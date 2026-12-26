#include <stdio.h>
#include <string.h>

#include "app_screens.h"
#include "button_settings.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "layout_texts.h"
#include "screen_snapshot.h"
#include "screens/calendar_screen.h"
#include "screens/clock_screen.h"
#include "screens/discman_now_playing.h"
#include "screens/listening_screen.h"
#include "sim_glyphs.h"
#include "test_language_glyphs.h"
#include "test_pack.h"
#include "text_spy.h"
#include "ui/footer_hints.h"
#include "ui/message_screen.h"
#include "ui/toast.h"

enum {
    TEXT_CAPACITY = 512,
    VARIANTS = 2 * TEXT_SIZE_COUNT,
    WEEKS_PAST_A_MONTH = 6,
    WEDNESDAY_0941_UTC = 1794390060u
};

static const char LONG_NAME[] = "A device name of 31 characters!";
static uint8_t pack[TEST_PACK_CAPACITY];
static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static const char *shown(StringId id)
{
    return i18n_attached() ? test_pack_text(pack, id) : i18n_text(id);
}

static const char *pattern_text(Pattern pattern)
{
    static char text[TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    (void)shown(pattern.id);
    i18n_format(&builder, pattern.id, pattern.arguments, 3);
    CHECK(!builder.overflowed);
    return text;
}

static Theme themed(int variant)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
    default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
    return theme;
}

static Canvas fresh_canvas(const Theme *theme)
{
    text_spy_reset();
    Rect screen = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    Canvas canvas = canvas_make(pixels, screen);
    canvas_fill_rect(&canvas, screen, theme->colors.background);
    return canvas;
}

static void check_hold_label(const MenuScreen *menu, int button, char sign)
{
    const Theme *theme = menu->config.theme;
    Canvas canvas = fresh_canvas(theme);
    int row = BUTTON_ROW_FIRST + button;
    Rect area = list_view_row_area(&menu->list, theme_content_area(theme));
    area.height = list_view_row_height(&menu->list);
    list_view_draw_row(&menu->list, &canvas, row, area, 0);
    const char *label = menu->model.label(menu, row);
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->rest, label) == 0) {
            CHECK(strchr(entry->shown, sign) != NULL);
            CHECK(strcmp(entry->shown, label) == 0);
            return;
        }
    }
    CHECK(false);
}

static void unselected_volume_holds_show_their_sign_in_portrait(void)
{
    if (strcmp(i18n_code(), "ru") != 0 && strcmp(i18n_code(), "uk") != 0) {
        return;
    }
    (void)shown(STR_BUTTON_VOL_UP_HOLD);
    Settings settings = settings_defaults();
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = themed(size);
        default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
        ButtonSettings buttons;
        Screen *screen = button_settings_init(
            &buttons, (ButtonSettingsConfig){.settings = &settings, .theme = &theme});
        screen->enter(screen->context, 0);
        check_hold_label(&buttons.menu, PLAYBACK_VOLUME_UP_HOLD, '+');
        check_hold_label(&buttons.menu, PLAYBACK_VOLUME_DOWN_HOLD, '-');
    }
}

/* A text the drawing code had to shorten ends in an ellipsis, which the spy records. */
static void check_nothing_cut(const char *place, const Theme *theme, int below)
{
    int cuts = 0;
    for (int index = 0; index < text_spy_cut_count(); index++) {
        if (text_spy_cut(index)->baseline > below) {
            printf("%s, %d wide, size %d: \"%s\" is cut off\n", place, theme->metrics.screen_width,
                   theme->metrics.text_size, text_spy_cut(index)->text);
            cuts++;
        }
    }
    CHECK_EQUAL(0, cuts);
}

static void keep_snapshot(const Canvas *canvas, const char *place, const Theme *theme)
{
    char name[32];
    snprintf(name, sizeof name, "%s-%s", place, i18n_code());
    int portrait = theme->metrics.screen_height > theme->metrics.screen_width;
    screen_snapshot_write(canvas, name, 10 * portrait + theme->metrics.text_size);
}

static void check_notice(const char *title, const char *message, int orientation, bool transient)
{
    static MessageScreen notice;
    Theme theme;
    default_theme_notice(&theme);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    Screen *screen = message_screen_init(&notice, (MessageConfig){title, message, &theme, NULL});
    if (transient) {
        screen->handle_key = NULL;
    }
    Canvas canvas = fresh_canvas(&theme);
    screen->draw(screen->context, &canvas);
    check_nothing_cut("notice", &theme, 0);
    keep_snapshot(&canvas, transient ? "progress" : "notice", &theme);
}

static void check_notices_titled(StringId title, const char *message)
{
    for (int variant = 0; variant < 4; variant++) {
        check_notice(shown(title), message, variant / 2, variant % 2 != 0);
    }
}

