// Radio: dial input, station loading, schedule tracking and display output,
// against an in-memory platform.

#include <unity.h>

#include <cstdio>
#include <cstdlib>

#include "../support/FakePlatform.h"
#include "core/Radio.h"

using namespace radio;
using namespace radio::test;

namespace {

constexpr int64_t kMondaySec = 20808LL * 86400;  // Mon 2026-12-21 00:00

struct Rig : FakePlatform {
    Radio radio{platform};
};

void addStation(MemoryStorage& s, const char* dir, const char* json, const std::string& schedule) {
    s.files[std::string("/stations/") + dir + "/station.json"] = json;
    if (!schedule.empty()) s.files[std::string("/stations/") + dir + "/schedule.txt"] = schedule;
}

void addTwoStations(MemoryStorage& s) {
    s.files["/system/config.json"] =
        R"({"dial": {"min": 88.0, "max": 108.0}, "signal": {"lock_mhz": 0.1, "fade_mhz": 0.4}})";
    // Listed in folder order, but 04 is lower on the dial: stations sort by frequency.
    addStation(s, "04_country", R"({"name": "Country", "frequency": 91.5})",
               ScheduleBuilder().add(60000, "music/001_a.mp3").add(30000, "dj/001_b.mp3").build());
    addStation(s, "01_crooner", R"({"name": "Crooner", "frequency": 95.3})",
               ScheduleBuilder().add(120000, "music/007_c.mp3").build());
    addStation(s, "02_broken", R"({"name": "No frequency"})", "");
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_dial_moves_and_redraws() {
    Rig r;
    r.clock.t = 23 * 3600 + 58 * 60;  // 23:58
    TEST_ASSERT_TRUE(r.radio.begin());
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.display.shows);
    TEST_ASSERT_EQUAL(23, r.display.state.hour);
    TEST_ASSERT_EQUAL(58, r.display.state.minute);

    r.radio.update();  // nothing changed: no redraw
    TEST_ASSERT_EQUAL(1, r.display.shows);

    r.input.next.dialSteps = 50;  // +5.0 MHz
    r.radio.update();
    TEST_ASSERT_EQUAL(2, r.display.shows);
    TEST_ASSERT_EQUAL(1036, r.radio.dial());
    TEST_ASSERT_EQUAL(1036, r.display.state.dial);
}

void test_dial_clamps_to_range() {
    Rig r;
    r.radio.begin();
    r.input.next.dialSteps = -10000;
    r.radio.update();
    TEST_ASSERT_EQUAL(r.radio.dialMin(), r.radio.dial());
    TEST_ASSERT_EQUAL(r.radio.dialMin(), r.display.state.dial);
    r.input.next.dialSteps = 10000;
    r.radio.update();
    TEST_ASSERT_EQUAL(r.radio.dialMax(), r.radio.dial());
    TEST_ASSERT_EQUAL(r.radio.dialMax(), r.display.state.dial);
}

void test_dial_range_from_config() {
    Rig r;
    r.storage.files["/system/config.json"] = R"({"dial": {"min": 530, "max": 1700}})";
    r.radio.begin();
    TEST_ASSERT_EQUAL(5300, r.radio.dialMin());
    TEST_ASSERT_EQUAL(17000, r.radio.dialMax());
}

void test_button_flashes_display() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    TEST_ASSERT_FALSE(r.display.state.flash);
    r.input.next.pressed = true;
    r.radio.update();
    TEST_ASSERT_TRUE(r.display.state.flash);
    r.clock.ms = 1000;
    r.radio.update();
    TEST_ASSERT_FALSE(r.display.state.flash);
}

// Holds the button down from now, stepping the clock by `ms` per update.
void holdFor(Rig& r, uint32_t total, uint32_t step = 100) {
    r.input.holding = true;
    r.input.next.pressed = true;
    for (uint32_t t = 0; t < total; t += step) {
        r.radio.update();
        r.clock.ms += step;
    }
    r.radio.update();
}

void release(Rig& r) {
    r.input.holding = false;
    r.radio.update();
}

void test_holding_the_button_opens_the_menu() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    holdFor(r, 1000);  // not long enough yet
    TEST_ASSERT_FALSE(r.radio.menuOpen());
    holdFor(r, 600);  // still the same press: 1.6 s in all
    TEST_ASSERT_TRUE(r.radio.menuOpen());
    TEST_ASSERT_EQUAL_STRING("Settings", r.display.state.menu);  // opens while still held
    release(r);  // letting go after a hold isn't a click
    TEST_ASSERT_TRUE(r.radio.menuOpen());
    TEST_ASSERT_EQUAL_STRING("Settings", r.display.state.menu);
}

