#include "check.h"
#include "core/i18n.h"
#include "gfx/text.h"
#include "test_pack.h"
#include "ui/list_view.h"
#include "ui/marquee.h"
#include "ui_test_canvas.h"
#include "ui_test_theme.h"

typedef struct FakeItems {
    int count;
    const char *detail_at_one;
    bool opens_at_one;
} FakeItems;

static int fake_count(const void *context)
{
    const FakeItems *items = context;
    return items->count;
}

static const char *fake_label(const void *context, int index)
{
    (void)context;
    return index % 2 == 0 ? "A" : "B";
}

static const char *fake_detail(const void *context, int index)
{
    const FakeItems *items = context;
    return index == 1 ? items->detail_at_one : NULL;
}

static bool fake_opens(const void *context, int index)
{
    const FakeItems *items = context;
    return index == 1 && items->opens_at_one;
}

static FakeItems items;
static ListModel model;

static ListView list_of(int count)
{
    items = (FakeItems){.count = count, .detail_at_one = NULL};
    model = (ListModel){.context = &items,
                        .count = fake_count,
                        .label = fake_label,
                        .detail = fake_detail,
                        .opens = fake_opens};
    ListView view;
    list_view_init(&view, &model, &TEST_THEME, 0);
    return view;
}

static void move_times(ListView *view, int delta, int times)
{
    for (int step = 0; step < times; step++) {
        list_view_move(view, delta, false, 100);
    }
}

static Rect row_rect(int row)
{
    Rect content = theme_content_area(&TEST_THEME);
    return (Rect){0, content.y + row * TEST_ROW_HEIGHT, 1, TEST_ROW_HEIGHT};
}

static void a_new_list_selects_the_first_item(void)
{
    ListView view = list_of(10);
    CHECK_EQUAL(0, view.selected);
    CHECK_EQUAL(0, view.top);
    CHECK_EQUAL(TEST_VISIBLE_ROWS, view.visible_rows);
}

static void fitting_taller_rows_keeps_the_selection_on_screen(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 2);
    Theme taller = TEST_THEME;
    taller.metrics.row_height = 8;
    view.theme = &taller;
    list_view_fit(&view);
    CHECK_EQUAL(1, view.visible_rows);
    CHECK_EQUAL(2, view.selected);
    CHECK_EQUAL(2, view.top);
}

static void fitting_shorter_rows_fills_the_screen_to_the_last_item(void)
{
    ListView view = list_of(6);
    move_times(&view, 1, 5);
    CHECK_EQUAL(3, view.top);
    Theme shorter = TEST_THEME;
    shorter.metrics.row_height = 3;
    view.theme = &shorter;
    list_view_fit(&view);
    CHECK_EQUAL(5, view.visible_rows);
    CHECK_EQUAL(5, view.selected);
    CHECK_EQUAL(1, view.top);
}

static void moving_within_the_page_keeps_the_top(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 2);
    CHECK_EQUAL(2, view.selected);
    CHECK_EQUAL(0, view.top);
}

static void moving_past_the_last_visible_row_scrolls_down(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 3);
    CHECK_EQUAL(3, view.selected);
    CHECK_EQUAL(1, view.top);
}

static void moving_above_the_first_visible_row_scrolls_up(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 5);
    move_times(&view, -1, 3);
    CHECK_EQUAL(2, view.selected);
    CHECK_EQUAL(2, view.top);
}

static void wrapping_forward_from_the_last_item_returns_to_the_top(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 9);
    list_view_move(&view, 1, true, 100);
    CHECK_EQUAL(0, view.selected);
    CHECK_EQUAL(0, view.top);
}

static void moving_past_the_end_without_wrap_stays_on_the_last_item(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 12);
    CHECK_EQUAL(9, view.selected);
    CHECK_EQUAL(7, view.top);
}

static void wrapping_back_from_the_first_item_shows_the_last_page(void)
{
    ListView view = list_of(10);
    list_view_move(&view, -1, true, 100);
    CHECK_EQUAL(9, view.selected);
    CHECK_EQUAL(7, view.top);
}

static void a_short_list_never_scrolls(void)
{
    ListView view = list_of(2);
    list_view_move(&view, -1, true, 100);
    CHECK_EQUAL(1, view.selected);
    CHECK_EQUAL(0, view.top);
}

static void an_empty_list_ignores_moves(void)
{
    ListView view = list_of(0);
    list_view_move(&view, 1, true, 100);
    list_view_move(&view, -1, true, 100);
    CHECK_EQUAL(0, view.selected);
    CHECK_EQUAL(0, view.top);
}

static void the_marquee_restarts_only_when_the_selection_changes(void)
{
    ListView view = list_of(3);
    list_view_move(&view, 1, false, 500);
    CHECK_EQUAL(500, view.selection_changed_ms);
    move_times(&view, 1, 5);
    list_view_move(&view, 1, false, 900);
    CHECK_EQUAL(100, view.selection_changed_ms);
    list_view_restart_marquee(&view, 1200);
    CHECK_EQUAL(1200, view.selection_changed_ms);
}

