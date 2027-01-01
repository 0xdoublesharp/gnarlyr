#include <string.h>

#include "app_screens.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "gfx/text.h"
#include "layout_texts.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/toast.h"
#include "ui/wheel_header.h"

enum {
    TEXT_CAPACITY = 128,
    HINT_LINES = 3
};

static const char *pattern_text(Pattern pattern)
{
    static char text[TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format(&builder, pattern.id, pattern.arguments, 3);
    return text;
}

static Theme themed(int size, int orientation)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    return theme;
}

static Theme notice_theme(int orientation)
{
    Theme theme;
    default_theme_notice(&theme);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    return theme;
}

static bool wraps_whole(const Font *font, const char *text, int width, int max_lines)
{
    const char *cursor = text;
    for (int line = 0; line < max_lines; line++) {
        char shown[TEXT_CAPACITY] = {0};
        size_t bytes = label_wrap_line(font, cursor, width);
        memcpy(shown, cursor, bytes);
        if (text_width(font, shown) > width) {
            return false;
        }
        cursor += bytes;
        while (*cursor == ' ') {
            cursor++;
        }
        cursor += *cursor == '\n' ? 1 : 0;
        if (*cursor == '\0') {
            return true;
        }
    }
    return false;
}

static void every_notice_title_fits_the_header_in_both_orientations(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = notice_theme(orientation);
        int room = header_title_bounds(&theme).width;
        for (size_t index = 0; index < sizeof NOTICE_TITLES / sizeof NOTICE_TITLES[0]; index++) {
            CHECK(text_width(theme.fonts.header, i18n_text(NOTICE_TITLES[index])) <= room);
        }
    }
}

static bool notice_fits(const Theme *theme, const char *text)
{
    Rect content = theme_content_area(theme);
    int lines = content.height / font_line_height(theme->fonts.body);
    return wraps_whole(theme->fonts.body, text, content.width - 2 * theme->metrics.padding, lines);
}

static void every_notice_message_wraps_whole_into_the_notice_in_both_orientations(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = notice_theme(orientation);
        for (size_t index = 0; index < sizeof NOTICE_MESSAGES / sizeof NOTICE_MESSAGES[0];
             index++) {
            CHECK(notice_fits(&theme, i18n_text(NOTICE_MESSAGES[index])));
        }
        for (size_t index = 0; index < sizeof NOTICE_PATTERNS / sizeof NOTICE_PATTERNS[0];
             index++) {
            CHECK(notice_fits(&theme, pattern_text(NOTICE_PATTERNS[index])));
        }
    }
}

static void every_screen_title_fits_the_header_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = themed(size, orientation);
            int room = header_title_bounds(&theme).width;
            for (size_t index = 0; index < sizeof SCREEN_TITLES / sizeof SCREEN_TITLES[0];
                 index++) {
                CHECK(text_width(theme.fonts.header, i18n_text(SCREEN_TITLES[index])) <= room);
            }
        }
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void the_reading_options_title_fits_beside_the_double_back_hint(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = themed(size, ORIENTATION_PORTRAIT);
        const char *hint = i18n_text(STR_CHIP_BACK_TWICE);
        StatusBarState bar = {
            .logo = true, .back = hint, .battery_known = true, .bluetooth = STATUS_BLUETOOTH_ON};
        bar.back_width = (int16_t)(WHEEL_HEADER_TEXT_X - theme.metrics.padding +
                                   text_width(theme.fonts.small, hint));
        int room = status_bar_title_area(&theme, &bar).width;
        int width = text_width(theme.fonts.header, i18n_text(STR_BOOK_OPTIONS));
        CHECK(width <= room);
    }
}
#endif

static void every_empty_screen_message_wraps_whole_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = themed(size, orientation);
            for (size_t index = 0; index < sizeof EMPTY_STATES / sizeof EMPTY_STATES[0]; index++) {
                CHECK(notice_fits(&theme, i18n_text(EMPTY_STATES[index])));
            }
            for (size_t index = 0;
                 index < sizeof SCREEN_MESSAGE_PATTERNS / sizeof SCREEN_MESSAGE_PATTERNS[0];
                 index++) {
                CHECK(notice_fits(&theme, pattern_text(SCREEN_MESSAGE_PATTERNS[index])));
            }
        }
    }
}

static void every_month_title_and_clock_hint_fits_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = themed(size, orientation);
            int room = header_title_bounds(&theme).width;
            int line = theme.metrics.screen_width - 2 * theme.metrics.padding;
            for (int month = 0; month < 12; month++) {
                char title[64];
                StringBuilder builder = string_builder_make(title, sizeof title);
                const char *arguments[] = {i18n_text((StringId)(STR_JANUARY + month)), "2026"};
                i18n_format(&builder, STR_CALENDAR_MONTH, arguments, 2);
                CHECK(text_width(theme.fonts.header, title) <= room);
            }
            CHECK(text_width(theme.fonts.small, i18n_text(STR_CALENDAR_HINT)) <= line);
            CHECK(text_width(theme.fonts.title, i18n_text(STR_TIME_UNKNOWN)) <= line);
        }
    }
}

static bool toast_fits(const Theme *theme, const char *text)
{
    int room = theme->metrics.screen_width - 2 * theme->metrics.padding;
    if (text_width(theme->fonts.body, text) <= room) {
        return true;
    }
    Toast toast;
    toast_show(&toast, text, 0);
    int lines = label_wrap_count(theme->fonts.small, text, room);
    return wraps_whole(theme->fonts.small, text, room, TOAST_MAX_LINES) &&
           lines * font_line_height(theme->fonts.small) <= toast_area(&toast, theme).height;
}

