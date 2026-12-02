#pragma once

#include <cstdint>

namespace radio {

// US daylight saving time (the rules since 2007): clocks go forward at 02:00
// on the second Sunday of March and back at 02:00 on the first Sunday of
// November. Times are local seconds, as Clock::now() gives them.
//
// The radio's clock keeps wall time, so it has to be moved at each change.
// Radio remembers whether it is on daylight time now and calls dstCorrection()
// every minute: that also catches up on a change missed while switched off.

// Is this instant, given in standard (winter) time, within daylight time?
bool usDaylight(int64_t standardSeconds);

// For a wall time set by hand: is the clock on daylight time? In the repeated
// hour in November, assumes daylight time.
inline bool usDaylightWall(int64_t wallSeconds) { return usDaylight(wallSeconds - 3600); }

// Seconds to move the clock (+3600, -3600 or 0) given its time and whether it
// is on daylight time now.
int64_t dstCorrection(int64_t clockSeconds, bool onDaylight);

}  // namespace radio