static void selecting_an_index_scrolls_it_into_view(void)
{
    ListView view = list_of(10);
    list_view_select(&view, 8, 300);
    CHECK_EQUAL(8, view.selected);
    CHECK_EQUAL(6, view.top);
    CHECK_EQUAL(300, view.selection_changed_ms);
    list_view_select(&view, 1, 400);
    CHECK_EQUAL(1, view.top);
}

static void selecting_past_the_end_picks_the_last_item(void)
{
    ListView view = list_of(4);
    list_view_select(&view, 9, 300);
    CHECK_EQUAL(3, view.selected);
    list_view_select(&view, -2, 300);
    CHECK_EQUAL(0, view.selected);
}

static void the_selected_row_is_highlighted(void)
{
    ListView view = list_of(10);
    move_times(&view, 1, 1);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 100);
    Rect selected = row_rect(1);
    selected.x = TEST_SCREEN_WIDTH / 2;
    CHECK(ui_test_area_has_only(&canvas, selected, TEST_THEME.colors.selection_background));
    CHECK(ui_test_area_has_only(&canvas, row_rect(0), TEST_THEME.colors.background));
    CHECK(ui_test_area_has_only(&canvas, row_rect(2), TEST_THEME.colors.background));
}

static void the_focus_is_a_lifted_fill_with_a_two_pixel_accent_bar(void)
{
    Theme theme = TEST_THEME;
    theme.colors.selection_top = 0xFFFF;
    theme.colors.accent = 0x07FF;
    theme.metrics.padding = 4;
    ListView view = list_of(10);
    view.theme = &theme;
    move_times(&view, 1, 1);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&theme), 100);
    Rect row = row_rect(1);
    CHECK(ui_test_area_has_only(&canvas, (Rect){0, row.y, 2, row.height}, theme.colors.accent));
    Color lifted = color_between(theme.colors.selection_background, 0xFFFF, 1, 10);
    CHECK_EQUAL(lifted, theme_selection_fill(&theme));
    CHECK(ui_test_area_has_only(&canvas, (Rect){2, row.y, 1, row.height}, lifted));
    Rect flat = {TEST_SCREEN_WIDTH / 2, row.y, 1, row.height};
    CHECK(ui_test_area_has_only(&canvas, flat, lifted));
}

enum {
    TALL_LIST = 100,
    BAR_X = TEST_SCREEN_WIDTH - 1 - 2,
    TRACK_TOP = 1,
    TRACK_END = TALL_LIST - 1
};

static const Rect TALL_AREA = {0, 0, TEST_SCREEN_WIDTH, TALL_LIST};
static Color tall_pixels[TEST_SCREEN_WIDTH * TALL_LIST];

static Color track_color(void)
{
    return color_between(TEST_THEME.colors.background, TEST_THEME.colors.scrollbar_thumb, 1, 3);
}

static Color thumb_color(void)
{
    return color_between(TEST_THEME.colors.scrollbar_thumb, TEST_THEME.colors.text, 1, 3);
}

static Canvas scrollbar_at(int count, int top)
{
    ListView view = list_of(count);
    view.top = top;
    Canvas canvas = canvas_make(tall_pixels, TALL_AREA);
    canvas_clear(&canvas, TEST_THEME.colors.background);
    list_view_draw_scrollbar(&view, &canvas, TALL_AREA, count - view.visible_rows);
    return canvas;
}

static int first_in_column(const Canvas *canvas, Color color)
{
    for (int y = 0; y < TALL_LIST; y++) {
        if (canvas_pixel_at(canvas, BAR_X, y) == color) {
            return y;
        }
    }
    return -1;
}

static int count_in_column(const Canvas *canvas, Color color)
{
    int count = 0;
    for (int y = 0; y < TALL_LIST; y++) {
        count += canvas_pixel_at(canvas, BAR_X, y) == color ? 1 : 0;
    }
    return count;
}

static void the_test_bar_geometry_follows_the_theme_metrics(void)
{
    const ThemeMetrics *metrics = &TEST_THEME.metrics;
    CHECK_EQUAL(TEST_SCREEN_WIDTH - metrics->scrollbar_inset - metrics->scrollbar_width, BAR_X);
    CHECK_EQUAL(metrics->scrollbar_inset, TRACK_TOP);
    CHECK_EQUAL(TALL_LIST - metrics->scrollbar_inset, TRACK_END);
}

static void the_scrollbar_track_and_thumb_sit_inside_the_inset(void)
{
    Rect content = theme_content_area(&TEST_THEME);
    ListView long_list = list_of(10);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&long_list, &canvas, content, 100);
    int inset = TEST_THEME.metrics.scrollbar_inset;
    Rect edge = {TEST_SCREEN_WIDTH - inset, content.y, inset, content.height};
    CHECK(ui_test_area_has_only(&canvas, edge, TEST_THEME.colors.background));
    Rect track_end = {BAR_X, content.y + content.height - inset - 1, 1, 1};
    CHECK(ui_test_area_has_only(&canvas, track_end, track_color()));
}

