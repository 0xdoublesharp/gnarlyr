#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "equalizer_presets.h"
#include "equalizer_ui.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "hal/storage.h"
#include "screen_snapshot.h"
#include "screens/equalizer_browser.h"
#include "screens/equalizer_plot.h"
#include "ui/screen_stack.h"

static bool real_equalizer_response_make(EqualizerResponse *response,
                                         const SettingsEqualizerCurve *curve);
#define equalizer_response_make static real_equalizer_response_make
#include "equalizer_response.c"
#undef equalizer_response_make

static int response_make_calls;

bool equalizer_response_make(EqualizerResponse *response, const SettingsEqualizerCurve *curve)
{
    response_make_calls++;
    return real_equalizer_response_make(response, curve);
}

static Settings settings;
static EqualizerPresets presets;
static EqualizerBrowser browser;
static SettingsEqualizerCurve audition;
static int previews;
static int commits;
static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
static Theme theme;

static int current(const void *context)
{
    (void)context;
    return (int)settings.equalizer;
}

static void preview(void *context, const SettingsEqualizerCurve *curve)
{
    (void)context;
    audition = *curve;
    previews++;
}

static void choose(void *context, int option)
{
    (void)context;
    if (option < EQUALIZER_PRESET_COUNT) {
        settings.equalizer = (EqualizerPreset)option;
    } else if (equalizer_presets_load(&presets, option, settings.equalizer_gains)) {
        settings.equalizer = EQUALIZER_CUSTOM;
    }
    commits++;
}

static void reset(void)
{
    fake_hal_reset();
    fake_hal_clear_eq_files();
    i18n_detach();
    settings = settings_defaults();
    settings.equalizer = EQUALIZER_POP;
    theme = BOARD_THEME;
    previews = 0;
    commits = 0;
}

static void open_browser(void)
{
    equalizer_presets_scan(&presets);
    equalizer_browser_init(&browser,
                           (EqualizerBrowserConfig){.choice = {.title = i18n_text(STR_EQUALIZER),
                                                               .options = presets.options,
                                                               .option_count = presets.option_count,
                                                               .current = current,
                                                               .choose = choose,
                                                               .theme = &theme},
                                                    .settings = &settings,
                                                    .presets = &presets,
                                                    .preview = preview});
}

static void highlight(int option)
{
    list_view_select(&browser.choice.list, option, 1000);
    browser.choice.screen.update(&browser, 1000);
}

static void check_curve(SettingsEqualizerCurve expected)
{
    CHECK_EQUAL(expected.pre_gain, audition.pre_gain);
    CHECK_EQUAL(expected.band_count, audition.band_count);
    for (int band = 0; band < expected.band_count; band++) {
        CHECK_EQUAL(expected.band_hz[band], audition.band_hz[band]);
        CHECK_EQUAL(expected.gain_half_db[band], audition.gain_half_db[band]);
    }
}

static void highlighting_a_preset_auditions_without_committing_and_back_restores(void)
{
    reset();
    SettingsEqualizerCurve committed = settings_equalizer_curve(&settings);
    open_browser();
    CHECK_EQUAL(0, previews);
    CHECK(!browser.previewing);
    CHECK(browser.choice.screen.header_status == NULL);
    highlight(EQUALIZER_BASS);
    CHECK(strcmp(browser.choice.screen.header_status, "Preview · Bass") == 0);
    CHECK(browser.valid);
    CHECK(browser.previewing);
    CHECK(audition.preview);
    CHECK_EQUAL(EQUALIZER_POP, settings.equalizer);
    CHECK_EQUAL(0, commits);
    Settings bass = settings;
    bass.equalizer = EQUALIZER_BASS;
    check_curve(settings_equalizer_curve(&bass));
    ScreenAction action = browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS}, 1000);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK(!browser.previewing);
    CHECK(!audition.preview);
    check_curve(committed);
}

static void confirming_a_previewed_preset_commits_without_reverting_first(void)
{
    reset();
    open_browser();
    highlight(EQUALIZER_BASS);
    int before = previews;
    ScreenAction action = browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 1000);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK_EQUAL(before, previews);
    CHECK_EQUAL(1, commits);
    CHECK_EQUAL(EQUALIZER_BASS, settings.equalizer);
    CHECK(!browser.previewing);
}

