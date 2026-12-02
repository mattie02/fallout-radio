#pragma once

#include "platform/Platform.h"

namespace radio {

// Settings changed in the hidden menu, kept across power-offs (Settings).
struct Prefs {
    int brightness = 100;  // screen, percent (10..100)
    int nightLevel = 0;    // screen at night, percent; 0 = no night dimming
    int nightFrom = 22;    // night starts at this hour...
    int nightUntil = 7;    // ...and ends at this one
    bool dst = false;      // follow US daylight saving time
    bool onDaylight = false;  // the clock is on daylight time now (kept by Radio)

    // Screen brightness 0..1 at this hour of the day.
    float screenLevel(int hour) const;
    bool isNight(int hour) const;
};

void loadPrefs(Settings& settings, Prefs& prefs);
// Writes only what differs from `saved`, then updates it.
void savePrefs(Settings& settings, const Prefs& prefs, Prefs& saved);

}  // namespace radio