void test_short_press_flashes_and_does_not_open_the_menu() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    holdFor(r, 300);
    release(r);
    TEST_ASSERT_FALSE(r.radio.menuOpen());
    TEST_ASSERT_EQUAL_STRING("", r.display.state.menu);
}

void test_knob_drives_the_menu_not_the_dial() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    const int dial = r.radio.dial();
    holdFor(r, 1600);
    release(r);
    r.input.next.dialSteps = 1;
    r.radio.update();
    TEST_ASSERT_EQUAL(dial, r.radio.dial());
    TEST_ASSERT_EQUAL(1, r.display.state.selected);  // highlight moved
    r.input.next.dialSteps = 50;  // to Exit, the last row
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("Exit", r.display.state.rows[r.display.state.selected].label);
    holdFor(r, 300);  // click
    release(r);
    TEST_ASSERT_FALSE(r.radio.menuOpen());  // Exit
    r.input.next.dialSteps = 1;
    r.radio.update();
    TEST_ASSERT_EQUAL(dial + 1, r.radio.dial());  // the knob tunes again
}

void test_hold_inside_the_menu_goes_back() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    holdFor(r, 1600);
    release(r);
    holdFor(r, 300);  // click: Now playing
    release(r);
    TEST_ASSERT_EQUAL_STRING("Now playing", r.display.state.menu);
    holdFor(r, 900);  // a hold inside the menu: back
    release(r);
    TEST_ASSERT_EQUAL_STRING("Settings", r.display.state.menu);
    holdFor(r, 900);
    release(r);
    TEST_ASSERT_FALSE(r.radio.menuOpen());
}

void test_menu_closes_after_a_while_untouched() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    holdFor(r, 1600);
    release(r);
    r.clock.ms += 29000;
    r.radio.update();
    TEST_ASSERT_TRUE(r.radio.menuOpen());
    r.clock.ms += 1500;
    r.radio.update();
    TEST_ASSERT_FALSE(r.radio.menuOpen());
    TEST_ASSERT_EQUAL_STRING("", r.display.state.menu);
}

// Opens the menu and picks a row of its main page.
void pickMenuRow(Rig& r, int row) {
    holdFor(r, 1600);
    release(r);
    r.input.next.dialSteps = row;
    r.radio.update();
    holdFor(r, 100);
    release(r);
}

void test_sleep_timer_fades_out_and_any_touch_wakes_it() {
    Rig r;
    addTwoStations(r.storage);
    r.audio.room = 0;
    r.radio.begin();
    r.radio.update();
    pickMenuRow(r, 2);  // Sleep timer: editing
    r.input.next.dialSteps = 1;  // 15 min
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("15 min", r.display.state.rows[2].value);
    holdFor(r, 100);
    release(r);
    TEST_ASSERT_EQUAL_STRING("Sleep timer set", r.display.state.hint);

    r.clock.ms += 14 * 60000;
    r.radio.update();
    TEST_ASSERT_TRUE(r.radio.menuOpen() == false);  // closed by itself, untouched
    TEST_ASSERT_EQUAL_FLOAT(1, r.display.state.brightness);
    r.clock.ms += 60000 + 15000;  // run out, and half way through the fade
    r.radio.update();
    r.radio.update();
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.5f, r.display.state.brightness);
    r.clock.ms += 16000;
    r.radio.update();
    TEST_ASSERT_TRUE(r.radio.asleep());
    TEST_ASSERT_EQUAL_FLOAT(0, r.display.state.brightness);

    // Turning the dial wakes it without tuning.
    const int dial = r.radio.dial();
    r.input.next.dialSteps = 3;
    r.radio.update();
    TEST_ASSERT_FALSE(r.radio.asleep());
    TEST_ASSERT_EQUAL(dial, r.radio.dial());
    r.clock.ms += 2000;
    r.radio.update();
    TEST_ASSERT_EQUAL_FLOAT(1, r.display.state.brightness);
    r.input.next.dialSteps = 3;  // now it tunes again
    r.radio.update();
    TEST_ASSERT_EQUAL(dial + 3, r.radio.dial());
}

