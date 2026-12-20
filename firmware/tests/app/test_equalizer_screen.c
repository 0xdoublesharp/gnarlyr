#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "screens/equalizer_plot.h"
#include "screens/equalizer_screen.h"
#include "ui/footer_hints.h"
#include "ui/label.h"

static Settings settings;
static EqualizerScreen equalizer;
static int changed;
static int finished;
static int previewed;
static SettingsEqualizerCurve audition;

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

static void check_area(Rect area, const Theme *theme)
{
    CHECK(area.x >= 0);
    CHECK(area.y >= 0);
    CHECK(area.width > 0);
    CHECK(area.height > 0);
    CHECK(area.x + area.width <= theme->metrics.screen_width);
    CHECK(area.y + area.height <= theme->metrics.screen_height);
}

static void curves_controls_and_hints_fit_all_six_native_layouts(void)
{
    static const FooterHint BROWSE[] = {{FOOTER_KEY_PLAY, STR_HINT_ADJUST}};
    static const FooterHint GAIN[] = {{FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                      {FOOTER_KEY_PLAY, STR_HINT_KEEP}};
    static const FooterHint SLOT[] = {{FOOTER_KEY_VOL, STR_HINT_CHOOSE},
                                      {FOOTER_KEY_PLAY, STR_HINT_SAVE}};
    const FooterHints hints[] = {{.items = BROWSE, .count = 1, .align = FOOTER_ALIGN_END},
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
                check_area(layout.preamp, &theme);
                if (layout.reference.width > 0) {
                    check_area(layout.reference, &theme);
                } else {
                    CHECK(layout.preamp.y >= layout.plot.y + layout.plot.height);
                }
                CHECK(index == 3 || layout.hint.height > 0);
                CHECK(index != 3 || layout.hint.height == 0);
                CHECK(layout.plot.height >= 2 * font_line_height(theme.fonts.small));
                CHECK(layout.plot.y + layout.plot.height <= layout.reference.y);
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

static void landscape_lists_run_from_the_header_to_the_hints_beside_the_chart(void)
{
    static const FooterHint BROWSE[] = {{FOOTER_KEY_PLAY, STR_HINT_ADJUST}};
    const FooterHints hints[] = {{.items = NULL, .count = 0, .align = FOOTER_ALIGN_END},
                                 {.items = BROWSE, .count = 1, .align = FOOTER_ALIGN_END}};
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)size);
        for (int index = 0; index < 2; index++) {
            EqualizerPlotLayout layout = equalizer_plot_layout(&theme, hints[index], true);
            Rect content = theme_content_area(&theme);
            CHECK_EQUAL(content.y, layout.list.y);
            CHECK_EQUAL(layout.hint.y, layout.list.y + layout.list.height);
            CHECK(layout.list.height / theme.metrics.row_height >= 4);
            CHECK(layout.list.x + layout.list.width <= layout.plot.x);
            CHECK(layout.plot.y + layout.plot.height <= layout.reference.y);
            if (index == 0) {
                CHECK(layout.preamp.x >= layout.plot.x);
                CHECK(layout.plot.y + layout.plot.height <= layout.preamp.y);
                CHECK(layout.preamp.y + layout.preamp.height <= layout.reference.y);
            } else {
                CHECK(layout.reference.width > 0);
                CHECK(layout.preamp.y >= layout.hint.y);
                CHECK(layout.preamp.y + layout.preamp.height <= layout.hint.y + layout.hint.height);
                CHECK(layout.preamp.x + layout.preamp.width <= layout.list.x + layout.list.width);
            }
        }
    }
}

static void starting_an_adjustment_keeps_the_landscape_chart_in_place(void)
{
    static const FooterHint BROWSE[] = {{FOOTER_KEY_PLAY, STR_HINT_ADJUST}};
    static const FooterHint EDIT[] = {{FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                      {FOOTER_KEY_PLAY, STR_HINT_KEEP},
                                      {FOOTER_KEY_BACK, STR_CANCEL}};
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)size);
        for (int browser = 0; browser < 2; browser++) {
            EqualizerPlotLayout browsing = equalizer_plot_layout(
                &theme, (FooterHints){.items = BROWSE, .count = 1, .align = FOOTER_ALIGN_END},
                browser != 0);
            EqualizerPlotLayout editing = equalizer_plot_layout(
                &theme, (FooterHints){.items = EDIT, .count = 3, .align = FOOTER_ALIGN_END},
                browser != 0);
            CHECK_EQUAL(browsing.plot.y, editing.plot.y);
            CHECK_EQUAL(browsing.plot.height, editing.plot.height);
            CHECK_EQUAL(browsing.list.height, editing.list.height);
        }
    }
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
        TEST_CASE(landscape_lists_run_from_the_header_to_the_hints_beside_the_chart),
        TEST_CASE(starting_an_adjustment_keeps_the_landscape_chart_in_place),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
