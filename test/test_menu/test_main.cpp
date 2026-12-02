// Menu: the hidden settings menu's pages, navigation and what each entry does.

#include <unity.h>

#include <cstring>

#include "../support/FakeMenuHost.h"
#include "core/CivilTime.h"
#include "core/Menu.h"

using namespace radio;
using namespace radio::test;

namespace {

// Rows of the main page (with no message).
enum { kNow, kGuide, kSleep, kScreen, kTime, kDst, kInfo, kUsb, kExit };

int64_t at(int y, int mo, int d, int h, int mi, int s = 0) {
    CivilTime t;
    t.year = y;
    t.month = mo;
    t.day = d;
    t.hour = h;
    t.minute = mi;
    t.second = s;
    return toSeconds(t);
}

DisplayState view(const Menu& m) {
    DisplayState d;
    m.fill(d);
    return d;
}

const char* selectedLabel(const Menu& m) {
    static DisplayState d;
    d = view(m);
    return d.rows[d.selected].label;
}

// Opens the menu and picks a row of the main page.
void pick(Menu& m, int row) {
    m.open();
    m.turn(row);
    TEST_ASSERT_TRUE(m.click());
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_closed_menu_shows_nothing_and_ignores_input() {
    FakeMenuHost host;
    Menu m(host);
    TEST_ASSERT_FALSE(m.isOpen());
    TEST_ASSERT_FALSE(m.turn(1));
    TEST_ASSERT_FALSE(m.click());
    TEST_ASSERT_FALSE(m.back());
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("", d.menu);
    TEST_ASSERT_EQUAL(0, d.rowCount);
}

void test_main_page_lists_the_entries() {
    FakeMenuHost host;
    host.t = at(2026, 12, 24, 23, 58);
    Menu m(host);
    m.open();
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Settings", d.menu);
    TEST_ASSERT_EQUAL(9, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("Now playing", d.rows[kNow].label);
    TEST_ASSERT_EQUAL_STRING("Station guide", d.rows[kGuide].label);
    TEST_ASSERT_EQUAL_STRING("Sleep timer", d.rows[kSleep].label);
    TEST_ASSERT_EQUAL_STRING("Off", d.rows[kSleep].value);
    TEST_ASSERT_EQUAL_STRING("Screen", d.rows[kScreen].label);
    TEST_ASSERT_EQUAL_STRING("100%", d.rows[kScreen].value);
    TEST_ASSERT_EQUAL_STRING("Set the time", d.rows[kTime].label);
    TEST_ASSERT_EQUAL_STRING("23:58", d.rows[kTime].value);
    TEST_ASSERT_EQUAL_STRING("Daylight saving", d.rows[kDst].label);
    TEST_ASSERT_EQUAL_STRING("Off", d.rows[kDst].value);
    TEST_ASSERT_EQUAL_STRING("Radio info", d.rows[kInfo].label);
    TEST_ASSERT_EQUAL_STRING("USB drive", d.rows[kUsb].label);
    TEST_ASSERT_EQUAL_STRING("Exit", d.rows[kExit].label);
    TEST_ASSERT_EQUAL(0, d.selected);
    TEST_ASSERT_FALSE(d.text);
}

void test_a_message_adds_an_entry_before_exit() {
    FakeMenuHost host;
    host.messageTitle = "For Grandma";
    host.messageText = "Merry Christmas!";
    Menu m(host);
    m.open();
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL(10, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("For Grandma", d.rows[8].label);
    TEST_ASSERT_EQUAL_STRING("Exit", d.rows[9].label);

    m.turn(8);
    m.click();
    const DisplayState page = view(m);
    TEST_ASSERT_EQUAL_STRING("For Grandma", page.menu);
    TEST_ASSERT_TRUE(page.text);
    TEST_ASSERT_EQUAL_STRING("Merry Christmas!", page.rows[0].label);
    m.click();  // back to the main page, on the message's row
    TEST_ASSERT_EQUAL_STRING("For Grandma", selectedLabel(m));
}

void test_turning_moves_the_highlight_within_the_page() {
    FakeMenuHost host;
    Menu m(host);
    m.open();
    TEST_ASSERT_FALSE(m.turn(-1));  // already at the top
    TEST_ASSERT_TRUE(m.turn(1));
    TEST_ASSERT_EQUAL(1, view(m).selected);
    m.turn(50);
    TEST_ASSERT_EQUAL_STRING("Exit", selectedLabel(m));
    TEST_ASSERT_FALSE(m.turn(1));  // already at the bottom
}

void test_exit_and_back_close_the_menu() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kExit);
    TEST_ASSERT_FALSE(m.isOpen());

    m.open();
    TEST_ASSERT_TRUE(m.back());
    TEST_ASSERT_FALSE(m.isOpen());
}

void test_set_time_starts_from_the_clock() {
    FakeMenuHost host;
    host.t = at(2026, 12, 2, 11, 52, 37);
    Menu m(host);
    pick(m, kTime);
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Set the time", d.menu);
    TEST_ASSERT_EQUAL(7, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("11", d.rows[0].value);
    TEST_ASSERT_EQUAL_STRING("52", d.rows[1].value);
    TEST_ASSERT_EQUAL_STRING("Wed 2", d.rows[2].value);
    TEST_ASSERT_EQUAL_STRING("Dec", d.rows[3].value);
    TEST_ASSERT_EQUAL_STRING("2026", d.rows[4].value);
    TEST_ASSERT_EQUAL_STRING("Save", d.rows[5].label);
    TEST_ASSERT_EQUAL_STRING("Cancel", d.rows[6].label);
    TEST_ASSERT_FALSE(d.editing);
}

void test_editing_a_field_wraps_and_click_stops_editing() {
    FakeMenuHost host;
    host.t = at(2026, 12, 2, 23, 0);
    Menu m(host);
    pick(m, kTime);
    m.click();  // edit Hour
    TEST_ASSERT_TRUE(view(m).editing);
    m.turn(2);  // 23 -> 01
    TEST_ASSERT_EQUAL_STRING("01", view(m).rows[0].value);
    TEST_ASSERT_EQUAL(0, view(m).selected);  // turning changed the value, not the row
    m.click();  // done
    TEST_ASSERT_FALSE(view(m).editing);
    m.turn(1);  // now it moves to Minute
    TEST_ASSERT_EQUAL(1, view(m).selected);
    m.click();
    m.turn(-1);  // 00 -> 59
    TEST_ASSERT_EQUAL_STRING("59", view(m).rows[1].value);
}

void test_day_follows_the_month_length() {
    FakeMenuHost host;
    host.t = at(2027, 1, 31, 12, 0);
    Menu m(host);
    pick(m, kTime);
    m.turn(3);  // Month
    m.click();
    m.turn(1);  // Jan -> Feb: day 31 becomes 28 (2027 isn't a leap year)
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Feb", d.rows[3].value);
    TEST_ASSERT_EQUAL_STRING("Sun 28", d.rows[2].value);
}

void test_save_sets_the_clock_and_returns_to_the_main_page() {
    FakeMenuHost host;
    host.t = at(2026, 12, 2, 8, 4, 47);
    Menu m(host);
    pick(m, kTime);
    m.click();  // edit Hour
    m.turn(3);  // 08 -> 11
    m.click();
    m.turn(1);  // Minute
    m.click();
    m.turn(47);  // 04 -> 51
    m.click();
    m.turn(10);  // past the last row: lands on Cancel
    m.turn(-1);  // Save
    TEST_ASSERT_EQUAL_STRING("Save", selectedLabel(m));
    m.click();

    TEST_ASSERT_EQUAL(1, host.sets);
    TEST_ASSERT_EQUAL_INT64(at(2026, 12, 2, 11, 51, 0), host.t);  // seconds start at 0
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Settings", d.menu);
    TEST_ASSERT_EQUAL_STRING("Time set", d.hint);
    TEST_ASSERT_EQUAL_STRING("Set the time", d.rows[d.selected].label);
    TEST_ASSERT_EQUAL_STRING("11:51", d.rows[kTime].value);
}

void test_cancel_and_back_leave_the_clock_alone() {
    FakeMenuHost host;
    host.t = at(2026, 12, 2, 8, 4);
    Menu m(host);
    pick(m, kTime);
    m.click();
    m.turn(5);
    m.click();
    m.turn(10);  // Cancel
    m.click();
    TEST_ASSERT_EQUAL(0, host.sets);
    TEST_ASSERT_EQUAL_STRING("Settings", view(m).menu);

    m.click();       // Set the time again (still highlighted)
    m.click();       // editing Hour
    m.back();        // stops editing
    TEST_ASSERT_FALSE(view(m).editing);
    TEST_ASSERT_EQUAL_STRING("Set the time", view(m).menu);
    m.back();  // leaves the page
    TEST_ASSERT_EQUAL_STRING("Settings", view(m).menu);
    TEST_ASSERT_EQUAL(0, host.sets);
}

void test_sleep_timer_is_picked_with_the_knob() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kSleep);
    DisplayState d = view(m);
    TEST_ASSERT_TRUE(d.editing);
    TEST_ASSERT_EQUAL_STRING("Settings", d.menu);  // changed in place
    m.turn(2);
    TEST_ASSERT_EQUAL_STRING("30 min", view(m).rows[kSleep].value);
    TEST_ASSERT_EQUAL(-1, host.sleepSet);  // not until it's pressed
    m.click();
    TEST_ASSERT_EQUAL(30, host.sleepSet);
    TEST_ASSERT_EQUAL_STRING("Sleep timer set", view(m).hint);

    host.sleepLeft = 23;  // time passes
    TEST_ASSERT_EQUAL_STRING("23 min", view(m).rows[kSleep].value);
    m.click();  // change it: starts from the time left, rounded up to a choice
    TEST_ASSERT_EQUAL_STRING("30 min", view(m).rows[kSleep].value);
    m.turn(-5);
    TEST_ASSERT_EQUAL_STRING("Off", view(m).rows[kSleep].value);
    m.click();
    TEST_ASSERT_EQUAL(0, host.sleepSet);
}

void test_screen_brightness_and_night_dimming() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kScreen);
    DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Screen", d.menu);
    TEST_ASSERT_EQUAL_STRING("100%", d.rows[0].value);
    TEST_ASSERT_EQUAL_STRING("Off", d.rows[1].value);
    TEST_ASSERT_EQUAL_STRING("22:00", d.rows[2].value);
    TEST_ASSERT_EQUAL_STRING("07:00", d.rows[3].value);
    TEST_ASSERT_EQUAL(-1, m.previewBrightness());

    m.click();  // Brightness
    m.turn(-3);
    TEST_ASSERT_EQUAL(70, host.p.brightness);  // live, so the screen shows it
    TEST_ASSERT_EQUAL(70, m.previewBrightness());
    m.turn(-20);
    TEST_ASSERT_EQUAL(10, host.p.brightness);  // never dark
    m.turn(5);
    m.click();
    TEST_ASSERT_EQUAL(1, host.prefsSaves);
    TEST_ASSERT_EQUAL(-1, m.previewBrightness());

    m.turn(1);  // Night dim
    m.click();
    m.turn(2);
    TEST_ASSERT_EQUAL(10, host.p.nightLevel);
    TEST_ASSERT_EQUAL(10, m.previewBrightness());  // shows the night level
    m.back();  // a hold also finishes the edit
    TEST_ASSERT_EQUAL(2, host.prefsSaves);
    TEST_ASSERT_EQUAL_STRING("10%", view(m).rows[1].value);

    m.turn(1);  // Night from: 22 -> 01
    m.click();
    m.turn(3);
    m.click();
    TEST_ASSERT_EQUAL(1, host.p.nightFrom);

    m.turn(10);  // Back
    m.click();
    TEST_ASSERT_EQUAL_STRING("Screen", selectedLabel(m));
    TEST_ASSERT_EQUAL_STRING("60%", view(m).rows[kScreen].value);
}