static void check_every_message_titled(StringId title)
{
    for (size_t index = 0; index < sizeof NOTICE_MESSAGES / sizeof NOTICE_MESSAGES[0]; index++) {
        check_notices_titled(title, shown(NOTICE_MESSAGES[index]));
    }
    for (size_t index = 0; index < sizeof NOTICE_PATTERNS / sizeof NOTICE_PATTERNS[0]; index++) {
        check_notices_titled(title, pattern_text(NOTICE_PATTERNS[index]));
    }
}

static void every_notice_is_shown_whole(void)
{
    for (size_t index = 0; index < sizeof NOTICE_TITLES / sizeof NOTICE_TITLES[0]; index++) {
        check_every_message_titled(NOTICE_TITLES[index]);
    }
    for (size_t index = 0; index < sizeof WRAPPING_NOTICE_TITLES / sizeof WRAPPING_NOTICE_TITLES[0];
         index++) {
        check_every_message_titled(WRAPPING_NOTICE_TITLES[index]);
    }
}

static void check_message(const Theme *theme, const char *text)
{
    Rect content = theme_content_area(theme);
    Canvas canvas = fresh_canvas(theme);
    message_draw(&canvas, theme, content, text);
    message_draw_panel(&canvas, theme, content, text);
    check_nothing_cut("message", theme, 0);
}

static void every_empty_screen_message_is_shown_whole(void)
{
    for (int variant = 0; variant < VARIANTS; variant++) {
        Theme theme = themed(variant);
        for (size_t index = 0; index < sizeof EMPTY_STATES / sizeof EMPTY_STATES[0]; index++) {
            check_message(&theme, shown(EMPTY_STATES[index]));
        }
        for (size_t index = 0;
             index < sizeof SCREEN_MESSAGE_PATTERNS / sizeof SCREEN_MESSAGE_PATTERNS[0]; index++) {
            check_message(&theme, pattern_text(SCREEN_MESSAGE_PATTERNS[index]));
        }
    }
}

static void check_toast(const Theme *theme, const char *text)
{
    Toast toast;
    toast_show(&toast, text, 0);
    CHECK(strcmp(toast.text, text) == 0);
    Rect area = toast_area(&toast, theme);
    CHECK(area.y >= theme->metrics.header_height);
    CHECK(area.y + area.height <= theme->metrics.screen_height);
    Canvas canvas = fresh_canvas(theme);
    toast_draw(&toast, &canvas, theme);
    check_nothing_cut("toast", theme, 0);
    keep_snapshot(&canvas, "toast", theme);
}

static void check_bluetooth_toasts(const Theme *theme)
{
    static const StringId IDS[] = {STR_BT_CONNECTED_TO, STR_BT_DISCONNECTED_FROM,
                                   STR_BT_PAUSED_BY,    STR_BT_RECONNECTING,
                                   STR_BT_FORGOT,       STR_BT_NOT_BACK};
    const char *key = footer_hints_key_name(FOOTER_KEY_PLAY);
    for (size_t index = 0; index < sizeof IDS / sizeof IDS[0]; index++) {
        check_toast(theme, pattern_text((Pattern){IDS[index], {LONG_NAME, key}}));
    }
}

static void every_toast_is_shown_whole(void)
{
    static const StringId HOME[] = {STR_HOME_WAS_HIDDEN, STR_HOME_WAS_SHOWN, STR_HOME_PLACED};
    for (int variant = 0; variant < VARIANTS; variant++) {
        Theme theme = themed(variant);
        for (size_t index = 0; index < sizeof TOASTS / sizeof TOASTS[0]; index++) {
            check_toast(&theme, shown(TOASTS[index]));
        }
        for (size_t index = 0; index < sizeof TOAST_PATTERNS / sizeof TOAST_PATTERNS[0]; index++) {
            check_toast(&theme, pattern_text(TOAST_PATTERNS[index]));
        }
        for (int item = 0; item < 3 * HOME_ITEM_COUNT; item++) {
            const char *name = shown(APP_HOME_ITEMS[item / 3].label);
            check_toast(&theme, pattern_text((Pattern){HOME[item % 3], {name}}));
        }
        check_bluetooth_toasts(&theme);
    }
}

static void check_calendar(const Theme *theme)
{
    static CalendarScreen calendar;
    calendar_screen_init(&calendar, (CalendarScreenConfig){.theme = theme});
    calendar.screen.enter(&calendar, 0);
    CalendarLayout layout = calendar_screen_layout(theme, WEEKS_PAST_A_MONTH);
    CHECK(layout.names.y + layout.names.height <= layout.grid.y);
    CHECK(layout.grid.y + layout.grid.height <= layout.hint.y);
    CHECK(layout.hint.y + layout.hint.height <= theme->metrics.screen_height);
    CHECK(layout.cell_height >= font_line_height(layout.font));
    (void)shown(STR_CALENDAR_HINT);
    Canvas canvas = fresh_canvas(theme);
    calendar.screen.draw(&calendar, &canvas);
    check_nothing_cut("calendar", theme, theme->metrics.header_height);
    keep_snapshot(&canvas, "calendar", theme);
}