static void the_scrollbar_track_runs_the_height_of_the_list_behind_the_thumb(void)
{
    for (int top = 0; top <= 7; top += 7) {
        Canvas canvas = scrollbar_at(10, top);
        CHECK_EQUAL(TRACK_END - TRACK_TOP, count_in_column(&canvas, track_color()) +
                                               count_in_column(&canvas, thumb_color()));
        CHECK_EQUAL(TEST_THEME.colors.background, canvas_pixel_at(&canvas, BAR_X, TRACK_TOP - 1));
        CHECK_EQUAL(TEST_THEME.colors.background, canvas_pixel_at(&canvas, BAR_X, TRACK_END));
    }
}

static void a_list_at_its_top_shows_track_only_below_the_thumb(void)
{
    Canvas canvas = scrollbar_at(10, 0);
    CHECK_EQUAL(TRACK_TOP, first_in_column(&canvas, thumb_color()));
    CHECK_EQUAL(track_color(), canvas_pixel_at(&canvas, BAR_X, TRACK_END - 1));
}

static void a_list_in_its_middle_shows_track_on_both_sides_of_the_thumb(void)
{
    Canvas canvas = scrollbar_at(10, 3);
    CHECK_EQUAL(track_color(), canvas_pixel_at(&canvas, BAR_X, TRACK_TOP));
    CHECK_EQUAL(track_color(), canvas_pixel_at(&canvas, BAR_X, TRACK_END - 1));
}

static void a_list_at_its_bottom_shows_track_only_above_the_thumb(void)
{
    Canvas canvas = scrollbar_at(10, 7);
    CHECK_EQUAL(track_color(), canvas_pixel_at(&canvas, BAR_X, TRACK_TOP));
    CHECK_EQUAL(thumb_color(), canvas_pixel_at(&canvas, BAR_X, TRACK_END - 1));
}

static void the_thumb_length_is_the_share_of_rows_shown(void)
{
    Canvas canvas = scrollbar_at(10, 0);
    CHECK_EQUAL((TRACK_END - TRACK_TOP) * 3 / 10, count_in_column(&canvas, thumb_color()));
}

static void the_thumb_moves_from_the_track_top_to_its_bottom(void)
{
    Color thumb = thumb_color();
    int length = (TRACK_END - TRACK_TOP) * 3 / 10;
    Canvas canvas = scrollbar_at(10, 7);
    CHECK_EQUAL(TRACK_END - length, first_in_column(&canvas, thumb));
    canvas = scrollbar_at(10, 3);
    CHECK_EQUAL(TRACK_TOP + (TRACK_END - TRACK_TOP - length) * 3 / 7,
                first_in_column(&canvas, thumb));
}

static void a_very_long_list_keeps_a_visible_thumb(void)
{
    Canvas canvas = scrollbar_at(10000, 0);
    CHECK(count_in_column(&canvas, thumb_color()) >= 2 * TEST_THEME.metrics.scrollbar_width);
}

static void a_list_that_fits_draws_no_scrollbar(void)
{
    ListView view = list_of(10);
    list_view_fit_rows(&view, TALL_LIST / TEST_ROW_HEIGHT);
    Canvas canvas = canvas_make(tall_pixels, TALL_AREA);
    canvas_clear(&canvas, TEST_THEME.colors.background);
    list_view_draw(&view, &canvas, TALL_AREA, 100);
    Rect gutter = {BAR_X - 1, 0, TEST_SCREEN_WIDTH - BAR_X + 1, TALL_LIST};
    CHECK(!ui_test_area_has_color(&canvas, gutter, track_color()));
    CHECK(!ui_test_area_has_color(&canvas, gutter, thumb_color()));
}

static void a_row_that_opens_something_shows_a_chevron(void)
{
    ListView view = list_of(3);
    items.opens_at_one = true;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 100);
    Rect right_of_row_one = {TEST_SCREEN_WIDTH - 8, row_rect(1).y, 8, TEST_ROW_HEIGHT};
    Rect right_of_row_two = {TEST_SCREEN_WIDTH - 8, row_rect(2).y, 8, TEST_ROW_HEIGHT};
    CHECK(!ui_test_area_has_only(&canvas, right_of_row_one, TEST_THEME.colors.background));
    CHECK(ui_test_area_has_only(&canvas, right_of_row_two, TEST_THEME.colors.background));
}

static void the_scrollbar_appears_only_when_items_overflow(void)
{
    Rect content = theme_content_area(&TEST_THEME);
    int thumb_x = TEST_SCREEN_WIDTH - TEST_THEME.metrics.scrollbar_inset - 1;
    Rect right_edge = {thumb_x, content.y, 1, content.height};
    ListView long_list = list_of(10);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&long_list, &canvas, content, 100);
    CHECK(ui_test_area_has_color(&canvas, right_edge, thumb_color()));
    ListView short_list = list_of(2);
    canvas = ui_test_canvas();
    list_view_draw(&short_list, &canvas, content, 100);
    CHECK(!ui_test_area_has_color(&canvas, right_edge, thumb_color()));
}

static void a_detail_is_drawn_in_the_secondary_color_at_the_right(void)
{
    ListView view = list_of(2);
    items.detail_at_one = "B";
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 100);
    Rect right_of_row_one = {TEST_SCREEN_WIDTH / 2, row_rect(1).y, TEST_SCREEN_WIDTH / 2,
                             TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, right_of_row_one, TEST_THEME.colors.text_secondary));
}