void test_sleep_wake_by_holding_the_button_does_not_open_the_menu() {
    Rig r;
    r.radio.begin();
    r.radio.update();
    pickMenuRow(r, 2);
    r.input.next.dialSteps = 1;
    r.radio.update();
    holdFor(r, 100);
    release(r);
    r.clock.ms += 16 * 60000 + 31000;
    r.radio.update();
    r.radio.update();
    TEST_ASSERT_TRUE(r.radio.asleep());
    holdFor(r, 2000);
    release(r);
    TEST_ASSERT_FALSE(r.radio.asleep());
    TEST_ASSERT_FALSE(r.radio.menuOpen());
}

void test_screen_dims_at_night() {
    Rig r;
    r.settings.ints["nightlvl"] = 20;
    r.clock.t = kMondaySec + 21 * 3600 + 59 * 60;  // 21:59
    r.radio.begin();
    r.radio.update();
    TEST_ASSERT_EQUAL_FLOAT(1, r.display.state.brightness);
    r.clock.t += 60;  // 22:00
    r.radio.update();
    TEST_ASSERT_EQUAL_FLOAT(0.2f, r.display.state.brightness);
}

void test_daylight_saving_moves_the_clock() {
    Rig r;
    r.settings.ints["dst"] = 1;
    r.settings.ints["ondaylight"] = 0;
    // Sun 14 Mar 2027 01:59:30, standard time.
    r.clock.t = (20891LL) * 86400 + 1 * 3600 + 59 * 60 + 30;
    r.radio.begin();
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.clock.sets);
    r.clock.t += 30;  // 02:00
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.clock.sets);
    TEST_ASSERT_EQUAL(3, r.display.state.hour);
    TEST_ASSERT_EQUAL(1, r.settings.ints["ondaylight"]);
    r.clock.t += 60;
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.clock.sets);  // once
}

void test_turning_daylight_saving_on_in_summer_keeps_the_time() {
    Rig r;
    r.clock.t = 20971LL * 86400 + 12 * 3600;  // Wed 2 Jun 2027 12:00
    r.radio.begin();
    r.radio.update();
    pickMenuRow(r, 5);  // Daylight saving: on
    TEST_ASSERT_EQUAL_STRING("Auto", r.display.state.rows[5].value);
    r.clock.t += 120;
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.clock.sets);  // already daylight time: nothing to move
    TEST_ASSERT_EQUAL(1, r.settings.ints["ondaylight"]);
}

