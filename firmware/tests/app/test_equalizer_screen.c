#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "screen_snapshot.h"
#include "screens/equalizer_plot.h"
#include "screens/equalizer_screen.h"
#include "screens/parametric_screen.h"
#include "ui/footer_hints.h"
#include "ui/label.h"

enum {
    TALL_DISPLAY = BOARD_DISPLAY_WIDTH * 3 <= BOARD_DISPLAY_HEIGHT * 4
};

static Settings settings;
static EqualizerScreen equalizer;
static int changed;
static int finished;
static int previewed;
static SettingsEqualizerCurve audition;
static EqualizerCompare sides;
static int slots_saved;

static void apply(void *context, bool done)
{
    (void)context;
    changed++;
    finished += done ? 1 : 0;
}

static void preview(void *context, const SettingsEqualizerCurve *curve)
{
    (void)context;
    previewed++;
    audition = *curve;
}

static bool unused(const void *context, int slot)
{
    (void)context;
    (void)slot;
    return false;
}

static void save_slot(void *context, int slot)
{
    (void)context;
    (void)slot;
    slots_saved++;
}

static void hold_play(void)
{
    equalizer.screen.handle_key(
        &equalizer, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 1000);
}

static bool header_is(const char *text)
{
    const char *shown = equalizer.screen.header_status;
    return shown != NULL && strcmp(shown, text) == 0;
}

static void key(Key key)
{
    equalizer.screen.handle_key(&equalizer, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS},
                                1000);
}

static void start_with_gain(int gain)
{
    settings = settings_defaults();
    settings.equalizer = EQUALIZER_CUSTOM;
    settings.equalizer_gains[0] = (int8_t)gain;
    changed = 0;
    finished = 0;
    previewed = 0;
    equalizer_screen_init(&equalizer, (EqualizerScreenConfig){.settings = &settings,
                                                              .changed = apply,
                                                              .preview = preview,
                                                              .slot_used = unused,
                                                              .save_slot = save_slot,
                                                              .compare = &sides,
                                                              .theme = &BOARD_THEME});
    equalizer.screen.enter(&equalizer, 0);
}

static void browsing_bands_does_not_change_the_sound(void)
{
    start_with_gain(0);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(1, equalizer.list.selected);
    CHECK_EQUAL(0, changed);
    CHECK(!equalizer.adjusting);
}

static void adjustment_keeps_half_decibel_precision_and_play_confirms(void)
{
    start_with_gain(0);
    key(KEY_PLAY);
    CHECK(equalizer.adjusting);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(1, equalizer.working.equalizer_gains[0]);
    CHECK_EQUAL(0, settings.equalizer_gains[0]);
    CHECK_EQUAL(1, previewed);
    CHECK_EQUAL(0, changed);
    key(KEY_PLAY);
    CHECK(!equalizer.adjusting);
    CHECK_EQUAL(1, settings.equalizer_gains[0]);
    CHECK_EQUAL(1, finished);
}

static void back_cancels_the_current_band_adjustment(void)
{
    start_with_gain(-3);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(-2, equalizer.working.equalizer_gains[0]);
    CHECK_EQUAL(-3, settings.equalizer_gains[0]);
    key(KEY_BACK);
    CHECK(!equalizer.adjusting);
    CHECK_EQUAL(-3, settings.equalizer_gains[0]);
    CHECK_EQUAL(-3, equalizer.working.equalizer_gains[0]);
    CHECK_EQUAL(-3, audition.gain_half_db[0]);
    CHECK_EQUAL(0, finished);
}

static void check_same_pixels(const Canvas *expected, const Canvas *actual, Rect area)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(expected, x, y), canvas_pixel_at(actual, x, y));
        }
    }
}

static void check_area(Rect area, const Theme *theme)
{
    CHECK(area.x >= 0);
    CHECK(area.y >= 0);
    CHECK(area.width > 0);
    CHECK(area.height > 0);
    CHECK(area.x + area.width <= theme->metrics.screen_width);
    CHECK(area.y + area.height <= theme->metrics.screen_height);
}

static bool apart(Rect first, Rect second)
{
    return first.x + first.width <= second.x || second.x + second.width <= first.x ||
           first.y + first.height <= second.y || second.y + second.height <= first.y;
}

static bool inside(Rect inner, Rect outer)
{
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.x + inner.width <= outer.x + outer.width &&
           inner.y + inner.height <= outer.y + outer.height;
}

static void check_preamp_beside_hints(EqualizerPlotLayout layout, const Theme *theme,
                                      FooterHints hints)
{
    if (!inside(layout.preamp, layout.hint)) {
        CHECK(apart(layout.preamp, layout.hint));
        return;
    }
    int free = theme->metrics.screen_width - layout.preamp.x - layout.preamp.width -
               2 * theme->metrics.padding;
    CHECK_EQUAL(1, footer_hints_lines(theme, hints, free));
}

