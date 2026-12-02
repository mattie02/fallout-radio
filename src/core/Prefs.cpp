#include "core/Prefs.h"

#include <algorithm>

namespace radio {

namespace {

constexpr char kBrightness[] = "bright";
constexpr char kNightLevel[] = "nightlvl";
constexpr char kNightFrom[] = "nightfrom";
constexpr char kNightUntil[] = "nightuntil";
constexpr char kDst[] = "dst";
constexpr char kOnDaylight[] = "ondaylight";

int clampInt(int v, int lo, int hi) { return std::min(std::max(v, lo), hi); }

}  // namespace

bool Prefs::isNight(int hour) const {
    if (nightFrom == nightUntil) return false;
    if (nightFrom < nightUntil) return hour >= nightFrom && hour < nightUntil;
    return hour >= nightFrom || hour < nightUntil;  // across midnight
}

float Prefs::screenLevel(int hour) const {
    int level = brightness;
    if (nightLevel > 0 && isNight(hour)) level = std::min(level, nightLevel);
    return level / 100.0f;
}

void loadPrefs(Settings& settings, Prefs& p) {
    int v = 0;
    if (settings.loadInt(kBrightness, v)) p.brightness = clampInt(v, 10, 100);
    if (settings.loadInt(kNightLevel, v)) p.nightLevel = clampInt(v, 0, 100);
    if (settings.loadInt(kNightFrom, v)) p.nightFrom = clampInt(v, 0, 23);
    if (settings.loadInt(kNightUntil, v)) p.nightUntil = clampInt(v, 0, 23);
    if (settings.loadInt(kDst, v)) p.dst = v != 0;
    if (settings.loadInt(kOnDaylight, v)) p.onDaylight = v != 0;
}

void savePrefs(Settings& settings, const Prefs& p, Prefs& saved) {
    if (p.brightness != saved.brightness) settings.saveInt(kBrightness, p.brightness);
    if (p.nightLevel != saved.nightLevel) settings.saveInt(kNightLevel, p.nightLevel);
    if (p.nightFrom != saved.nightFrom) settings.saveInt(kNightFrom, p.nightFrom);
    if (p.nightUntil != saved.nightUntil) settings.saveInt(kNightUntil, p.nightUntil);
    if (p.dst != saved.dst) settings.saveInt(kDst, p.dst);
    if (p.onDaylight != saved.onDaylight) settings.saveInt(kOnDaylight, p.onDaylight);
    saved = p;
}

}  // namespace radio
