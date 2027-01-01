#include <string.h>

#include "app_screens.h"
#include "check.h"
#include "default_theme.h"

static AppScreens screens;
static AppOptions options;

static const MenuConfig *built(void)
{
    memset(&screens, 0, sizeof screens);
    diagnostics_menu_build(&screens, &options, &BOARD_THEME);
    return &app_screens_about(&screens)->diagnostics.config;
}

static void release_about_belongs_to_the_format_module(void)
{
    built();
    CHECK_EQUAL(SCREEN_MODULE_FORMAT,
                screen_modules_of(&screens, &app_screens_about(&screens)->diagnostics.screen));
}

static bool has_row(const MenuConfig *menu, const char *label)
{
    for (int index = 0; index < menu->item_count; index++) {
        if (strcmp(menu->items[index].label, label) == 0) {
            return true;
        }
    }
    return false;
}

static void the_release_menu_keeps_only_the_safe_rows(void)
{
    static const char *const SAFE[] = {"Player",   "Firmware", "Battery",
                                       "Jack 3.5", "Music",    "CPU clock"};
    const MenuConfig *menu = built();
    CHECK_EQUAL(6 + BOARD_AUDIO_HAS_BALANCED + BOARD_INPUT_HAS_HEADSET_REMOTE, menu->item_count);
    for (size_t index = 0; index < sizeof SAFE / sizeof SAFE[0]; index++) {
        CHECK(has_row(menu, SAFE[index]));
    }
}

static void the_release_menu_lists_only_the_jacks_and_remote_the_player_has(void)
{
    const MenuConfig *menu = built();
    CHECK_EQUAL((bool)BOARD_AUDIO_HAS_BALANCED, has_row(menu, "Jack 4.4"));
    CHECK_EQUAL((bool)BOARD_INPUT_HAS_HEADSET_REMOTE, has_row(menu, "Headset"));
}

static void the_release_menu_has_no_tests_that_act_on_the_hardware(void)
{
    static const char *const DEVELOPER[] = {
        "Test tone", "DMA tone",      "Tone 192k", "Tone 176k", "Stall test", "Watchdog test",
        "Core 1",    "Core 1 decode", "LPC accel", "High RAM",  "Bluetooth",  "Profiler",
        "USB sense", "Connect USB",   "DAC A",     "DAC B"};
    const MenuConfig *menu = built();
    for (size_t index = 0; index < sizeof DEVELOPER / sizeof DEVELOPER[0]; index++) {
        CHECK(!has_row(menu, DEVELOPER[index]));
    }
}

static void the_release_menu_leaves_the_developer_options_off(void)
{
    const MenuConfig *menu = built();
    CHECK(!has_row(menu, "Frame time"));
    CHECK(!has_row(menu, "Power taps"));
    for (int index = 0; index < menu->item_count; index++) {
        CHECK(menu->items[index].context != &options);
    }
}

static void every_value_row_reads_without_a_selection(void)
{
    const MenuConfig *menu = built();
    for (int index = 0; index < menu->item_count; index++) {
        const MenuItem *item = &menu->items[index];
        if (!item->opens) {
            CHECK(item->select == NULL);
            CHECK(item->value != NULL);
            CHECK(item->value(item->context) != NULL);
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(release_about_belongs_to_the_format_module),
        TEST_CASE(the_release_menu_keeps_only_the_safe_rows),
        TEST_CASE(the_release_menu_lists_only_the_jacks_and_remote_the_player_has),
        TEST_CASE(the_release_menu_has_no_tests_that_act_on_the_hardware),
        TEST_CASE(the_release_menu_leaves_the_developer_options_off),
        TEST_CASE(every_value_row_reads_without_a_selection),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