static void check_captions(EqualizerPlotLayout layout, const Theme *theme, FooterHints hints)
{
    TextStyle figures = {theme->fonts.small, theme->colors.text, true};
    check_area(layout.preamp, theme);
    CHECK(apart(layout.plot, layout.preamp));
    CHECK(apart(layout.plot, layout.hint));
    CHECK(text_style_width(figures, "Preamp -12.0 dB") <= layout.preamp.width);
    check_preamp_beside_hints(layout, theme, hints);
    if (layout.reference.width == 0) {
        CHECK_EQUAL(layout.reference.y, layout.preamp.y);
        return;
    }
    check_area(layout.reference, theme);
    CHECK(apart(layout.plot, layout.reference));
    CHECK(apart(layout.preamp, layout.reference));
    CHECK(apart(layout.reference, layout.hint));
    CHECK(text_style_width(figures, i18n_text(STR_EQ_REFERENCE)) <= layout.reference.width);
}

static void curves_controls_and_hints_fit_all_six_native_layouts(void)
{
    static const FooterHint BROWSE[] = {{FOOTER_KEY_VOL, STR_HINT_CHOOSE},
                                        {FOOTER_KEY_PLAY, STR_HINT_ADJUST}};
    static const FooterHint GAIN[] = {{FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                      {FOOTER_KEY_PLAY, STR_HINT_KEEP}};
    static const FooterHint SLOT[] = {{FOOTER_KEY_VOL, STR_HINT_CHOOSE},
                                      {FOOTER_KEY_PLAY, STR_HINT_SAVE}};
    const FooterHints hints[] = {{.items = BROWSE, .count = 2, .align = FOOTER_ALIGN_END},
                                 {.items = GAIN, .count = 2, .align = FOOTER_ALIGN_END},
                                 {.items = SLOT, .count = 2, .align = FOOTER_ALIGN_END},
                                 {.items = NULL, .count = 0, .align = FOOTER_ALIGN_END}};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            for (int index = 0; index < 4; index++) {
                EqualizerPlotLayout layout =
                    equalizer_plot_layout(&theme, hints[index], index == 3);
                check_area(layout.primary, &theme);
                check_area(layout.plot, &theme);
                check_captions(layout, &theme, hints[index]);
                CHECK(index == 3 || layout.hint.height > 0);
                CHECK(index != 3 || layout.hint.height == 0);
                CHECK(layout.plot.height >= 2 * font_line_height(theme.fonts.small));
                CHECK(layout.plot.y + layout.plot.height <= layout.preamp.y);
                CHECK(layout.hint.y >= layout.reference.y + layout.reference.height);
                CHECK_EQUAL(footer_hints_height(&theme, hints[index]), layout.hint.height);
                CHECK(layout.hint.y + layout.hint.height <= theme.metrics.screen_height);
                if (index == 3) {
                    check_area(layout.list, &theme);
                    CHECK(layout.list.height >= theme.metrics.row_height);
                } else {
                    check_area(layout.secondary, &theme);
                }
            }
        }
    }
}

static void zero_gain_reads_0_db_and_other_gains_keep_a_sign_and_tenths(void)
{
    char text[24];
    equalizer_plot_gain(text, sizeof text, 0);
    CHECK(strcmp("0 dB", text) == 0);
    equalizer_plot_gain(text, sizeof text, -5);
    CHECK(strcmp("-0.5 dB", text) == 0);
    equalizer_plot_gain(text, sizeof text, 120);
    CHECK(strcmp("+12.0 dB", text) == 0);
}

static void a_narrow_preamp_box_falls_back_to_the_gain_without_truncating(void)
{
    static Color actual_pixels[240 * 32];
    static Color expected_pixels[240 * 32];
    Theme theme = BOARD_THEME;
    TextStyle figures = {theme.fonts.small, theme.colors.text, true};
    int height = font_line_height(theme.fonts.small);
    EqualizerResponse response = {.preamp_tenth_db = -120};
    Rect narrow = {0, 0, text_style_width(figures, "Preamp -12.0 dB") - 4, height};
    CHECK(narrow.width >= text_style_width(figures, "-12.0 dB"));
    Canvas actual = canvas_make(actual_pixels, narrow);
    Canvas expected = canvas_make(expected_pixels, narrow);
    canvas_clear(&actual, theme.colors.background);
    canvas_clear(&expected, theme.colors.background);
    equalizer_plot_caption(&actual, &theme, narrow, &response);
    label_draw(&expected, figures, (Label){narrow, "-12.0 dB"});
    for (int y = 0; y < narrow.height; y++) {
        for (int x = 0; x < narrow.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&expected, x, y), canvas_pixel_at(&actual, x, y));
        }
    }
    Rect wide = {0, 0, text_style_width(figures, "Preamp -12.0 dB") + 8, height};
    actual = canvas_make(actual_pixels, wide);
    expected = canvas_make(expected_pixels, wide);
    canvas_clear(&actual, theme.colors.background);
    canvas_clear(&expected, theme.colors.background);
    equalizer_plot_caption(&actual, &theme, wide, &response);
    label_draw(&expected, figures, (Label){wide, "Preamp -12.0 dB"});
    for (int y = 0; y < wide.height; y++) {
        for (int x = 0; x < wide.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&expected, x, y), canvas_pixel_at(&actual, x, y));
        }
    }
}

