#include "app_state.h"
#include "check.h"
#include "cover_tint.h"
#include "default_theme.h"
#include "theme_sweep.h"
#include <string.h>

enum {
    SIDE = COVER_FULL_SIZE,
    LEVEL_STEP = 51,
    LEVELS = 6,
    NOISE_BLOCK = 3
};

typedef struct Look {
    Color first;
    Color second;
    int split;
} Look;

static Color pixels[COVER_FULL_PIXELS];

static Theme sleeve(void)
{
    Theme theme = ECHO_THEME;
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    return theme;
}

static void paint(Look look)
{
    for (int at = 0; at < COVER_FULL_PIXELS; at++) {
        pixels[at] = at % SIDE < look.split ? look.second : look.first;
    }
}

static bool pick(ThemeColors *tint)
{
    Theme theme = sleeve();
    *tint = theme.colors;
    return cover_tint_pick(&(Image){pixels, SIDE, SIDE}, &theme.colors, tint);
}

static bool readable(const ThemeColors *tint)
{
    const Color words[] = {tint->text,        tint->text_secondary, tint->text_tertiary,
                           tint->header_text, tint->accent,         tint->accent_alt,
                           tint->danger,      tint->success,        tint->chevron};
    bool good = true;
    for (int word = 0; word < 9; word++) {
        good &= theme_sweep_contrast(words[word], tint->background) >= 4.5;
    }
    good &= theme_sweep_contrast(tint->selection_text, tint->selection_background) >= 4.5;
    good &= theme_sweep_contrast(tint->selection_shine, tint->selection_text) >= 4.5;
    return good && theme_sweep_contrast(tint->accent, tint->divider) >= 3.0;
}

static bool one_ground(const ThemeColors *tint)
{
    return tint->header_background == tint->background && tint->header_top == tint->background &&
           tint->backdrop_top == tint->background && tint->backdrop_bottom == tint->background;
}

static Color level_color(int index)
{
    return COLOR_RGB(index / LEVELS / LEVELS * LEVEL_STEP, index / LEVELS % LEVELS * LEVEL_STEP,
                     index % LEVELS * LEVEL_STEP);
}

static void every_pair_of_cover_colors_gives_readable_words(void)
{
    int tinted = 0;
    for (int first = 0; first < LEVELS * LEVELS * LEVELS; first++) {
        for (int second = 0; second < LEVELS * LEVELS * LEVELS; second++) {
            paint((Look){level_color(first), level_color(second), SIDE / 4});
            ThemeColors tint;
            if (pick(&tint)) {
                tinted++;
                CHECK(readable(&tint));
                CHECK(one_ground(&tint));
            }
        }
    }
    CHECK(tinted > 30000);
}

static void every_plain_cover_color_gives_readable_words(void)
{
    for (int color = 0; color <= UINT16_MAX; color += 3) {
        paint((Look){(Color)color, 0, 0});
        ThemeColors tint;
        if (pick(&tint)) {
            CHECK(readable(&tint));
        }
    }
}

static void the_ground_and_accent_come_from_the_cover(void)
{
    ThemeColors tint;
    paint((Look){COLOR_RGB(15, 76, 82), COLOR_RGB(232, 97, 58), SIDE / 4});
    CHECK(pick(&tint));
    CHECK_EQUAL(COLOR_RGB(15, 76, 82), tint.background);
    CHECK((tint.accent >> 11) > (tint.accent & 31));
    paint((Look){COLOR_RGB(224, 165, 38), COLOR_RGB(26, 23, 18), SIDE / 4});
    CHECK(pick(&tint));
    CHECK_EQUAL(COLOR_RGB(224, 165, 38), tint.background);
    CHECK_EQUAL(sleeve().colors.background, tint.text);
}

static void a_wide_quiet_color_wins_over_a_small_loud_one(void)
{
    ThemeColors tint;
    paint((Look){COLOR_RGB(15, 76, 82), COLOR_RGB(255, 0, 0), SIDE / 3});
    CHECK(pick(&tint));
    CHECK((tint.background & 31) > (tint.background >> 11));
}

static void pale_grey_and_nearly_plain_covers_keep_the_theme(void)
{
    static const Look KEPT[] = {
        {COLOR_RGB(247, 236, 214), 0, 0},
        {COLOR_RGB(255, 215, 207), 0, 0},
        {COLOR_RGB(201, 199, 192), 0, 0},
        {COLOR_RGB(128, 128, 128), COLOR_RGB(20, 20, 20), SIDE / 2},
        {COLOR_RGB(0, 0, 0), 0, 0},
        {COLOR_RGB(255, 255, 255), 0, 0},
        {COLOR_RGB(230, 230, 226), COLOR_RGB(220, 40, 30), SIDE / 12},
    };
    for (size_t index = 0; index < sizeof KEPT / sizeof KEPT[0]; index++) {
        ThemeColors tint;
        paint(KEPT[index]);
        CHECK(!pick(&tint));
        CHECK_EQUAL(sleeve().colors.background, tint.background);
    }
}

