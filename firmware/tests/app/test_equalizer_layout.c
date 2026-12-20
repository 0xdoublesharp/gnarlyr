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
#include "screens/equalizer_plot.h"
#include "screens/parametric_screen.h"
#include "sim_glyphs.h"
#include "test_pack.h"
#include "text_spy.h"

enum {
    CAPTION_BYTES = 96
};

static const char *const LANGUAGES[] = {"en", "de", "es", "fr", "ja", "pt", "zh", "pl"};
static const char *const PREAMPS[] = {"-12.0"};
static Settings settings;
static ParametricScreen editor;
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

static void open_editor(Theme *theme, int layout, ParametricEq eq)
{
    default_theme_set_orientation(theme, (Orientation)(layout / TEXT_SIZE_COUNT));
    default_theme_set_text_size(theme, (TextSize)(layout % TEXT_SIZE_COUNT));
    settings = settings_defaults();
    settings.parametric = eq;
    parametric_screen_init(
        &editor, (ParametricScreenConfig){
                     .settings = &settings, .commit = commit, .preview = preview, .theme = theme});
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
    int reference = text_width(theme->fonts.small, i18n_text(STR_EQ_REFERENCE));
    CHECK(layout.reference.width == 0 || reference <= layout.reference.width);
    CHECK(text_width(theme->fonts.small, i18n_text(STR_PEQ_MUTED)) <= layout.preamp.width);
    for (unsigned index = 0; index < sizeof PREAMPS / sizeof PREAMPS[0]; index++) {
        char caption[CAPTION_BYTES];
        StringBuilder builder = string_builder_make(caption, sizeof caption);
        i18n_format_text(&builder, STR_EQ_PREAMP, PREAMPS[index]);
        CHECK(text_width(theme->fonts.small, caption) <= layout.preamp.width);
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

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_reference_and_preamp_captions_fit_in_every_language_and_layout),
    };
    fake_hal_reset();
    sim_glyphs_attach();
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