static void check_landscape_list(EqualizerPlotLayout layout, const Theme *theme, int size,
                                 int hints)
{
    int header = theme->metrics.header_height;
    int rows =
        (theme->metrics.screen_height - header - layout.hint.height) / theme->metrics.row_height;
    CHECK_EQUAL(theme_content_area(theme).y, layout.list.y);
    CHECK_EQUAL(layout.hint.y, layout.list.y + layout.list.height);
    CHECK_EQUAL(rows, layout.list.height / theme->metrics.row_height);
    CHECK(rows >= 4);
    CHECK(BOARD_COMPACT_DISPLAY || size != TEXT_SIZE_MEDIUM || rows == 6 - hints);
    CHECK(layout.list.x + layout.list.width <= layout.plot.x);
}

static void landscape_lists_run_from_the_header_to_the_hints_beside_the_chart(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)size);
        const FooterHints hints[] = {{.items = NULL, .count = 0, .align = FOOTER_ALIGN_END},
                                     parametric_screen_hints(&theme, EDITOR_HINTS_BROWSE)};
        for (int index = 0; index < 2; index++) {
            EqualizerPlotLayout layout = equalizer_plot_layout(&theme, hints[index], true);
            check_landscape_list(layout, &theme, size, index);
            check_captions(layout, &theme, hints[index]);
            CHECK(layout.reference.width > 0);
            if (index == 0 || TALL_DISPLAY) {
                CHECK(layout.preamp.x >= layout.plot.x);
                CHECK(layout.plot.y + layout.plot.height <= layout.preamp.y);
                CHECK(layout.preamp.y + layout.preamp.height <= layout.reference.y);
            } else {
                CHECK(inside(layout.preamp, layout.hint));
            }
        }
    }
}

static void starting_an_adjustment_moves_the_landscape_chart_only_as_far_as_the_hints_grow(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)size);
        const FooterHints browse = parametric_screen_hints(&theme, EDITOR_HINTS_BROWSE);
        const FooterHints edit = parametric_screen_hints(&theme, EDITOR_HINTS_CHANGE);
        for (int browser = 0; browser < 2; browser++) {
            EqualizerPlotLayout browsing = equalizer_plot_layout(&theme, browse, browser != 0);
            EqualizerPlotLayout editing = equalizer_plot_layout(&theme, edit, browser != 0);
            int growth = editing.hint.height - browsing.hint.height;
            CHECK(BOARD_COMPACT_DISPLAY == (growth > 0));
            CHECK_EQUAL(browsing.plot.y, editing.plot.y);
            CHECK_EQUAL(browsing.plot.height - growth, editing.plot.height);
            CHECK_EQUAL(browsing.list.height - growth, editing.list.height);
        }
    }
}

static void check_caption_drawn(const Theme *theme, EqualizerPlotLayout layout,
                                const Canvas *actual)
{
    static Color expected_pixels[480 * 222];
    Canvas expected = canvas_make(expected_pixels, actual->bounds);
    bool bar = inside(layout.preamp, layout.hint);
    canvas_clear(&expected, bar ? theme->colors.header_background : theme->colors.background);
    equalizer_plot_caption(&expected, theme, layout.preamp, equalizer.response);
    check_same_pixels(&expected, actual, layout.preamp);
}

static FooterHints open_landscape_graphic(Theme *theme, bool adjusting)
{
    start_with_gain(-3);
    equalizer.config.theme = theme;
    equalizer.list.theme = theme;
    if (adjusting) {
        key(KEY_PLAY);
    }
    equalizer.screen.update(&equalizer, 0);
    return parametric_screen_hints(theme, adjusting ? EDITOR_HINTS_CHANGE : EDITOR_HINTS_BROWSE);
}

