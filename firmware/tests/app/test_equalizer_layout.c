#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/font.h"
#include "gfx/text.h"
#include "screen_snapshot.h"
#include "screens/equalizer_compare.h"
#include "screens/equalizer_plot.h"
#include "screens/equalizer_screen.h"
#include "screens/parametric_screen.h"
#include "sim_glyphs.h"
#include "test_pack.h"
#include "text_spy.h"

enum {
    CAPTION_BYTES = 96,
    VALUE_BYTES = 160
};

static const char *const LANGUAGES[] = {"en", "de", "es", "fr", "ja", "pt", "zh", "pl"};
static const char *const PREAMPS[] = {"-60.0", "-58.8", "-48.8", "-20.5", "-12.0"};
static Settings settings;
static ParametricScreen editor;
static EqualizerCompare sides;
static Color pixels[480 * 240];

static bool commit(void *context, const ParametricEq *eq, int slot)
{
    (void)context;
    (void)slot;
    settings.parametric = *eq;
    return true;
}

static void preview(void *context, const SettingsEqualizerCurve *curve)
{
    (void)context;
    (void)curve;
}

static void use_language(const char *code)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    i18n_detach();
    if (strcmp(code, "en") == 0) {
        return;
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.pack", ECHO_LAYOUT_PACKS, code);
    uint32_t bytes = test_pack_load(path, pack, sizeof pack);
    CHECK(i18n_attach(pack, bytes));
    uint32_t segment = test_pack_segment_of(STR_EQ_REFERENCE);
    CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
    CHECK(test_pack_segment_of(STR_PEQ_HIGH_SHELF) == 0 ||
          test_pack_segment_of(STR_PEQ_HIGH_SHELF) == segment);
}

static void press(Key key, KeyGesture gesture)
{
    editor.screen.handle_key(&editor, (KeyEvent){.key = key, .gesture = gesture}, 100);
}

static void open_editor(Theme *theme, int layout, ParametricEq eq)
{
    default_theme_set_orientation(theme, (Orientation)(layout / TEXT_SIZE_COUNT));
    default_theme_set_text_size(theme, (TextSize)(layout % TEXT_SIZE_COUNT));
    settings = settings_defaults();
    settings.parametric = eq;
    parametric_screen_init(&editor, (ParametricScreenConfig){.settings = &settings,
                                                             .commit = commit,
                                                             .preview = preview,
                                                             .theme = theme,
                                                             .compare = &sides});
    editor.screen.enter(&editor, 0);
    editor.screen.update(&editor, 0);
}

static void draw(const Theme *theme, const char *name, int layout)
{
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
    text_spy_reset();
    editor.screen.draw(&editor, &canvas);
    screen_snapshot_write(&canvas, name, layout / TEXT_SIZE_COUNT * 10 + layout % TEXT_SIZE_COUNT);
}

static void check_captions(const Theme *theme, EqualizerPlotLayout layout)
{
    TextStyle figures = {theme->fonts.small, theme->colors.text, true};
    int reference = text_style_width(figures, i18n_text(STR_EQ_REFERENCE));
    CHECK(layout.reference.width == 0 || reference <= layout.reference.width);
    CHECK(text_style_width(figures, i18n_text(STR_PEQ_MUTED)) <= layout.preamp.width);
    for (unsigned index = 0; index < sizeof PREAMPS / sizeof PREAMPS[0]; index++) {
        char caption[CAPTION_BYTES];
        StringBuilder builder = string_builder_make(caption, sizeof caption);
        i18n_format_text(&builder, STR_EQ_PREAMP, PREAMPS[index]);
        CHECK(text_style_width(figures, caption) <= layout.preamp.width);
    }
}

static void the_reference_and_preamp_captions_fit_in_every_language_and_layout(void)
{
    for (unsigned language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        use_language(LANGUAGES[language]);
        for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
            Theme theme = BOARD_THEME;
            open_editor(&theme, layout, (ParametricEq){.count = 0});
            check_captions(&theme, parametric_screen_layout(&editor));
            check_captions(&theme, equalizer_plot_layout(&theme, (FooterHints){0}, true));
            char name[32];
            snprintf(name, sizeof name, "eq-caption-%s", LANGUAGES[language]);
            draw(&theme, name, layout);
        }
    }
    i18n_detach();
}

static void append_unspaced(char *joined, size_t capacity, const char *text)
{
    size_t length = strlen(joined);
    for (; *text != '\0' && length + 1 < capacity; text++) {
        if (*text != ' ') {
            joined[length++] = *text;
        }
    }
    joined[length] = '\0';
}

