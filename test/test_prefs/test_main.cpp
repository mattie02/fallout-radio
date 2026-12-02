// Prefs (screen brightness, saving), daylight saving rules, and the titles
// shown by "Now playing".

#include <unity.h>

#include "../support/FakePlatform.h"
#include "core/CivilTime.h"
#include "core/Dst.h"
#include "core/Prefs.h"
#include "core/Titles.h"

using namespace radio;
using namespace radio::test;

namespace {

int64_t at(int y, int mo, int d, int h, int mi) {
    CivilTime t;
    t.year = y;
    t.month = mo;
    t.day = d;
    t.hour = h;
    t.minute = mi;
    return toSeconds(t);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_us_daylight_time_dates() {
    // 2027: forward Sun 14 Mar 02:00, back Sun 7 Nov 02:00.
    TEST_ASSERT_FALSE(usDaylight(at(2027, 3, 14, 1, 59)));
    TEST_ASSERT_TRUE(usDaylight(at(2027, 3, 14, 2, 0)));
    TEST_ASSERT_TRUE(usDaylight(at(2027, 7, 4, 12, 0)));
    TEST_ASSERT_TRUE(usDaylight(at(2027, 11, 7, 0, 59)));  // standard time: 01:59 on the wall
    TEST_ASSERT_FALSE(usDaylight(at(2027, 11, 7, 1, 0)));
    TEST_ASSERT_FALSE(usDaylight(at(2026, 12, 25, 12, 0)));
    // 2026: 8 Mar and 1 Nov.
    TEST_ASSERT_TRUE(usDaylight(at(2026, 3, 8, 2, 0)));
    TEST_ASSERT_FALSE(usDaylight(at(2026, 11, 1, 1, 0)));
}

void test_clock_moves_forward_and_back_once() {
    // Spring: at 02:00 the clock jumps to 03:00.
    int64_t clock = at(2027, 3, 14, 1, 59);
    bool onDaylight = false;
    TEST_ASSERT_EQUAL_INT64(0, dstCorrection(clock, onDaylight));
    clock = at(2027, 3, 14, 2, 0);
    TEST_ASSERT_EQUAL_INT64(3600, dstCorrection(clock, onDaylight));
    clock += 3600;
    onDaylight = true;
    TEST_ASSERT_EQUAL_INT64(at(2027, 3, 14, 3, 0), clock);
    TEST_ASSERT_EQUAL_INT64(0, dstCorrection(clock, onDaylight));

    // Autumn: at 02:00 daylight time the clock goes back to 01:00, and the
    // repeated hour doesn't move it again.
    clock = at(2027, 11, 7, 1, 59);
    TEST_ASSERT_EQUAL_INT64(0, dstCorrection(clock, onDaylight));
    clock = at(2027, 11, 7, 2, 0);
    TEST_ASSERT_EQUAL_INT64(-3600, dstCorrection(clock, onDaylight));
    clock -= 3600;
    onDaylight = false;
    TEST_ASSERT_EQUAL_INT64(0, dstCorrection(clock, onDaylight));
    TEST_ASSERT_EQUAL_INT64(0, dstCorrection(clock + 3599, onDaylight));
}

void test_a_change_missed_while_off_is_caught_up() {
    // Switched off in winter, on again in summer.
    TEST_ASSERT_EQUAL_INT64(3600, dstCorrection(at(2027, 6, 1, 9, 0), false));
    // Off in summer, on in winter.
    TEST_ASSERT_EQUAL_INT64(-3600, dstCorrection(at(2027, 12, 1, 9, 0), true));
}

void test_wall_time_set_by_hand() {
    TEST_ASSERT_TRUE(usDaylightWall(at(2027, 6, 1, 9, 0)));
    TEST_ASSERT_FALSE(usDaylightWall(at(2027, 12, 1, 9, 0)));
    TEST_ASSERT_TRUE(usDaylightWall(at(2027, 3, 14, 3, 0)));
    TEST_ASSERT_TRUE(usDaylightWall(at(2027, 11, 7, 1, 30)));  // the repeated hour
    TEST_ASSERT_FALSE(usDaylightWall(at(2027, 11, 7, 2, 0)));
}

void test_screen_level_dims_at_night() {
    Prefs p;
    p.brightness = 80;
    TEST_ASSERT_EQUAL_FLOAT(0.8f, p.screenLevel(23));  // night dim off
    p.nightLevel = 20;
    TEST_ASSERT_EQUAL_FLOAT(0.2f, p.screenLevel(23));
    TEST_ASSERT_EQUAL_FLOAT(0.2f, p.screenLevel(3));
    TEST_ASSERT_EQUAL_FLOAT(0.8f, p.screenLevel(7));
    TEST_ASSERT_EQUAL_FLOAT(0.8f, p.screenLevel(21));
    p.nightFrom = 1;  // not across midnight
    p.nightUntil = 5;
    TEST_ASSERT_EQUAL_FLOAT(0.8f, p.screenLevel(0));
    TEST_ASSERT_EQUAL_FLOAT(0.2f, p.screenLevel(4));
    p.brightness = 10;  // night never brighter than day
    TEST_ASSERT_EQUAL_FLOAT(0.1f, p.screenLevel(4));
}

void test_prefs_save_only_what_changed_and_load_back() {
    FakeSettings settings;
    Prefs p, saved;
    savePrefs(settings, p, saved);
    TEST_ASSERT_EQUAL(0, settings.intSaves);
    p.brightness = 60;
    p.dst = true;
    savePrefs(settings, p, saved);
    TEST_ASSERT_EQUAL(2, settings.intSaves);
    savePrefs(settings, p, saved);
    TEST_ASSERT_EQUAL(2, settings.intSaves);

    Prefs loaded;
    loadPrefs(settings, loaded);
    TEST_ASSERT_EQUAL(60, loaded.brightness);
    TEST_ASSERT_TRUE(loaded.dst);
    TEST_ASSERT_EQUAL(22, loaded.nightFrom);

    settings.ints["bright"] = 0;  // out of range: clamped
    loadPrefs(settings, loaded);
    TEST_ASSERT_EQUAL(10, loaded.brightness);
}

void test_titles_from_file_names() {
    TEST_ASSERT_EQUAL_STRING("If I Didn't Care",
                             titleFromFileName("music/077_if_i_didn_t_care.mp3").c_str());
    TEST_ASSERT_EQUAL_STRING("It's Been A Long Long Time",
                             titleFromFileName("music/012_it_s_been_a_long_long_time.mp3").c_str());
    TEST_ASSERT_EQUAL_STRING("1999 4 21 Show", titleFromFileName("shows/003_1999_4_21_show.mp3").c_str());
    TEST_ASSERT_EQUAL_STRING("Stardust", titleFromFileName("stardust.mp3").c_str());

    std::string title, artist;
    splitTitle("Ain't That A Kick In The Head - 1997 - Remastered - Dean Martin", title, artist);
    TEST_ASSERT_EQUAL_STRING("Ain't That A Kick In The Head - 1997 - Remastered", title.c_str());
    TEST_ASSERT_EQUAL_STRING("Dean Martin", artist.c_str());
    splitTitle("Stardust", title, artist);
    TEST_ASSERT_EQUAL_STRING("Stardust", title.c_str());
    TEST_ASSERT_EQUAL_STRING("", artist.c_str());

    TEST_ASSERT_EQUAL_STRING("The disc jockey", categoryLabel("dj"));
    TEST_ASSERT_EQUAL_STRING("", categoryLabel("music"));
}

void test_to_ascii_keeps_text_readable() {
    TEST_ASSERT_EQUAL_STRING("Besame Mucho - Nino", toAscii("B\xC3\xA9same Mucho \xE2\x80\x93 Ni\xC3\xB1o").c_str());
    TEST_ASSERT_EQUAL_STRING("Don't say \"no\"...",
                             toAscii("Don\xE2\x80\x99t say \xE2\x80\x9Cno\xE2\x80\x9D\xE2\x80\xA6").c_str());
    TEST_ASSERT_EQUAL_STRING("snowman: ", toAscii("snowman: \xE2\x98\x83").c_str());
}

void test_title_finder_reads_a_piece_at_a_time() {
    MemoryStorage storage;
    std::string titles;
    for (int i = 1; i <= 200; ++i) {
        char line[96];
        std::snprintf(line, sizeof(line), "%03d_song_number_%d.mp3\tSong Number %d - The Players\n", i, i, i);
        titles += line;
    }
    storage.files["/stations/01_a/music/titles.txt"] = titles;

    TitleFinder f;
    f.start(storage, "01_a", "music/150_song_number_150.mp3");
    int steps = 0;
    while (f.step()) ++steps;
    TEST_ASSERT_TRUE(f.found());
    TEST_ASSERT_EQUAL_STRING("Song Number 150 - The Players", f.name().c_str());
    TEST_ASSERT_GREATER_THAN(5, steps);  // many small reads, not one big one
    TEST_ASSERT_FALSE(f.busy());

    f.start(storage, "01_a", "music/200_song_number_200.mp3");  // the last line
    while (f.step()) {
    }
    TEST_ASSERT_TRUE(f.found());

    f.start(storage, "01_a", "music/999_missing.mp3");
    while (f.step()) {
    }
    TEST_ASSERT_FALSE(f.found());

    f.start(storage, "02_none", "music/001_x.mp3");  // no titles.txt
    TEST_ASSERT_FALSE(f.busy());
    TEST_ASSERT_FALSE(f.step());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_us_daylight_time_dates);
    RUN_TEST(test_clock_moves_forward_and_back_once);
    RUN_TEST(test_a_change_missed_while_off_is_caught_up);
    RUN_TEST(test_wall_time_set_by_hand);
    RUN_TEST(test_screen_level_dims_at_night);
    RUN_TEST(test_prefs_save_only_what_changed_and_load_back);
    RUN_TEST(test_titles_from_file_names);
    RUN_TEST(test_to_ascii_keeps_text_readable);
    RUN_TEST(test_title_finder_reads_a_piece_at_a_time);
    return UNITY_END();
}