static void a_long_detail_stops_at_its_maximum_width(void)
{
    ListView view = list_of(2);
    items.detail_at_one = "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB";
    model.detail_max_width = TEST_SCREEN_WIDTH / 3;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 100);
    Rect left_half_of_row_one = {0, row_rect(1).y, TEST_SCREEN_WIDTH / 2, TEST_ROW_HEIGHT};
    CHECK(!ui_test_area_has_color(&canvas, left_half_of_row_one, TEST_THEME.colors.text_secondary));
    Rect right_of_row_one = {TEST_SCREEN_WIDTH / 2, row_rect(1).y, TEST_SCREEN_WIDTH / 2,
                             TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, right_of_row_one, TEST_THEME.colors.text_secondary));
}

static void a_portrait_detail_leaves_the_label_its_room(void)
{
    static Theme theme;
    theme = TEST_THEME;
    theme.metrics.screen_width = TEST_SCREEN_HEIGHT;
    theme.metrics.screen_height = TEST_SCREEN_WIDTH;
    items = (FakeItems){.count = 2, .detail_at_one = "BBBBBBBBBB"};
    model = (ListModel){.context = &items,
                        .count = fake_count,
                        .label = fake_label,
                        .detail = fake_detail,
                        .opens = fake_opens};
    ListView view;
    list_view_init(&view, &model, &theme, 0);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&theme), 100);
    Rect label = {theme.metrics.padding, row_rect(1).y, 3, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, label, theme.colors.text));
    Rect detail = {theme.metrics.screen_width / 2, row_rect(1).y, theme.metrics.screen_width / 2,
                   TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, detail, theme.colors.text_secondary));
}

static void a_row_taller_than_one_line_draws_its_detail_under_the_label(void)
{
    ListView view = list_of(2);
    items.detail_at_one = "B";
    Canvas canvas = ui_test_canvas();
    Rect content = theme_content_area(&TEST_THEME);
    int height = 2 * TEST_ROW_HEIGHT;
    list_view_draw_row(&view, &canvas, 1, (Rect){0, content.y, TEST_SCREEN_WIDTH, height}, 100);
    Rect first_line = {TEST_SCREEN_WIDTH / 2, content.y, TEST_SCREEN_WIDTH / 2, TEST_ROW_HEIGHT};
    Rect under = {0, content.y + TEST_ROW_HEIGHT, TEST_SCREEN_WIDTH, TEST_ROW_HEIGHT};
    CHECK(!ui_test_area_has_color(&canvas, first_line, TEST_THEME.colors.text_secondary));
    CHECK(ui_test_area_has_color(&canvas, under, TEST_THEME.colors.text_secondary));
    Rect label = {TEST_THEME.metrics.padding, content.y, 3, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, label, TEST_THEME.colors.text));
}

static IconId fake_icon(const void *context, int index)
{
    (void)context;
    (void)index;
    return ICON_MIXTAPE;
}

static void optional_row_icons_use_the_themes_accent_ink(void)
{
    ListView view = list_of(2);
    Theme theme = TEST_THEME;
    theme.colors.accent = 0xF800;
    view.theme = &theme;
    model.icon = fake_icon;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&theme), 0);
    Rect icon = {theme.metrics.padding, row_rect(1).y, TEST_ROW_HEIGHT, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, icon, theme.colors.accent));
}

static void selected_icons_use_only_the_selected_text_ink(void)
{
    ListView view = list_of(2);
    Theme theme = TEST_THEME;
    theme.colors.accent = 0xF800;
    view.theme = &theme;
    model.icon = fake_icon;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&theme), 0);
    Rect icon = {3, row_rect(0).y, TEST_ROW_HEIGHT, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, icon, theme.colors.selection_text));
    CHECK(!ui_test_area_has_color(&canvas, icon, theme.colors.accent));
}

static void a_long_detail_cannot_paint_over_the_icon(void)
{
    ListView view = list_of(2);
    model.icon = fake_icon;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    Color before[TEST_ROW_HEIGHT * TEST_ROW_HEIGHT];
    Rect icon = {TEST_THEME.metrics.padding, row_rect(1).y, TEST_ROW_HEIGHT, TEST_ROW_HEIGHT};
    for (int y = 0; y < icon.height; y++) {
        for (int x = 0; x < icon.width; x++) {
            before[y * icon.width + x] = canvas_pixel_at(&canvas, icon.x + x, icon.y + y);
        }
    }
    items.detail_at_one = "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB";
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    for (int y = 0; y < icon.height; y++) {
        for (int x = 0; x < icon.width; x++) {
            CHECK_EQUAL(before[y * icon.width + x],
                        canvas_pixel_at(&canvas, icon.x + x, icon.y + y));
        }
    }
}

static const char *cjk_label(const void *context, int index)
{
    (void)context;
    (void)index;
    return "春夏秋冬春夏秋冬春夏秋冬春夏秋冬春夏秋冬春夏秋冬春夏秋冬";
}

static const char *long_label(const void *context, int index)
{
    (void)context;
    (void)index;
    return "ABABABABABABABABABABABABABABABABABAB";
}

