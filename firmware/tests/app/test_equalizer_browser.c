#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "equalizer_presets.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "hal/storage.h"
#include "screen_snapshot.h"
#include "screens/equalizer_browser.h"
#include "screens/equalizer_plot.h"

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
    highlight(EQUALIZER_BASS);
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
        if (canvas_pixel_at(canvas, x, y) == theme.colors.scrollbar_thumb) {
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

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(highlighting_a_preset_auditions_without_committing_and_back_restores),
        TEST_CASE(confirming_a_previewed_preset_commits_without_reverting_first),
        TEST_CASE(response_and_audition_are_cached_between_selection_changes),
        TEST_CASE(saved_and_file_curves_preview_without_mutating_custom_settings),
        TEST_CASE(an_invalid_file_restores_the_committed_sound_and_cannot_be_applied),
        TEST_CASE(file_errors_and_parametric_files_are_distinguished),
        TEST_CASE(invalid_options_and_failed_slot_writes_change_nothing),
        TEST_CASE(a_transient_slot_read_failure_refuses_to_overwrite_existing_presets),
        TEST_CASE(a_reload_rebuilds_the_names_count_and_selection_without_auditioning),
        TEST_CASE(the_list_stays_in_its_area_keeps_focus_and_shows_the_scroll_bar),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