static void response_and_audition_are_cached_between_selection_changes(void)
{
    reset();
    open_browser();
    highlight(EQUALIZER_JAZZ);
    int before = previews;
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    for (int frame = 0; frame < 3; frame++) {
        browser.choice.screen.update(&browser, (uint32_t)frame);
        browser.choice.screen.draw(&browser, &canvas);
    }
    CHECK_EQUAL(before, previews);
    CHECK_EQUAL(0, commits);
}

static void saved_and_file_curves_preview_without_mutating_custom_settings(void)
{
    reset();
    EqualizerSlots slots = {0};
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {6};
    uint8_t bytes[EQUALIZER_SLOTS_FILE_SIZE];
    equalizer_slots_put(&slots, 2, gains);
    equalizer_slots_encode(&slots, bytes);
    CHECK(hal_internal_file_write(EQUALIZER_SLOTS_PATH, bytes, sizeof bytes));
    fake_hal_add_eq_file("warm.txt", "GraphicEQ: 20 2; 20000 2\n");
    open_browser();
    highlight(EQUALIZER_PRESET_COUNT);
    CHECK(browser.valid);
    CHECK_EQUAL(1, audition.band_count);
    CHECK_EQUAL(6, audition.gain_half_db[0]);
    highlight(EQUALIZER_PRESET_COUNT + 1);
    CHECK(browser.valid);
    CHECK_EQUAL(SETTINGS_EQUALIZER_BANDS, audition.band_count);
    CHECK_EQUAL(4, audition.gain_half_db[0]);
    CHECK_EQUAL(EQUALIZER_POP, settings.equalizer);
    CHECK_EQUAL(0, settings.equalizer_gains[0]);
    CHECK_EQUAL(0, commits);
}

static void an_invalid_file_restores_the_committed_sound_and_cannot_be_applied(void)
{
    reset();
    fake_hal_add_eq_file("broken.txt", "no curve\n");
    SettingsEqualizerCurve committed = settings_equalizer_curve(&settings);
    open_browser();
    highlight(EQUALIZER_BASS);
    highlight(EQUALIZER_PRESET_COUNT);
    CHECK(!browser.valid);
    check_curve(committed);
    browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 1000);
    CHECK_EQUAL(0, commits);
    CHECK_EQUAL(EQUALIZER_POP, settings.equalizer);
}

static void file_errors_and_parametric_files_are_distinguished(void)
{
    static const char PATH[] = "/EQ/curve.txt";
    reset();
    fake_hal_add_eq_file("curve.txt", "GraphicEQ: 20 2; 20000 2\n");
    equalizer_presets_scan(&presets);
    fake_hal_fail_file_opens(PATH);
    CHECK(!equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT, &settings));

    reset();
    fake_hal_add_eq_file("curve.txt", "GraphicEQ: 20 2; 20000 2\n");
    equalizer_presets_scan(&presets);
    fake_hal_fail_file_reads(PATH);
    CHECK(!equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT, &settings));

    reset();
    fake_hal_add_eq_file("curve.txt", "Preamp: -2 dB\nFilter 1: ON PK Fc 1000 Hz Gain 2 dB Q 1\n");
    equalizer_presets_scan(&presets);
    CHECK(equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT, &settings));
    CHECK_EQUAL(EQUALIZER_PARAMETRIC, settings.equalizer);
    CHECK_EQUAL(1, settings.parametric.count);

    reset();
    fake_hal_add_eq_file("curve.txt", "Filter 1: ON PK Fc 1000 Hz Gain 2 dB Q\n");
    equalizer_presets_scan(&presets);
    CHECK(!equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT, &settings));
}