static void every_toast_is_shown_whole_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = themed(size, orientation);
            for (size_t index = 0; index < sizeof TOASTS / sizeof TOASTS[0]; index++) {
                CHECK(toast_fits(&theme, i18n_text(TOASTS[index])));
            }
            for (size_t index = 0; index < sizeof TOAST_PATTERNS / sizeof TOAST_PATTERNS[0];
                 index++) {
                CHECK(toast_fits(&theme, pattern_text(TOAST_PATTERNS[index])));
            }
        }
    }
}

static void every_home_item_name_and_its_toasts_fit_at_every_size_and_orientation(void)
{
    static const StringId TOAST_IDS[] = {STR_HOME_WAS_HIDDEN, STR_HOME_WAS_SHOWN, STR_HOME_PLACED};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = themed(size, orientation);
            int room = header_title_bounds(&theme).width;
            for (int item = 0; item < HOME_ITEM_COUNT; item++) {
                const char *name = i18n_text(APP_HOME_ITEMS[item].label);
                CHECK(text_width(theme.fonts.header, name) <= room);
                for (int toast = 0; toast < 3; toast++) {
                    Pattern text = {TOAST_IDS[toast], {name}};
                    CHECK(toast_fits(&theme, pattern_text(text)));
                }
            }
        }
    }
}

static int export_height(const Theme *theme, const char *headline, const char *detail)
{
    int width = theme_content_area(theme).width - 2 * theme->metrics.padding;
    CHECK(wraps_whole(theme->fonts.title, headline, width, HINT_LINES));
    CHECK(wraps_whole(theme->fonts.body, detail, width, HINT_LINES));
    return label_wrap_count(theme->fonts.title, headline, width) *
               font_line_height(theme->fonts.title) +
           label_wrap_count(theme->fonts.body, detail, width) * font_line_height(theme->fonts.body);
}

static void every_export_status_fits_its_screen_at_every_size_and_orientation(void)
{
    size_t headlines = sizeof EXPORT_HEADLINES / sizeof EXPORT_HEADLINES[0];
    size_t details = sizeof EXPORT_DETAILS / sizeof EXPORT_DETAILS[0];
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        Theme theme = themed(variant % TEXT_SIZE_COUNT, variant / TEXT_SIZE_COUNT);
        Rect content = theme_content_area(&theme);
        int room = content.height - theme.metrics.padding - font_line_height(theme.fonts.small);
        int width = content.width - 2 * theme.metrics.padding;
        CHECK(text_width(theme.fonts.small, i18n_text(STR_BACK_CANCELS)) <= width);
        for (size_t headline = 0; headline < headlines; headline++) {
            char shown[TEXT_CAPACITY];
            memcpy(shown, pattern_text(EXPORT_HEADLINES[headline]), TEXT_CAPACITY);
            for (size_t detail = 0; detail < details; detail++) {
                const char *text = pattern_text(EXPORT_DETAILS[detail]);
                CHECK(export_height(&theme, shown, text) + 8 <= room);
            }
        }
    }
}

static void a_toast_taller_than_one_line_stays_on_screen(void)
{
    Theme theme = themed(TEXT_SIZE_LARGE, ORIENTATION_PORTRAIT);
    Toast toast;
    toast_show(&toast, i18n_text(STR_SCAN_NO_CODE), 0);
    Rect area = toast_area(&toast, &theme);
    CHECK(area.height > theme.metrics.row_height);
    CHECK(area.y > theme.metrics.header_height);
    CHECK(area.y + area.height <= theme.metrics.screen_height);
}

static void every_bluetooth_hint_fits_three_lines_in_portrait_and_one_in_landscape(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = themed(TEXT_SIZE_MEDIUM, orientation);
        int room = theme.metrics.screen_width - 2 * theme.metrics.padding;
        for (size_t index = 0; index < sizeof BLUETOOTH_HINTS / sizeof BLUETOOTH_HINTS[0];
             index++) {
            char text[TEXT_CAPACITY];
            StringBuilder builder = string_builder_make(text, sizeof text);
            i18n_format_text(&builder, BLUETOOTH_HINTS[index],
                             footer_hints_key_name(FOOTER_KEY_PLAY));
            CHECK(!builder.overflowed);
            CHECK(wraps_whole(theme.fonts.small, text, room, orientation == 0 ? 1 : HINT_LINES));
        }
    }
}

int main(void)
{
    i18n_detach();
    static const TestCase cases[] = {
        TEST_CASE(every_notice_title_fits_the_header_in_both_orientations),
        TEST_CASE(every_notice_message_wraps_whole_into_the_notice_in_both_orientations),
        TEST_CASE(every_screen_title_fits_the_header_at_every_size_and_orientation),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(the_reading_options_title_fits_beside_the_double_back_hint),
#endif
        TEST_CASE(every_empty_screen_message_wraps_whole_at_every_size_and_orientation),
        TEST_CASE(every_month_title_and_clock_hint_fits_at_every_size_and_orientation),
        TEST_CASE(every_toast_is_shown_whole_at_every_size_and_orientation),
        TEST_CASE(every_home_item_name_and_its_toasts_fit_at_every_size_and_orientation),
        TEST_CASE(a_toast_taller_than_one_line_stays_on_screen),
        TEST_CASE(every_export_status_fits_its_screen_at_every_size_and_orientation),
        TEST_CASE(every_bluetooth_hint_fits_three_lines_in_portrait_and_one_in_landscape),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
