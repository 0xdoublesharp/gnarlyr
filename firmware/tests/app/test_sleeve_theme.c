#include "about_layout.h"
#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "player.h"
#include "screens/up_next_screen.h"
#include "text_spy.h"
#include "theme_sweep.h"
#include "ui/list_view.h"
#include "ui/menu_screen.h"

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

static int readable_words_on_the_bar(const Theme *theme)
{
    int words_on_bar = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        for (int at = 0; at < entry->behind_count; at++) {
            if (entry->behind[at] == theme->colors.selection_background) {
                CHECK(theme_sweep_contrast(entry->color, entry->behind[at]) >= WORDS);
                words_on_bar++;
                break;
            }
        }
    }
    return words_on_bar;
}

static Theme sleeve_in(int orientation)
{
    Theme theme = BOARD_THEME;
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    return theme;
}

static Canvas spied_canvas(const Theme *theme)
{
    text_spy_reset();
    text_spy_sample_backgrounds(true);
    return canvas_make(pixels,
                       (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
}

static const char *long_value(const void *context)
{
    (void)context;
    return "A value much too long for its row, so it takes the lines under the label instead";
}

static void a_long_value_on_the_selected_about_row_is_readable(void)
{
    static MenuScreen menu;
    static const MenuItem ITEMS[] = {{.label = "Firmware", .value = long_value},
                                     {.label = "Player", .value = long_value}};
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = sleeve_in(orientation);
        menu_screen_init(
            &menu,
            (MenuConfig){.title = "About", .items = ITEMS, .item_count = 2, .theme = &theme});
        about_layout_attach(&menu);
        about_layout_notice(NULL);
        Canvas canvas = spied_canvas(&theme);
        menu.screen.draw(&menu, &canvas);
        CHECK(readable_words_on_the_bar(&theme) > 1);
    }
}

static void the_selected_up_next_row_is_readable(void)
{
    static FixtureLibrary fixture;
    static Player player;
    static UpNextScreen up_next;
    static Toast toast;
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    for (int row = 0; row < 6; row++) {
        Theme theme = sleeve_in(row % 2);
        Screen *screen = up_next_screen_init(&up_next, (UpNextConfig){.library = &fixture.library,
                                                                      .theme = &theme,
                                                                      .player = &player,
                                                                      .toast = &toast});
        screen->enter(screen->context, 100);
        up_next.list.selected = row / 2;
        Canvas canvas = spied_canvas(&theme);
        screen->draw(screen->context, &canvas);
        CHECK(readable_words_on_the_bar(&theme) >= (row < 4 ? 2 : 1));
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_sleeve_word_and_mark_is_readable),
        TEST_CASE(words_and_accents_on_the_sleeve_selection_are_readable),
        TEST_CASE(only_sleeve_asks_for_a_solid_selection),
        TEST_CASE(a_selected_sleeve_row_uses_only_the_bar_and_its_two_inks),
        TEST_CASE(a_long_value_on_the_selected_about_row_is_readable),
        TEST_CASE(the_selected_up_next_row_is_readable),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
