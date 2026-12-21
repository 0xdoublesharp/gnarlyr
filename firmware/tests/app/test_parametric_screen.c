#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "screen_snapshot.h"
#include "screens/equalizer_plot.h"
#include "screens/parametric_screen.h"
#include "text_spy.h"
#include "ui/label.h"

#include <string.h>

static Settings settings;
static ParametricScreen editor;
static int committed;
static int previewed;
static int saved_slot;
static bool reject;
static Color pixels[480 * 222];

static bool commit(void *context, const ParametricEq *eq, int slot)
{
    (void)context;
    if (reject) {
        return false;
    }
    settings.parametric = *eq;
    settings.equalizer = EQUALIZER_PARAMETRIC;
    committed++;
    saved_slot = slot;
    return true;
}

static void preview(void *context, const SettingsEqualizerCurve *curve)
{
    (void)context;
    CHECK(curve->is_parametric || curve->band_count == 0);
    previewed++;
}

static void key(Key key)
{
    editor.screen.handle_key(&editor, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS}, 1000);
}

static void start(void)
{
    settings = settings_defaults();
    committed = 0;
    previewed = 0;
    saved_slot = -1;
    reject = false;
    parametric_screen_init(&editor, (ParametricScreenConfig){.settings = &settings,
                                                             .commit = commit,
                                                             .preview = preview,
                                                             .theme = &BOARD_THEME});
}

static void add_edit_cancel_keep_and_remove_work_with_buttons(void)
{
    start();
    key(KEY_PLAY);
    CHECK_EQUAL(1, settings.parametric.count);
    CHECK_EQUAL(1, committed);
    CHECK_EQUAL(0, editor.filter);
    CHECK(!editor.model.opens(&editor, 0));
    key(KEY_BACK);
    CHECK(editor.model.opens(&editor, 0));
    CHECK(!editor.model.opens(&editor, 2));
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_VOLUME_UP);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(1, editor.working.filters[0].gain);
    CHECK_EQUAL(0, settings.parametric.filters[0].gain);
    CHECK(editor.previewing);
    key(KEY_BACK);
    CHECK_EQUAL(0, editor.working.filters[0].gain);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(1, settings.parametric.filters[0].gain);
    CHECK_EQUAL(2, committed);
    key(KEY_VOLUME_UP);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(0, settings.parametric.count);
    CHECK_EQUAL(-1, editor.filter);
}

static void the_requested_preamp_stops_at_zero_db(void)
{
    start();
    CHECK_EQUAL(0, editor.working.preamp);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK(editor.adjusting);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(0, editor.working.preamp);
    key(KEY_VOLUME_DOWN);
    CHECK_EQUAL(-1, editor.working.preamp);
}

static void failed_publication_keeps_the_saved_curve_and_slot_selection_works(void)
{
    start();
    reject = true;
    key(KEY_PLAY);
    CHECK_EQUAL(0, settings.parametric.count);
    CHECK_EQUAL(0, committed);
    reject = false;
    key(KEY_VOLUME_UP);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(1, saved_slot);
}

static void every_native_layout_draws_the_editor_and_graph(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start();
            Theme theme = BOARD_THEME;
            default_theme_set_orientation(&theme, (Orientation)orientation);
            default_theme_set_text_size(&theme, (TextSize)size);
            editor.config.theme = &theme;
            editor.list.theme = &theme;
            key(KEY_PLAY);
            CHECK(editor.screen.draw != NULL);
            CHECK_EQUAL(1, editor.working.count);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            editor.screen.draw(&editor, &canvas);
            CHECK(editor.list.visible_rows > 0);
            CHECK(canvas_pixel_at(&canvas, 0, 0) != 0);
        }
    }
}

static bool scroll_thumb_drawn(const Canvas *canvas, const Theme *theme, Rect area)
{
    int x = area.x + area.width - theme->metrics.scrollbar_inset -
            theme->metrics.scrollbar_width / 2 - 1;
    for (int y = area.y; y < area.y + area.height; y++) {
        if (canvas_pixel_at(canvas, x, y) ==
            color_between(theme->colors.scrollbar_thumb, theme->colors.text, 1, 3)) {
            return true;
        }
    }
    return false;
}

