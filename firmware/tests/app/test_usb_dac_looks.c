#include <math.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/charge_screen.h"
#include "screens/usb_dac_looks.h"
#include "test_pack.h"
#include "text_spy.h"
#ifdef ECHO_TEST_GLYPHS
#include "sim_glyphs.h"
#endif

enum {
    RING_FRAMES = 4096,
    LOUD = 14000,
    STEP_MS = 50,
    STEPS = 24,
    MOVES = 12,
    QUIET_LUMA = 80
};

static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
static Color before[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
static uint32_t ring[RING_FRAMES * 2];
static UsbDacMotion motion;
static UsbScene scene;
static Theme theme;
static UsbScreenLayout layout;
static UsbDacPlan plan;
static int areas_shown;
static const char *const NAMES[USB_DAC_LOOK_COUNT] = {"levels", "vu", "spectrum", "scope", "quiet"};

#if BOARD_INPUT_HAS_WHEEL
static const FooterHint HINTS[] = {{FOOTER_KEY_VOL, STR_HINT_VIEW_STATS},
                                   {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}};
#else
static const FooterHint HINTS[] = {{FOOTER_KEY_MENU, STR_SETTINGS},
                                   {FOOTER_KEY_BACK, STR_HINT_VIEW_STATS},
                                   {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}};
#endif

static Canvas canvas_now(void)
{
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static AppUsbStatus status_now(void)
{
    return (AppUsbStatus){.view = APP_USB_DAC, .scene = &scene};
}

static void prepare(int look, int orientation, int size)
{
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    memset(&motion, 0, sizeof motion);
    motion.look = USB_DAC_LOOK_COUNT;
    scene = (UsbScene){.state = USB_SCENE_DAC_PLAYING,
                       .high_speed = true,
                       .hints = HINTS,
                       .hint_count = sizeof HINTS / sizeof HINTS[0],
                       .motion = &motion,
                       .chrome = look == USB_DAC_LOOK_LEVELS,
                       .dac = {.look = (uint8_t)look,
                               .rate = 96000,
                               .bits = 24,
                               .volume = 35,
                               .jack = HAL_AUDIO_JACK_SINGLE_ENDED,
                               .level = {200, 178}}};
}

static void place(void)
{
    layout = usb_screen_layout(&theme, status_now());
    plan = usb_dac_plan(&theme, &layout, &scene);
}

static void draw(Rect clip)
{
    Canvas canvas = canvas_now();
    Canvas clipped = canvas_clipped(&canvas, clip);
    HalBattery battery = {.known = true, .percent = 72, .usb_power = true};
    usb_screen_draw(&clipped, &theme, battery, status_now());
}

static void draw_all(void)
{
    draw((Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void show(const void *context, Rect face, Rect area)
{
    (void)context;
    CHECK(area.y >= face.y && area.y + area.height <= face.y + face.height);
    area = rect_intersection(area, face);
    areas_shown++;
    draw(area);
}

static void synthesize(uint32_t rate, int step, int loud)
{
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        double time = (double)frame / rate + step * 0.0137;
        double left = sin(time * 1382) * 0.6 + sin(time * 2776 + 1) * 0.3 + sin(time * 9000) * 0.1;
        double right = sin(time * 921) * 0.5 + sin(time * 4150) * 0.25 + sin(time * 23000) * 0.05;
        ring[frame * 2] = (uint32_t)((int32_t)(left * loud) * 65536);
        ring[frame * 2 + 1] = (uint32_t)((int32_t)(right * loud) * 65536);
    }
}

static void step_motion(int step, int loud, bool shown)
{
    uint32_t rate = scene.dac.rate;
    synthesize(rate, step, loud);
    scene.dac.level[0] = (uint8_t)(loud == 0 ? 0 : 200 - step % 5 * 9);
    scene.dac.level[1] = (uint8_t)(loud == 0 ? 0 : 178 + step % 7 * 11);
    UsbDacTick tick = {.plan = &plan,
                       .theme = &theme,
                       .levels = scene.dac.level,
                       .audio = {ring, RING_FRAMES, 0, 2560, rate},
                       .elapsed_ms = STEP_MS,
                       .now_ms = (uint32_t)(1000 + step * STEP_MS),
                       .show = shown ? show : NULL,
                       .look = usb_dac_look_of(&scene)};
    usb_dac_motion_step(&motion, &tick);
}

static void settle(void)
{
    place();
    for (int step = 0; step < STEPS; step++) {
        step_motion(step, LOUD, false);
    }
}

static void snapshot(const char *name, int variant)
{
    Canvas canvas = canvas_now();
    screen_snapshot_write(&canvas, name, variant);
}

static bool inside_screen(Rect area)
{
    return area.x >= 0 && area.y >= 0 && area.width >= 0 && area.height >= 0 &&
           area.x + area.width <= theme.metrics.screen_width &&
           area.y + area.height <= theme.metrics.screen_height;
}

static bool apart(Rect first, Rect second)
{
    return rect_is_empty(first) || rect_is_empty(second) ||
           rect_is_empty(rect_intersection(first, second));
}

static void check_plan(void)
{
    const Rect areas[] = {plan.faces[0], plan.faces[1], plan.figures,
                          plan.status,   plan.volume,   plan.output};
    int count = sizeof areas / sizeof areas[0];
    Rect header = {0, 0, theme.metrics.screen_width, layout.header.height};
    int floor = scene.chrome ? layout.detail.y : theme.metrics.screen_height;
    for (int index = 0; index < count; index++) {
        CHECK(inside_screen(areas[index]));
        CHECK(apart(header, areas[index]));
        CHECK(areas[index].y + areas[index].height <= floor);
        for (int other = index + 1; other < count; other++) {
            bool line = areas[index].y == plan.status.y && areas[other].y == plan.volume.y;
            CHECK((plan.wide && line) || apart(areas[index], areas[other]));
        }
    }
    bool faced = !rect_is_empty(plan.faces[0]) || scene.dac.look == USB_DAC_LOOK_LEVELS;
    bool quiet = usb_dac_look_of(&scene) != scene.dac.look || scene.dac.look == USB_DAC_LOOK_QUIET;
    CHECK(quiet || faced);
    CHECK(rect_is_empty(plan.faces[0]) ||
          plan.faces[0].height >= 2 * font_line_height(theme.fonts.small) / 3);
    CHECK(plan.volume.height >= font_line_height(theme.fonts.small));
}

static void every_look_keeps_its_parts_apart_in_every_layout(void)
{
    for (int look = 0; look < USB_DAC_LOOK_COUNT; look++) {
        for (int variant = 0; variant < 4 * TEXT_SIZE_COUNT; variant++) {
            prepare(look, variant % 2, variant / 4);
            scene.chrome = scene.chrome || (variant & 2) != 0;
            settle();
            check_plan();
            text_spy_reset();
            draw_all();
            CHECK_EQUAL(0, text_spy_cut_count());
            char name[40];
            snprintf(name, sizeof name, "%s-%s", NAMES[look],
                     (variant & 2) != 0 ? "keys" : "still");
            snapshot(name, (variant % 2) * 100 + variant / 4);
        }
    }
}

static void check_drawn(void)
{
    settle();
    check_plan();
    text_spy_reset();
    draw_all();
    CHECK_EQUAL(0, text_spy_cut_count());
}

static void check_formats(void)
{
    static const uint32_t RATES[] = {44100, 88200, 176400, 192000, 352800, 384000};
    for (size_t index = 0; index < sizeof RATES / sizeof RATES[0]; index++) {
        scene.dac.rate = RATES[index];
        scene.dac.bits = 32;
        scene.dac.volume = HAL_AUDIO_VOLUME_MAX;
        scene.dac.jack = (uint8_t)(index % 3);
        check_drawn();
    }
    scene.dac.dop = true;
    check_drawn();
    scene.dac.dop = false;
}

static void check_states(void)
{
    static const uint8_t STATES[] = {USB_SCENE_DAC_READY, USB_SCENE_DAC_FAILED,
                                     USB_SCENE_DAC_CHOOSE};
    scene.dac.host_muted = true;
    check_drawn();
    scene.dac.host_muted = false;
    for (size_t index = 0; index < sizeof STATES / sizeof STATES[0]; index++) {
        scene.state = STATES[index];
        scene.dac.bits = scene.state == USB_SCENE_DAC_CHOOSE ? 0 : 24;
        check_drawn();
    }
}

static bool said(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strstr(text_spy_entry(index)->shown, text) != NULL) {
            return true;
        }
    }
    return false;
}

static void check_live(void)
{
    scene.dac.live = true;
    check_drawn();
    CHECK(said(i18n_text(STR_USB_DAC_LIVE)));
}

static void a_chosen_look_stays_while_no_sound_plays(void)
{
    for (int look = USB_DAC_LOOK_VU; look <= USB_DAC_LOOK_SCOPE; look++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            prepare(look, orientation, TEXT_SIZE_MEDIUM);
            place();
            Rect face = plan.faces[0];
            scene.state = USB_SCENE_DAC_CHOOSE;
            scene.dac.bits = 0;
            place();
            CHECK_EQUAL(look, usb_dac_look_of(&scene));
            CHECK(memcmp(&face, &plan.faces[0], sizeof face) == 0);
            step_motion(0, 0, false);
            scene.dac.rate = 0;
            text_spy_reset();
            draw_all();
            CHECK_EQUAL(0, text_spy_cut_count());
            CHECK(said(i18n_text(STR_USB_DAC_IDLE)) || !rect_is_empty(plan.figures));
            snapshot("waiting", look * 10 + orientation);
        }
    }
}

static void check_every_layout(void (*check)(void))
{
    for (int look = 0; look < USB_DAC_LOOK_COUNT; look++) {
        for (int variant = 0; variant < 4 * TEXT_SIZE_COUNT; variant++) {
            prepare(look, variant % 2, variant / 4);
            scene.chrome = scene.chrome || (variant & 2) != 0;
            check();
        }
    }
}

static void every_look_says_when_the_computer_is_editing(void)
{
    check_every_layout(check_live);
    for (int look = 0; look < USB_DAC_LOOK_COUNT; look++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            prepare(look, orientation, TEXT_SIZE_MEDIUM);
            uint32_t facts = usb_dac_facts(&scene);
            check_live();
            CHECK(usb_dac_facts(&scene) != facts);
            snapshot("live", look * 10 + orientation);
        }
    }
}

