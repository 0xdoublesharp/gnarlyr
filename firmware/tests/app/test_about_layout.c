#include <stdio.h>
#include <string.h>

#include "about_layout.h"
#include "check.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "diagnostics_values.h"
#include "fake_hal.h"
#include "gfx/font.h"
#include "gfx/text.h"
#include "screen_snapshot.h"
#include "sim_glyphs.h"
#include "test_pack.h"
#include "text_spy.h"

static Theme theme;

static const char *about_value(const void *context)
{
    return context;
}

static const char *const LAYOUT_LANGUAGES[] = {"en", "de", "es", "fr", "ja", "pt", "zh", "pl"};
static const HalBattery BATTERY_STATES[] = {
    {.known = false, .charge_disabled = true},
    {.known = true, .usb_power = true, .charging = true, .millivolts = 4162},
    {.known = true, .usb_power = true, .percent = 100, .millivolts = 4162},
    {.known = true, .usb_power = true, .charge_disabled = true, .millivolts = 4162},
    {.known = true, .usb_power = true, .charge_idle = true, .millivolts = 4162},
};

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
    uint32_t segment = test_pack_segment_of(STR_ABOUT_BATTERY);
    CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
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
    char wanted[DIAGNOSTICS_VALUE_CAPACITY] = "";
    joined[0] = '\0';
    for (int index = 0; index < text_spy_count(); index++) {
        append_unspaced(joined, sizeof joined, text_spy_entry(index)->shown);
    }
    append_unspaced(wanted, sizeof wanted, text);
    return strstr(joined, wanted) != NULL;
}

static bool every_glyph_drawable(const Font *font, const char *text)
{
    const char *cursor = text;
    while (*cursor != '\0') {
        uint32_t codepoint = utf8_next(&cursor);
        if (font_find_glyph(font, codepoint)->codepoint != codepoint) {
            return false;
        }
    }
    return true;
}

static void draw_battery_row(MenuScreen *menu, MenuItem *items, int count, Canvas *canvas)
{
    menu_screen_init(
        menu, (MenuConfig){.title = "About", .items = items, .item_count = count, .theme = &theme});
    about_layout_attach(menu);
    about_layout_notice(NULL);
    text_spy_reset();
    menu->screen.draw(menu, canvas);
}

static void check_battery_states(MenuScreen *menu, MenuItem *items, int count, Canvas *canvas)
{
    static char value[DIAGNOSTICS_VALUE_CAPACITY];
    items[2] =
        (MenuItem){.label = i18n_text(STR_ABOUT_BATTERY), .value = about_value, .context = value};
    for (unsigned state = 0; state < sizeof BATTERY_STATES / sizeof BATTERY_STATES[0]; state++) {
        diagnostics_battery_text(BATTERY_STATES[state], value, sizeof value);
        draw_battery_row(menu, items, count, canvas);
        CHECK_EQUAL(0, text_spy_cut_count());
        CHECK(drawn_whole(items[2].label));
        CHECK(drawn_whole(value));
        CHECK(i18n_attached() || (every_glyph_drawable(theme.fonts.small, value) &&
                                  every_glyph_drawable(theme.fonts.body, value)));
    }
}

static void the_battery_row_keeps_its_label_and_whole_value_in_every_layout_and_language(void)
{
    static Color pixels[480 * 480];
    static MenuScreen menu;
    static MenuItem items[] = {
        {.label = "Player", .value = about_value, .context = FIRMWARE_PLAYER_NAME},
        {.label = "Firmware", .value = about_value, .context = FIRMWARE_VERSION},
        {.label = "Battery"},
        {.label = "Storage", .value = about_value, .context = "Card + internal"},
        {.label = "Jack 3.5", .value = about_value, .context = "Empty"},
        {.label = "CPU clock", .value = about_value, .context = "200 MHz"},
        {.label = "Keys", .opens = true},
    };
    int count = sizeof items / sizeof items[0];
    for (unsigned language = 0; language < sizeof LAYOUT_LANGUAGES / sizeof LAYOUT_LANGUAGES[0];
         language++) {
        for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
            theme = BOARD_THEME;
            use_language(LAYOUT_LANGUAGES[language]);
            default_theme_set_text_size(&theme, (TextSize)(layout % TEXT_SIZE_COUNT));
            default_theme_set_orientation(&theme, (Orientation)(layout / TEXT_SIZE_COUNT));
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            check_battery_states(&menu, items, count, &canvas);
            char name[32];
            snprintf(name, sizeof name, "about-battery-%s", LAYOUT_LANGUAGES[language]);
            screen_snapshot_write(&canvas, name,
                                  layout / TEXT_SIZE_COUNT * 10 + layout % TEXT_SIZE_COUNT);
        }
    }
    i18n_detach();
}

static void a_right_to_left_value_stands_under_its_label_at_the_right(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    static Color pixels[480 * 480];
    static MenuScreen menu;
    static MenuItem items[] = {
        {.label = "Player"},
        {.label = "Firmware", .value = about_value, .context = "1.1.0-0123456789abcdef"}};
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));
    theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_sample_backgrounds(true);
    draw_battery_row(&menu, items, 2, &canvas);
    text_spy_sample_backgrounds(false);
    int last = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        bool value = strncmp(entry->shown, "1.1.0-", 6) == 0 ||
                     (entry->shown[0] != '\0' && strstr(items[1].context, entry->shown) != NULL);
        for (int row = 1; value && row < 8; row++) {
            Color background = canvas_pixel_at(&canvas, 0, entry->baseline - row);
            for (int x = 0; x < theme.metrics.screen_width; x++) {
                if (canvas_pixel_at(&canvas, x, entry->baseline - row) != background && x > last) {
                    last = x;
                }
            }
        }
    }
    CHECK(last >= theme.metrics.screen_width - 2 * theme.metrics.padding);
    i18n_detach();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_battery_row_keeps_its_label_and_whole_value_in_every_layout_and_language),
        TEST_CASE(a_right_to_left_value_stands_under_its_label_at_the_right),
    };
    fake_hal_reset();
    sim_glyphs_attach();
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