static void the_rows_stay_in_their_area_keep_focus_and_show_the_scroll_bar(void)
{
    for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
        start();
        Theme theme = BOARD_THEME;
        default_theme_set_orientation(&theme, (Orientation)(layout / TEXT_SIZE_COUNT));
        default_theme_set_text_size(&theme, (TextSize)(layout % TEXT_SIZE_COUNT));
        settings.parametric =
            (ParametricEq){.count = 8,
                           .filters = {{105, 70, -23, PARAMETRIC_LOW_SHELF, true},
                                       {250, 70, 10, PARAMETRIC_PEAK, true},
                                       {500, 70, 10, PARAMETRIC_PEAK, true},
                                       {1000, 140, 62, PARAMETRIC_PEAK, true},
                                       {2000, 70, -10, PARAMETRIC_PEAK, true},
                                       {4000, 70, 10, PARAMETRIC_PEAK, true},
                                       {6000, 70, 10, PARAMETRIC_PEAK, true},
                                       {8000, 70, -10, PARAMETRIC_HIGH_SHELF, true}}};
        ParametricScreenConfig config = editor.config;
        config.theme = &theme;
        parametric_screen_init(&editor, config);
        editor.screen.enter(&editor, 0);
        int count = editor.model.count(&editor);
        for (int step = 0; step <= count; step++) {
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            editor.screen.draw(&editor, &canvas);
            Rect area = parametric_screen_layout(&editor).list;
            CHECK(editor.list.visible_rows > 0 && editor.list.visible_rows < count);
            CHECK(editor.list.visible_rows * list_view_row_height(&editor.list) <= area.height);
            CHECK(editor.list.top <= editor.list.selected);
            CHECK(editor.list.selected < editor.list.top + editor.list.visible_rows);
            CHECK(scroll_thumb_drawn(&canvas, &theme, area));
            if (step == 0) {
                screen_snapshot_write(&canvas, "eq-parametric", layout);
            }
            key(KEY_VOLUME_UP);
        }
    }
}

static void adjusting_keeps_the_full_preamp_caption_visible_in_every_layout(void)
{
    static Color expected_pixels[480 * 222];
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start();
            Theme theme = BOARD_THEME;
            default_theme_set_orientation(&theme, (Orientation)orientation);
            default_theme_set_text_size(&theme, (TextSize)size);
            settings.parametric =
                (ParametricEq){.count = 2,
                               .preamp = -62,
                               .filters = {{105, 70, -23, PARAMETRIC_LOW_SHELF, true},
                                           {1000, 140, 62, PARAMETRIC_PEAK, true}}};
            ParametricScreenConfig config = editor.config;
            config.theme = &theme;
            parametric_screen_init(&editor, config);
            key(KEY_PLAY);
            key(KEY_VOLUME_UP);
            key(KEY_VOLUME_UP);
            key(KEY_VOLUME_UP);
            key(KEY_PLAY);
            EqualizerPlotLayout layout = parametric_screen_layout(&editor);
            CHECK(layout.preamp.y + layout.preamp.height <= layout.hint.y);
            Canvas actual = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            for (int y = 0; y < theme.metrics.screen_height; y += 23) {
                int height =
                    theme.metrics.screen_height - y < 23 ? theme.metrics.screen_height - y : 23;
                Canvas strip = canvas_make(pixels + y * theme.metrics.screen_width,
                                           (Rect){0, y, theme.metrics.screen_width, height});
                editor.screen.draw(&editor, &strip);
            }
            Canvas expected = canvas_make(expected_pixels, actual.bounds);
            canvas_clear(&expected, theme.colors.background);
            equalizer_plot_caption(&expected, &theme, layout.preamp, editor.response);
            for (int y = layout.preamp.y; y < layout.preamp.y + layout.preamp.height; y++) {
                for (int x = layout.preamp.x; x < layout.preamp.x + layout.preamp.width; x++) {
                    CHECK_EQUAL(canvas_pixel_at(&expected, x, y), canvas_pixel_at(&actual, x, y));
                }
            }
        }
    }
}

static bool shape_commit(void *context, const ParametricEq *eq, const SoundShaping *shape, int slot)
{
    CHECK(shape->active);
    return commit(context, eq, slot);
}