static void a_busy_cover_keeps_the_theme(void)
{
    uint32_t seed = 7;
    for (int y = 0; y < SIDE; y++) {
        for (int x = 0; x < SIDE; x++) {
            bool fresh = x % NOISE_BLOCK == 0 && y % NOISE_BLOCK == 0;
            seed = fresh ? seed * 1664525u + 1013904223u : seed;
            int from = y % NOISE_BLOCK != 0 ? (y - y % NOISE_BLOCK) * SIDE + x : y * SIDE + x;
            pixels[y * SIDE + x] = fresh                  ? (Color)(seed >> 16)
                                   : y % NOISE_BLOCK != 0 ? pixels[from]
                                                          : pixels[from - 1];
        }
    }
    ThemeColors tint;
    CHECK(!pick(&tint));
}

static CoverCache *cached(uint32_t record, CoverState state, Color color)
{
    static CoverCache covers;
    covers.full_record = record;
    covers.full_state = state;
    for (int at = 0; at < COVER_FULL_PIXELS; at++) {
        covers.full[at] = color;
    }
    return &covers;
}

static void colors_are_worked_out_once_for_each_cover(void)
{
    Theme theme = sleeve();
    cover_tint_update(cached(1, COVER_LOADED, COLOR_RGB(143, 42, 30)), &theme, false);
    CHECK(cover_tint.tinted);
    Color ground = cover_tint.colors.background;
    CoverCache *covers = cached(1, COVER_LOADED, COLOR_RGB(15, 76, 82));
    cover_tint_update(covers, &theme, false);
    CHECK_EQUAL(ground, cover_tint.colors.background);
    cover_tint_update(covers, &theme, true);
    CHECK(ground != cover_tint.colors.background);
    cover_tint_update(cached(0, COVER_MISSING, COLOR_RGB(143, 42, 30)), &theme, false);
    CHECK(!cover_tint.tinted);
}

static void a_cover_still_loading_is_not_settled_as_plain(void)
{
    Theme theme = sleeve();
    cover_tint = (CoverTint){0};
    cover_tint_update(cached(1, COVER_EMPTY, COLOR_RGB(0, 0, 0)), &theme, true);
    CHECK_EQUAL(0, cover_tint.record);
    cover_tint_update(cached(1, COVER_LOADED, COLOR_RGB(143, 42, 30)), &theme, false);
    CHECK_EQUAL(1, cover_tint.record);
    CHECK(cover_tint.tinted);
}

static void other_themes_and_packs_never_take_cover_colors(void)
{
    for (int appearance = 0; appearance <= APPEARANCE_THEME_COUNT; appearance++) {
        Theme theme = ECHO_THEME;
        default_theme_set_appearance(&theme, (AppearanceTheme)(appearance % APPEARANCE_SLEEVE));
        theme.appearance = appearance == APPEARANCE_THEME_COUNT ? UINT8_MAX : theme.appearance;
        cover_tint = (CoverTint){0};
        cover_tint_update(cached(1, COVER_LOADED, COLOR_RGB(143, 42, 30)), &theme, true);
        CHECK_EQUAL(0, cover_tint.record);
        CHECK(!cover_tint.tinted);
    }
}

static void a_swap_lasts_only_until_the_next_one(void)
{
    app.theme = sleeve();
    ThemeColors plain = app.theme.colors;
    ThemeColors other = {.background = 1234, .backdrop_bottom = 77};
    cover_tint_swap(&other);
    CHECK_EQUAL(1234, app.theme.colors.background);
    CHECK_EQUAL(77, app.theme.colors.backdrop_bottom);
    cover_tint_swap(&other);
    CHECK(memcmp(&plain, &app.theme.colors, sizeof plain) == 0);
}

static void the_playing_colors_show_only_in_sleeve_and_only_for_their_record(void)
{
    Theme theme = sleeve();
    CoverCache *cache = cached(5, COVER_LOADED, COLOR_RGB(143, 42, 30));
    cover_tint = (CoverTint){.record = 5, .tinted = true};
    CHECK(cover_tint_shown(&theme, cache));
    CHECK(!cover_tint_shown(&theme, NULL));
    cache->full_record = 6;
    CHECK(!cover_tint_shown(&theme, cache));
    cache->full_record = 5;
    default_theme_set_appearance(&theme, APPEARANCE_GRAPHITE);
    CHECK(!cover_tint_shown(&theme, cache));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_pair_of_cover_colors_gives_readable_words),
        TEST_CASE(every_plain_cover_color_gives_readable_words),
        TEST_CASE(the_ground_and_accent_come_from_the_cover),
        TEST_CASE(a_wide_quiet_color_wins_over_a_small_loud_one),
        TEST_CASE(pale_grey_and_nearly_plain_covers_keep_the_theme),
        TEST_CASE(a_busy_cover_keeps_the_theme),
        TEST_CASE(colors_are_worked_out_once_for_each_cover),
        TEST_CASE(a_cover_still_loading_is_not_settled_as_plain),
        TEST_CASE(other_themes_and_packs_never_take_cover_colors),
        TEST_CASE(a_swap_lasts_only_until_the_next_one),
        TEST_CASE(the_playing_colors_show_only_in_sleeve_and_only_for_their_record),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