static void combined_storage_lists_internal_eq_files_and_lets_card_files_shadow_them(void)
{
    reset();
    fake_hal_add_eq_file("Shared.txt", "GraphicEQ: 20 4; 20000 4\n");
    fake_hal_add_internal_eq_file("shared.txt", "GraphicEQ: 20 -4; 20000 -4\n");
    fake_hal_add_internal_eq_file("internal.txt", "GraphicEQ: 20 2; 20000 2\n");

    equalizer_presets_scan(&presets);
    CHECK_EQUAL(1, presets.file_count);
    CHECK(strcmp(presets.files[0], "Shared.txt") == 0);

    fake_hal_set_combined(true);
    equalizer_presets_scan(&presets);
    CHECK_EQUAL(2, presets.file_count);
    CHECK(strcmp(presets.files[0], "Shared.txt") == 0);
    CHECK(strcmp(presets.files[1], "internal.txt") == 0);
    CHECK_EQUAL(0, presets.internal_files & 1u);
    CHECK_EQUAL(2u, presets.internal_files & 2u);

    Settings chosen = settings_defaults();
    CHECK(equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT, &chosen));
    CHECK_EQUAL(EQUALIZER_CUSTOM, chosen.equalizer);
    CHECK_EQUAL(8, chosen.equalizer_gains[0]);

    chosen = settings_defaults();
    CHECK(equalizer_presets_choose(&presets, EQUALIZER_PRESET_COUNT + 1, &chosen));
    CHECK_EQUAL(EQUALIZER_CUSTOM, chosen.equalizer);
    CHECK_EQUAL(4, chosen.equalizer_gains[0]);
}

static void invalid_options_and_failed_slot_writes_change_nothing(void)
{
    reset();
    equalizer_presets_scan(&presets);
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {0};
    CHECK(!equalizer_presets_load(&presets, -1, gains));
    CHECK(!equalizer_presets_load(&presets, presets.option_count + 1, gains));
    fake_hal_fail_file_writes(EQUALIZER_SLOTS_PATH);
    CHECK(!equalizer_presets_save_slot(&presets, 0, gains));
}

static void a_transient_slot_read_failure_refuses_to_overwrite_existing_presets(void)
{
    reset();
    int8_t first[SETTINGS_EQUALIZER_BANDS] = {4, 2, 0, -2, -4, 3, 1, -1, -3, 5};
    int8_t second[SETTINGS_EQUALIZER_BANDS] = {-6, -4, -2, 0, 2, 4, 6, 4, 2, 0};
    CHECK(equalizer_presets_save_slot(&presets, 1, first));
    fake_hal_fail_internal_reads(EQUALIZER_SLOTS_PATH);
    CHECK(!equalizer_presets_save_slot(&presets, 2, second));
    fake_hal_fail_internal_reads(NULL);
    presets = (EqualizerPresets){0};
    equalizer_presets_read_slots(&presets);
    CHECK(equalizer_presets_slot_used(&presets, 1));
    CHECK(!equalizer_presets_slot_used(&presets, 2));
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        CHECK_EQUAL(first[band], presets.slots.gains[1][band]);
    }
}

static void a_reload_rebuilds_the_names_count_and_selection_without_auditioning(void)
{
    reset();
    fake_hal_add_eq_file("warm.txt", "GraphicEQ: 20 2; 20000 2\n");
    fake_hal_add_eq_file("cool.txt", "GraphicEQ: 20 -2; 20000 -2\n");
    fake_hal_add_eq_file("flat.txt", "GraphicEQ: 20 0; 20000 0\n");
    open_browser();
    int last = equalizer_presets_new_option(&presets) - 1;
    highlight(last);
    int before = previews;
    fake_hal_clear_eq_files();
    presets = (EqualizerPresets){0};
    equalizer_presets_scan(&presets);
    equalizer_browser_refit(&browser);
    int count = browser.choice.model.count(&browser.choice);
    CHECK_EQUAL(presets.option_count, count);
    CHECK(count <= last);
    CHECK(browser.choice.list.selected < count);
    for (int option = 0; option < count; option++) {
        CHECK(browser.choice.model.label(&browser.choice, option) != NULL);
    }
    CHECK_EQUAL(before, previews);
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    browser.choice.screen.draw(&browser, &canvas);
    browser.choice.screen.update(&browser, 2000);
    CHECK(browser.valid);
    CHECK_EQUAL(0, commits);
}

static bool scroll_thumb_drawn(const Canvas *canvas, Rect area)
{
    int x =
        area.x + area.width - theme.metrics.scrollbar_inset - theme.metrics.scrollbar_width / 2 - 1;
    for (int y = area.y; y < area.y + area.height; y++) {
        if (canvas_pixel_at(canvas, x, y) ==
            color_between(theme.colors.scrollbar_thumb, theme.colors.text, 1, 3)) {
            return true;
        }
    }
    return false;
}