static void shaping_previews_cancels_saves_resets_and_refuses_an_overfull_stack(void)
{
    start();
    ParametricBank bank = {0};
    bank.used = 1;
    bank.slots[0].count = 10;
    for (int index = 0; index < 10; index++) {
        bank.slots[0].filters[index] = (ParametricFilter){1000, 70, -10, PARAMETRIC_PEAK, true};
    }
    editor.config.bank = &bank;
    editor.config.shape_commit = shape_commit;
    editor.shaping_requested = true;
    editor.screen.enter(&editor, 0);
    CHECK(editor.shaping_mode);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(1, editor.shaping.positions[0]);
    CHECK_EQUAL(0, committed);
    CHECK_EQUAL(1, previewed);
    key(KEY_BACK);
    CHECK_EQUAL(0, editor.shaping.positions[0]);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(1, committed);
    CHECK_EQUAL(1, settings.parametric.count);
    for (int index = 0; index < 7; index++) {
        key(KEY_VOLUME_UP);
    }
    key(KEY_PLAY);
    CHECK_EQUAL(0, settings.parametric.count);
    CHECK_EQUAL(0, editor.shaping.positions[0]);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(1, saved_slot);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    CHECK_EQUAL(10, settings.parametric.count);
    CHECK_EQUAL(10, editor.shaping.base_count);
    for (int index = 0; index < 9; index++) {
        key(KEY_VOLUME_DOWN);
    }
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(0, editor.shaping.positions[0]);
    CHECK_EQUAL(STR_SHAPE_LIMIT, editor.notice);
    CHECK_EQUAL(10, settings.parametric.count);
}

static void shaping_sliders_and_preamp_fit_both_themes_in_all_native_layouts(void)
{
    for (int appearance = 0; appearance < 2; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                start();
                Theme theme = BOARD_THEME;
                default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
                default_theme_set_orientation(&theme, (Orientation)orientation);
                default_theme_set_text_size(&theme, (TextSize)size);
                editor.config.theme = &theme;
                editor.list.theme = &theme;
                editor.shaping_requested = true;
                editor.screen.enter(&editor, 0);
                key(KEY_PLAY);
                key(orientation == 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
                Canvas canvas = canvas_make(
                    pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
                editor.screen.draw(&editor, &canvas);
                CHECK(editor.list.visible_rows > 0);
                CHECK(editor.response->range_tenth_db >= 100);
                EqualizerPlotLayout layout = parametric_screen_layout(&editor);
                Rect graph = sound_shaping_screen_slider(&editor, &canvas, layout.plot);
                CHECK(graph.height >= 2 * font_line_height(theme.fonts.small));
                CHECK(graph.y + graph.height <= layout.preamp.y);
                screen_snapshot_write(&canvas, "eq-shaping-adjust",
                                      appearance * 100 + orientation * 10 + size);
            }
        }
    }
}

static void rejected_base_choices_remain_uncommitted_and_do_not_block_later_slots(void)
{
    start();
    ParametricBank bank = {.used = 3};
    bank.slots[0].count = 10;
    bank.slots[1].count = 1;
    for (int index = 0; index < 10; index++) {
        bank.slots[0].filters[index] = (ParametricFilter){1000, 70, -10, PARAMETRIC_PEAK, true};
    }
    bank.slots[1].filters[0] = bank.slots[0].filters[0];
    editor.config.bank = &bank;
    editor.config.shape_commit = shape_commit;
    editor.shaping_requested = true;
    editor.screen.enter(&editor, 0);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    key(KEY_PLAY);
    for (int index = 0; index < 9; index++) {
        key(KEY_VOLUME_UP);
    }
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(STR_SHAPE_LIMIT, editor.notice);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(1, editor.base_slot);
    CHECK_EQUAL(2, editor.working.count);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(STR_SHAPE_BASE_INVALID, editor.notice);
    int before = committed;
    key(KEY_MENU);
    key(KEY_PLAY);
    CHECK_EQUAL(before, committed);
    CHECK(editor.adjusting);
    key(KEY_BACK);
    CHECK_EQUAL(1, editor.working.count);
}

static void a_slot_saved_from_sound_shaping_is_refused_as_the_base(void)
{
    start();
    ParametricBank bank = {.used = 3};
    bank.slots[0].count = 1;
    bank.slots[1].count = 1;
    bank.slots[0].filters[0] = (ParametricFilter){1000, 70, -10, PARAMETRIC_PEAK, true};
    bank.slots[1].filters[0] = bank.slots[0].filters[0];
    bank.shaping[2] = (SoundShaping){.positions = {2}, .base_count = 0, .active = true};
    editor.config.bank = &bank;
    editor.config.shape_commit = shape_commit;
    editor.shaping_requested = true;
    editor.screen.enter(&editor, 0);
    for (int index = 0; index < 9; index++) {
        key(KEY_VOLUME_UP);
    }
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(0, editor.base_slot);
    CHECK_EQUAL(STRING_COUNT, editor.notice);
    ParametricEq kept = editor.working;
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(STR_SHAPE_BASE_INVALID, editor.notice);
    CHECK(parametric_same(&kept, &editor.working));
    int before = committed;
    key(KEY_PLAY);
    CHECK_EQUAL(before, committed);
}