static void a_marquee_cannot_scroll_text_through_the_icon(void)
{
    ListView view = list_of(2);
    model.icon = fake_icon;
    model.label = long_label;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    Color before[TEST_ROW_HEIGHT * TEST_ROW_HEIGHT];
    Rect icon = {TEST_THEME.metrics.padding, row_rect(0).y, TEST_ROW_HEIGHT, TEST_ROW_HEIGHT};
    for (int y = 0; y < icon.height; y++) {
        for (int x = 0; x < icon.width; x++) {
            before[y * icon.width + x] = canvas_pixel_at(&canvas, icon.x + x, icon.y + y);
        }
    }
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 5000);
    for (int y = 0; y < icon.height; y++) {
        for (int x = 0; x < icon.width; x++) {
            CHECK_EQUAL(before[y * icon.width + x],
                        canvas_pixel_at(&canvas, icon.x + x, icon.y + y));
        }
    }
}

static int text_mask(const Canvas *canvas, Rect row, Color ink, bool *mask)
{
    int count = 0;
    for (int y = 0; y < row.height; y++) {
        for (int x = 0; x < row.width; x++) {
            mask[y * row.width + x] = canvas_pixel_at(canvas, row.x + x, row.y + y) == ink;
            count += mask[y * row.width + x] ? 1 : 0;
        }
    }
    return count;
}

static void a_selected_label_too_long_starts_at_its_first_letter_and_fades_its_cut_edge(void)
{
    ListView view = list_of(2);
    model.label = long_label;
    Canvas canvas = ui_test_canvas();
    Rect row = {0, row_rect(0).y, TEST_SCREEN_WIDTH, TEST_ROW_HEIGHT};
    bool selected[TEST_SCREEN_WIDTH * TEST_ROW_HEIGHT];
    bool plain[TEST_SCREEN_WIDTH * TEST_ROW_HEIGHT];
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    int inked = text_mask(&canvas, row, TEST_THEME.colors.selection_text, selected);
    int edge = TEST_SCREEN_WIDTH - TEST_THEME.metrics.padding - 1;
    Rect cut = {edge, row.y, 1, row.height};
    CHECK(ui_test_area_has_only(&canvas, cut, theme_selection_fill(&TEST_THEME)));
    list_view_select(&view, 1, 0);
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    text_mask(&canvas, row, TEST_THEME.colors.text, plain);
    CHECK(inked > 0);
    for (int y = 0; y < TEST_ROW_HEIGHT; y++) {
        for (int x = 0; x < TEST_SCREEN_WIDTH / 4; x++) {
            CHECK_EQUAL(plain[y * TEST_SCREEN_WIDTH + x], selected[y * TEST_SCREEN_WIDTH + x]);
        }
    }
}

static void the_chevron_is_eight_wide_and_ten_wide_at_large_text(void)
{
    Theme theme = TEST_THEME;
    CHECK_EQUAL(8, list_view_chevron_width(&theme));
    theme.metrics.text_size = 2;
    CHECK_EQUAL(10, list_view_chevron_width(&theme));
}

static ListRowRole labelled_role(const void *context, int index)
{
    (void)context;
    return index == 0 || index == 3 ? LIST_ROW_SECTION
           : index == 2             ? LIST_ROW_NEEDS
                                    : LIST_ROW_PLAIN;
}

static ListView labelled_list(int count)
{
    ListView view = list_of(count);
    model.role = labelled_role;
    list_view_init(&view, &model, &TEST_THEME, 0);
    return view;
}

static void a_section_label_is_never_focused(void)
{
    ListView view = labelled_list(6);
    CHECK_EQUAL(1, view.selected);
    move_times(&view, 1, 2);
    CHECK_EQUAL(4, view.selected);
    move_times(&view, -1, 1);
    CHECK_EQUAL(2, view.selected);
    list_view_select(&view, 3, 0);
    CHECK_EQUAL(4, view.selected);
    list_view_select(&view, 1, 0);
    list_view_move(&view, -1, true, 0);
    CHECK_EQUAL(5, view.selected);
    list_view_move(&view, 1, true, 0);
    CHECK_EQUAL(1, view.selected);
}

static void focusing_the_first_row_under_a_label_scrolls_the_label_into_view(void)
{
    ListView view = labelled_list(10);
    list_view_select(&view, 9, 0);
    CHECK(view.top > 0);
    list_view_select(&view, 1, 0);
    CHECK_EQUAL(0, view.top);
}

static void a_section_label_is_drawn_in_the_accent_colour_without_focus(void)
{
    ListView view = labelled_list(6);
    Theme theme = TEST_THEME;
    theme.colors.accent = 0x07FF;
    view.theme = &theme;
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&theme), 0);
    Rect label = {0, row_rect(0).y, TEST_SCREEN_WIDTH, TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, label, theme.colors.accent));
    CHECK(!ui_test_area_has_color(&canvas, label, theme.colors.selection_background));
}