static int brightest_luma(void)
{
    int brightest = 0;
    for (int index = 0; index < theme.metrics.screen_width * theme.metrics.screen_height; index++) {
        int luma = color_luma(pixels[index]);
        brightest = luma > brightest ? luma : brightest;
    }
    return brightest;
}

static void every_theme_draws_every_look(void)
{
    for (int look = 0; look < USB_DAC_LOOK_COUNT; look++) {
        for (int variant = 0; variant < 2 * APPEARANCE_THEME_COUNT; variant++) {
            prepare(look, variant % 2, TEXT_SIZE_MEDIUM);
            default_theme_set_appearance(&theme, (AppearanceTheme)(variant / 2));
            check_drawn();
            CHECK(look != USB_DAC_LOOK_QUIET || brightest_luma() >= QUIET_LUMA);
            char name[40];
            snprintf(name, sizeof name, "%s-theme", NAMES[look]);
            snapshot(name, (variant % 2) * 100 + variant / 2);
        }
    }
}

static void every_format_and_state_fits_every_look(void)
{
    check_every_layout(check_formats);
    check_every_layout(check_states);
}

static void check_resident_words(const uint8_t *pack)
{
    static const StringId WORDS[] = {STR_USB_DAC_RATE, STR_CODEC_DSD,           STR_GAIN,
                                     STR_VOLUME,       STR_USB_DAC_MUTED_VALUE, STR_PLAYING,
                                     STR_USB_DAC_IDLE, STR_USB_DAC_FAILED,      STR_USB_DAC_PICK,
                                     STR_USB_DAC_LIVE};
    for (size_t index = 0; index < sizeof WORDS / sizeof WORDS[0]; index++) {
        CHECK_EQUAL(0, test_pack_segment_of(WORDS[index]));
        CHECK(strcmp(test_pack_text(pack, WORDS[index]), i18n_text(WORDS[index])) == 0);
    }
    CHECK(strstr(i18n_text(STR_USB_DAC_RATE), " \xC2\xB7 ") != NULL);
}

