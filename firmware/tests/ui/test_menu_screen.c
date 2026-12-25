#include <stdbool.h>
#include <stddef.h>

#include "check.h"
#include "ui/menu_screen.h"
#include "ui_test_canvas.h"
#include "ui_test_theme.h"

static Screen first_target = {.title = "first"};
static Screen second_target = {.title = "second"};
static Screen last_target = {.title = "last"};
static bool toggled;

static ScreenAction toggle(void *context)
{
    bool *flag = context;
    *flag = !*flag;
    return screen_action_none();
}

static const char *toggle_value(const void *context)
{
    const bool *flag = context;
    return *flag ? "A" : "B";
}

static const MenuItem ITEMS[] = {
    {.label = "A", .select = menu_open_screen, .context = &first_target, .opens = true},
    {.label = "B", .select = menu_open_screen, .context = &second_target},
    {.label = "A"},
    {.label = "B", .select = toggle, .context = &toggled, .value = toggle_value},
    {.label = "A", .select = menu_open_screen, .context = &last_target, .opens = true},
};

static MenuScreen menu;

static Screen *open_menu(void)
{
    toggled = false;
    MenuConfig config = {.title = "Menu", .items = ITEMS, .item_count = 5, .theme = &TEST_THEME};
    Screen *screen = menu_screen_init(&menu, config);
    screen->enter(screen->context, 0);
    return screen;
}

static ScreenAction press(Screen *screen, Key key, KeyGesture gesture)
{
    return screen->handle_key(screen->context, (KeyEvent){.key = key, .gesture = gesture}, 100);
}

static void next(Screen *screen, int times)
{
    for (int step = 0; step < times; step++) {
        press(screen, KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
}

static void the_menu_title_is_the_screen_title(void)
{
    Screen *screen = open_menu();
    CHECK(screen->title == menu.config.title);
}

static void selecting_the_first_item_opens_its_screen(void)
{
    Screen *screen = open_menu();
    ScreenAction action = press(screen, KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &first_target);
}

static void moving_next_then_selecting_opens_the_second_screen(void)
{
    Screen *screen = open_menu();
    next(screen, 1);
    CHECK(press(screen, KEY_PLAY, KEY_GESTURE_PRESS).target == &second_target);
}

static void previous_on_the_first_item_wraps_to_the_last_on_a_press(void)
{
    Screen *screen = open_menu();
    press(screen, KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    CHECK(press(screen, KEY_PLAY, KEY_GESTURE_PRESS).target == &last_target);
}

static void a_repeated_previous_does_not_wrap(void)
{
    Screen *screen = open_menu();
    press(screen, KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT);
    CHECK(press(screen, KEY_PLAY, KEY_GESTURE_PRESS).target == &first_target);
}

static void back_pops_and_a_long_back_goes_home(void)
{
    Screen *screen = open_menu();
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, press(screen, KEY_BACK, KEY_GESTURE_LONG_PRESS).type);
}

static void an_item_without_an_action_does_nothing(void)
{
    Screen *screen = open_menu();
    next(screen, 2);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(screen, KEY_PLAY, KEY_GESTURE_PRESS).type);
}

static void an_item_action_can_change_state_in_place(void)
{
    Screen *screen = open_menu();
    next(screen, 3);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(screen, KEY_PLAY, KEY_GESTURE_PRESS).type);
    CHECK(toggled);
}

static void the_header_and_the_list_are_drawn(void)
{
    Screen *screen = open_menu();
    Canvas canvas = ui_test_canvas();
    screen->update(screen->context, 100);
    screen->draw(screen->context, &canvas);
    Rect header = {0, 0, 1, TEST_HEADER_HEIGHT - 1};
    Rect first_row = {TEST_SCREEN_WIDTH / 2, TEST_HEADER_HEIGHT, 1, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_only(&canvas, header, TEST_THEME.colors.header_background));
    CHECK(ui_test_area_has_only(&canvas, first_row, TEST_THEME.colors.selection_background));
}

static void items_that_open_a_screen_show_a_chevron(void)
{
    Screen *screen = open_menu();
    Canvas canvas = ui_test_canvas();
    screen->update(screen->context, 100);
    screen->draw(screen->context, &canvas);
    Rect first_right = {TEST_SCREEN_WIDTH - 8, TEST_HEADER_HEIGHT, 5, TEST_ROW_HEIGHT};
    Rect second_right = {TEST_SCREEN_WIDTH - 8, TEST_HEADER_HEIGHT + TEST_ROW_HEIGHT, 5,
                         TEST_ROW_HEIGHT};
    CHECK(!ui_test_area_has_only(&canvas, first_right, TEST_THEME.colors.selection_background));
    CHECK(ui_test_area_has_only(&canvas, second_right, TEST_THEME.colors.background));
}

