#include "core/clock_face.h"
#include "core/i18n.h"
#include "set_clock_screen.h"

void set_clock_number(StringBuilder *text, uint32_t value, int width)
{
    if (width == 2 && value < 10) {
        string_builder_append_char(text, '0');
    }
    string_builder_append_unsigned(text, value);
}

static void date_text(StringBuilder *text, CalendarDate date)
{
    set_clock_number(text, date.year, 4);
    string_builder_append_char(text, '-');
    set_clock_number(text, date.month, 2);
    string_builder_append_char(text, '-');
    set_clock_number(text, date.day, 2);
}

const char *set_clock_screen_summary(const Settings *settings)
{
    static char summary[SET_CLOCK_TEXT_CAPACITY];
    HalWallTime wall = hal_clock_wall();
    StringBuilder text = string_builder_make(summary, sizeof summary);
    if (wall.source == HAL_WALL_UNKNOWN) {
        string_builder_append(&text, i18n_text(STR_SET_CLOCK_NOT_SET));
    } else {
        uint32_t local = clock_local_seconds(wall.utc_s, wall.offset_minutes);
        date_text(&text, calendar_date(local / CALENDAR_DAY_SECONDS));
        string_builder_append_char(&text, ' ');
        clock_face_text(&text, clock_face(local, settings->clock_24h));
    }
    return summary;
}