static void check_language(const uint8_t *pack, uint32_t size)
{
    i18n_detach();
    CHECK(size > 0 && i18n_attach(pack, size));
    check_resident_words(pack);
    check_every_layout(check_drawn);
    check_every_layout(check_states);
    check_every_layout(check_live);
}

static void every_language_fits_every_look(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        check_language(pack, test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack));
    }
    i18n_detach();
}

static void small_redraws_leave_the_same_picture_as_a_full_frame(void)
{
    for (int look = USB_DAC_LOOK_LEVELS; look < USB_DAC_LOOK_QUIET; look++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            prepare(look, orientation, TEXT_SIZE_MEDIUM);
            settle();
            draw_all();
            areas_shown = 0;
            for (int move = 0; move < MOVES; move++) {
                step_motion(STEPS + move, move % 4 == 3 ? 0 : LOUD, true);
                memcpy(before, pixels, sizeof before);
                draw_all();
                CHECK(memcmp(before, pixels, sizeof before) == 0);
            }
            CHECK(areas_shown > 0);
        }
    }
}

int main(void)
{
#ifdef ECHO_TEST_GLYPHS
    sim_glyphs_attach();
#endif
    static const TestCase cases[] = {
        TEST_CASE(every_look_keeps_its_parts_apart_in_every_layout),
        TEST_CASE(every_theme_draws_every_look),
        TEST_CASE(every_format_and_state_fits_every_look),
        TEST_CASE(every_look_says_when_the_computer_is_editing),
        TEST_CASE(a_chosen_look_stays_while_no_sound_plays),
        TEST_CASE(every_language_fits_every_look),
        TEST_CASE(small_redraws_leave_the_same_picture_as_a_full_frame),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