void test_guide_leaves_out_the_hidden_station_and_tunes() {
    Rig r;
    addTwoStations(r.storage);
    addStation(r.storage, "99_hidden", R"({"name": "Secret", "frequency": 107.9, "hidden": true})", "");
    r.radio.begin();
    r.radio.update();
    pickMenuRow(r, 1);
    const DisplayState& d = r.display.state;
    TEST_ASSERT_EQUAL_STRING("Station guide", d.menu);
    TEST_ASSERT_EQUAL(2, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("Country", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("95.3", d.rows[1].value);
    r.input.next.dialSteps = 1;
    r.radio.update();
    holdFor(r, 100);
    release(r);
    TEST_ASSERT_FALSE(r.radio.menuOpen());
    TEST_ASSERT_EQUAL(953, r.radio.dial());
}

void test_now_playing_finds_the_title() {
    Rig r;
    addTwoStations(r.storage);
    r.storage.files["/stations/01_crooner/music/titles.txt"] =
        "006_b.mp3\tOther - Someone\n007_c.mp3\tStardust - Hoagy Carmichael\n";
    r.clock.t = kMondaySec + 65;
    r.radio.begin();
    r.radio.tuneTo(95.3f);
    r.radio.update();
    pickMenuRow(r, 0);
    r.radio.update();
    r.radio.update();
    const DisplayState& d = r.display.state;
    TEST_ASSERT_EQUAL_STRING("Now playing", d.menu);
    TEST_ASSERT_EQUAL_STRING("Crooner", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("Stardust", d.rows[2].label);
    TEST_ASSERT_EQUAL_STRING("Hoagy Carmichael", d.rows[3].label);
    TEST_ASSERT_EQUAL_STRING("1:05 of 2:00", d.rows[4].label);

    // Breaks between songs say what they are.
    r.radio.tuneTo(91.5f);  // Country: dj/001_b.mp3 at 1:05
    r.radio.update();
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("Country", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("The disc jockey", d.rows[2].label);

    // Without titles.txt the file name will do.
    r.clock.t = kMondaySec + 5;  // Country: music/001_a.mp3
    r.radio.update();
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("A", d.rows[2].label);
}

void test_message_comes_from_the_card() {
    Rig r;
    r.storage.files["/system/message.txt"] = "For You\nMerry Christmas \xE2\x80\x94 love, me.\n";
    r.radio.begin();
    r.radio.update();
    holdFor(r, 1600);
    release(r);
    TEST_ASSERT_EQUAL(10, r.display.state.rowCount);
    TEST_ASSERT_EQUAL_STRING("For You", r.display.state.rows[8].label);
    r.input.next.dialSteps = 8;
    r.radio.update();
    holdFor(r, 100);
    release(r);
    TEST_ASSERT_EQUAL_STRING("For You", r.display.state.menu);
    TEST_ASSERT_EQUAL_STRING("Merry Christmas -", r.display.state.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("love, me.", r.display.state.rows[1].label);
}

void test_display_shows_station_and_volume() {
    Rig r;
    addStation(r.storage, "01_a", R"({"name": "Country", "frequency": 91.5})", "");
    r.radio.begin();
    r.radio.tuneTo(91.5f);
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("Country", r.display.state.station);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, r.display.state.signal);
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, r.display.state.volume);

    const int shows = r.display.shows;
    r.input.next.knob = 0.5f;  // turning the knob redraws
    r.radio.update();
    TEST_ASSERT_EQUAL(shows + 1, r.display.shows);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, r.display.state.volume);

    r.radio.tuneTo(100.0f);  // out of range
    r.radio.update();
    TEST_ASSERT_EQUAL_STRING("", r.display.state.station);
}

void test_dial_restored_at_boot() {
    Rig r;
    r.settings.hasDial = true;
    r.settings.dial = 1031;
    r.radio.begin();
    TEST_ASSERT_EQUAL(1031, r.radio.dial());
    r.clock.ms = 60000;
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.settings.saves);  // restoring isn't a change to save
}

void test_saved_dial_outside_the_range_is_clamped() {
    Rig r;
    r.settings.hasDial = true;
    r.settings.dial = 50000;
    r.radio.begin();
    TEST_ASSERT_EQUAL(r.radio.dialMax(), r.radio.dial());
}

void test_dial_saved_once_after_it_settles() {
    Rig r;
    r.radio.begin();
    const int start = r.radio.dial();
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.settings.saves);

    // Still turning: each step restarts the wait, however long it goes on.
    for (int i = 1; i <= 10; ++i) {
        r.clock.ms = i * 1000;
        r.input.next.dialSteps = 1;
        r.radio.update();
        TEST_ASSERT_EQUAL(0, r.settings.saves);
    }
    r.clock.ms = 12999;
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.settings.saves);

    r.clock.ms = 13000;
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.settings.saves);
    TEST_ASSERT_EQUAL(start + 10, r.settings.dial);

    r.clock.ms = 60000;
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.settings.saves);  // no more writes while it stays put
}

void test_dial_not_saved_if_it_comes_back() {
    Rig r;
    r.radio.begin();
    r.input.next.dialSteps = 5;
    r.radio.update();
    r.clock.ms = 1000;
    r.input.next.dialSteps = -5;
    r.radio.update();
    r.clock.ms = 60000;
    r.radio.update();
    TEST_ASSERT_EQUAL(0, r.settings.saves);  // flash wear for nothing
}

void test_dial_save_survives_millis_wrapping() {
    Rig r;
    r.clock.ms = 0xFFFFF000u;
    r.radio.begin();
    r.input.next.dialSteps = 1;
    r.radio.update();
    r.clock.ms = 0xFFFFF000u + 3000;  // wrapped past zero
    r.radio.update();
    TEST_ASSERT_EQUAL(1, r.settings.saves);
}

void test_display_gets_audio_even_with_volume_down() {
    Rig r;
    r.radio.begin();
    r.input.next.knob = 0;  // knob all the way down
    r.audio.room = 2 * kSampleRate / 256 * 256;  // past the warm-up fade
    r.radio.update();
    TEST_ASSERT_EQUAL(2 * kSampleRate / 256 * 256, r.display.audioSamples);
    TEST_ASSERT_GREATER_THAN(1000, r.display.audioPeak);  // the static
    for (int16_t s : r.audio.written) TEST_ASSERT_EQUAL(0, s);  // silent speaker
}

