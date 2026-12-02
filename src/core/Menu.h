#pragma once

#include <cstdint>

#include "core/CivilTime.h"
#include "platform/Platform.h"

namespace radio {

// The hidden menu: settings reached by holding the encoder button. Pure logic,
// no timing: Radio turns the encoder and button into turn(), click() and back()
// and decides when to open and close it.
//
// Pages:
//   Main      "Set the time", "Exit"
//   SetTime   Hour, Minute, Day, Month, Year, Save, Cancel. Click a field to
//             change it with the knob, click again to stop. Save sets the clock
//             (seconds = 0) and goes back to Main.
//
// Turning moves the highlight; while a field is being edited it changes the
// value instead (wrapping round, the year clamped). back() stops editing,
// leaves a page, and from Main closes the menu.
class Menu {
public:
    bool isOpen() const { return page_ != Page::Closed; }
    void open();
    void close();

    // Each returns true if what's shown changed.
    bool turn(int steps);
    bool click(Clock& clock);
    bool back();

    // Fills the menu fields of a DisplayState (title, rows, hint). `now` is
    // the current local time, for the Main page's clock row.
    void fill(DisplayState& d, int64_t now) const;

private:
    enum class Page { Closed, Main, SetTime };
    enum MainRow { kMainSetTime, kMainExit, kMainRows };
    enum TimeRow { kHour, kMinute, kDay, kMonth, kYear, kSave, kCancel, kTimeRows };

    int rowCount() const;
    void change(int steps);

    Page page_ = Page::Closed;
    int selected_ = 0;
    bool editing_ = false;
    CivilTime edit_;        // the time being set, from the clock when the page opens
    char notice_[24] = "";  // shown on Main after saving, until the next input
};

}  // namespace radio
