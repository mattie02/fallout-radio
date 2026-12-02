#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/Config.h"
#include "core/Menu.h"
#include "core/Mixer.h"
#include "core/Prefs.h"
#include "core/Schedule.h"
#include "core/StationPlayer.h"
#include "core/Titles.h"
#include "core/Tuner.h"
#include "core/VolumeKnob.h"
#include "core/WarmUp.h"
#include "platform/Platform.h"

namespace radio {

// Main state machine: reads the dial, tunes, plays the tuned station's
// schedule mixed with static, draws the display. Also the hidden menu's host:
// what it shows and changes.
class Radio : private MenuHost {
public:
    struct Station {
        StationInfo info;
        Schedule schedule;  // closed if schedule.txt is missing or invalid
        bool scheduled = false;  // schedule.txt opened at startup
    };

    // Snapshot for debugging / the simulator's window title.
    struct Status {
        float dialMhz = 0;
        int station = -1;  // index into stations(), -1 if nothing in range
        float signal = 0;
        bool playing = false;  // a schedule entry is known for the station
        Schedule::Entry entry;
        uint32_t offsetMs = 0;
        float knob = -1;  // volume knob level 0..1, -1 if no knob reading yet
    };

    // Audio diagnostics, accumulated since the last call to audioStats().
    struct AudioStats {
        bool decoderOpen = false;
        int sampleRate = 0;          // as decoded from the current file
        uint32_t framesRendered = 0;
        float stationPeak = 0;       // 0..1, decoded station audio before mixing
        float outputPeak = 0;        // 0..1, after mixing and effects
        uint32_t storageRecoveries = 0;
    };
    AudioStats audioStats();

    explicit Radio(Platform& platform) : p_(platform), player_(platform.storage), menu_(*this) {}

    bool begin();
    // Call as often as possible. Never blocks.
    void update();
    // Re-reads /system/config.json (signal and audio settings).
    void reloadConfig();
    // Moves the dial (clamped to the dial range), as if turned there.
    void tuneTo(float mhz);
    // Overrides the master volume (0..1) until the config is reloaded. The
    // volume knob scales this: full turn = master volume.
    void setVolume(float volume);

    // Dial position in tenths of MHz.
    int dial() const { return dial_; }
    int dialMin() const { return dialMin_; }
    int dialMax() const { return dialMax_; }
    float dialMhz() const { return dial_ / 10.0f; }

    const std::vector<Station>& stations() const { return stations_; }
    Status status() const;
    bool menuOpen() const { return menu_.isOpen(); }
    // The sleep timer has run out and the radio has faded to silence.
    bool asleep() const { return sleep_ == Sleep::Asleep; }
    const Prefs& currentPrefs() const { return prefs_; }
    // Sets the clock to a local wall time (keeps daylight saving in step).
    bool setClock(int64_t localSeconds) { return setTime(localSeconds); }

private:
    static constexpr size_t kAudioBlock = 256;
    // Re-seek the player if it drifts this far from the clock.
    static constexpr int64_t kMaxDriftMs = 2000;

    // Reads config.json and the stations from storage, then applyConfig().
    void loadContent();
    // Dial range, signal and audio settings from config_; re-clamps the dial.
    void applyConfig();
    void loadStations();
    void retune();
    int64_t localMs();
    void syncPlayer(int64_t nowMs);
    void renderAudio();
    bool storageTrouble() const;
    void recoverStorage(int64_t nowMs);
    static std::string schedulePath(const Station& s);
    void render();
    void saveDialWhenSettled(uint32_t ms);
    enum class Button { None, Click, Hold };
    Button button(const InputState& in, uint32_t ms);
    // The hidden menu takes the encoder while it's open. Returns true if it
    // used the input (then the dial doesn't move).
    bool updateMenu(const InputState& in, Button b, uint32_t ms);
    // Sleep timer: runs it, and wakes the radio on any input once it has run
    // out. Returns true if the input only woke the radio.
    bool updateSleep(bool input, uint32_t ms);
    float screenBrightness() const;
    // Daylight saving: moves the clock when it's time (prefs_.dst). True if
    // it did.
    bool checkDst();
    void lookUpTitle();