static void a_row_that_needs_something_is_dim_and_brightens_a_step_when_focused(void)
{
    ListView view = labelled_list(6);
    Canvas canvas = ui_test_canvas();
    Rect row = {0, row_rect(2).y, TEST_SCREEN_WIDTH, TEST_ROW_HEIGHT};
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    CHECK(ui_test_area_has_color(&canvas, row, TEST_THEME.colors.text_tertiary));
    CHECK(!ui_test_area_has_color(&canvas, row, TEST_THEME.colors.text));
    list_view_select(&view, 2, 0);
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 0);
    CHECK(ui_test_area_has_color(&canvas, row, TEST_THEME.colors.text_secondary));
    CHECK(!ui_test_area_has_color(&canvas, row, TEST_THEME.colors.selection_text));
}

static const char *one_long_label(const void *context, int index)
{
    (void)context;
    return index == 1 ? "ABAB ABAB ABAB ABAB" : "A";
}

static ListView wrapping_list(void)
{
    ListView view = list_of(3);
    model.wraps = true;
    return view;
}

static void a_list_of_rows_that_fit_keeps_single_line_rows(void)
{
    ListView view = wrapping_list();
    list_view_measure(&view, TEST_SCREEN_WIDTH);
    CHECK_EQUAL(LIST_LINES_ONE, view.lines);
    CHECK_EQUAL(TEST_ROW_HEIGHT, list_view_row_height(&view));
}

static void one_label_too_long_turns_every_row_into_a_two_line_row(void)
{
    ListView view = wrapping_list();
    model.label = one_long_label;
    list_view_measure(&view, TEST_SCREEN_WIDTH);
    CHECK_EQUAL(LIST_LINES_WRAPPED, view.lines);
    int line = font_line_height(TEST_THEME.fonts.title);
    CHECK_EQUAL(2 * (line + LIST_VIEW_DETAIL_LINE_GAP), list_view_row_height(&view));
    Canvas canvas = ui_test_canvas();
    int top = theme_content_area(&TEST_THEME).y;
    list_view_draw_row(&view, &canvas, 1,
                       (Rect){0, top, TEST_SCREEN_WIDTH, list_view_row_height(&view)}, 0);
    int first = top + (list_view_row_height(&view) - 2 * line) / 2;
    Rect upper = {0, first, TEST_SCREEN_WIDTH, line};
    Rect lower = {0, first + line, TEST_SCREEN_WIDTH, line};
    CHECK(ui_test_area_has_color(&canvas, upper, TEST_THEME.colors.text));
    CHECK(ui_test_area_has_color(&canvas, lower, TEST_THEME.colors.text));
}

static void a_value_that_does_not_fit_beside_its_label_drops_under_it(void)
{
    ListView view = wrapping_list();
    items.detail_at_one = "ABABABABABAB";
    list_view_measure(&view, TEST_SCREEN_WIDTH);
    CHECK_EQUAL(LIST_LINES_VALUE_UNDER, view.lines);
    int height = list_view_row_height(&view);
    CHECK_EQUAL(TEST_ROW_HEIGHT + font_line_height(TEST_THEME.fonts.small) +
                    LIST_VIEW_DETAIL_LINE_GAP,
                height);
    Canvas canvas = ui_test_canvas();
    int top = theme_content_area(&TEST_THEME).y;
    list_view_draw_row(&view, &canvas, 1, (Rect){0, top, TEST_SCREEN_WIDTH, height}, 0);
    Rect under = {0, top + TEST_ROW_HEIGHT, TEST_SCREEN_WIDTH, height - TEST_ROW_HEIGHT};
    CHECK(ui_test_area_has_color(&canvas, under, TEST_THEME.colors.text_secondary));
}

static const char *three_word_label(const void *context, int index)
{
    (void)context;
    return index == 1 ? "ABAB ABAB ABAB" : "A";
}

static void a_wrapped_row_given_three_lines_draws_its_third_line(void)
{
    ListView view = wrapping_list();
    model.label = three_word_label;
    const Font *font = TEST_THEME.fonts.title;
    int width = text_width(font, "ABAB") + 2 * TEST_THEME.metrics.padding;
    list_view_measure(&view, width);
    CHECK_EQUAL(LIST_LINES_WRAPPED, view.lines);
    int line = font_line_height(font);
    int height = LIST_VIEW_MAX_WRAPPED_LINES * (line + LIST_VIEW_DETAIL_LINE_GAP);
    Canvas canvas = ui_test_canvas();
    int top = theme_content_area(&TEST_THEME).y;
    list_view_draw_row(&view, &canvas, 1, (Rect){0, top, width, height}, 0);
    Rect third = {0, top + (height - 3 * line) / 2 + 2 * line, width, line};
    CHECK(ui_test_area_has_color(&canvas, third, TEST_THEME.colors.text));
}

static void a_list_that_does_not_wrap_never_grows_its_rows(void)
{
    ListView view = list_of(3);
    model.label = one_long_label;
    list_view_measure(&view, TEST_SCREEN_WIDTH);
    CHECK_EQUAL(LIST_LINES_ONE, view.lines);
}

