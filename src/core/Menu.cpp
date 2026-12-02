#include "core/Menu.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace radio {

namespace {

constexpr int kMinYear = 2024;
constexpr int kMaxYear = 2099;
constexpr int kBrightnessStep = 10;
const int kNightLevels[] = {0, 5, 10, 20, 30, 50};
constexpr int kNightLevelCount = sizeof(kNightLevels) / sizeof(kNightLevels[0]);

const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* const kDays[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

int daysInMonth(int year, int month) {
    static const int kLen[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kLen[month - 1];
}

// lo..hi inclusive, wrapping round.
int wrapInt(int v, int lo, int hi) {
    const int n = hi - lo + 1;
    return lo + ((v - lo) % n + n) % n;
}

int clampInt(int v, int lo, int hi) { return std::min(std::max(v, lo), hi); }

void setRow(DisplayState& d, int i, const char* label, const char* value = "") {
    if (i >= DisplayState::kMenuRows) return;
    std::snprintf(d.rows[i].label, sizeof(d.rows[i].label), "%s", label);
    std::snprintf(d.rows[i].value, sizeof(d.rows[i].value), "%s", value);
}

void setHint(DisplayState& d, const char* hint) { std::snprintf(d.hint, sizeof(d.hint), "%s", hint); }

void formatSleep(char* out, size_t size, int minutes) {
    if (minutes <= 0) std::snprintf(out, size, "Off");
    else std::snprintf(out, size, "%d min", minutes);
}

void formatBytes(char* out, size_t size, uint64_t bytes) {
    const double gb = bytes / 1e9;
    if (gb >= 1) std::snprintf(out, size, "%.1f GB", gb);
    else std::snprintf(out, size, "%d MB", static_cast<int>(bytes / 1000000));
}

void formatDuration(char* out, size_t size, uint32_t ms) {
    const uint32_t s = ms / 1000;
    if (s >= 3600) std::snprintf(out, size, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
    else std::snprintf(out, size, "%u:%02u", s / 60, s % 60);
}

int nightLevelIndex(int level) {
    for (int i = 0; i < kNightLevelCount; ++i)
        if (kNightLevels[i] >= level) return i;
    return kNightLevelCount - 1;
}

}  // namespace

std::vector<std::string> Menu::wrap(const std::string& text, int width) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string para = text.substr(start, end - start);
        if (!para.empty() && para.back() == '\r') para.pop_back();
        std::string line;
        size_t i = 0;
        bool any = false;
        while (i < para.size()) {
            while (i < para.size() && para[i] == ' ') ++i;
            if (i >= para.size()) break;
            size_t j = para.find(' ', i);
            if (j == std::string::npos) j = para.size();
            std::string word = para.substr(i, j - i);
            i = j;
            while (static_cast<int>(word.size()) > width) {  // a very long word
                if (!line.empty()) lines.push_back(line);
                lines.push_back(word.substr(0, width));
                word = word.substr(width);
                line.clear();
            }
            if (line.empty()) {
                line = word;
            } else if (static_cast<int>(line.size() + 1 + word.size()) <= width) {
                line += ' ' + word;
            } else {
                lines.push_back(line);
                line = word;
            }
            any = true;
        }
        if (!line.empty() || !any) lines.push_back(line);  // a blank line stays
        if (end == text.size()) break;
        start = end + 1;
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    while (!lines.empty() && lines.front().empty()) lines.erase(lines.begin());
    return lines;
}

void Menu::open() {
    page_ = Page::Main;
    selected_ = 0;
    editing_ = false;
    notice_[0] = 0;
    std::string text;
    host_.message(messageTitle_, text);
    message_ = wrap(text);
}

void Menu::close() {
    if (editing_ && page_ == Page::Screen) host_.prefsChanged();
    page_ = Page::Closed;
    editing_ = false;
}

std::vector<int> Menu::mainRows() const {
    std::vector<int> rows = {kNow, kGuide, kSleep, kScreen, kTime, kDst, kInfo, kUsb};
    if (!messageTitle_.empty()) rows.push_back(kMessage);
    rows.push_back(kExit);
    return rows;
}

int Menu::rowCount() const {
    switch (page_) {
        case Page::Main: return static_cast<int>(mainRows().size());
        case Page::Guide: return host_.guideCount();
        case Page::Screen: return kScreenRows;
        case Page::SetTime: return kTimeRows;
        case Page::Info: return kInfoRows;
        case Page::Usb: return kUsbRows;
        case Page::NowPlaying:
        case Page::Message: return static_cast<int>(textLines().size());
        default: return 0;
    }
}

std::vector<std::string> Menu::textLines() const {
    if (page_ == Page::Message) return message_;
    if (page_ != Page::NowPlaying) return {};
    const MenuHost::NowPlaying np = host_.nowPlaying();
    std::vector<std::string> lines;
    if (np.station.empty()) {
        lines = {"", "Just static.", "", "Tune in a station", "to hear what's on."};
        return lines;
    }
    for (auto& l : wrap(np.station)) lines.push_back(l);
    lines.push_back("");
    if (!np.what.empty()) {
        for (auto& l : wrap(np.what)) lines.push_back(l);
    } else {
        for (auto& l : wrap(np.title)) lines.push_back(l);
        if (!np.artist.empty())
            for (auto& l : wrap(np.artist)) lines.push_back(l);
    }
    char t[32], len[16];
    formatDuration(t, sizeof(t), np.positionMs);
    if (np.lengthMs > 0) {
        formatDuration(len, sizeof(len), np.lengthMs);
        std::snprintf(t + std::strlen(t), sizeof(t) - std::strlen(t), " of %s", len);
    }
    lines.push_back(t);
    return lines;
}

int Menu::previewBrightness() const {
    if (page_ != Page::Screen || !editing_) return -1;
    const Prefs& p = host_.prefs();
    if (selected_ == kBright) return p.brightness;
    if (selected_ == kNightLevel) return p.nightLevel > 0 ? std::min(p.nightLevel, p.brightness) : p.brightness;
    return -1;
}

bool Menu::turn(int steps) {
    if (!isOpen() || steps == 0) return false;
    notice_[0] = 0;
    if (editing_) {
        if (page_ == Page::SetTime) changeTime(steps);
        else if (page_ == Page::Screen) changeScreen(steps);
        else if (page_ == Page::Main)  // the sleep timer
            sleepChoice_ = clampInt(sleepChoice_ + steps, 0, kSleepChoiceCount - 1);
        return true;
    }
    const int count = rowCount();
    const int last = isText() ? std::max(count - kTextLines, 0) : count - 1;
    const int next = clampInt(selected_ + steps, 0, std::max(last, 0));
    if (next == selected_) return false;
    selected_ = next;
    return true;
}

void Menu::changeTime(int steps) {
    CivilTime& t = edit_;
    switch (selected_) {
        case kHour: t.hour = wrapInt(t.hour + steps, 0, 23); break;
        case kMinute: t.minute = wrapInt(t.minute + steps, 0, 59); break;
        case kDay: t.day = wrapInt(t.day + steps, 1, daysInMonth(t.year, t.month)); break;
        case kMonth: t.month = wrapInt(t.month + steps, 1, 12); break;
        case kYear: t.year = clampInt(t.year + steps, kMinYear, kMaxYear); break;
        default: break;
    }
    t.day = std::min(t.day, daysInMonth(t.year, t.month));  // e.g. 31 Jan -> Feb
}

void Menu::changeScreen(int steps) {
    Prefs& p = host_.prefs();
    switch (selected_) {
        case kBright: p.brightness = clampInt(p.brightness + steps * kBrightnessStep, 10, 100); break;
        case kNightLevel:
            p.nightLevel = kNightLevels[clampInt(nightLevelIndex(p.nightLevel) + steps, 0, kNightLevelCount - 1)];
            break;
        case kNightFrom: p.nightFrom = wrapInt(p.nightFrom + steps, 0, 23); break;
        case kNightUntil: p.nightUntil = wrapInt(p.nightUntil + steps, 0, 23); break;
        default: break;
    }
}

void Menu::toMain(int row) {
    page_ = Page::Main;
    editing_ = false;
    const std::vector<int> rows = mainRows();
    const auto it = std::find(rows.begin(), rows.end(), row);
    selected_ = it == rows.end() ? 0 : static_cast<int>(it - rows.begin());
}

void Menu::clickMain() {
    const std::vector<int> rows = mainRows();
    switch (rows[clampInt(selected_, 0, static_cast<int>(rows.size()) - 1)]) {
        case kNow:
            page_ = Page::NowPlaying;
            selected_ = 0;
            break;
        case kGuide:
            page_ = Page::Guide;
            selected_ = std::max(host_.guideTuned(), 0);
            break;
        case kSleep:
            if (!editing_) {
                const int left = host_.sleepMinutesLeft();
                sleepChoice_ = 0;
                if (left > 0)
                    while (sleepChoice_ + 1 < kSleepChoiceCount && kSleepChoices[sleepChoice_] < left) ++sleepChoice_;
                editing_ = true;
            } else {
                host_.setSleep(kSleepChoices[sleepChoice_]);
                editing_ = false;
                if (kSleepChoices[sleepChoice_] > 0) std::snprintf(notice_, sizeof(notice_), "Sleep timer set");
            }
            break;
        case kScreen:
            page_ = Page::Screen;
            selected_ = kBright;
            break;
        case kTime:
            page_ = Page::SetTime;
            edit_ = fromSeconds(host_.now());
            edit_.year = clampInt(edit_.year, kMinYear, kMaxYear);
            edit_.second = 0;
            selected_ = kHour;
            break;
        case kDst: {
            Prefs& p = host_.prefs();
            p.dst = !p.dst;
            host_.prefsChanged();
            break;
        }
        case kInfo:
            info_ = host_.info();
            page_ = Page::Info;
            selected_ = kInfoBack;
            break;
        case kUsb:
            page_ = Page::Usb;
            selected_ = kUsbCancel;
            break;
        case kMessage:
            page_ = Page::Message;
            selected_ = 0;
            break;
        case kExit: close(); break;
    }
}

bool Menu::click() {
    if (!isOpen()) return false;
    notice_[0] = 0;
    switch (page_) {
        case Page::Main: clickMain(); break;
        case Page::NowPlaying: toMain(kNow); break;
        case Page::Message: toMain(kMessage); break;
        case Page::Info: toMain(kInfo); break;
        case Page::Guide:
            if (host_.guideCount() > 0) host_.tune(host_.guide(clampInt(selected_, 0, host_.guideCount() - 1)).dial);
            close();
            break;
        case Page::Screen:
            if (selected_ == kScreenBack) {
                toMain(kScreen);
            } else {
                if (editing_) host_.prefsChanged();
                editing_ = !editing_;
            }
            break;
        case Page::SetTime:
            if (selected_ < kSave) {
                editing_ = !editing_;
            } else {
                if (selected_ == kSave) {
                    const bool kept = host_.setTime(toSeconds(edit_));
                    toMain(kTime);
                    std::snprintf(notice_, sizeof(notice_), kept ? "Time set" : "No clock chip!");
                } else {
                    toMain(kTime);
                }
            }
            break;
        case Page::Usb:
            if (selected_ == kUsbStart && !host_.startUsbDrive()) {
                toMain(kUsb);
                std::snprintf(notice_, sizeof(notice_), "Not on this radio");
            } else {
                toMain(kUsb);
            }
            break;
        default: break;
    }
    return true;
}

bool Menu::back() {
    if (!isOpen()) return false;
    notice_[0] = 0;
    if (editing_) {
        if (page_ == Page::Screen) host_.prefsChanged();
        editing_ = false;
        return true;
    }
    switch (page_) {
        case Page::Main: close(); break;
        case Page::NowPlaying: toMain(kNow); break;
        case Page::Guide: toMain(kGuide); break;
        case Page::Screen: toMain(kScreen); break;
        case Page::SetTime: toMain(kTime); break;
        case Page::Info: toMain(kInfo); break;
        case Page::Usb: toMain(kUsb); break;
        case Page::Message: toMain(kMessage); break;
        default: break;
    }
    return true;
}

void Menu::fillMain(DisplayState& d) const {
    std::snprintf(d.menu, sizeof(d.menu), "Settings");
    const std::vector<int> rows = mainRows();
    const Prefs& p = host_.prefs();
    char v[16];
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        switch (rows[i]) {
            case kNow: setRow(d, i, "Now playing"); break;
            case kGuide: setRow(d, i, "Station guide"); break;
            case kSleep:
                formatSleep(v, sizeof(v),
                            editing_ ? kSleepChoices[sleepChoice_] : host_.sleepMinutesLeft());
                setRow(d, i, "Sleep timer", v);
                break;
            case kScreen:
                std::snprintf(v, sizeof(v), "%d%%", p.brightness);
                setRow(d, i, "Screen", v);
                break;
            case kTime: {
                const CivilTime t = fromSeconds(host_.now());
                std::snprintf(v, sizeof(v), "%02d:%02d", t.hour, t.minute);
                setRow(d, i, "Set the time", v);
                break;
            }
            case kDst: setRow(d, i, "Daylight saving", p.dst ? "Auto" : "Off"); break;
            case kInfo: setRow(d, i, "Radio info"); break;
            case kUsb: setRow(d, i, "USB drive"); break;
            case kMessage: setRow(d, i, messageTitle_.c_str()); break;
            case kExit: setRow(d, i, "Exit"); break;
        }
    }
    setHint(d, notice_[0] ? notice_ : editing_ ? "Turn, then press" : "Hold to leave");
}

void Menu::fillText(DisplayState& d, const char* title) const {
    std::snprintf(d.menu, sizeof(d.menu), "%s", title);
    const std::vector<std::string> lines = textLines();
    const int count = static_cast<int>(lines.size());
    const int first = clampInt(selected_, 0, std::max(count - kTextLines, 0));
    int n = 0;
    for (int i = first; i < count && n < kTextLines; ++i, ++n) setRow(d, n, lines[i].c_str());
    d.text = true;
    d.rowCount = n;
    d.selected = 0;
    d.moreAbove = first > 0;
    d.moreBelow = first + n < count;
    setHint(d, d.moreAbove || d.moreBelow ? "Turn to read on" : "Press to go back");
}

void Menu::fill(DisplayState& d) const {
    d.text = d.moreAbove = d.moreBelow = false;
    if (!isOpen()) {
        d.menu[0] = 0;
        d.rowCount = 0;
        return;
    }
    if (isText()) {
        fillText(d, page_ == Page::NowPlaying ? "Now playing" : messageTitle_.c_str());
        return;
    }
    char v[16];
    switch (page_) {
        case Page::Main: fillMain(d); break;
        case Page::Guide: {
            std::snprintf(d.menu, sizeof(d.menu), "Station guide");
            const int n = std::min(host_.guideCount(), DisplayState::kMenuRows);
            for (int i = 0; i < n; ++i) {
                const MenuHost::GuideEntry g = host_.guide(i);
                std::snprintf(v, sizeof(v), "%d.%d", g.dial / 10, g.dial % 10);
                setRow(d, i, g.name.c_str(), v);
            }
            setHint(d, "Press to tune");
            break;
        }
        case Page::Screen: {
            std::snprintf(d.menu, sizeof(d.menu), "Screen");
            const Prefs& p = host_.prefs();
            std::snprintf(v, sizeof(v), "%d%%", p.brightness);
            setRow(d, kBright, "Brightness", v);
            if (p.nightLevel > 0) std::snprintf(v, sizeof(v), "%d%%", p.nightLevel);
            else std::snprintf(v, sizeof(v), "Off");
            setRow(d, kNightLevel, "Night dim", v);
            std::snprintf(v, sizeof(v), "%02d:00", p.nightFrom);
            setRow(d, kNightFrom, "Night from", v);
            std::snprintf(v, sizeof(v), "%02d:00", p.nightUntil);
            setRow(d, kNightUntil, "Night until", v);
            setRow(d, kScreenBack, "Back");
            setHint(d, editing_ ? "Turn, then press" : selected_ == kScreenBack ? "Press to pick" : "Press to change");
            break;
        }
        case Page::SetTime: {
            std::snprintf(d.menu, sizeof(d.menu), "Set the time");
            const CivilTime& t = edit_;
            std::snprintf(v, sizeof(v), "%02d", t.hour);
            setRow(d, kHour, "Hour", v);
            std::snprintf(v, sizeof(v), "%02d", t.minute);
            setRow(d, kMinute, "Minute", v);
            std::snprintf(v, sizeof(v), "%s %d", kDays[t.weekday()], t.day);
            setRow(d, kDay, "Day", v);
            setRow(d, kMonth, "Month", kMonths[t.month - 1]);
            std::snprintf(v, sizeof(v), "%d", t.year);
            setRow(d, kYear, "Year", v);
            setRow(d, kSave, "Save");
            setRow(d, kCancel, "Cancel");
            setHint(d, editing_ ? "Turn, then press" : selected_ < kSave ? "Press to change" : "Press to pick");
            break;
        }
        case Page::Info: {
            std::snprintf(d.menu, sizeof(d.menu), "Radio info");
            if (info_.cardBytes > 0) formatBytes(v, sizeof(v), info_.cardBytes);
            else std::snprintf(v, sizeof(v), "-");
            setRow(d, kCard, "SD card", v);
            if (info_.hasFree) formatBytes(v, sizeof(v), info_.freeBytes);
            else std::snprintf(v, sizeof(v), "-");
            setRow(d, kFree, "Free", v);
            setRow(d, kClock, "Clock chip", info_.clockChip ? "OK" : "Missing");
            std::snprintf(v, sizeof(v), "%d", host_.stationCount());
            setRow(d, kStations, "Stations", v);
            setRow(d, kBuild, "Built", info_.build[0] ? info_.build : "-");
            setRow(d, kInfoBack, "Back");
            setHint(d, "Press to go back");
            break;
        }
        case Page::Usb:
            std::snprintf(d.menu, sizeof(d.menu), "USB drive");
            setRow(d, kUsbStart, "Start USB drive");
            setRow(d, kUsbCancel, "Cancel");
            setHint(d, "Radio restarts");
            break;
        default: break;
    }
    d.rowCount = std::min(rowCount(), DisplayState::kMenuRows);
    d.selected = selected_;
    d.editing = editing_;
}

}  // namespace radio