static bool second_shown;

static bool is_second_shown(const void *context)
{
    (void)context;
    return second_shown;
}

static const MenuItem SOMETIMES_ITEMS[] = {
    {.label = "A", .select = menu_open_screen, .context = &first_target},
    {.label = "B", .select = menu_open_screen, .context = &second_target, .shown = is_second_shown},
    {.label = "A", .select = menu_open_screen, .context = &last_target},
};

static Screen *open_sometimes_menu(bool shown)
{
    second_shown = shown;
    MenuConfig config = {
        .title = "Menu", .items = SOMETIMES_ITEMS, .item_count = 3, .theme = &TEST_THEME};
    Screen *screen = menu_screen_init(&menu, config);
    screen->enter(screen->context, 0);
    return screen;
}

static void a_hidden_item_is_skipped(void)
{
    Screen *screen = open_sometimes_menu(false);
    CHECK_EQUAL(2, menu.model.count(menu.model.context));
    next(screen, 1);
    CHECK(press(screen, KEY_PLAY, KEY_GESTURE_PRESS).target == &last_target);
}

static void an_item_appears_once_it_is_shown(void)
{
    Screen *screen = open_sometimes_menu(false);
    second_shown = true;
    CHECK_EQUAL(3, menu.model.count(menu.model.context));
    next(screen, 1);
    CHECK(press(screen, KEY_PLAY, KEY_GESTURE_PRESS).target == &second_target);
}

static Rect panel_area_seen;
static int panel_updates;

static void record_panel_update(void *context, uint32_t now_ms)
{
    (void)context;
    (void)now_ms;
    panel_updates++;
}

static void paint_panel(void *context, Canvas *canvas, Rect area)
{
    (void)context;
    panel_area_seen = area;
    canvas_fill_rect(canvas, area, TEST_THEME.colors.danger);
}

static void a_side_panel_takes_the_right_of_the_content(void)
{
    enum {
        PANEL_WIDTH = 12
    };
    panel_updates = 0;
    MenuConfig config = {.title = "Menu",
                         .items = ITEMS,
                         .item_count = 5,
                         .theme = &TEST_THEME,
                         .panel = {.width = PANEL_WIDTH,
                                   .update = record_panel_update,
                                   .draw = paint_panel,
                                   .context = NULL}};
    Screen *screen = menu_screen_init(&menu, config);
    screen->enter(screen->context, 0);
    screen->update(screen->context, 100);
    Canvas canvas = ui_test_canvas();
    screen->draw(screen->context, &canvas);
    Rect content = theme_content_area(&TEST_THEME);
    CHECK_EQUAL(1, panel_updates);
    CHECK_EQUAL(TEST_SCREEN_WIDTH - PANEL_WIDTH, panel_area_seen.x);
    CHECK_EQUAL(content.y, panel_area_seen.y);
    CHECK_EQUAL(PANEL_WIDTH, panel_area_seen.width);
    CHECK_EQUAL(content.height, panel_area_seen.height);
    Rect first_row_left = {0, TEST_HEADER_HEIGHT, TEST_SCREEN_WIDTH - PANEL_WIDTH, 1};
    CHECK(!ui_test_area_has_color(&canvas, first_row_left, TEST_THEME.colors.danger));
}

enum {
    PANEL_MIN_HEIGHT = 20
};

static Rect panel_area;
static int panel_draws;

static void record_panel(void *context, Canvas *canvas, Rect area)
{
    (void)context;
    (void)canvas;
    panel_area = area;
    panel_draws++;
}

static Screen *open_menu_with_panel(const Theme *theme, int item_count, int width)
{
    MenuConfig config = {
        .title = "Menu",
        .items = ITEMS,
        .item_count = item_count,
        .theme = theme,
        .panel = {.width = width, .min_height = PANEL_MIN_HEIGHT, .draw = record_panel}};
    Screen *screen = menu_screen_init(&menu, config);
    screen->enter(screen->context, 0);
    panel_draws = 0;
    Canvas canvas = ui_test_canvas();
    screen->update(screen->context, 100);
    screen->draw(screen->context, &canvas);
    return screen;
}

static Theme portrait_menu_theme(void)
{
    Theme theme = TEST_THEME;
    theme.metrics.screen_width = TEST_SCREEN_HEIGHT;
    theme.metrics.screen_height = TEST_SCREEN_WIDTH;
    return theme;
}

