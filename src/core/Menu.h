#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/CivilTime.h"
#include "core/Prefs.h"
#include "platform/Platform.h"

namespace radio {

// What the menu shows and changes, provided by Radio (and by a fake in tests).
class MenuHost {
public:
    struct NowPlaying {
        std::string station;  // empty: nothing tuned in
        std::string what;     // instead of a title: "Station break", "Dead air"...
        std::string title;
        std::string artist;
        uint32_t positionMs = 0;
        uint32_t lengthMs = 0;  // 0 = unknown
    };
    struct GuideEntry {
        std::string name;
        int dial = 0;  // tenths of MHz
    };

    virtual ~MenuHost() = default;
    virtual int64_t now() = 0;  // local seconds
    // Sets the clock; false if it can't be kept (no clock chip).
    virtual bool setTime(int64_t localSeconds) = 0;

    // Edited in place; prefsChanged() once an edit is done (saves them).
    virtual Prefs& prefs() = 0;
    virtual void prefsChanged() = 0;

    virtual int sleepMinutesLeft() = 0;  // rounded up; -1 = timer off
    virtual void setSleep(int minutes) = 0;  // 0 = off

    // The station guide: stations in dial order, the hidden one left out.
    virtual int guideCount() = 0;
    virtual GuideEntry guide(int i) = 0;
    virtual int guideTuned() = 0;  // the entry tuned in now, -1 if none
    virtual void tune(int dial) = 0;

    virtual NowPlaying nowPlaying() = 0;
    virtual int stationCount() = 0;
    virtual System::Info info() = 0;
    // /system/message.txt: first line the title, the rest the text. Empty
    // title = no message, and no menu entry for it.
    virtual void message(std::string& title, std::string& text) = 0;
    // Doesn't return if it works; false where there's no USB drive mode.
    virtual bool startUsbDrive() = 0;
};

// The hidden menu: settings reached by holding the encoder button. Pure logic,
// no timing: Radio turns the encoder and button into turn(), click() and back()
// and decides when to open and close it.
//
// Pages:
//   Main        Now playing, Station guide, Sleep timer, Screen, Set the time,
//               Daylight saving, Radio info, USB drive, [message], Exit
//   NowPlaying  station, title and artist, time into it (text)
//   Guide       the stations; press one to tune to it (the menu closes)
//   Screen      Brightness, Night dim, Night from, Night until, Back
//   SetTime     Hour, Minute, Day, Month, Year, Save, Cancel
//   Info        card size and free space, clock chip, stations, firmware
//   Usb         Start USB drive / Cancel
//   Message     the personal message (text)
//
// Turning moves the highlight (on a text page it scrolls). A value with a
// choice is changed by pressing it, turning, and pressing again. back() stops
// editing, leaves a page, and from Main closes the menu.
class Menu {
public:
    explicit Menu(MenuHost& host) : host_(host) {}

    bool isOpen() const { return page_ != Page::Closed; }
    void open();
    void close();

    // Each returns true if what's shown changed.
    bool turn(int steps);
    bool click();
    bool back();

    // Fills the menu fields of a DisplayState (title, rows, hint).
    void fill(DisplayState& d) const;

    // True while the page shows something that changes by itself (time into
    // a song), so Radio redraws it every second.
    bool live() const { return page_ == Page::NowPlaying || page_ == Page::Main; }
    // Screen brightness to show while one is being changed, percent; -1 = none.
    int previewBrightness() const;

    // Text pages wrap at this many characters and show this many lines.
    static constexpr int kTextWidth = 22;
    static constexpr int kTextLines = 6;
    static std::vector<std::string> wrap(const std::string& text, int width = kTextWidth);

    static constexpr int kSleepChoices[] = {0, 15, 30, 45, 60, 90, 120};
    static constexpr int kSleepChoiceCount = sizeof(kSleepChoices) / sizeof(kSleepChoices[0]);

private:
    enum class Page { Closed, Main, NowPlaying, Guide, Screen, SetTime, Info, Usb, Message };
    enum MainRow { kNow, kGuide, kSleep, kScreen, kTime, kDst, kInfo, kUsb, kMessage, kExit };
    enum ScreenRow { kBright, kNightLevel, kNightFrom, kNightUntil, kScreenBack, kScreenRows };
    enum TimeRow { kHour, kMinute, kDay, kMonth, kYear, kSave, kCancel, kTimeRows };
    enum InfoRow { kCard, kFree, kClock, kStations, kBuild, kInfoBack, kInfoRows };
    enum UsbRow { kUsbStart, kUsbCancel, kUsbRows };

    std::vector<int> mainRows() const;
    int rowCount() const;
    bool isText() const { return page_ == Page::NowPlaying || page_ == Page::Message; }
    std::vector<std::string> textLines() const;
    void toMain(int row);
    void clickMain();
    void changeTime(int steps);
    void changeScreen(int steps);
    void fillMain(DisplayState& d) const;
    void fillText(DisplayState& d, const char* title) const;

    MenuHost& host_;
    Page page_ = Page::Closed;
    int selected_ = 0;  // highlighted row; on a text page, the first line shown
    bool editing_ = false;
    int sleepChoice_ = 0;  // index into kSleepChoices while editing the timer
    CivilTime edit_;       // the time being set, from the clock when the page opens
    System::Info info_;    // read when the info page opens
    std::string messageTitle_;
    std::vector<std::string> message_;  // wrapped
    char notice_[24] = "";  // shown on Main after an action, until the next input
};

}  // namespace radio