static void check_unknown_time(const Theme *theme)
{
    (void)shown(STR_TIME_UNKNOWN);
    Canvas canvas = fresh_canvas(theme);
    clock_screen_draw_unknown(&canvas, theme, theme_content_area(theme));
    check_nothing_cut("clock", theme, 0);
    keep_snapshot(&canvas, "clock", theme);
}

static void the_calendar_and_the_clock_without_a_time_are_shown_whole(void)
{
    fake_hal_reset();
    fake_hal_set_wall(WEDNESDAY_0941_UTC, 0);
    for (int variant = 0; variant < VARIANTS; variant++) {
        Theme theme = themed(variant);
        check_calendar(&theme);
        check_unknown_time(&theme);
    }
}

static void check_export(const Theme *theme, const char *headline, const char *detail)
{
    const char *hint = shown(STR_BACK_CANCELS);
    Canvas canvas = fresh_canvas(theme);
    listening_screen_draw_status(theme, &canvas, theme_content_area(theme),
                                 (ExportStatus){headline, detail, hint, NULL});
    check_nothing_cut("export", theme, 0);
    keep_snapshot(&canvas, "export", theme);
}

static void every_export_status_is_shown_whole(void)
{
    size_t headlines = sizeof EXPORT_HEADLINES / sizeof EXPORT_HEADLINES[0];
    size_t details = sizeof EXPORT_DETAILS / sizeof EXPORT_DETAILS[0];
    for (int variant = 0; variant < VARIANTS; variant++) {
        Theme theme = themed(variant);
        for (size_t index = 0; index < headlines * details; index++) {
            char headline[TEXT_CAPACITY];
            snprintf(headline, sizeof headline, "%s",
                     pattern_text(EXPORT_HEADLINES[index / details]));
            check_export(&theme, headline, pattern_text(EXPORT_DETAILS[index % details]));
        }
    }
}

static void check_texts_on_screen(const Theme *theme)
{
    for (int index = 0; index < text_spy_count(); index++) {
        CHECK(text_spy_entry(index)->baseline <= theme->metrics.screen_height);
    }
}

static void check_disc(const Theme *theme, uint8_t minutes, int slot)
{
    static Player player;
    static NowPlayingScreen screen;
    uint8_t timer = (uint8_t)(slot % (DISC_REMAINING + 1));
    player = (Player){.disc = {.count = 1, .minutes = minutes, .timer = timer}};
    const char *name = shown(minutes == 74 ? STR_DISC_CD74 : STR_DISC_CD80);
    snprintf(player.disc.title, sizeof player.disc.title, "%s %d", name, slot);
    screen = (NowPlayingScreen){.config = {.theme = theme, .player = &player}, .title = "Song"};
    Canvas canvas = fresh_canvas(theme);
    discman_now_playing_draw(&screen, &canvas);
    check_nothing_cut("disc", theme, 0);
    check_texts_on_screen(theme);
    keep_snapshot(&canvas, minutes == 74 ? "disc74" : "disc80", theme);
}

static void the_disc_screen_is_shown_whole_for_every_slot_and_timer(void)
{
    for (int variant = 0; variant < VARIANTS; variant++) {
        Theme theme = themed(variant);
        for (int slot = 1; slot <= MIX_CATALOG_SLOTS; slot++) {
            check_disc(&theme, 74, slot);
            check_disc(&theme, 80, slot);
        }
    }
}

static bool attach_language(const char *code)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.pack", ECHO_LAYOUT_PACKS, code);
    uint32_t bytes = test_pack_load(path, pack, sizeof pack);
    return bytes > 0 && i18n_attach(pack, bytes);
}

int main(int argc, char **argv)
{
    static const TestCase cases[] = {
        TEST_CASE(unselected_volume_holds_show_their_sign_in_portrait),
        TEST_CASE(every_notice_is_shown_whole),
        TEST_CASE(every_empty_screen_message_is_shown_whole),
        TEST_CASE(every_toast_is_shown_whole),
        TEST_CASE(the_calendar_and_the_clock_without_a_time_are_shown_whole),
        TEST_CASE(every_export_status_is_shown_whole),
        TEST_CASE(the_disc_screen_is_shown_whole_for_every_slot_and_timer),
    };
    fake_hal_reset();
    sim_glyphs_attach();
    if (!test_language_glyphs_attach() || argc < 2 || !attach_language(argv[1])) {
        printf("no language pack or no fonts\n");
        return 1;
    }
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