static void the_list_stays_in_its_area_keeps_focus_and_shows_the_scroll_bar(void)
{
    for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
        reset();
        fake_hal_add_eq_file("warm.txt", "GraphicEQ: 20 2; 20000 2\n");
        fake_hal_add_eq_file("bright.txt", "GraphicEQ: 20 -2; 20000 4\n");
        default_theme_set_text_size(&theme, (TextSize)(layout % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(layout / TEXT_SIZE_COUNT));
        open_browser();
        browser.choice.screen.enter(&browser, 1000);
        Rect area = equalizer_plot_layout(&theme, (FooterHints){0}, true).list;
        const ListView *list = &browser.choice.list;
        int count = browser.choice.model.count(&browser.choice);
        for (int step = 0; step <= count; step++) {
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            browser.choice.screen.draw(&browser, &canvas);
            CHECK(list->visible_rows > 0 && list->visible_rows < count);
            CHECK(list->visible_rows * list_view_row_height(list) <= area.height);
            CHECK(list->top <= list->selected);
            CHECK(list->selected < list->top + list->visible_rows);
            CHECK(scroll_thumb_drawn(&canvas, area));
            if (step == 0) {
                screen_snapshot_write(&canvas, "eq-browser", layout);
            }
            browser.choice.screen.handle_key(
                &browser, (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, 1000);
        }
    }
}

static EqualizerUi ui;
static SettingsStore store;
static Player player;
static Toast toast;
static Screen root_screen;

static void noop_draw(void *context, Canvas *canvas)
{
    (void)context;
    (void)canvas;
}

static void init_equalizer_ui(EqualizerPreset preset, int8_t custom_gain)
{
    reset();
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_internal_file_reserve(PARAMETRIC_STORE_PATH, 4096));
    store = (SettingsStore){.settings = settings_defaults()};
    store.settings.equalizer = preset;
    store.settings.equalizer_gains[0] = custom_gain;
    player = (Player){0};
    toast = (Toast){0};
    root_screen = (Screen){.title = i18n_text(STR_SETTINGS), .draw = noop_draw};
    equalizer_ui_init(&ui, &store, &player, &toast, &theme);
}

static void check_response_matches(const EqualizerResponse *actual,
                                   const SettingsEqualizerCurve *curve)
{
    EqualizerResponse expected;
    CHECK(real_equalizer_response_make(&expected, curve));
    CHECK(actual != NULL);
    if (actual == NULL) {
        return;
    }
    CHECK_EQUAL(expected.preamp_tenth_db, actual->preamp_tenth_db);
    CHECK_EQUAL(expected.range_tenth_db, actual->range_tenth_db);
    CHECK(memcmp(expected.gain_tenth_db, actual->gain_tenth_db, sizeof expected.gain_tenth_db) ==
          0);
}

static void draw_slide_frames(ScreenStack *stack, Screen *leaving, int frames)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    Screen *top = screen_stack_top(stack);
    for (int frame = 0; frame < frames; frame++) {
        if (top->update != NULL) {
            top->update(top->context, (uint32_t)(1000 + frame * 30));
        }
        leaving->draw(leaving->context, &canvas);
        top->draw(top->context, &canvas);
    }
}

static void first_browser_entry_reclaims_the_plot_buffer_from_custom(void)
{
    init_equalizer_ui(EQUALIZER_POP, 12);
    CHECK(equalizer_plot_current(&ui.graphic));
    ScreenStack stack;
    screen_stack_init(&stack, &root_screen, 0);
    CHECK(screen_stack_apply(&stack, screen_action_push(&ui.browser.choice.screen), 100));
    Screen *top = screen_stack_top(&stack);
    top->update(top->context, 100);
    SettingsEqualizerCurve pop = settings_equalizer_curve(&store.settings);
    CHECK(equalizer_plot_current(&ui.browser));
    check_response_matches(ui.browser.response, &pop);
    int calls_after = response_make_calls;
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    top->draw(top->context, &canvas);
    top->update(top->context, 130);
    top->draw(top->context, &canvas);
    CHECK_EQUAL(calls_after, response_make_calls);
}