static bool drawn_whole(const char *text)
{
    static char joined[TEXT_SPY_CAPACITY * 8];
    char wanted[VALUE_BYTES] = "";
    joined[0] = '\0';
    for (int index = 0; index < text_spy_count(); index++) {
        append_unspaced(joined, sizeof joined, text_spy_entry(index)->shown);
    }
    append_unspaced(wanted, sizeof wanted, text);
    return strstr(joined, wanted) != NULL;
}

static void widest_value(char *text, size_t capacity)
{
    char gain[CAPTION_BYTES];
    StringBuilder builder = string_builder_make(text, capacity);
    string_builder_append(&builder, i18n_text(STR_PEQ_HIGH_SHELF));
    i18n_format_counts(&builder, STR_PEQ_HZ, PARAMETRIC_MAX_HZ, 0);
    equalizer_plot_gain(gain, sizeof gain, -PARAMETRIC_MAX_GAIN);
    string_builder_append(&builder, gain);
    string_builder_append(&builder, i18n_text(STR_PEQ_Q));
    string_builder_append(&builder, "10.00");
}

static bool apart(Rect first, Rect second)
{
    return first.x + first.width <= second.x || second.x + second.width <= first.x ||
           first.y + first.height <= second.y || second.y + second.height <= first.y;
}

static void check_hint_bar(Rect hint)
{
    char caption[CAPTION_BYTES];
    StringBuilder builder = string_builder_make(caption, sizeof caption);
    i18n_format_text(&builder, STR_EQ_PREAMP, "-20.5");
    CHECK(drawn_whole(caption));
    for (int index = 0; index < text_spy_cut_count(); index++) {
        int baseline = text_spy_cut(index)->baseline;
        CHECK(baseline < hint.y || baseline >= hint.y + hint.height);
    }
}

static void check_value_layout(const Theme *theme)
{
    char value[VALUE_BYTES];
    EqualizerPlotLayout layout = parametric_screen_layout(&editor);
    check_hint_bar(layout.hint);
    int small = font_line_height(theme->fonts.small);
    widest_value(value, sizeof value);
    CHECK(drawn_whole(value));
    CHECK(layout.primary.y + layout.primary.height <= layout.plot.y);
    CHECK(layout.plot.height >= 3 * small);
    CHECK(apart(layout.plot, layout.preamp) && apart(layout.plot, layout.hint));
    CHECK(layout.reference.width == 0 || apart(layout.plot, layout.reference));
}

static void the_widest_filter_value_is_drawn_whole_in_every_language_and_layout(void)
{
    ParametricEq eq = {.count = 1,
                       .filters = {{PARAMETRIC_MAX_HZ, PARAMETRIC_MAX_Q, -PARAMETRIC_MAX_GAIN,
                                    PARAMETRIC_HIGH_SHELF, true}}};
    for (unsigned language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        use_language(LANGUAGES[language]);
        for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
            Theme theme = BOARD_THEME;
            open_editor(&theme, layout, eq);
            char name[32];
            snprintf(name, sizeof name, "eq-value-%s", LANGUAGES[language]);
            draw(&theme, name, layout);
            check_value_layout(&theme);
        }
    }
    i18n_detach();
}

static void check_exact_entry(const Theme *theme)
{
    EqualizerPlotLayout layout = parametric_screen_layout(&editor);
    int digits = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const char *shown = text_spy_entry(index)->shown;
        digits += shown[0] >= '0' && shown[0] <= '9' && shown[1] == '\0' ? 1 : 0;
    }
    CHECK_EQUAL(5, digits);
    CHECK(text_width(theme->fonts.small, editor.screen.header_status) <=
          theme->metrics.screen_width / 2);
    CHECK(!theme_is_portrait(theme) || drawn_whole(editor.screen.header_status));
    for (int index = 0; index < text_spy_cut_count(); index++) {
        CHECK(text_spy_cut(index)->baseline < layout.hint.y);
    }
}

