#include "calendar_screen.h"

#include "clock_screen.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "gfx/text.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/navigation.h"
#include "wall_time.h"

enum {
    TITLE_CAPACITY = 48,
    NAME_OVERLAP = 2,
    SHORT_NAME_LETTERS = 2,
    NUMBER_CAPACITY = 4,
    MONTH_ARGUMENTS = 2,
    COMPACT_DAY_ASCENT = 14,
    COMPACT_DAY_DESCENT = 3
};

_Static_assert(STR_SUNDAY_SHORT - STR_MONDAY_SHORT == CALENDAR_WEEK_DAYS - 1,
               "short weekdays are in order");

static const char WIDEST_DAY[] = "28";

static int fitting_cell(const Theme *theme, Rect room, uint8_t weeks, const Font **font)
{
    int body = font_line_height(theme->fonts.body);
    int small = font_line_height(theme->fonts.small);
    int pad = theme->metrics.padding;
    int height = room.height / weeks;
    bool roomy =
        height >= body && room.width >= text_width(theme->fonts.body, WIDEST_DAY) + pad / 2;
    *font = roomy ? theme->fonts.body : theme->fonts.small;
    if (BOARD_COMPACT_DISPLAY && height < small) {
        static Font day_font;
        day_font = *theme->fonts.small;
        day_font.ascent = COMPACT_DAY_ASCENT;
        day_font.descent = COMPACT_DAY_DESCENT;
        *font = &day_font;
    }
    int line = font_line_height(*font) + pad;
    return height < line ? height : line;
}

static int hint_lines(const Theme *theme, int width)
{
    return BOARD_INPUT_HAS_WHEEL
               ? 1
               : label_wrap_count(theme->fonts.small, i18n_text(STR_CALENDAR_HINT), width);
}

CalendarLayout calendar_screen_layout(const Theme *theme, uint8_t weeks)
{
    Rect content = theme_content_area(theme);
    int pad = theme->metrics.padding;
    int small = font_line_height(theme->fonts.small);
    int width = content.width - 2 * pad;
    int inset = BOARD_COMPACT_DISPLAY && theme_is_portrait(theme) ? 1 : pad;
    int cell_width = (content.width - 2 * inset) / CALENDAR_WEEK_DAYS;
    int left = (content.width - cell_width * CALENDAR_WEEK_DAYS) / 2;
    int lines = hint_lines(theme, width);
    int gap = (content.height - (weeks + 1 + lines) * small) / 3;
    gap = gap < 1 ? 1 : gap > pad / 2 ? pad / 2 : gap;
    Rect hint = {pad, content.y + content.height - lines * small - gap, width, lines * small};
    Rect names = {left, content.y + gap, cell_width * CALENDAR_WEEK_DAYS, small};
    int room = hint.y - names.y - names.height - gap;
    const Font *font = theme->fonts.body;
    int cell_height = fitting_cell(theme, (Rect){0, 0, cell_width, room}, weeks, &font);
    Rect grid = {left, names.y + names.height + (room - cell_height * weeks) / 2, names.width,
                 cell_height * weeks};
    return (CalendarLayout){.names = names,
                            .grid = grid,
                            .hint = hint,
                            .cell_width = cell_width,
                            .cell_height = cell_height,
                            .font = font};
}

Rect calendar_screen_cell(const CalendarLayout *layout, int index)
{
    int column = index % CALENDAR_WEEK_DAYS;
    column = i18n_is_rtl() ? CALENDAR_WEEK_DAYS - 1 - column : column;
    return (Rect){layout->grid.x + column * layout->cell_width,
                  layout->grid.y + index / CALENDAR_WEEK_DAYS * layout->cell_height,
                  layout->cell_width, layout->cell_height};
}

static void draw_centered(Canvas *canvas, TextStyle style, Rect area, const char *text)
{
    label_draw(canvas, style,
               (Label){.area = label_centered_area(style.font, area, text), .text = text});
}

static void month_title(CalendarMonth month, char *text, size_t capacity)
{
    char year[NUMBER_CAPACITY + 2];
    StringBuilder year_text = string_builder_make(year, sizeof year);
    string_builder_append_unsigned(&year_text, month.year);
    const char *arguments[MONTH_ARGUMENTS] = {i18n_text(clock_screen_month(month.month)), year};
    StringBuilder builder = string_builder_make(text, capacity);
    i18n_format(&builder, STR_CALENDAR_MONTH, arguments, MONTH_ARGUMENTS);
}

static const char *weekday(int day)
{
    return i18n_text((StringId)(STR_MONDAY_SHORT + day));
}

static bool names_fit(const Font *font, int width)
{
    int day = 0;
    while (day < CALENDAR_WEEK_DAYS && text_width(font, weekday(day)) <= width) {
        day++;
    }
    return day == CALENDAR_WEEK_DAYS;
}

