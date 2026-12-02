#include "core/Radio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/Dst.h"

namespace radio {

namespace {

constexpr uint32_t kPressFlashMs = 120;
// If a lookup fails (bad file, card error), wait this long before trying again.
constexpr int64_t kLookupRetryMs = 5000;
constexpr int64_t kRecoveryMinMs = 2000;
constexpr int64_t kRecoveryMaxMs = 30000;
constexpr float kKnobRedrawStep = 0.02f;
constexpr uint32_t kDialSaveDelayMs = 3000;
// Hidden menu: hold the button this long to open it; inside, a shorter hold
// goes back. It closes by itself after a while with no input.
constexpr uint32_t kMenuOpenHoldMs = 1500;
constexpr uint32_t kMenuBackHoldMs = 800;
constexpr uint32_t kMenuIdleMs = 30000;
constexpr int kForceRestart = -2;  // playerStation_ value that no target matches
// Sleep timer: the radio fades out over this long when it runs out, and back
// up this fast when woken.
constexpr uint32_t kSleepFadeMs = 30000;
constexpr uint32_t kWakeFadeMs = 1500;
// Redraw the screen when its brightness moves this much (fades).
constexpr float kBrightnessRedrawStep = 0.02f;
// /system/message.txt, the hidden menu's personal message: read at most this much.
constexpr size_t kMessageMax = 2048;

int tenths(float mhz) { return static_cast<int>(std::lround(mhz * 10.0f)); }

}  // namespace

bool Radio::begin() {
    bool ok = true;
    ok &= p_.display.begin();
    ok &= p_.input.begin();
    ok &= p_.clock.begin();
    const bool storageOk = p_.storage.begin();
    ok &= storageOk;

    mixer_.setRadioLevel(0, true);
    loadPrefs(p_.settings, prefs_);
    savedPrefs_ = prefs_;
    checkDst();
    int restored = dial_;
    if (p_.settings.loadDial(restored)) dial_ = restored;
    if (storageOk) {
        loadContent();
        warmUp_.begin(p_.storage);
    } else {
        // Not there yet (a cold card can be slow to wake): recoverStorage()
        // keeps trying, and the stations appear once it answers.
        applyConfig();
    }
    savedDial_ = lastSeenDial_ = dial_;
    dialMovedMs_ = p_.clock.millis();
    // Last: once it starts, the output needs feeding, and loading takes a while.
    ok &= p_.audio.begin(kSampleRate);
    return ok;
}

void Radio::loadContent() {
    loadRadioConfig(p_.storage, config_);
    loadStations();
    contentLoaded_ = true;
    applyConfig();
}

void Radio::applyConfig() {
    dialMin_ = tenths(config_.dialMinMhz);
    dialMax_ = std::max(dialMin_, tenths(config_.dialMaxMhz));
    dial_ = std::min(std::max(dial_, dialMin_), dialMax_);
    tuner_.setSignal(config_.lockMhz, config_.fadeMhz);
    mixer_.configure(config_.audio);
    retune();
    dirty_ = true;
}

void Radio::reloadConfig() {
    RadioConfig fresh;  // keys removed from the file go back to defaults
    loadRadioConfig(p_.storage, fresh);
    fresh.dialMinMhz = config_.dialMinMhz;  // dial range needs a restart
    fresh.dialMaxMhz = config_.dialMaxMhz;
    config_ = fresh;
    tuner_.setSignal(config_.lockMhz, config_.fadeMhz);
    mixer_.configure(config_.audio);
    retune();
}

void Radio::loadStations() {
    std::vector<std::string> dirs;
    if (!p_.storage.list("/stations", dirs)) return;
    std::sort(dirs.begin(), dirs.end());
    for (const auto& dir : dirs) {
        Station s;
        if (!loadStationInfo(p_.storage, dir, s.info)) continue;
        s.scheduled = s.schedule.open(p_.storage, schedulePath(s).c_str());
        stations_.push_back(std::move(s));
    }
    std::stable_sort(stations_.begin(), stations_.end(), [](const Station& a, const Station& b) {
        return a.info.frequencyMhz < b.info.frequencyMhz;
    });
    std::vector<float> freqs;
    for (const auto& s : stations_) freqs.push_back(s.info.frequencyMhz);
    tuner_.setStations(std::move(freqs));
}

void Radio::retune() {
    const Tuner::Result r = tuner_.tune(dialMhz());
    if (r.station != tuned_.station || r.signal != tuned_.signal) dirty_ = true;
    tuned_ = r;
}

void Radio::tuneTo(float mhz) {
    dial_ = std::min(std::max(tenths(mhz), dialMin_), dialMax_);
    dirty_ = true;
    retune();
}

void Radio::setVolume(float volume) {
    config_.audio.volume = volume;
    mixer_.configure(config_.audio);
}

int64_t Radio::localMs() {
    const int64_t sec = p_.clock.now();
    const uint32_t ms = p_.clock.millis();
    if (sec != lastSec_) {
        lastSec_ = sec;
        secStartMillis_ = ms;
    }
    return sec * 1000 + std::min<uint32_t>(ms - secStartMillis_, 999);
}

// The player moves from entry to entry by itself; the schedule is only
// searched (storage reads) when starting a station or when the player has
// drifted from the clock, e.g. after a clock change.
void Radio::syncPlayer(int64_t nowMs) {
    int target = -1;
    if (tuned_.station >= 0 && tuned_.signal > 0 && stations_[tuned_.station].schedule.isOpen())
        target = tuned_.station;

    bool restart = target != playerStation_;
    if (!restart && target >= 0) {
        if (player_.active()) {
            // Cheap check, no storage access: is the player where the clock says?
            const int64_t length = stations_[target].schedule.lengthMs();
            int64_t drift = (static_cast<int64_t>(player_.schedulePositionMs()) -
                             Schedule::positionMs(nowMs, stations_[target].schedule.lengthMs())) %
                            length;
            if (drift > length / 2) drift -= length;
            if (drift < -length / 2) drift += length;
            restart = drift > kMaxDriftMs || drift < -kMaxDriftMs;
        } else {
            restart = nowMs - lastLookupFailMs_ >= kLookupRetryMs;  // previous lookup failed
        }
    }
    if (!restart) return;

    playerStation_ = target;
    if (target < 0) {
        player_.stop();
        return;
    }
    Schedule::Position pos;
    lookupFailed_ = !stations_[target].schedule.lookup(nowMs, pos);
    if (!lookupFailed_) {
        player_.start(stations_[target].info.dir, stations_[target].schedule, pos);
    } else {
        player_.stop();
        lastLookupFailMs_ = nowMs;
    }
}

std::string Radio::schedulePath(const Station& s) {
    return "/stations/" + s.info.dir + "/schedule.txt";
}

bool Radio::storageTrouble() const {
    if (!contentLoaded_ || player_.failed() || lookupFailed_) return true;
    for (const auto& s : stations_)
        if (s.scheduled && !s.schedule.isOpen()) return true;  // lost in a failed recovery
    return false;
}

// SD cards can drop out (power dips, worn contacts). Rather than going silent
// until a reboot: close everything, remount, reopen the schedules and resume
// the station where the clock says. Each attempt can stall the audio briefly,
// so retries back off from 2 s to 30 s while the trouble persists.
void Radio::recoverStorage(int64_t nowMs) {
    if (!storageTrouble()) {
        recoveryBackoffMs_ = kRecoveryMinMs;
        return;
    }
    if (nowMs < nextRecoveryMs_) return;

    player_.stop();
    warmUp_.stop();
    for (auto& s : stations_) s.schedule.close();
    const bool back = p_.storage.recover();
    if (!contentLoaded_) {
        if (back) loadContent();  // the card wasn't ready at power-on
    } else {
        for (auto& s : stations_)
            if (s.scheduled) s.schedule.open(p_.storage, schedulePath(s).c_str());
    }
    lookupFailed_ = false;
    playerStation_ = kForceRestart;
    ++statRecoveries_;

    nextRecoveryMs_ = nowMs + recoveryBackoffMs_;
    recoveryBackoffMs_ = std::min(recoveryBackoffMs_ * 2, kRecoveryMaxMs);
}

void Radio::renderAudio() {
    size_t avail = p_.audio.availableFrames();
    while (avail >= kAudioBlock) {
        player_.read(stationBuf_, kAudioBlock);
        const bool boot = warmUp_.playing();
        warmUp_.read(bootBuf_, kAudioBlock);
        mixer_.setRadioLevel(warmUp_.radioLevel() * sleepLevel_);
        mixer_.render(stationBuf_, tuned_.signal, outBuf_, kAudioBlock, beforeVolumeBuf_,
                      boot ? bootBuf_ : nullptr);
        p_.display.audio(beforeVolumeBuf_, kAudioBlock);
        for (size_t i = 0; i < kAudioBlock; ++i) {
            statStationPeak_ = std::max(statStationPeak_, std::abs(static_cast<int>(stationBuf_[i])));
            statOutputPeak_ = std::max(statOutputPeak_, std::abs(static_cast<int>(outBuf_[i])));
        }
        statFrames_ += kAudioBlock;
        const size_t written = p_.audio.write(outBuf_, kAudioBlock);
        if (written < kAudioBlock) break;
        avail -= kAudioBlock;
    }
}

Radio::AudioStats Radio::audioStats() {
    AudioStats s;
    s.decoderOpen = player_.active() && player_.decoderOpen();
    s.sampleRate = player_.decodedSampleRate();
    s.framesRendered = statFrames_;
    s.stationPeak = statStationPeak_ / 32768.0f;
    s.outputPeak = statOutputPeak_ / 32768.0f;
    s.storageRecoveries = statRecoveries_;
    statRecoveries_ = 0;
    statFrames_ = 0;
    statStationPeak_ = statOutputPeak_ = 0;
    return s;
}

void Radio::update() {
    const InputState in = p_.input.read();
    bool knobMoved = false;
    if (in.knob >= 0) {
        const bool first = knob_.level() < 0;
        if (knob_.update(in.knob)) {
            mixer_.setKnobGain(knob_.gain(), first);
            // The pot jitters by a percent or so: don't redraw the screen for that.
            const float level = knob_.level();
            if (shownKnob_ < 0 || std::fabs(level - shownKnob_) >= kKnobRedrawStep ||
                ((level == 0 || level == 1) && level != shownKnob_)) {
                knobMoved = shownKnob_ >= 0;
                shownKnob_ = level;
                dirty_ = true;
            }
        }
    }
    const uint32_t ms = p_.clock.millis();
    const Button b = button(in, ms);
    const bool woke = updateSleep(in.dialSteps != 0 || in.pressed || in.held || knobMoved, ms);
    if (!woke && !updateMenu(in, b, ms) && in.dialSteps != 0) {
        const int d = std::min(std::max(dial_ + in.dialSteps, dialMin_), dialMax_);
        if (d != dial_) {
            dial_ = d;
            dirty_ = true;
            retune();
        }
    }

    if (in.pressed && !woke && !menu_.isOpen()) {
        flashing_ = true;
        flashUntil_ = ms + kPressFlashMs;
        dirty_ = true;
    } else if (flashing_ && static_cast<int32_t>(ms - flashUntil_) >= 0) {
        flashing_ = false;
        dirty_ = true;
    }

    const int64_t nowMs = localMs();
    syncPlayer(nowMs);
    renderAudio();
    recoverStorage(nowMs);

    saveDialWhenSettled(ms);

    if (lastSec_ / 60 != shownMinute_) {
        if (checkDst()) localMs();  // show the new time straight away
        shownMinute_ = lastSec_ / 60;
        dirty_ = true;
    }
    if (menu_.isOpen()) {
        if (menu_.live() && lastSec_ != shownSec_) dirty_ = true;  // time into a song
        lookUpTitle();
    }
    shownSec_ = lastSec_;
    const float brightness = screenBrightness();
    if (std::fabs(brightness - shownBrightness_) >= kBrightnessRedrawStep ||
        ((brightness == 0 || brightness == 1) && brightness != shownBrightness_))
        dirty_ = true;

    if (dirty_) {
        render();
        dirty_ = false;
    }
}

// A click is a press let go before the hold time; a hold fires once, while
// still held, so the menu opens without waiting for the release.
Radio::Button Radio::button(const InputState& in, uint32_t ms) {
    // Pressed and released between two reads (fast taps in the simulator).
    if (in.pressed && !in.held && !buttonDown_) return Button::Click;
    if (in.held && !buttonDown_) {
        buttonDown_ = true;
        buttonDownMs_ = ms;
        holdFired_ = false;
    } else if (!in.held && buttonDown_) {
        buttonDown_ = false;
        return holdFired_ ? Button::None : Button::Click;
    }
    const uint32_t holdMs = menu_.isOpen() ? kMenuBackHoldMs : kMenuOpenHoldMs;
    if (buttonDown_ && !holdFired_ && ms - buttonDownMs_ >= holdMs) {
        holdFired_ = true;
        return Button::Hold;
    }
    return Button::None;
}

bool Radio::updateMenu(const InputState& in, Button b, uint32_t ms) {
    if (!menu_.isOpen()) {
        if (b != Button::Hold) return false;
        menu_.open();
        menuActiveMs_ = ms;
        flashing_ = false;
        dirty_ = true;
        return true;
    }
    bool changed = false;
    if (in.dialSteps != 0) changed |= menu_.turn(in.dialSteps);
    if (b == Button::Click) changed |= menu_.click();
    if (b == Button::Hold) changed |= menu_.back();
    if (in.dialSteps != 0 || b != Button::None || buttonDown_) menuActiveMs_ = ms;
    if (menu_.isOpen() && ms - menuActiveMs_ >= kMenuIdleMs) {
        menu_.close();
        changed = true;
    }
    if (changed) dirty_ = true;
    return true;
}

void Radio::saveDialWhenSettled(uint32_t ms) {
    if (dial_ != lastSeenDial_) {
        lastSeenDial_ = dial_;
        dialMovedMs_ = ms;
    }
    if (dial_ == savedDial_ || ms - dialMovedMs_ < kDialSaveDelayMs) return;
    p_.settings.saveDial(dial_);
    savedDial_ = dial_;
}

Radio::Status Radio::status() const {
    Status s;
    s.dialMhz = dialMhz();
    s.station = tuned_.station;
    s.signal = tuned_.signal;
    s.knob = knob_.level();
    if (player_.active() && playerStation_ == tuned_.station) {
        s.playing = true;
        s.entry = player_.entry();
        s.offsetMs = player_.offsetMs();
    }
    return s;
}

void Radio::render() {
    DisplayState d;
    d.dial = dial_;
    d.dialMin = dialMin_;
    d.dialMax = dialMax_;
    if (tuned_.station >= 0) {
        std::snprintf(d.station, sizeof(d.station), "%s", stations_[tuned_.station].info.name.c_str());
    }
    d.signal = tuned_.signal;
    const int64_t secOfDay = ((shownMinute_ * 60) % 86400 + 86400) % 86400;
    d.hour = static_cast<int>(secOfDay / 3600);
    d.minute = static_cast<int>(secOfDay / 60 % 60);
    d.volume = shownKnob_;
    d.flash = flashing_;
    d.brightness = shownBrightness_ = screenBrightness();
    menu_.fill(d);
    p_.display.show(d);
}

float Radio::screenBrightness() const {
    const int64_t secOfDay = ((lastSec_ % 86400) + 86400) % 86400;
    float level = prefs_.screenLevel(static_cast<int>(secOfDay / 3600));
    const int preview = menu_.previewBrightness();
    if (preview >= 0) level = preview / 100.0f;
    return level * sleepLevel_;
}

// --- Sleep timer ----------------------------------------------------------------

bool Radio::updateSleep(bool input, uint32_t ms) {
    bool woke = false;
    if (input && (sleep_ == Sleep::Fading || sleep_ == Sleep::Asleep)) {
        // Any touch wakes it, and does nothing else: the dial stays put, and a
        // press held on doesn't open the menu.
        sleep_ = Sleep::Off;
        waking_ = true;
        wakeFrom_ = sleepLevel_;
        fadeStartMs_ = ms;
        holdFired_ = buttonDown_;
        woke = true;
    }
    switch (sleep_) {
        case Sleep::Off:
            if (waking_) {
                const float t = static_cast<float>(ms - fadeStartMs_) / kWakeFadeMs;
                sleepLevel_ = std::min(1.0f, wakeFrom_ + t * (1 - wakeFrom_));
                waking_ = sleepLevel_ < 1;
            } else {
                sleepLevel_ = 1;
            }
            break;
        case Sleep::Running:
            if (static_cast<int32_t>(ms - sleepAtMs_) >= 0) {
                sleep_ = Sleep::Fading;
                fadeStartMs_ = sleepAtMs_;
                if (menu_.isOpen()) {
                    menu_.close();
                    dirty_ = true;
                }
            }
            break;
        case Sleep::Fading: {
            const float t = static_cast<float>(ms - fadeStartMs_) / kSleepFadeMs;
            sleepLevel_ = std::max(0.0f, 1 - t);
            if (sleepLevel_ == 0) sleep_ = Sleep::Asleep;
            break;
        }
        case Sleep::Asleep: sleepLevel_ = 0; break;
    }
    return woke;
}

int Radio::sleepMinutesLeft() {
    if (sleep_ != Sleep::Running) return -1;
    const uint32_t left = sleepAtMs_ - p_.clock.millis();
    if (static_cast<int32_t>(left) <= 0) return 0;
    return static_cast<int>((left + 59999) / 60000);
}

void Radio::setSleep(int minutes) {
    if (minutes <= 0) {
        if (sleep_ == Sleep::Running) sleep_ = Sleep::Off;
        return;
    }
    sleep_ = Sleep::Running;
    sleepAtMs_ = p_.clock.millis() + static_cast<uint32_t>(minutes) * 60000u;
}

// --- Clock and settings ------------------------------------------------------------

bool Radio::checkDst() {
    if (!prefs_.dst) return false;
    const int64_t now = p_.clock.now();
    const int64_t change = dstCorrection(now, prefs_.onDaylight);
    if (change == 0) return false;
    // Flip the flag even if the clock chip didn't take it: the clock has moved
    // either way, and otherwise it would move again every minute.
    p_.clock.set(now + change);
    prefs_.onDaylight = change > 0;
    savePrefs(p_.settings, prefs_, savedPrefs_);
    dirty_ = true;
    return true;
}

bool Radio::setTime(int64_t localSeconds) {
    const bool kept = p_.clock.set(localSeconds);
    if (prefs_.dst) {
        prefs_.onDaylight = usDaylightWall(localSeconds);
        savePrefs(p_.settings, prefs_, savedPrefs_);
    }
    dirty_ = true;
    return kept;
}

void Radio::prefsChanged() {
    // Turning daylight saving on: the clock shows the right time now, so it's
    // on daylight time if this is summer.
    if (prefs_.dst && !savedPrefs_.dst) prefs_.onDaylight = usDaylightWall(p_.clock.now());
    savePrefs(p_.settings, prefs_, savedPrefs_);
    dirty_ = true;
}

// --- Station guide, now playing, message ----------------------------------------------

int Radio::guideCount() {
    int n = 0;
    for (const auto& s : stations_) n += !s.info.hidden;
    return n;
}

MenuHost::GuideEntry Radio::guide(int i) {
    for (const auto& s : stations_) {
        if (s.info.hidden) continue;
        if (i-- == 0) return {s.info.name, tenths(s.info.frequencyMhz)};
    }
    return {};
}

int Radio::guideTuned() {
    if (tuned_.station < 0 || stations_[tuned_.station].info.hidden) return -1;
    int n = 0;
    for (int i = 0; i < tuned_.station; ++i) n += !stations_[i].info.hidden;
    return n;
}

void Radio::tune(int dial) {
    dial_ = std::min(std::max(dial, dialMin_), dialMax_);
    dirty_ = true;
    retune();
}

void Radio::lookUpTitle() {
    if (tuned_.station < 0 || !player_.active() || playerStation_ != tuned_.station) return;
    const Schedule::Entry& e = player_.entry();
    const std::string key = stations_[tuned_.station].info.dir + "/" + e.path;
    if (key != titlePath_) {
        titlePath_ = key;
        title_.clear();
        titleFinder_.stop();
        if (!e.isSilence()) titleFinder_.start(p_.storage, stations_[tuned_.station].info.dir, e.path);
    }
    if (titleFinder_.busy() && !titleFinder_.step() && titleFinder_.found()) {
        title_ = toAscii(titleFinder_.name());
        dirty_ = true;
    }
}

MenuHost::NowPlaying Radio::nowPlaying() {
    NowPlaying np;
    if (tuned_.station < 0) return np;
    const Station& s = stations_[tuned_.station];
    np.station = s.info.name;
    if (!player_.active() || playerStation_ != tuned_.station) {
        np.what = "Nothing on the air";
        return np;
    }
    const Schedule::Entry& e = player_.entry();
    np.positionMs = player_.offsetMs();
    np.lengthMs = e.durationMs;
    if (e.isSilence()) {
        np.what = "Dead air";
        return np;
    }
    const char* slash = std::strchr(e.path, '/');
    const char* label = categoryLabel(slash ? std::string(e.path, slash - e.path) : std::string());
    if (label[0]) {
        np.what = label;
    } else if (titlePath_ == s.info.dir + "/" + e.path && !title_.empty()) {
        splitTitle(title_, np.title, np.artist);
    } else {
        np.title = titleFromFileName(e.path);
    }
    return np;
}

void Radio::message(std::string& title, std::string& text) {
    title.clear();
    text.clear();
    auto f = p_.storage.open("/system/message.txt");
    if (!f) return;
    std::string all(std::min<size_t>(f->size(), kMessageMax), '\0');
    all.resize(f->read(reinterpret_cast<uint8_t*>(&all[0]), all.size()));
    all = toAscii(all);
    const size_t nl = all.find('\n');
    title = all.substr(0, nl);
    while (!title.empty() && (title.back() == '\r' || title.back() == ' ')) title.pop_back();
    if (title.size() > 20) title.resize(20);
    if (nl != std::string::npos) text = all.substr(nl + 1);
}

}  // namespace radio