static void pop_screen(ScreenStack *stack, Screen *screen, uint32_t now_ms)
{
    ScreenAction pop = screen->handle_key(
        screen->context, (KeyEvent){.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS}, now_ms);
    CHECK_EQUAL(SCREEN_ACTION_POP, pop.type);
    CHECK(screen_stack_apply(stack, pop, now_ms));
}

static bool area_has_color(const Canvas *canvas, Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (canvas_pixel_at(canvas, x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void check_browser_plot_drawn(bool expected)
{
    EqualizerPlotLayout layout = equalizer_plot_layout(&theme, (FooterHints){0}, true);
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    ui.browser.choice.screen.draw(&ui.browser, &canvas);
    CHECK_EQUAL(expected, area_has_color(&canvas, layout.plot, theme.colors.accent));
    CHECK_EQUAL(expected, area_has_color(&canvas, layout.preamp, theme.colors.text));
}

static void check_screen_plot(Screen *screen, Rect plot, bool expected)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    screen->draw(screen->context, &canvas);
    CHECK_EQUAL(expected, area_has_color(&canvas, plot, theme.colors.accent));
}

static void push_and_pop_slide_frames_do_not_rebuild_graphic_curve_each_frame(void)
{
    init_equalizer_ui(EQUALIZER_CUSTOM, 8);
    ScreenStack stack;
    screen_stack_init(&stack, &root_screen, 0);
    Screen *browser_screen = &ui.browser.choice.screen;
    Screen *graphic_screen = &ui.graphic.screen;
    CHECK(screen_stack_apply(&stack, screen_action_push(browser_screen), 100));
    browser_screen->update(browser_screen->context, 100);
    response_make_calls = 0;
    CHECK(screen_stack_apply(&stack, screen_action_push(graphic_screen), 200));
    draw_slide_frames(&stack, browser_screen, 8);
    CHECK_EQUAL(1, response_make_calls);
    response_make_calls = 0;
    pop_screen(&stack, graphic_screen, 500);
    draw_slide_frames(&stack, graphic_screen, 8);
    CHECK_EQUAL(1, response_make_calls);
}

static void push_and_pop_slide_frames_do_not_rebuild_parametric_curve_each_frame(void)
{
    init_equalizer_ui(EQUALIZER_OFF, 0);
    ScreenStack stack;
    screen_stack_init(&stack, &root_screen, 0);
    Screen *browser_screen = &ui.browser.choice.screen;
    Screen *peq_screen = &ui.parametric.screen;
    CHECK(screen_stack_apply(&stack, screen_action_push(browser_screen), 100));
    list_view_select(&ui.browser.choice.list, equalizer_presets_new_option(ui.presets), 150);
    browser_screen->update(browser_screen->context, 150);
    response_make_calls = 0;
    CHECK(screen_stack_apply(&stack, screen_action_push(peq_screen), 200));
    draw_slide_frames(&stack, browser_screen, 8);
    CHECK_EQUAL(1, response_make_calls);
    response_make_calls = 0;
    pop_screen(&stack, peq_screen, 500);
    draw_slide_frames(&stack, peq_screen, 8);
    CHECK_EQUAL(2, response_make_calls);
}

static void leaving_browser_skips_plot_after_new_peq_claims_shared_buffer(void)
{
    init_equalizer_ui(EQUALIZER_POP, 0);
    ScreenStack stack;
    screen_stack_init(&stack, &root_screen, 0);
    Screen *browser_screen = &ui.browser.choice.screen;
    CHECK(screen_stack_apply(&stack, screen_action_push(browser_screen), 100));
    list_view_select(&ui.browser.choice.list, equalizer_presets_new_option(ui.presets), 150);
    browser_screen->update(browser_screen->context, 150);
    ScreenAction open = browser_screen->handle_key(
        browser_screen->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 200);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, open.type);
    CHECK(open.target == &ui.parametric.screen);
    CHECK(screen_stack_apply(&stack, open, 200));
    CHECK(!equalizer_plot_current(&ui.browser));
    check_browser_plot_drawn(false);
    browser_screen->update(browser_screen->context, 300);
    CHECK(equalizer_plot_current(&ui.browser));
    check_browser_plot_drawn(true);
}

static void leaving_editors_skip_plot_after_browser_reclaims_shared_buffer(void)
{
    init_equalizer_ui(EQUALIZER_CUSTOM, 8);
    EqualizerPlotLayout graphic =
        equalizer_plot_layout(&theme, parametric_screen_hints(&theme, EDITOR_HINTS_BROWSE), false);
    ui.graphic.screen.enter(&ui.graphic, 100);
    ui.browser.choice.screen.update(&ui.browser, 200);
    check_screen_plot(&ui.graphic.screen, graphic.plot, false);
    ui.graphic.screen.update(&ui.graphic, 250);
    check_screen_plot(&ui.graphic.screen, graphic.plot, true);
    ui.parametric.screen.enter(&ui.parametric, 300);
    EqualizerPlotLayout peq = parametric_screen_layout(&ui.parametric);
    ui.browser.choice.screen.update(&ui.browser, 400);
    check_screen_plot(&ui.parametric.screen, peq.plot, false);
    ui.parametric.screen.update(&ui.parametric, 450);
    check_screen_plot(&ui.parametric.screen, peq.plot, true);
}

static void replace_slide_from_browser_to_editor_does_not_rebuild_each_frame(void)
{
    init_equalizer_ui(EQUALIZER_CUSTOM, 8);
    ScreenStack stack;
    screen_stack_init(&stack, &root_screen, 0);
    Screen *browser_screen = &ui.browser.choice.screen;
    CHECK(screen_stack_apply(&stack, screen_action_push(browser_screen), 100));
    browser_screen->update(browser_screen->context, 100);
    response_make_calls = 0;
    ScreenAction open = browser_screen->handle_key(
        browser_screen->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 200);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, open.type);
    CHECK(open.target == &ui.graphic.screen);
    CHECK(screen_stack_apply(&stack, open, 200));
    draw_slide_frames(&stack, browser_screen, 8);
    CHECK_EQUAL(1, response_make_calls);
}