static void a_settings_page_keeps_a_long_value_beside_its_label(void)
{
    Theme theme = TEST_THEME;
    theme.metrics.screen_width = TEST_SCREEN_HEIGHT / 2;
    ListView view = list_of(3);
    view.theme = &theme;
    model.small_detail = true;
    model.label = one_long_label;
    items.detail_at_one = "ABABABABABAB";
    list_view_measure(&view, theme.metrics.screen_width);
    CHECK_EQUAL(TEST_ROW_HEIGHT, list_view_row_height(&view));
}

static void attach_right_to_left(void)
{
    static uint8_t rtl_pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(rtl_pack, (TestPackLanguage){"ar", "RTL", NULL});
    rtl_pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(rtl_pack, size);
    CHECK(i18n_attach(rtl_pack, size));
}

static void a_right_to_left_list_lines_latin_names_up_on_the_right(void)
{
    attach_right_to_left();
    ListView view = list_of(3);
    Canvas canvas = ui_test_canvas();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 100);
    for (int index = 0; index < 3; index++) {
        Color ink = index == 0 ? TEST_THEME.colors.selection_text : TEST_THEME.colors.text;
        Rect left = {0, row_rect(index).y, TEST_SCREEN_WIDTH / 2, TEST_ROW_HEIGHT};
        Rect right = {TEST_SCREEN_WIDTH / 2, left.y, TEST_SCREEN_WIDTH / 2, TEST_ROW_HEIGHT};
        CHECK(!ui_test_area_has_color(&canvas, left, ink));
        CHECK(ui_test_area_has_color(&canvas, right, ink));
    }
    i18n_detach();
}

static void rtl_list_view_mirrors_focus_bar_icon_detail_chevron_and_scrollbar(void)
{
    attach_right_to_left();
    Theme theme = TEST_THEME;
    theme.colors.accent = 0x07FF;
    theme.metrics.padding = 4;
    ListView view = list_of(10);
    view.theme = &theme;
    model.icon = fake_icon;
    items.opens_at_one = true;
    items.detail_at_one = "B";
    move_times(&view, 1, 1);

    Canvas canvas = ui_test_canvas();
    Rect content = theme_content_area(&theme);
    list_view_draw(&view, &canvas, content, 100);

    int inset = theme.metrics.scrollbar_inset;
    int bar_w = theme.metrics.scrollbar_width;
    int gutter = bar_w + 2 * inset;
    Rect left_bar = {inset, content.y, bar_w, content.height};
    Rect right_bar = {TEST_SCREEN_WIDTH - inset - bar_w, content.y, bar_w, content.height};
    CHECK(ui_test_area_has_color(
        &canvas, left_bar, color_between(theme.colors.scrollbar_thumb, theme.colors.text, 1, 3)));
    CHECK(!ui_test_area_has_color(
        &canvas, right_bar, color_between(theme.colors.scrollbar_thumb, theme.colors.text, 1, 3)));

    Rect row1 = row_rect(1);
    Rect right_focus = {TEST_SCREEN_WIDTH - 2, row1.y, 2, row1.height};
    Rect left_edge_of_row1 = {gutter, row1.y, 2, row1.height};
    CHECK(ui_test_area_has_only(&canvas, right_focus, theme.colors.accent));
    CHECK(!ui_test_area_has_color(&canvas, left_edge_of_row1, theme.colors.accent));

    Rect row0 = row_rect(0);
    Rect right_icon_zone = {TEST_SCREEN_WIDTH / 2, row0.y, TEST_SCREEN_WIDTH / 2, row0.height};
    Rect left_icon_zone = {gutter, row0.y, TEST_SCREEN_WIDTH / 2 - gutter, row0.height};
    CHECK(ui_test_area_has_color(&canvas, right_icon_zone, theme.colors.accent));
    CHECK(!ui_test_area_has_color(&canvas, left_icon_zone, theme.colors.accent));

    Rect left_chevron = {gutter, row1.y, 12, row1.height};
    CHECK(ui_test_area_has_color(&canvas, left_chevron, theme.colors.accent));
    Rect left_of_row1 = {gutter, row1.y, TEST_SCREEN_WIDTH / 2 - gutter, row1.height};
    CHECK(ui_test_area_has_color(&canvas, left_of_row1, theme.colors.selection_text));

    ListView detail_only = list_of(2);
    detail_only.theme = &theme;
    items.detail_at_one = "B";
    canvas = ui_test_canvas();
    list_view_draw(&detail_only, &canvas, content, 100);
    Rect left_half_row1 = {0, row1.y, TEST_SCREEN_WIDTH / 2, row1.height};
    Rect right_half_row1 = {TEST_SCREEN_WIDTH / 2, row1.y, TEST_SCREEN_WIDTH / 2, row1.height};
    CHECK(ui_test_area_has_color(&canvas, left_half_row1, theme.colors.text_secondary));
    CHECK(!ui_test_area_has_color(&canvas, right_half_row1, theme.colors.text_secondary));

    Rect rtl_rows = list_view_row_area(&view, content);
    CHECK_EQUAL(content.x + bar_w + inset, rtl_rows.x);
    CHECK_EQUAL(content.width - bar_w - inset, rtl_rows.width);
    CHECK(rtl_rows.x >= left_bar.x + left_bar.width);

    i18n_detach();

    Rect ltr_rows = list_view_row_area(&view, content);
    CHECK_EQUAL(content.x, ltr_rows.x);
    CHECK_EQUAL(content.width - bar_w - inset, ltr_rows.width);
    CHECK(ltr_rows.x + ltr_rows.width <= right_bar.x);
}

