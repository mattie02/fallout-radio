#include "core/Menu.h"

#include <algorithm>
#include <cstdio>

namespace radio {

namespace {

constexpr int kMinYear = 2024;
constexpr int kMaxYear = 2099;

const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* const kDays[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

int daysInMonth(int year, int month) {
    static const int kLen[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kLen[month - 1];
}

// lo..hi inclusive, wrapping round.
int wrap(int v, int lo, int hi) {
    const int n = hi - lo + 1;
    return lo + ((v - lo) % n + n) % n;
}

void setRow(DisplayState& d, int i, const char* label, const char* value = "") {
    std::snprintf(d.rows[i].label, sizeof(d.rows[i].label), "%s", label);
    std::snprintf(d.rows[i].value, sizeof(d.rows[i].value), "%s", value);
}

}  // namespace

void Menu::open() {
    page_ = Page::Main;
    selected_ = 0;
    editing_ = false;
    notice_[0] = 0;
}

void Menu::close() {
    page_ = Page::Closed;
    editing_ = false;
}

int Menu::rowCount() const {
    switch (page_) {
        case Page::Main: return kMainRows;
        case Page::SetTime: return kTimeRows;
        default: return 0;
    }
}

bool Menu::turn(int steps) {
    if (!isOpen() || steps == 0) return false;
    notice_[0] = 0;
    if (editing_) {
        change(steps);
        return true;
    }
    const int next = std::min(std::max(selected_ + steps, 0), rowCount() - 1);
    if (next == selected_) return false;
    selected_ = next;
    return true;
}

void Menu::change(int steps) {
    CivilTime& t = edit_;
    switch (selected_) {
        case kHour: t.hour = wrap(t.hour + steps, 0, 23); break;
        case kMinute: t.minute = wrap(t.minute + steps, 0, 59); break;
        case kDay: t.day = wrap(t.day + steps, 1, daysInMonth(t.year, t.month)); break;
        case kMonth: t.month = wrap(t.month + steps, 1, 12); break;
        case kYear: t.year = std::min(std::max(t.year + steps, kMinYear), kMaxYear); break;
        default: break;
    }
    t.day = std::min(t.day, daysInMonth(t.year, t.month));  // e.g. 31 Jan -> Feb
}

bool Menu::click(Clock& clock) {
    if (!isOpen()) return false;
    notice_[0] = 0;
    if (page_ == Page::Main) {
        if (selected_ == kMainExit) {
            close();
        } else {
            page_ = Page::SetTime;
            edit_ = fromSeconds(clock.now());
            edit_.year = std::min(std::max(edit_.year, kMinYear), kMaxYear);
            edit_.second = 0;
            selected_ = kHour;
            editing_ = false;
        }
        return true;
    }
    // SetTime
    if (selected_ < kSave) {
        editing_ = !editing_;
    } else {
        if (selected_ == kSave) {
            const bool kept = clock.set(toSeconds(edit_));
            std::snprintf(notice_, sizeof(notice_), kept ? "Time set" : "No clock chip!");
        }
        page_ = Page::Main;
        selected_ = kMainSetTime;
        editing_ = false;
    }
    return true;
}

bool Menu::back() {
    if (!isOpen()) return false;
    notice_[0] = 0;
    if (editing_) {
        editing_ = false;
    } else if (page_ == Page::SetTime) {
        page_ = Page::Main;
        selected_ = kMainSetTime;
    } else {
        close();
    }
    return true;
}

void Menu::fill(DisplayState& d, int64_t now) const {
    if (!isOpen()) {
        d.menu[0] = 0;
        d.rowCount = 0;
        return;
    }
    char v[16];
    if (page_ == Page::Main) {
        std::snprintf(d.menu, sizeof(d.menu), "Settings");
        const CivilTime t = fromSeconds(now);
        std::snprintf(v, sizeof(v), "%02d:%02d", t.hour, t.minute);
        setRow(d, kMainSetTime, "Set the time", v);
        setRow(d, kMainExit, "Exit");
        std::snprintf(d.hint, sizeof(d.hint), "%s", notice_[0] ? notice_ : "Hold to leave");
    } else {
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
        std::snprintf(d.hint, sizeof(d.hint), "%s",
                      editing_ ? "Turn, then press" : selected_ < kSave ? "Press to change" : "Press to pick");
    }
    d.rowCount = rowCount();
    d.selected = selected_;
    d.editing = editing_;
}

}  // namespace radio