static bool apart(Rect first, Rect second)
{
    return first.x + first.width <= second.x || second.x + second.width <= first.x ||
           first.y + first.height <= second.y || second.y + second.height <= first.y;
}

static bool on_screen(Rect area, const Theme *theme)
{
    return area.x >= 0 && area.y >= 0 && area.width > 0 && area.height > 0 &&
           area.x + area.width <= theme->metrics.screen_width &&
           area.y + area.height <= theme->metrics.screen_height;
}

static void check_landscape_editor_areas(EqualizerPlotLayout layout, const Theme *theme)
{
    bool bar = !apart(layout.preamp, layout.hint);
    CHECK_EQUAL(theme->metrics.header_height, layout.list.y);
    CHECK_EQUAL(layout.hint.y, layout.list.y + layout.list.height);
    CHECK(on_screen(layout.plot, theme) && on_screen(layout.preamp, theme));
    CHECK(apart(layout.list, layout.plot) && apart(layout.list, layout.preamp));
    CHECK(apart(layout.primary, layout.plot) && apart(layout.plot, layout.preamp));
    CHECK(apart(layout.plot, layout.hint));
    CHECK(!bar || layout.preamp.y + layout.preamp.height <= layout.hint.y + layout.hint.height);
    CHECK(text_width(theme->fonts.small, "Preamp -12.0 dB") <= layout.preamp.width);
    if (layout.reference.width > 0) {
        CHECK(on_screen(layout.reference, theme));
        CHECK(apart(layout.plot, layout.reference) && apart(layout.preamp, layout.reference));
        CHECK(apart(layout.reference, layout.hint));
    }
}

static void open_landscape_editor(Theme *theme, bool shaping, bool adjusting)
{
    start();
    settings.parametric = (ParametricEq){
        .count = 1, .preamp = -62, .filters = {{1000, 140, 62, PARAMETRIC_PEAK, true}}};
    ParametricScreenConfig config = editor.config;
    config.theme = theme;
    parametric_screen_init(&editor, config);
    editor.shaping_requested = shaping;
    editor.screen.enter(&editor, 0);
    for (int row = 0; adjusting && !shaping && row < editor.working.count + 1; row++) {
        key(KEY_VOLUME_UP);
    }
    if (adjusting) {
        key(KEY_PLAY);
    }
    editor.screen.update(&editor, 0);
    CHECK_EQUAL(adjusting, editor.adjusting);
    CHECK_EQUAL(shaping, editor.shaping_mode);
}

static void check_caption_drawn(const Theme *theme, EqualizerPlotLayout layout,
                                const Canvas *actual)
{
    static Color expected_pixels[480 * 222];
    Canvas expected = canvas_make(expected_pixels, actual->bounds);
    bool bar = !apart(layout.preamp, layout.hint);
    canvas_clear(&expected, bar ? theme->colors.header_background : theme->colors.background);
    equalizer_plot_caption(&expected, theme, layout.preamp, editor.response);
    for (int y = layout.preamp.y; y < layout.preamp.y + layout.preamp.height; y++) {
        for (int x = layout.preamp.x; x < layout.preamp.x + layout.preamp.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&expected, x, y), canvas_pixel_at(actual, x, y));
        }
    }
}

static int times_drawn(const char *text)
{
    int count = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        if (strstr(text_spy_entry(index)->shown, text) != NULL) {
            count++;
        }
    }
    return count;
}

static void the_highlighted_row_is_named_once_in_every_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start();
            Theme theme = BOARD_THEME;
            default_theme_set_orientation(&theme, (Orientation)orientation);
            default_theme_set_text_size(&theme, (TextSize)size);
            editor.config.theme = &theme;
            editor.list.theme = &theme;
            key(KEY_PLAY);
            key(KEY_BACK);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            for (int depth = 0; depth < 2; depth++) {
                const char *name = editor.model.label(&editor, editor.list.selected);
                text_spy_reset();
                editor.screen.draw(&editor, &canvas);
                CHECK(name[0] != 0);
                CHECK_EQUAL(1, times_drawn(name));
                key(KEY_PLAY);
            }
        }
    }
}