static void check_editor_reload(Screen *screen, EqualizerResponse **response,
                                const SettingsEqualizerCurve *curve)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    equalizer_ui_reload(&ui);
    CHECK(*response == NULL);
    screen->draw(screen->context, &canvas);
    CHECK(equalizer_plot_current(screen->context));
    check_response_matches(*response, curve);
    equalizer_ui_reload(&ui);
    CHECK(*response == NULL);
    CHECK(screen->update != NULL);
    screen->update(screen->context, 400);
    CHECK(equalizer_plot_current(screen->context));
    check_response_matches(*response, curve);
}

static void editors_recover_their_curve_after_module_reload_in_draw_and_update(void)
{
    init_equalizer_ui(EQUALIZER_CUSTOM, 6);
    ui.graphic.screen.enter(&ui.graphic, 100);
    SettingsEqualizerCurve custom = settings_equalizer_curve(&store.settings);
    check_editor_reload(&ui.graphic.screen, &ui.graphic.response, &custom);
    store.settings.equalizer = EQUALIZER_PARAMETRIC;
    store.settings.parametric =
        (ParametricEq){.count = 1, .filters = {{1000, 71, 60, PARAMETRIC_PEAK, true}}};
    SettingsEqualizerCurve peq = settings_equalizer_curve(&store.settings);
    ui.parametric.screen.enter(&ui.parametric, 300);
    check_editor_reload(&ui.parametric.screen, &ui.parametric.response, &peq);
}

static void the_chart_takes_the_room_of_the_repeated_name(void)
{
    for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
        Theme sized = BOARD_THEME;
        default_theme_set_text_size(&sized, (TextSize)(layout % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&sized, (Orientation)(layout / TEXT_SIZE_COUNT));
        EqualizerPlotLayout shared = equalizer_plot_layout(&sized, (FooterHints){0}, true);
        Rect plot = equalizer_browser_plot_area(&sized);
        int pad = sized.metrics.padding;
        int above = theme_is_portrait(&sized) ? shared.list.y + shared.list.height : shared.list.y;
        CHECK(plot.y >= above);
        CHECK(plot.y - above <= pad);
        CHECK_EQUAL(shared.plot.y + shared.plot.height, plot.y + plot.height);
    }
}