static void a_landscape_panel_sits_beside_the_list(void)
{
    open_menu_with_panel(&TEST_THEME, 5, 10);
    CHECK_EQUAL(1, panel_draws);
    CHECK_EQUAL(TEST_SCREEN_WIDTH - 10, panel_area.x);
    CHECK_EQUAL(TEST_HEADER_HEIGHT, panel_area.y);
    CHECK_EQUAL(10, panel_area.width);
    CHECK_EQUAL(TEST_SCREEN_HEIGHT - TEST_HEADER_HEIGHT, panel_area.height);
}

static void a_portrait_panel_sits_above_the_list_across_the_screen(void)
{
    static Theme theme;
    theme = portrait_menu_theme();
    open_menu_with_panel(&theme, 5, 10);
    CHECK_EQUAL(1, panel_draws);
    CHECK_EQUAL(0, panel_area.x);
    CHECK_EQUAL(theme.metrics.screen_width, panel_area.width);
    CHECK_EQUAL(theme.metrics.header_height, panel_area.y);
    CHECK(panel_area.height >= PANEL_MIN_HEIGHT);
}

static void a_short_portrait_list_leaves_the_panel_the_rest(void)
{
    static Theme theme;
    theme = portrait_menu_theme();
    open_menu_with_panel(&theme, 5, 10);
    int crowded = panel_area.height;
    open_menu_with_panel(&theme, 2, 10);
    CHECK(panel_area.height > crowded);
    CHECK_EQUAL(theme.metrics.screen_height - 2 * theme.metrics.row_height,
                panel_area.y + panel_area.height);
}

static void a_portrait_list_keeps_the_selection_visible_below_the_panel(void)
{
    static Theme theme;
    theme = portrait_menu_theme();
    Screen *screen = open_menu_with_panel(&theme, 5, 10);
    next(screen, 4);
    static Color pixels[TEST_SCREEN_WIDTH * TEST_SCREEN_HEIGHT];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, TEST_SCREEN_HEIGHT, TEST_SCREEN_WIDTH});
    canvas_clear(&canvas, 0x0821);
    screen->update(screen->context, 200);
    screen->draw(screen->context, &canvas);
    int list_top = panel_area.y + panel_area.height;
    Rect below_panel = {theme.metrics.screen_width / 2, list_top, 1,
                        theme.metrics.screen_height - list_top};
    CHECK(ui_test_area_has_color(&canvas, below_panel, theme.colors.selection_background));
}

static bool hidden_icon(const void *context)
{
    (void)context;
    return false;
}

static void an_unconfigured_menu_keeps_the_plain_list_layout(void)
{
    open_menu();
    CHECK(menu.model.icon == NULL);
}

static void menu_icons_follow_the_visible_item_mapping(void)
{
    static const MenuItem icon_items[] = {
        {.label = "A", .icon = ICON_MUSIC, .shown = hidden_icon},
        {.label = "B", .icon = ICON_ALBUM},
        {.label = "A"},
    };
    MenuConfig config = {
        .title = "Menu", .items = icon_items, .item_count = 3, .theme = &TEST_THEME};
    menu_screen_init(&menu, config);
    CHECK(menu.model.icon != NULL);
    CHECK_EQUAL(2, menu.model.count(menu.model.context));
    CHECK_EQUAL(ICON_ALBUM, menu.model.icon(menu.model.context, 0));
    CHECK_EQUAL(ICON_NONE, menu.model.icon(menu.model.context, 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_landscape_panel_sits_beside_the_list),
        TEST_CASE(a_portrait_panel_sits_above_the_list_across_the_screen),
        TEST_CASE(a_short_portrait_list_leaves_the_panel_the_rest),
        TEST_CASE(a_portrait_list_keeps_the_selection_visible_below_the_panel),
        TEST_CASE(the_menu_title_is_the_screen_title),
        TEST_CASE(an_unconfigured_menu_keeps_the_plain_list_layout),
        TEST_CASE(menu_icons_follow_the_visible_item_mapping),
        TEST_CASE(items_that_open_a_screen_show_a_chevron),
        TEST_CASE(a_hidden_item_is_skipped),
        TEST_CASE(a_side_panel_takes_the_right_of_the_content),
        TEST_CASE(an_item_appears_once_it_is_shown),
        TEST_CASE(selecting_the_first_item_opens_its_screen),
        TEST_CASE(moving_next_then_selecting_opens_the_second_screen),
        TEST_CASE(previous_on_the_first_item_wraps_to_the_last_on_a_press),
        TEST_CASE(a_repeated_previous_does_not_wrap),
        TEST_CASE(back_pops_and_a_long_back_goes_home),
        TEST_CASE(an_item_without_an_action_does_nothing),
        TEST_CASE(an_item_action_can_change_state_in_place),
        TEST_CASE(the_header_and_the_list_are_drawn),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