static void draw_names(Canvas *canvas, const Theme *theme, const CalendarLayout *layout)
{
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    bool whole = names_fit(style.font, layout->cell_width + NAME_OVERLAP);
    for (int day = 0; day < CALENDAR_WEEK_DAYS; day++) {
        const char *name = weekday(day);
        const char *end = name;
        for (int letter = 0; *end != '\0' && (whole || letter < SHORT_NAME_LETTERS); letter++) {
            (void)utf8_next(&end);
        }
        Rect cell = calendar_screen_cell(layout, day);
        int spare = cell.width - text_width_until(style.font, name, end);
        Point pen = {cell.x + spare / 2, label_baseline(style.font, layout->names)};
        text_draw_span(canvas, style, pen, (TextSpan){name, (size_t)(end - name)});
    }
}

static void draw_day(Canvas *canvas, const Theme *theme, Rect cell, const CalendarLayout *layout,
                     int day, bool today)
{
    char number[NUMBER_CAPACITY];
    StringBuilder builder = string_builder_make(number, sizeof number);
    string_builder_append_unsigned(&builder, (uint32_t)day);
    Color ink = today ? theme->colors.selection_text : theme->colors.text;
    if (today) {
        int side = cell.width < cell.height ? cell.width : cell.height;
        canvas_fill_rect(
            canvas,
            (Rect){cell.x + (cell.width - side) / 2, cell.y + (cell.height - side) / 2, side, side},
            theme->colors.selection_background);
    }
    draw_centered(canvas, (TextStyle){layout->font, ink, false}, cell, number);
}

static int today_in(CalendarMonth month)
{
    WallNow now = wall_time_now();
    CalendarDate today = calendar_date(now.local_s / CALENDAR_DAY_SECONDS);
    return now.known && today.year == month.year && today.month == month.month ? today.day : 0;
}

static void draw_month(Canvas *canvas, const CalendarScreen *calendar)
{
    const Theme *theme = calendar->config.theme;
    CalendarGrid grid = calendar_grid(calendar->shown);
    CalendarLayout layout = calendar_screen_layout(theme, grid.weeks);
    int today = today_in(calendar->shown);
    draw_names(canvas, theme, &layout);
    for (int day = 1; day <= grid.days; day++) {
        Rect cell = calendar_screen_cell(&layout, grid.first_column + day - 1);
        draw_day(canvas, theme, cell, &layout, day, day == today);
    }
#if BOARD_INPUT_HAS_WHEEL
    static const FooterHint HINTS[] = {{FOOTER_KEY_VOL, STR_SET_CLOCK_MONTH},
                                       {FOOTER_KEY_PLAY, STR_RECAP_THIS_MONTH}};
    footer_hints_draw_inline(canvas, theme, layout.hint,
                             (FooterHints){.items = HINTS + !calendar->screen.center_back,
                                           .count = 1,
                                           .align = FOOTER_ALIGN_CENTER});
#else
    label_draw_wrapped(canvas, (TextStyle){theme->fonts.small, theme->colors.text_tertiary, false},
                       (Label){layout.hint, i18n_text(STR_CALENDAR_HINT)});
#endif
}

static void draw(void *context, Canvas *canvas)
{
    CalendarScreen *calendar = context;
    const Theme *theme = calendar->config.theme;
    Rect content = theme_content_area(theme);
    char title[TITLE_CAPACITY];
    canvas_fill_rect(canvas, content, theme->colors.background);
    calendar->screen.header_title_width = 0;
    if (!wall_time_now().known) {
        header_draw(canvas, theme, i18n_text(STR_CALENDAR));
        clock_screen_draw_unknown(canvas, theme, content);
        return;
    }
    month_title(calendar->shown, title, sizeof title);
    calendar->screen.header_title_width = (uint16_t)text_width(theme->fonts.header, title);
    header_draw(canvas, theme, title);
    draw_month(canvas, calendar);
}

static CalendarMonth this_month(void)
{
    CalendarDate today = calendar_date(wall_time_now().local_s / CALENDAR_DAY_SECONDS);
    return (CalendarMonth){today.year, today.month};
}

static void show(CalendarScreen *calendar, CalendarMonth month)
{
    calendar->shown = month;
#if BOARD_INPUT_HAS_WHEEL
    CalendarMonth now = this_month();
    calendar->screen.center_back = month.year == now.year && month.month == now.month;
#endif
}

static void enter(void *context, uint32_t now_ms)
{
    (void)now_ms;
    show(context, this_month());
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    CalendarScreen *calendar = context;
    (void)now_ms;
    switch (navigation_from_key(event).intent) {
    case NAVIGATION_PREVIOUS:
        show(calendar, calendar_step(calendar->shown, -1));
        return screen_action_none();
    case NAVIGATION_NEXT:
        show(calendar, calendar_step(calendar->shown, 1));
        return screen_action_none();
    case NAVIGATION_SELECT:
        show(calendar, this_month());
        return screen_action_none();
    default:
        return navigation_exit_action(event);
    }
}

Screen *calendar_screen_init(CalendarScreen *calendar, CalendarScreenConfig config)
{
    *calendar = (CalendarScreen){.config = config, .shown = this_month()};
    calendar->screen = (Screen){.title = i18n_text(STR_CALENDAR),
                                .context = calendar,
#if BOARD_INPUT_HAS_WHEEL
                                .wheel_pages = true,
#endif
                                .enter = enter,
                                .handle_key = handle_key,
                                .draw = draw};
    return &calendar->screen;
}