    // MenuHost
    int64_t now() override { return p_.clock.now(); }
    bool setTime(int64_t localSeconds) override;
    Prefs& prefs() override { return prefs_; }
    void prefsChanged() override;
    int sleepMinutesLeft() override;
    void setSleep(int minutes) override;
    int guideCount() override;
    GuideEntry guide(int i) override;
    int guideTuned() override;
    void tune(int dial) override;
    NowPlaying nowPlaying() override;
    int stationCount() override { return guideCount(); }
    System::Info info() override { return p_.system.info(); }
    void message(std::string& title, std::string& text) override;
    bool startUsbDrive() override { return p_.system.startUsbDrive(); }

    Platform& p_;
    StationPlayer player_;
    Mixer mixer_;
    WarmUp warmUp_;
    int playerStation_ = -1;
    int16_t stationBuf_[kAudioBlock] = {};
    int16_t outBuf_[kAudioBlock] = {};
    int16_t beforeVolumeBuf_[kAudioBlock] = {};
    int16_t bootBuf_[kAudioBlock] = {};
    uint32_t statFrames_ = 0;
    int statStationPeak_ = 0;
    int statOutputPeak_ = 0;
    // Sub-second wall clock: Clock::now() has 1 s resolution.
    int64_t lastSec_ = INT64_MIN;
    uint32_t secStartMillis_ = 0;

    RadioConfig config_;
    std::vector<Station> stations_;
    Tuner tuner_;
    Tuner::Result tuned_;
    VolumeKnob knob_;

    int dial_ = 986;
    int dialMin_ = 880;
    int dialMax_ = 1080;

    // The dial is saved once it has stayed put for a while, not on every step.
    int savedDial_ = 0;
    int lastSeenDial_ = 0;
    uint32_t dialMovedMs_ = 0;

    // When a schedule lookup last failed (bad file): retry after a pause
    // rather than hammering storage every update.
    int64_t lastLookupFailMs_ = INT64_MIN / 2;
    bool lookupFailed_ = false;

    // False while storage hasn't answered since power-on: no config or
    // stations yet. Storage recovery keeps trying until it does.
    bool contentLoaded_ = false;
    // Storage recovery (SD card dropouts): retry with growing pauses.
    int64_t nextRecoveryMs_ = INT64_MIN / 2;
    int64_t recoveryBackoffMs_ = 2000;
    uint32_t statRecoveries_ = 0;

    bool dirty_ = true;
    int64_t shownMinute_ = -1;
    int64_t shownSec_ = -1;
    float shownKnob_ = -1;
    uint32_t flashUntil_ = 0;
    bool flashing_ = false;

    Menu menu_;
    uint32_t menuActiveMs_ = 0;  // last input while the menu was open
    bool buttonDown_ = false;
    uint32_t buttonDownMs_ = 0;
    bool holdFired_ = false;  // this press already counted as a hold

    Prefs prefs_;
    Prefs savedPrefs_;
    float shownBrightness_ = -1;

    // Sleep timer: runs, then fades the radio (sound and screen) to nothing.
    enum class Sleep { Off, Running, Fading, Asleep };
    Sleep sleep_ = Sleep::Off;
    uint32_t sleepAtMs_ = 0;   // Running: when the fade starts
    uint32_t fadeStartMs_ = 0;  // Fading, or waking (fading back up)
    float wakeFrom_ = 1;        // level the wake-up fade starts from
    bool waking_ = false;
    float sleepLevel_ = 1;      // 0..1, sound and screen

    // "Now playing": the title of the entry playing, looked up in titles.txt.
    TitleFinder titleFinder_;
    std::string titlePath_;  // the entry the title is for ("dir/path")
    std::string title_;      // "Title - Artist", empty if none was found
};

}  // namespace radio