static void hold_play(void)
{
    browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 1000);
    browser.choice.screen.update(&browser, 1000);
}

static bool header_is(const char *text)
{
    const char *shown = browser.choice.screen.header_status;
    return shown != NULL && strcmp(shown, text) == 0;
}

static void holding_play_compares_the_highlighted_curve_with_the_one_in_use(void)
{
    reset();
    SettingsEqualizerCurve committed = settings_equalizer_curve(&settings);
    open_browser();
    highlight(EQUALIZER_BASS);
    SettingsEqualizerCurve bass = audition;
    hold_play();
    CHECK(header_is("A \xC2\xB7 Pop"));
    check_curve(committed);
    CHECK(audition.preview);
    hold_play();
    CHECK(header_is("B \xC2\xB7 Bass"));
    check_curve(bass);
    hold_play();
    highlight(EQUALIZER_JAZZ);
    CHECK(header_is("Preview \xC2\xB7 Jazz"));
    CHECK_EQUAL(0, commits);
    hold_play();
    browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS}, 1000);
    CHECK(!audition.preview);
    check_curve(committed);
}

static void the_curve_in_use_compares_with_off_and_play_keeps_the_highlighted_one(void)
{
    reset();
    open_browser();
    hold_play();
    CHECK(header_is("A \xC2\xB7 Off"));
    CHECK_EQUAL(0, audition.band_count);
    hold_play();
    CHECK(header_is("B \xC2\xB7 Pop"));
    highlight(EQUALIZER_BASS);
    hold_play();
    browser.choice.screen.handle_key(
        &browser, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 1000);
    CHECK_EQUAL(1, commits);
    CHECK_EQUAL(EQUALIZER_BASS, settings.equalizer);
}

static void a_browser_preview_ended_elsewhere_clears_the_side_shown(void)
{
    reset();
    open_browser();
    hold_play();
    browser.previewing = false;
    browser.choice.screen.update(&browser, 1100);
    CHECK(browser.choice.screen.header_status == NULL);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(highlighting_a_preset_auditions_without_committing_and_back_restores),
        TEST_CASE(confirming_a_previewed_preset_commits_without_reverting_first),
        TEST_CASE(response_and_audition_are_cached_between_selection_changes),
        TEST_CASE(saved_and_file_curves_preview_without_mutating_custom_settings),
        TEST_CASE(an_invalid_file_restores_the_committed_sound_and_cannot_be_applied),
        TEST_CASE(file_errors_and_parametric_files_are_distinguished),
        TEST_CASE(combined_storage_lists_internal_eq_files_and_lets_card_files_shadow_them),
        TEST_CASE(invalid_options_and_failed_slot_writes_change_nothing),
        TEST_CASE(a_transient_slot_read_failure_refuses_to_overwrite_existing_presets),
        TEST_CASE(a_reload_rebuilds_the_names_count_and_selection_without_auditioning),
        TEST_CASE(the_list_stays_in_its_area_keeps_focus_and_shows_the_scroll_bar),
        TEST_CASE(first_browser_entry_reclaims_the_plot_buffer_from_custom),
        TEST_CASE(push_and_pop_slide_frames_do_not_rebuild_graphic_curve_each_frame),
        TEST_CASE(push_and_pop_slide_frames_do_not_rebuild_parametric_curve_each_frame),
        TEST_CASE(leaving_browser_skips_plot_after_new_peq_claims_shared_buffer),
        TEST_CASE(leaving_editors_skip_plot_after_browser_reclaims_shared_buffer),
        TEST_CASE(replace_slide_from_browser_to_editor_does_not_rebuild_each_frame),
        TEST_CASE(editors_recover_their_curve_after_module_reload_in_draw_and_update),
        TEST_CASE(the_chart_takes_the_room_of_the_repeated_name),
        TEST_CASE(hold_play),
        TEST_CASE(holding_play_compares_the_highlighted_curve_with_the_one_in_use),
        TEST_CASE(the_curve_in_use_compares_with_off_and_play_keeps_the_highlighted_one),
        TEST_CASE(a_browser_preview_ended_elsewhere_clears_the_side_shown),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