static void open_shaping(Theme *theme, int layout)
{
    start();
    default_theme_set_orientation(theme, (Orientation)(layout / TEXT_SIZE_COUNT));
    default_theme_set_text_size(theme, (TextSize)(layout % TEXT_SIZE_COUNT));
    editor.config.theme = theme;
    editor.list.theme = theme;
    editor.shaping_requested = true;
    editor.screen.enter(&editor, 0);
    editor.screen.update(&editor, 0);
}

static void sound_shaping_names_the_highlighted_row_once_in_every_layout(void)
{
    for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
        Theme theme = BOARD_THEME;
        open_shaping(&theme, layout);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        const char *name = editor.model.label(&editor, editor.list.selected);
        text_spy_reset();
        editor.screen.draw(&editor, &canvas);
        CHECK(editor.shaping_mode && name[0] != 0);
        CHECK_EQUAL(1, times_drawn(name));
        screen_snapshot_write(&canvas, "eq-shaping-value", layout);
    }
}

static void open_low_shelf(Theme *theme, TextSize size)
{
    start();
    default_theme_set_text_size(theme, size);
    settings.parametric =
        (ParametricEq){.count = 1, .filters = {{105, 70, -23, PARAMETRIC_LOW_SHELF, true}}};
    editor.config.theme = theme;
    editor.list.theme = theme;
    editor.screen.enter(&editor, 0);
    editor.screen.update(&editor, 0);
}

static void the_landscape_value_wraps_whenever_the_graph_keeps_room(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        open_low_shelf(&theme, (TextSize)size);
        int small = font_line_height(theme.fonts.small);
        EqualizerPlotLayout layout = parametric_screen_layout(&editor);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        text_spy_reset();
        editor.screen.draw(&editor, &canvas);
        CHECK_EQUAL(1, times_drawn("0.70"));
        CHECK(layout.plot.height >= 3 * small);
        CHECK(layout.primary.y + layout.primary.height <= layout.plot.y);
        screen_snapshot_write(&canvas, "eq-peq-value", size);
    }
}

static void landscape_editors_keep_list_graph_captions_and_hints_apart(void)
{
    for (int variant = 0; variant < 4 * TEXT_SIZE_COUNT; variant++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        open_landscape_editor(&theme, variant / TEXT_SIZE_COUNT % 2 != 0,
                              variant / TEXT_SIZE_COUNT / 2 != 0);
        EqualizerPlotLayout layout = parametric_screen_layout(&editor);
        check_landscape_editor_areas(layout, &theme);
        Canvas actual = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        editor.screen.draw(&editor, &actual);
        screen_snapshot_write(&actual, editor.shaping_mode ? "eq-shaping" : "eq-peq", variant);
        check_caption_drawn(&theme, layout, &actual);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(shaping_sliders_and_preamp_fit_both_themes_in_all_native_layouts),
        TEST_CASE(rejected_base_choices_remain_uncommitted_and_do_not_block_later_slots),
        TEST_CASE(a_slot_saved_from_sound_shaping_is_refused_as_the_base),
        TEST_CASE(shaping_previews_cancels_saves_resets_and_refuses_an_overfull_stack),
        TEST_CASE(add_edit_cancel_keep_and_remove_work_with_buttons),
        TEST_CASE(failed_publication_keeps_the_saved_curve_and_slot_selection_works),
        TEST_CASE(every_native_layout_draws_the_editor_and_graph),
        TEST_CASE(the_highlighted_row_is_named_once_in_every_layout),
        TEST_CASE(sound_shaping_names_the_highlighted_row_once_in_every_layout),
        TEST_CASE(the_landscape_value_wraps_whenever_the_graph_keeps_room),
        TEST_CASE(adjusting_keeps_the_full_preamp_caption_visible_in_every_layout),
        TEST_CASE(the_requested_preamp_stops_at_zero_db),
        TEST_CASE(landscape_editors_keep_list_graph_captions_and_hints_apart),
        TEST_CASE(the_rows_stay_in_their_area_keep_focus_and_show_the_scroll_bar),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