static void a_selected_long_cjk_name_scrolls_in_its_row(void)
{
    ListView view = list_of(2);
    model.label = cjk_label;
    Canvas canvas = ui_test_canvas();
    marquee_watch_start();
    list_view_draw(&view, &canvas, theme_content_area(&TEST_THEME), 1400);
    Rect band = marquee_watch_band(MARQUEE_BAND_TEXT);
    CHECK_EQUAL(MARQUEE_STEP_MS, marquee_watch_wait_ms());
    CHECK(!rect_is_empty(band));
    CHECK(band.y >= row_rect(0).y && band.y + band.height <= row_rect(1).y);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_selected_long_cjk_name_scrolls_in_its_row),
        TEST_CASE(a_right_to_left_list_lines_latin_names_up_on_the_right),
        TEST_CASE(a_list_of_rows_that_fit_keeps_single_line_rows),
        TEST_CASE(one_label_too_long_turns_every_row_into_a_two_line_row),
        TEST_CASE(a_value_that_does_not_fit_beside_its_label_drops_under_it),
        TEST_CASE(a_list_that_does_not_wrap_never_grows_its_rows),
        TEST_CASE(a_settings_page_keeps_a_long_value_beside_its_label),
        TEST_CASE(a_wrapped_row_given_three_lines_draws_its_third_line),
        TEST_CASE(a_section_label_is_never_focused),
        TEST_CASE(focusing_the_first_row_under_a_label_scrolls_the_label_into_view),
        TEST_CASE(a_section_label_is_drawn_in_the_accent_colour_without_focus),
        TEST_CASE(a_row_that_needs_something_is_dim_and_brightens_a_step_when_focused),
        TEST_CASE(the_chevron_is_eight_wide_and_ten_wide_at_large_text),
        TEST_CASE(a_new_list_selects_the_first_item),
        TEST_CASE(optional_row_icons_use_the_themes_accent_ink),
        TEST_CASE(selected_icons_use_only_the_selected_text_ink),
        TEST_CASE(a_long_detail_cannot_paint_over_the_icon),
        TEST_CASE(a_row_taller_than_one_line_draws_its_detail_under_the_label),
        TEST_CASE(a_marquee_cannot_scroll_text_through_the_icon),
        TEST_CASE(a_selected_label_too_long_starts_at_its_first_letter_and_fades_its_cut_edge),
        TEST_CASE(fitting_taller_rows_keeps_the_selection_on_screen),
        TEST_CASE(fitting_shorter_rows_fills_the_screen_to_the_last_item),
        TEST_CASE(moving_within_the_page_keeps_the_top),
        TEST_CASE(moving_past_the_last_visible_row_scrolls_down),
        TEST_CASE(moving_above_the_first_visible_row_scrolls_up),
        TEST_CASE(wrapping_forward_from_the_last_item_returns_to_the_top),
        TEST_CASE(moving_past_the_end_without_wrap_stays_on_the_last_item),
        TEST_CASE(wrapping_back_from_the_first_item_shows_the_last_page),
        TEST_CASE(a_short_list_never_scrolls),
        TEST_CASE(an_empty_list_ignores_moves),
        TEST_CASE(the_marquee_restarts_only_when_the_selection_changes),
        TEST_CASE(selecting_an_index_scrolls_it_into_view),
        TEST_CASE(selecting_past_the_end_picks_the_last_item),
        TEST_CASE(the_selected_row_is_highlighted),
        TEST_CASE(the_scrollbar_appears_only_when_items_overflow),
        TEST_CASE(the_focus_is_a_lifted_fill_with_a_two_pixel_accent_bar),
        TEST_CASE(the_test_bar_geometry_follows_the_theme_metrics),
        TEST_CASE(the_scrollbar_track_and_thumb_sit_inside_the_inset),
        TEST_CASE(the_scrollbar_track_runs_the_height_of_the_list_behind_the_thumb),
        TEST_CASE(a_list_at_its_top_shows_track_only_below_the_thumb),
        TEST_CASE(a_list_in_its_middle_shows_track_on_both_sides_of_the_thumb),
        TEST_CASE(a_list_at_its_bottom_shows_track_only_above_the_thumb),
        TEST_CASE(the_thumb_length_is_the_share_of_rows_shown),
        TEST_CASE(the_thumb_moves_from_the_track_top_to_its_bottom),
        TEST_CASE(a_very_long_list_keeps_a_visible_thumb),
        TEST_CASE(a_list_that_fits_draws_no_scrollbar),
        TEST_CASE(a_row_that_opens_something_shows_a_chevron),
        TEST_CASE(a_detail_is_drawn_in_the_secondary_color_at_the_right),
        TEST_CASE(a_long_detail_stops_at_its_maximum_width),
        TEST_CASE(a_portrait_detail_leaves_the_label_its_room),
        TEST_CASE(rtl_list_view_mirrors_focus_bar_icon_detail_chevron_and_scrollbar),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
