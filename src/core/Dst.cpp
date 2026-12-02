#include "core/Dst.h"

#include "core/CivilTime.h"

namespace radio {

namespace {

// 00:00 on the nth Sunday (1-based) of a month.
int64_t nthSunday(int year, int month, int n) {
    CivilTime t;
    t.year = year;
    t.month = month;
    t.day = 1;
    const int toSunday = (6 - t.weekday() + 7) % 7;  // weekday(): 6 = Sunday
    t.day = 1 + toSunday + 7 * (n - 1);
    return toSeconds(t);
}

}  // namespace

bool usDaylight(int64_t standardSeconds) {
    const int year = fromSeconds(standardSeconds).year;
    const int64_t start = nthSunday(year, 3, 2) + 2 * 3600;  // 02:00 standard
    const int64_t end = nthSunday(year, 11, 1) + 1 * 3600;   // 02:00 daylight = 01:00 standard
    return standardSeconds >= start && standardSeconds < end;
}

int64_t dstCorrection(int64_t clockSeconds, bool onDaylight) {
    const bool want = usDaylight(onDaylight ? clockSeconds - 3600 : clockSeconds);
    if (want == onDaylight) return 0;
    return want ? 3600 : -3600;
}

}  // namespace radio
