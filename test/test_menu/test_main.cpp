// Menu: the hidden settings menu's pages, navigation and time setting.

#include <unity.h>

#include <cstring>

#include "../support/FakePlatform.h"
#include "core/CivilTime.h"
#include "core/Menu.h"

using namespace radio;
using namespace radio::test;

namespace {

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

DisplayState view(const Menu& m, int64_t now) {
    DisplayState d;
    m.fill(d, now);
    return d;
}

// Opens the menu and goes into Set the time.
void toSetTime(Menu& m, FakeClock& clock) {
    m.open();
    TEST_ASSERT_TRUE(m.click(clock));  // "Set the time" is the first row
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_closed_menu_shows_nothing_and_ignores_input() {
    Menu m;
    FakeClock clock;
    TEST_ASSERT_FALSE(m.isOpen());
    TEST_ASSERT_FALSE(m.turn(1));
    TEST_ASSERT_FALSE(m.click(clock));
    TEST_ASSERT_FALSE(m.back());
    const DisplayState d = view(m, 0);
    TEST_ASSERT_EQUAL_STRING("", d.menu);
    TEST_ASSERT_EQUAL(0, d.rowCount);
}

void test_main_page_lists_time_and_exit() {
    Menu m;
    m.open();
    const DisplayState d = view(m, at(2026, 12, 24, 23, 58));
    TEST_ASSERT_EQUAL_STRING("Settings", d.menu);
    TEST_ASSERT_EQUAL(2, d.rowCount);
    TEST_ASSERT_EQUAL_STRING("Set the time", d.rows[0].label);
    TEST_ASSERT_EQUAL_STRING("23:58", d.rows[0].value);
    TEST_ASSERT_EQUAL_STRING("Exit", d.rows[1].label);
    TEST_ASSERT_EQUAL(0, d.selected);
}

void test_turning_moves_the_highlight_within_the_page() {
    Menu m;
    m.open();
    TEST_ASSERT_FALSE(m.turn(-1));  // already at the top
    TEST_ASSERT_TRUE(m.turn(1));
    TEST_ASSERT_EQUAL(1, view(m, 0).selected);
    TEST_ASSERT_FALSE(m.turn(5));  // already at the bottom
    TEST_ASSERT_EQUAL(1, view(m, 0).selected);
}

void test_exit_and_back_close_the_menu() {
    Menu m;
    FakeClock clock;
    m.open();
    m.turn(1);
    m.click(clock);  // Exit
    TEST_ASSERT_FALSE(m.isOpen());

    m.open();
    TEST_ASSERT_TRUE(m.back());
    TEST_ASSERT_FALSE(m.isOpen());
}

void test_set_time_starts_from_the_clock() {
    Menu m;
    FakeClock clock;
    clock.t = at(2026, 12, 2, 11, 52, 37);
    toSetTime(m, clock);
    const DisplayState d = view(m, clock.t);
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
    Menu m;
    FakeClock clock;
    clock.t = at(2026, 12, 2, 23, 0);
    toSetTime(m, clock);
    m.click(clock);  // edit Hour
    TEST_ASSERT_TRUE(view(m, 0).editing);
    m.turn(2);  // 23 -> 01
    TEST_ASSERT_EQUAL_STRING("01", view(m, 0).rows[0].value);
    TEST_ASSERT_EQUAL(0, view(m, 0).selected);  // turning changed the value, not the row
    m.click(clock);  // done
    TEST_ASSERT_FALSE(view(m, 0).editing);
    m.turn(1);  // now it moves to Minute
    TEST_ASSERT_EQUAL(1, view(m, 0).selected);
    m.click(clock);
    m.turn(-1);  // 00 -> 59
    TEST_ASSERT_EQUAL_STRING("59", view(m, 0).rows[1].value);
}

void test_day_follows_the_month_length() {
    Menu m;
    FakeClock clock;
    clock.t = at(2027, 1, 31, 12, 0);
    toSetTime(m, clock);
    m.turn(3);  // Month
    m.click(clock);
    m.turn(1);  // Jan -> Feb: day 31 becomes 28 (2027 isn't a leap year)
    const DisplayState d = view(m, 0);
    TEST_ASSERT_EQUAL_STRING("Feb", d.rows[3].value);
    TEST_ASSERT_EQUAL_STRING("Sun 28", d.rows[2].value);
}

void test_save_sets_the_clock_and_returns_to_the_main_page() {
    Menu m;
    FakeClock clock;
    clock.t = at(2026, 12, 2, 8, 4, 47);
    toSetTime(m, clock);
    m.click(clock);  // edit Hour
    m.turn(3);       // 08 -> 11
    m.click(clock);
    m.turn(1);  // Minute
    m.click(clock);
    m.turn(47);  // 04 -> 51
    m.click(clock);
    m.turn(10);  // past the last row: lands on Cancel
    m.turn(-1);  // Save
    TEST_ASSERT_EQUAL_STRING("Save", view(m, 0).rows[view(m, 0).selected].label);
    m.click(clock);

    TEST_ASSERT_EQUAL(1, clock.sets);
    TEST_ASSERT_EQUAL_INT64(at(2026, 12, 2, 11, 51, 0), clock.t);  // seconds start at 0
    const DisplayState d = view(m, clock.t);
    TEST_ASSERT_EQUAL_STRING("Settings", d.menu);
    TEST_ASSERT_EQUAL_STRING("Time set", d.hint);
    TEST_ASSERT_EQUAL_STRING("11:51", d.rows[0].value);
}

void test_cancel_and_back_leave_the_clock_alone() {
    Menu m;
    FakeClock clock;
    clock.t = at(2026, 12, 2, 8, 4);
    toSetTime(m, clock);
    m.click(clock);
    m.turn(5);
    m.click(clock);
    m.turn(10);  // Cancel
    m.click(clock);
    TEST_ASSERT_EQUAL(0, clock.sets);
    TEST_ASSERT_EQUAL_STRING("Settings", view(m, 0).menu);

    toSetTime(m, clock);
    m.click(clock);  // editing Hour
    m.back();        // stops editing
    TEST_ASSERT_FALSE(view(m, 0).editing);
    TEST_ASSERT_EQUAL_STRING("Set the time", view(m, 0).menu);
    m.back();  // leaves the page
    TEST_ASSERT_EQUAL_STRING("Settings", view(m, 0).menu);
    TEST_ASSERT_EQUAL(0, clock.sets);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_closed_menu_shows_nothing_and_ignores_input);
    RUN_TEST(test_main_page_lists_time_and_exit);
    RUN_TEST(test_turning_moves_the_highlight_within_the_page);
    RUN_TEST(test_exit_and_back_close_the_menu);
    RUN_TEST(test_set_time_starts_from_the_clock);
    RUN_TEST(test_editing_a_field_wraps_and_click_stops_editing);
    RUN_TEST(test_day_follows_the_month_length);
    RUN_TEST(test_save_sets_the_clock_and_returns_to_the_main_page);
    RUN_TEST(test_cancel_and_back_leave_the_clock_alone);
    return UNITY_END();
}