static void digits_and_the_side_that_plays_are_drawn_in_every_language_and_layout(void)
{
    ParametricEq eq = {.count = 1, .filters = {{12456, 71, 60, PARAMETRIC_PEAK, true}}};
    for (unsigned language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        use_language(LANGUAGES[language]);
        for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
            Theme theme = BOARD_THEME;
            open_editor(&theme, layout, eq);
            press(KEY_PLAY, KEY_GESTURE_PRESS);
            press(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
            press(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
            press(KEY_PLAY, KEY_GESTURE_PRESS);
            press(KEY_MENU, KEY_GESTURE_PRESS);
            press(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
            press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
            press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
            char name[32];
            snprintf(name, sizeof name, "eq-digits-%s", LANGUAGES[language]);
            draw(&theme, name, layout);
            check_exact_entry(&theme);
        }
    }
    i18n_detach();
}

static void check_marker(const Theme *theme, Rect caption, const char *side, int tenths)
{
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
    Screen screen = {.header_status = side, .status_in_body = true};
    EqualizerResponse response = {.preamp_tenth_db = (int16_t)tenths};
    text_spy_reset();
    equalizer_compare_caption(&screen, &canvas, theme, (EqualizerCaption){caption, &response});
    CHECK_EQUAL(0, text_spy_cut_count());
    CHECK(text_spy_count() > 1);
    const char *shown = text_spy_entry(0)->shown;
    CHECK(shown[0] == side[0]);
    int used = text_width(theme->fonts.small, shown);
    for (int index = 1; index < text_spy_count(); index++) {
        used += text_style_width((TextStyle){.font = theme->fonts.small, .tabular = true},
                                 text_spy_entry(index)->shown);
    }
    CHECK(used < caption.width);
}

static void check_markers(const Theme *theme, Rect caption)
{
    static const StringId NAMES[] = {STR_EQ_BEFORE, STR_EQ_EDITED, STR_OFF};
    static const int TENTHS[] = {-600, -205, 0};
    for (unsigned index = 0; index < 9; index++) {
        const char *name = i18n_text(NAMES[index % 3]);
        check_marker(theme, caption, equalizer_compare_name(&sides, theme, name),
                     TENTHS[index / 3]);
    }
}

static void the_side_that_plays_never_meets_the_preamp_caption(void)
{
    for (unsigned language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        use_language(LANGUAGES[language]);
        for (int layout = 0; layout < TEXT_SIZE_COUNT; layout++) {
            Theme theme = BOARD_THEME;
            open_editor(&theme, layout, (ParametricEq){.count = 0});
            Theme *shown = &theme;
            if (!theme_is_portrait(shown)) {
                open_editor(&theme, layout + TEXT_SIZE_COUNT, (ParametricEq){.count = 0});
            }
            CHECK(theme_is_portrait(shown));
            sides.side = EQUALIZER_COMPARE_BEFORE;
            check_markers(shown, parametric_screen_layout(&editor).preamp);
            check_markers(shown, equalizer_plot_layout(shown, (FooterHints){0}, true).preamp);
            check_markers(shown, equalizer_plot_layout(shown, (FooterHints){0}, false).preamp);
        }
    }
    i18n_detach();
}

static bool slot_taken(const void *context, int slot)
{
    (void)context;
    (void)slot;
    return true;
}

static bool cut_text(const char *text)
{
    for (int index = 0; index < text_spy_cut_count(); index++) {
        if (strcmp(text_spy_cut(index)->text, text) == 0) {
            return true;
        }
    }
    return false;
}

static void check_save_slot(int layout)
{
    static EqualizerScreen custom;
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, (Orientation)(layout / TEXT_SIZE_COUNT));
    default_theme_set_text_size(&theme, (TextSize)(layout % TEXT_SIZE_COUNT));
    settings = settings_defaults();
    equalizer_screen_init(&custom, (EqualizerScreenConfig){.settings = &settings,
                                                           .slot_used = slot_taken,
                                                           .preview = preview,
                                                           .compare = &sides,
                                                           .theme = &theme});
    custom.screen.enter(&custom, 0);
    list_view_select(&custom.list, SETTINGS_EQUALIZER_BANDS, 0);
    Rect all = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, all);
    text_spy_reset();
    custom.screen.draw(&custom, &canvas);
    CHECK(!cut_text(i18n_text(STR_EQ_SAVE_TO_SLOT)));
    CHECK(!cut_text(custom.text[SETTINGS_EQUALIZER_BANDS]));
}

static void the_save_slot_and_its_state_are_drawn_whole_in_every_language_and_layout(void)
{
    for (unsigned language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        use_language(LANGUAGES[language]);
        for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
            check_save_slot(layout);
        }
    }
    i18n_detach();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_reference_and_preamp_captions_fit_in_every_language_and_layout),
        TEST_CASE(the_widest_filter_value_is_drawn_whole_in_every_language_and_layout),
        TEST_CASE(digits_and_the_side_that_plays_are_drawn_in_every_language_and_layout),
        TEST_CASE(the_side_that_plays_never_meets_the_preamp_caption),
        TEST_CASE(the_save_slot_and_its_state_are_drawn_whole_in_every_language_and_layout),
    };
    fake_hal_reset();
    sim_glyphs_attach();
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
