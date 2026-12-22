#include "check.h"
#include "default_theme.h"
#include "theme_sweep.h"
#include "ui/list_view.h"

enum {
    SCREEN_WIDTH = 480,
    SCREEN_HEIGHT = 480
};

static const double WORDS = 4.5;
static const double MARKS = 3.0;
static Color pixels[SCREEN_WIDTH * SCREEN_HEIGHT];
static ListRowRole role;

static Theme sleeve(void)
{
    Theme theme = ECHO_THEME;
    default_theme_invalidate(&theme);
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    return theme;
}

static void every_sleeve_word_and_mark_is_readable(void)
{
    Theme theme = sleeve();
    const ThemeColors *colors = &theme.colors;
    const Color words[] = {colors->text,        colors->text_secondary, colors->text_tertiary,
                           colors->header_text, colors->accent,         colors->accent_alt,
                           colors->danger,      colors->success,        colors->chevron};
    const Color grounds[] = {colors->background, colors->header_background, colors->header_top,
                             colors->backdrop_top, colors->backdrop_bottom};
    for (int ground = 0; ground < 5; ground++) {
        for (int word = 0; word < 9; word++) {
            CHECK(theme_sweep_contrast(words[word], grounds[ground]) >= WORDS);
        }
        CHECK(theme_sweep_contrast(colors->scrollbar_thumb, grounds[ground]) >= MARKS);
        CHECK(theme_sweep_contrast(theme_selection_fill(&theme), grounds[ground]) >= MARKS);
    }
}

static void words_and_accents_on_the_sleeve_selection_are_readable(void)
{
    Theme theme = sleeve();
    Color bar = theme_selection_fill(&theme);
    CHECK_EQUAL(theme.colors.selection_background, bar);
    CHECK_EQUAL(theme.colors.selection_background, theme.colors.selection_top);
    CHECK(theme_sweep_contrast(theme.colors.selection_text, bar) >= WORDS);
    CHECK(theme_sweep_contrast(theme.colors.selection_shine, bar) >= WORDS);
}

static void only_sleeve_asks_for_a_solid_selection(void)
{
    Theme theme = ECHO_THEME;
    for (int index = 0; index < APPEARANCE_THEME_COUNT; index++) {
        default_theme_set_appearance(&theme, (AppearanceTheme)index);
        CHECK_EQUAL(index == APPEARANCE_SLEEVE, theme.solid_selection);
    }
    CHECK_EQUAL(APPEARANCE_SLEEVE, APPEARANCE_DEFAULT);
    CHECK_EQUAL(6, APPEARANCE_SLEEVE);
}

static int one_row(const void *context)
{
    (void)context;
    return 1;
}

static const char *words(const void *context, int index)
{
    (void)context;
    (void)index;
    return "Kind of Blue";
}

static ListRowRole role_of(const void *context, int index)
{
    (void)context;
    (void)index;
    return role;
}

static IconId heart(const void *context, int index)
{
    (void)context;
    (void)index;
    return ICON_FAVORITE;
}

static bool opens(const void *context, int index)
{
    (void)context;
    (void)index;
    return true;
}

static bool known_ink(Color pixel, const Theme *theme)
{
    const Color inks[] = {theme->colors.selection_text, theme->colors.selection_shine};
    Color bar = theme->colors.selection_background;
    for (int ink = 0; ink < 2; ink++) {
        for (int amount = 0; amount <= 15; amount++) {
            if (pixel == color_blend(bar, inks[ink], (uint8_t)amount)) {
                return true;
            }
        }
    }
    return false;
}

static void a_selected_sleeve_row_uses_only_the_bar_and_its_two_inks(void)
{
    static const ListModel model = {.count = one_row,
                                    .label = words,
                                    .detail = words,
                                    .icon = heart,
                                    .role = role_of,
                                    .opens = opens};
    Theme theme = sleeve();
    Rect row = {0, 0, SCREEN_WIDTH, theme.metrics.row_height};
    static const ListRowRole ROLES[] = {LIST_ROW_PLAIN, LIST_ROW_ACTIVE, LIST_ROW_NEEDS,
                                        LIST_ROW_DANGER};
    for (int at_role = 0; at_role < 4; at_role++) {
        role = ROLES[at_role];
        Canvas canvas = canvas_make(pixels, (Rect){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT});
        ListView view;
        list_view_init(&view, &model, &theme, 0);
        list_view_draw_row(&view, &canvas, 0, row, 0);
        int bar = 0;
        for (int at = 0; at < row.width * row.height; at++) {
            Color pixel = canvas_pixel_at(&canvas, at % row.width, at / row.width);
            CHECK(known_ink(pixel, &theme));
            bar += pixel == theme.colors.selection_background;
        }
        CHECK(bar > row.width * row.height / 2);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_sleeve_word_and_mark_is_readable),
        TEST_CASE(words_and_accents_on_the_sleeve_selection_are_readable),
        TEST_CASE(only_sleeve_asks_for_a_solid_selection),
        TEST_CASE(a_selected_sleeve_row_uses_only_the_bar_and_its_two_inks),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