static void the_landscape_preamp_caption_stays_drawn_while_browsing_and_adjusting(void)
{
    static Color pixels[480 * 222];
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        bool adjusting = variant >= TEXT_SIZE_COUNT;
        FooterHints hints = open_landscape_graphic(&theme, adjusting);
        EqualizerPlotLayout layout = equalizer_plot_layout(&theme, hints, false);
        check_captions(layout, &theme, hints);
        CHECK_EQUAL(!TALL_DISPLAY && !adjusting, inside(layout.preamp, layout.hint));
        Canvas actual = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        equalizer.screen.draw(&equalizer, &actual);
        screen_snapshot_write(&actual, "eq-graphic", variant);
        check_caption_drawn(&theme, layout, &actual);
    }
}

static void hiding_hints_reclaims_the_equalizer_footer_and_keeps_preamp_above_reference(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = BOARD_THEME;
        default_theme_set_orientation(&theme, (Orientation)orientation);
        const FooterHints hints = parametric_screen_hints(&theme, EDITOR_HINTS_BROWSE);
        EqualizerPlotLayout shown = equalizer_plot_layout(&theme, hints, false);
        theme.hide_hints = true;
        EqualizerPlotLayout hidden = equalizer_plot_layout(&theme, hints, false);
        CHECK(shown.hint.height > 0);
        CHECK_EQUAL(0, hidden.hint.height);
        CHECK(hidden.plot.height > shown.plot.height);
        CHECK(hidden.preamp.y + hidden.preamp.height <= hidden.reference.y);
    }
}

static void holding_play_switches_between_the_edit_and_the_curve_before_it(void)
{
    start_with_gain(-3);
    key(KEY_PLAY);
    key(KEY_VOLUME_UP);
    CHECK_EQUAL(-2, audition.gain_half_db[0]);
    hold_play();
    CHECK(header_is("A \xC2\xB7 Before"));
    CHECK_EQUAL(-3, audition.gain_half_db[0]);
    CHECK(audition.preview);
    hold_play();
    CHECK(header_is("B \xC2\xB7 Edited"));
    CHECK_EQUAL(-2, audition.gain_half_db[0]);
    hold_play();
    key(KEY_VOLUME_UP);
    CHECK(header_is("B \xC2\xB7 Edited"));
    CHECK_EQUAL(-1, audition.gain_half_db[0]);
    hold_play();
    key(KEY_PLAY);
    CHECK_EQUAL(-1, settings.equalizer_gains[0]);
    CHECK_EQUAL(1, finished);
    CHECK(equalizer.screen.header_status == NULL);
}

static void an_unchanged_custom_curve_compares_with_off_and_back_restores_it(void)
{
    start_with_gain(-3);
    hold_play();
    CHECK(header_is("A \xC2\xB7 Off"));
    CHECK_EQUAL(0, audition.band_count);
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN, audition.pre_gain);
    key(KEY_BACK);
    CHECK_EQUAL(-3, audition.gain_half_db[0]);
    CHECK(!audition.preview);
    CHECK_EQUAL(0, finished);
}

static void saving_a_slot_while_comparing_brings_the_kept_curve_back(void)
{
    start_with_gain(-3);
    hold_play();
    key(KEY_VOLUME_DOWN);
    CHECK_EQUAL(SETTINGS_EQUALIZER_BANDS, equalizer.list.selected);
    key(KEY_PLAY);
    int before = slots_saved;
    key(KEY_PLAY);
    CHECK_EQUAL(before + 1, slots_saved);
    CHECK_EQUAL(-3, audition.gain_half_db[0]);
    CHECK(!audition.preview);
    CHECK(equalizer.screen.header_status == NULL);
}

int main(void)
{
    i18n_detach();
    static const TestCase cases[] = {
        TEST_CASE(curves_controls_and_hints_fit_all_six_native_layouts),
        TEST_CASE(browsing_bands_does_not_change_the_sound),
        TEST_CASE(adjustment_keeps_half_decibel_precision_and_play_confirms),
        TEST_CASE(back_cancels_the_current_band_adjustment),
        TEST_CASE(zero_gain_reads_0_db_and_other_gains_keep_a_sign_and_tenths),
        TEST_CASE(a_narrow_preamp_box_falls_back_to_the_gain_without_truncating),
        TEST_CASE(landscape_lists_run_from_the_header_to_the_hints_beside_the_chart),
        TEST_CASE(starting_an_adjustment_moves_the_landscape_chart_only_as_far_as_the_hints_grow),
        TEST_CASE(the_landscape_preamp_caption_stays_drawn_while_browsing_and_adjusting),
        TEST_CASE(hiding_hints_reclaims_the_equalizer_footer_and_keeps_preamp_above_reference),
        TEST_CASE(holding_play_switches_between_the_edit_and_the_curve_before_it),
        TEST_CASE(an_unchanged_custom_curve_compares_with_off_and_back_restores_it),
        TEST_CASE(saving_a_slot_while_comparing_brings_the_kept_curve_back),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