void test_daylight_saving_toggles() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kDst);
    TEST_ASSERT_TRUE(host.p.dst);
    TEST_ASSERT_EQUAL(1, host.prefsSaves);
    TEST_ASSERT_EQUAL_STRING("Auto", view(m).rows[kDst].value);
    m.click();
    TEST_ASSERT_FALSE(host.p.dst);
}

void test_station_guide_tunes_and_closes() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kGuide);
    DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Station guide", d.menu);
    TEST_ASSERT_EQUAL(4, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("Late Night Talk", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("88.9", d.rows[0].value);
    TEST_ASSERT_EQUAL_STRING("95.3", d.rows[2].value);
    TEST_ASSERT_EQUAL(2, d.selected);  // starts on the station tuned in
    m.turn(-1);
    m.click();
    TEST_ASSERT_EQUAL(915, host.tunedTo);
    TEST_ASSERT_FALSE(m.isOpen());  // to hear it
}

void test_now_playing_shows_title_artist_and_time() {
    FakeMenuHost host;
    host.playing.station = "Crooner Ballads";
    host.playing.title = "If I Didn't Care";
    host.playing.artist = "The Ink Spots";
    host.playing.positionMs = 83000;
    host.playing.lengthMs = 185000;
    Menu m(host);
    pick(m, kNow);
    TEST_ASSERT_TRUE(m.live());
    DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Now playing", d.menu);
    TEST_ASSERT_TRUE(d.text);
    TEST_ASSERT_EQUAL(5, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("Crooner Ballads", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("", d.rows[1].label);
    TEST_ASSERT_EQUAL_STRING("If I Didn't Care", d.rows[2].label);
    TEST_ASSERT_EQUAL_STRING("The Ink Spots", d.rows[3].label);
    TEST_ASSERT_EQUAL_STRING("1:23 of 3:05", d.rows[4].label);

    host.playing.title.clear();
    host.playing.artist.clear();
    host.playing.what = "Station identification";
    host.playing.positionMs = 3 * 3600000 + 61000;
    host.playing.lengthMs = 0;
    d = view(m);
    TEST_ASSERT_EQUAL_STRING("Station identification", d.rows[2].label);
    TEST_ASSERT_EQUAL_STRING("3:01:01", d.rows[3].label);

    host.playing = {};
    TEST_ASSERT_EQUAL_STRING("Just static.", view(m).rows[1].label);
    m.click();
    TEST_ASSERT_EQUAL_STRING("Now playing", selectedLabel(m));
}

void test_long_text_scrolls() {
    FakeMenuHost host;
    host.messageTitle = "Hello";
    host.messageText =
        "One two three four five six seven eight nine ten eleven twelve thirteen fourteen "
        "fifteen sixteen seventeen eighteen nineteen twenty.\n\nThe end.";
    Menu m(host);
    m.open();
    m.turn(8);
    m.click();
    DisplayState d = view(m);
    TEST_ASSERT_EQUAL(Menu::kTextLines, d.rowCount);
    TEST_ASSERT_FALSE(d.moreAbove);
    TEST_ASSERT_TRUE(d.moreBelow);
    TEST_ASSERT_EQUAL_STRING("Turn to read on", d.hint);
    TEST_ASSERT_TRUE(m.turn(10));
    d = view(m);
    TEST_ASSERT_TRUE(d.moreAbove);
    TEST_ASSERT_FALSE(d.moreBelow);
    TEST_ASSERT_EQUAL_STRING("The end.", d.rows[d.rowCount - 1].label);
    TEST_ASSERT_FALSE(m.turn(1));  // already at the end
}

void test_wrap_breaks_at_spaces_and_keeps_paragraphs() {
    auto lines = Menu::wrap("The quick brown fox jumps over the lazy dog\n\nAgain", 12);
    TEST_ASSERT_EQUAL(6, lines.size());
    TEST_ASSERT_EQUAL_STRING("The quick", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("brown fox", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("jumps over", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("the lazy dog", lines[3].c_str());
    TEST_ASSERT_EQUAL_STRING("", lines[4].c_str());
    TEST_ASSERT_EQUAL_STRING("Again", lines[5].c_str());

    lines = Menu::wrap("Supercalifragilistic", 8);  // a word longer than a line
    TEST_ASSERT_EQUAL(3, lines.size());
    TEST_ASSERT_EQUAL_STRING("Supercal", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("stic", lines[2].c_str());

    TEST_ASSERT_EQUAL(0, Menu::wrap("\n\n").size());
}

void test_info_page_shows_the_card_and_clock() {
    FakeMenuHost host;
    host.details.cardBytes = 15931539456ull;
    host.details.freeBytes = 6200000000ull;
    host.details.hasFree = true;
    host.details.clockChip = true;
    host.details.setBuild("Dec  2 2026");
    Menu m(host);
    pick(m, kInfo);
    const DisplayState d = view(m);
    TEST_ASSERT_EQUAL_STRING("Radio info", d.menu);
    TEST_ASSERT_EQUAL_STRING("15.9 GB", d.rows[0].value);
    TEST_ASSERT_EQUAL_STRING("6.2 GB", d.rows[1].value);
    TEST_ASSERT_EQUAL_STRING("OK", d.rows[2].value);
    TEST_ASSERT_EQUAL_STRING("4", d.rows[3].value);
    TEST_ASSERT_EQUAL_STRING("Dec 2 2026", d.rows[4].value);
    TEST_ASSERT_EQUAL_STRING("Back", d.rows[d.selected].label);
    m.click();
    TEST_ASSERT_EQUAL_STRING("Radio info", selectedLabel(m));
}

void test_usb_drive_asks_first() {
    FakeMenuHost host;
    Menu m(host);
    pick(m, kUsb);
    TEST_ASSERT_EQUAL_STRING("USB drive", view(m).menu);
    TEST_ASSERT_EQUAL_STRING("Cancel", selectedLabel(m));  // the safe choice first
    m.click();
    TEST_ASSERT_EQUAL(0, host.usbRequests);
    TEST_ASSERT_EQUAL_STRING("Settings", view(m).menu);

    m.click();
    m.turn(-1);  // Start
    m.click();
    TEST_ASSERT_EQUAL(1, host.usbRequests);
    TEST_ASSERT_EQUAL_STRING("Not on this radio", view(m).hint);  // the fake can't
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_closed_menu_shows_nothing_and_ignores_input);
    RUN_TEST(test_main_page_lists_the_entries);
    RUN_TEST(test_a_message_adds_an_entry_before_exit);
    RUN_TEST(test_turning_moves_the_highlight_within_the_page);
    RUN_TEST(test_exit_and_back_close_the_menu);
    RUN_TEST(test_set_time_starts_from_the_clock);
    RUN_TEST(test_editing_a_field_wraps_and_click_stops_editing);
    RUN_TEST(test_day_follows_the_month_length);
    RUN_TEST(test_save_sets_the_clock_and_returns_to_the_main_page);
    RUN_TEST(test_cancel_and_back_leave_the_clock_alone);
    RUN_TEST(test_sleep_timer_is_picked_with_the_knob);
    RUN_TEST(test_screen_brightness_and_night_dimming);
    RUN_TEST(test_daylight_saving_toggles);
    RUN_TEST(test_station_guide_tunes_and_closes);
    RUN_TEST(test_now_playing_shows_title_artist_and_time);
    RUN_TEST(test_long_text_scrolls);
    RUN_TEST(test_wrap_breaks_at_spaces_and_keeps_paragraphs);
    RUN_TEST(test_info_page_shows_the_card_and_clock);
    RUN_TEST(test_usb_drive_asks_first);
    return UNITY_END();
}