void test_loads_valid_stations_sorted_by_frequency() {
    Rig r;
    addTwoStations(r.storage);
    r.radio.begin();
    TEST_ASSERT_EQUAL(2, r.radio.stations().size());
    TEST_ASSERT_EQUAL_STRING("Country", r.radio.stations()[0].info.name.c_str());
    TEST_ASSERT_EQUAL_STRING("Crooner", r.radio.stations()[1].info.name.c_str());
    TEST_ASSERT_TRUE(r.radio.stations()[0].schedule.isOpen());
}

void test_tuning_and_now_playing() {
    Rig r;
    addTwoStations(r.storage);
    r.clock.t = kMondaySec + 75;  // 75 s into the week
    r.radio.begin();

    r.input.next.dialSteps = 915 - r.radio.dial();  // to 91.5: Country
    r.radio.update();
    Radio::Status s = r.radio.status();
    TEST_ASSERT_EQUAL(0, s.station);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, s.signal);
    TEST_ASSERT_TRUE(s.playing);
    TEST_ASSERT_EQUAL_STRING("dj/001_b.mp3", s.entry.path);
    TEST_ASSERT_EQUAL_UINT32(15000, s.offsetMs);

    // Time passes into the next entry (the 90 s schedule wraps).
    r.clock.t = kMondaySec + 95;
    r.radio.update();
    s = r.radio.status();
    TEST_ASSERT_EQUAL_STRING("music/001_a.mp3", s.entry.path);
    TEST_ASSERT_EQUAL_UINT32(5000, s.offsetMs);

    // Off station: static. Partly tuned: weaker signal, same programme.
    r.input.next.dialSteps = 40;  // 95.5
    r.radio.update();
    s = r.radio.status();
    TEST_ASSERT_EQUAL(1, s.station);
    TEST_ASSERT_EQUAL_STRING("music/007_c.mp3", s.entry.path);
    TEST_ASSERT_EQUAL_UINT32(95000, s.offsetMs);
    r.input.next.dialSteps = 20;  // 97.5
    r.radio.update();
    s = r.radio.status();
    TEST_ASSERT_EQUAL(-1, s.station);
    TEST_ASSERT_FALSE(s.playing);
}

void test_station_without_schedule() {
    Rig r;
    addStation(r.storage, "01_x", R"({"name": "X", "frequency": 98.6})", "");
    r.radio.begin();
    r.radio.update();
    const Radio::Status s = r.radio.status();
    TEST_ASSERT_EQUAL(0, s.station);
    TEST_ASSERT_FALSE(s.playing);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_dial_moves_and_redraws);
    RUN_TEST(test_dial_clamps_to_range);
    RUN_TEST(test_dial_range_from_config);
    RUN_TEST(test_button_flashes_display);
    RUN_TEST(test_holding_the_button_opens_the_menu);
    RUN_TEST(test_short_press_flashes_and_does_not_open_the_menu);
    RUN_TEST(test_knob_drives_the_menu_not_the_dial);
    RUN_TEST(test_hold_inside_the_menu_goes_back);
    RUN_TEST(test_menu_closes_after_a_while_untouched);
    RUN_TEST(test_sleep_timer_fades_out_and_any_touch_wakes_it);
    RUN_TEST(test_sleep_wake_by_holding_the_button_does_not_open_the_menu);
    RUN_TEST(test_screen_dims_at_night);
    RUN_TEST(test_daylight_saving_moves_the_clock);
    RUN_TEST(test_turning_daylight_saving_on_in_summer_keeps_the_time);
    RUN_TEST(test_guide_leaves_out_the_hidden_station_and_tunes);
    RUN_TEST(test_now_playing_finds_the_title);
    RUN_TEST(test_message_comes_from_the_card);
    RUN_TEST(test_display_shows_station_and_volume);
    RUN_TEST(test_display_gets_audio_even_with_volume_down);
    RUN_TEST(test_dial_restored_at_boot);
    RUN_TEST(test_saved_dial_outside_the_range_is_clamped);
    RUN_TEST(test_dial_saved_once_after_it_settles);
    RUN_TEST(test_dial_not_saved_if_it_comes_back);
    RUN_TEST(test_dial_save_survives_millis_wrapping);
    RUN_TEST(test_loads_valid_stations_sorted_by_frequency);
    RUN_TEST(test_tuning_and_now_playing);
    RUN_TEST(test_station_without_schedule);
    return UNITY_END();
}
