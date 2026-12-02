#pragma once

// A MenuHost for testing (and drawing) the hidden menu on its own.

#include <string>
#include <vector>

#include "core/Menu.h"

namespace radio::test {

struct FakeMenuHost : MenuHost {
    int64_t t = 0;
    int sets = 0;
    bool clockChip = true;
    Prefs p;
    int prefsSaves = 0;
    int sleepLeft = -1;
    int sleepSet = -1;  // last setSleep()
    std::vector<GuideEntry> stations = {{"Late Night Talk", 889}, {"Crooner Ballads", 915},
                                        {"Galaxy News Radio", 953}, {"Big Band", 997}};
    int tuned = 2;
    int tunedTo = -1;  // last tune()
    NowPlaying playing;
    System::Info details;
    std::string messageTitle, messageText;
    int usbRequests = 0;

    int64_t now() override { return t; }
    bool setTime(int64_t s) override {
        t = s;
        ++sets;
        return clockChip;
    }
    Prefs& prefs() override { return p; }
    void prefsChanged() override { ++prefsSaves; }
    int sleepMinutesLeft() override { return sleepLeft; }
    void setSleep(int minutes) override {
        sleepSet = minutes;
        sleepLeft = minutes > 0 ? minutes : -1;
    }
    int guideCount() override { return static_cast<int>(stations.size()); }
    GuideEntry guide(int i) override { return stations[i]; }
    int guideTuned() override { return tuned; }
    void tune(int dial) override { tunedTo = dial; }
    NowPlaying nowPlaying() override { return playing; }
    int stationCount() override { return guideCount(); }
    System::Info info() override { return details; }
    void message(std::string& title, std::string& text) override {
        title = messageTitle;
        text = messageText;
    }
    bool startUsbDrive() override {
        ++usbRequests;
        return false;
    }
};

}  // namespace radio::test
