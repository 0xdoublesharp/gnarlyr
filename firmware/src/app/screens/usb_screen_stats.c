#include "usb_screen_parts.h"

#include "core/i18n.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "ui/label.h"

enum {
    ROW_VALUE,
    ROW_HEADING,
    ROW_SECTION,
    SECTOR_BYTES = 512,
    BYTES_PER_KB = 1000,
    DB_STEPS = 256,
    TENTHS = 10,
    FIXED_ONE = 65536,
    FEEDBACK_PLACES = 10000,
    HEX_DIGIT = 16,
    WIDE_COLUMNS = 2
};

typedef enum StatField {
    FIELD_NONE,
    FIELD_READ,
    FIELD_WRITTEN,
    FIELD_COMMANDS,
    FIELD_PER_COMMAND,
    FIELD_FREE,
    FIELD_PEAK,
    FIELD_AVERAGE,
    FIELD_BUSY,
    FIELD_ERRORS,
    FIELD_LINK,
    FIELD_TIME,
    FIELD_FORMAT,
    FIELD_INTERFACE,
    FIELD_BUFFER,
    FIELD_CLOCK,
    FIELD_FEEDBACK,
    FIELD_UNDERRUNS,
    FIELD_OVERRUNS,
    FIELD_OUTPUT,
    FIELD_GAIN,
    FIELD_HOST,
    FIELD_DATA,
    FIELD_DAC_TIME
} StatField;

typedef struct StatSpec {
    uint8_t kind;
    uint8_t lun;
    uint8_t field;
    StringId name;
} StatSpec;

typedef struct StatTable {
    const StatSpec *rows;
    int count;
} StatTable;

typedef struct StatPlace {
    int page;
    int column;
    int line;
} StatPlace;

typedef struct StatGrid {
    Rect area;
    int columns;
    int lines;
    int width;
    int line;
} StatGrid;

#define DRIVE_ROWS(lun, title)                                                                     \
    {ROW_HEADING, lun, FIELD_NONE, title}, {ROW_VALUE, lun, FIELD_READ, STR_USB_STAT_READ},        \
        {ROW_VALUE, lun, FIELD_WRITTEN, STR_USB_STAT_WRITTEN},                                     \
        {ROW_VALUE, lun, FIELD_COMMANDS, STR_USB_STAT_COMMANDS},                                   \
        {ROW_VALUE, lun, FIELD_PER_COMMAND, STR_USB_STAT_PER_COMMAND},                             \
    {                                                                                              \
        ROW_VALUE, lun, FIELD_FREE, STR_USB_STAT_FREE                                              \
    }

static const StatSpec STORAGE_ROWS[] = {
    DRIVE_ROWS(0, STR_USB_STAT_INTERNAL),
    DRIVE_ROWS(1, STR_USB_STAT_CARD),
    {ROW_SECTION, 0, FIELD_PEAK, STR_USB_STAT_PEAK},
    {ROW_VALUE, 0, FIELD_AVERAGE, STR_USB_STAT_AVERAGE},
    {ROW_VALUE, 0, FIELD_BUSY, STR_USB_STAT_BUSY},
    {ROW_VALUE, 0, FIELD_ERRORS, STR_USB_STAT_ERRORS},
    {ROW_VALUE, 0, FIELD_LINK, STR_USB_STAT_LINK},
    {ROW_VALUE, 0, FIELD_TIME, STR_USB_DAC_TIME},
};

static const StatSpec DAC_ROWS[] = {
    {ROW_SECTION, 0, FIELD_FORMAT, STR_USB_DAC_FORMAT},
    {ROW_VALUE, 0, FIELD_INTERFACE, STR_USB_DAC_INTERFACE},
    {ROW_VALUE, 0, FIELD_BUFFER, STR_USB_DAC_BUFFER},
    {ROW_VALUE, 0, FIELD_CLOCK, STR_USB_DAC_CLOCK},
    {ROW_VALUE, 0, FIELD_FEEDBACK, STR_USB_DAC_FEEDBACK},
    {ROW_VALUE, 0, FIELD_UNDERRUNS, STR_USB_DAC_UNDERRUNS},
    {ROW_VALUE, 0, FIELD_OVERRUNS, STR_USB_DAC_OVERRUNS},
    {ROW_VALUE, 0, FIELD_OUTPUT, STR_OUTPUT},
    {ROW_VALUE, 0, FIELD_GAIN, STR_GAIN},
    {ROW_VALUE, 0, FIELD_HOST, STR_USB_DAC_HOST},
    {ROW_VALUE, 0, FIELD_DATA, STR_USB_DAC_DATA},
    {ROW_VALUE, 0, FIELD_DAC_TIME, STR_USB_DAC_TIME},
};

static const UsbSceneDrive *drive_of(const UsbPainter *painter, uint8_t lun)
{
    return &painter->scene->drives[lun < USB_SCENE_DRIVES ? lun : 0];
}

static const UsbSceneUsage *usage_of(const UsbPainter *painter, uint8_t lun)
{
    return &painter->scene->usage[lun < USB_SCENE_DRIVES ? lun : 0];
}

static void format_counts(char *text, StringId id, uint32_t first, uint32_t second)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    i18n_format_counts(&builder, id, first, second);
}

static void format_pair(char *text, StringId id, const char *first, const char *second)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    const char *arguments[] = {first, second};
    i18n_format(&builder, id, arguments, 2);
}

static void fill_commands(const UsbSceneUsage *drive, char *text)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    string_builder_append_unsigned(&builder, drive->reads);
    string_builder_append(&builder, " / ");
    string_builder_append_unsigned(&builder, drive->writes);
}

static void fill_per_command(const UsbSceneUsage *drive, char *text)
{
    uint32_t commands = drive->reads + drive->writes;
    uint64_t bytes = ((uint64_t)drive->read_sectors + drive->written_sectors) * SECTOR_BYTES;
    uint64_t each = commands == 0 ? 0 : (bytes / commands + BYTES_PER_KB / 2) / BYTES_PER_KB;
    format_counts(text, STR_USB_KB, (uint32_t)each, 0);
}

static void fill_rate(char *text, uint32_t kilobytes_per_second)
{
    char number[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_rate_text(number, kilobytes_per_second);
    usb_screen_format_one(text, STR_USB_MB_S, number);
}

static char hex_digit(uint32_t value)
{
    return (char)(value < TENTHS ? '0' + value : 'A' + value - TENTHS);
}

static void append_hex(StringBuilder *builder, uint8_t value)
{
    string_builder_append_char(builder, hex_digit(value / HEX_DIGIT));
    string_builder_append_char(builder, hex_digit(value % HEX_DIGIT));
}

static void fill_errors(const UsbSceneLink *link, char *text)
{
    if (link->errors == 0) {
        usb_screen_number_text(text, 0);
        return;
    }
    char count[USB_SCREEN_NUMBER_CAPACITY];
    char sense[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_number_text(count, link->errors);
    StringBuilder code = string_builder_make(sense, sizeof sense);
    append_hex(&code, link->sense_key);
    string_builder_append_char(&code, '/');
    append_hex(&code, link->sense_code);
    format_pair(text, STR_USB_ERRORS_VALUE, count, sense);
}

static void fill_buffer(const UsbSceneDac *dac, char *text)
{
    char average[USB_SCREEN_NUMBER_CAPACITY];
    char low[USB_SCREEN_NUMBER_CAPACITY];
    char high[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_number_text(average, dac->buffer_average_ms);
    usb_screen_number_text(low, dac->buffer_low_ms);
    usb_screen_number_text(high, dac->buffer_high_ms);
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    const char *arguments[] = {average, low, high};
    i18n_format(&builder, STR_USB_DAC_BUFFER_RANGE, arguments, 3);
}

static void fill_clock(const UsbSceneDac *dac, char *text)
{
    char number[USB_SCREEN_NUMBER_CAPACITY];
    StringBuilder builder = string_builder_make(number, sizeof number);
    int32_t value = dac->drift_ppm;
    string_builder_append_char(&builder, value < 0 ? '-' : '+');
    string_builder_append_unsigned(&builder, (uint32_t)(value < 0 ? -value : value));
    usb_screen_format_one(text, STR_USB_DAC_PPM, number);
}

static void fill_feedback(const UsbSceneDac *dac, char *text)
{
    if (!dac->asynchronous) {
        usb_screen_format_one(text, STR_USB_DAC_ADAPTIVE, "");
        return;
    }
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    uint32_t places =
        (uint32_t)((uint64_t)(dac->feedback % FIXED_ONE) * FEEDBACK_PLACES / FIXED_ONE);
    string_builder_append_unsigned(&builder, dac->feedback / FIXED_ONE);
    string_builder_append_char(&builder, '.');
    for (uint32_t digit = FEEDBACK_PLACES / TENTHS; digit > 0; digit /= TENTHS) {
        string_builder_append_char(&builder, (char)('0' + places / digit % TENTHS));
    }
}

static void fill_output(const UsbSceneDac *dac, char *text)
{
    StringId id = dac->jack == HAL_AUDIO_JACK_BALANCED ? STR_JACK_44 : STR_ABOUT_NONE;
    usb_screen_format_one(text, dac->jack == HAL_AUDIO_JACK_SINGLE_ENDED ? STR_JACK_35 : id, "");
}

static void fill_gain(const UsbSceneDac *dac, char *text)
{
    char value[USB_SCREEN_NUMBER_CAPACITY];
    StringBuilder hex = string_builder_make(value, sizeof value);
    string_builder_append(&hex, "0x");
    append_hex(&hex, dac->gain_register);
    static const StringId GAINS[] = {STR_GAIN_LOW, STR_GAIN_HIGH, STR_GAIN_MEDIUM};
    format_pair(text, STR_USB_DAC_GAIN_VALUE, i18n_text(GAINS[dac->gain]), value);
}

static void fill_host(const UsbSceneDac *dac, char *text)
{
    if (dac->host_muted) {
        usb_screen_format_one(text, STR_USB_DAC_MUTED_VALUE, "");
        return;
    }
    int32_t tenths = dac->host_volume * TENTHS / DB_STEPS;
    uint32_t size = (uint32_t)(tenths < 0 ? -tenths : tenths);
    char number[USB_SCREEN_NUMBER_CAPACITY];
    StringBuilder builder = string_builder_make(number, sizeof number);
    if (tenths == 0) {
        string_builder_append_char(&builder, '0');
    } else {
        string_builder_append_char(&builder, tenths < 0 ? '-' : '+');
        usb_screen_append_tenths(&builder, size);
    }
    usb_screen_format_one(text, STR_EQ_GAIN, number);
}

static void fill_drive_field(const UsbSceneUsage *drive, uint8_t field, char *text)
{
    if (field == FIELD_COMMANDS) {
        fill_commands(drive, text);
        return;
    }
    if (field == FIELD_PER_COMMAND) {
        fill_per_command(drive, text);
        return;
    }
    uint32_t sectors = field == FIELD_READ      ? drive->read_sectors
                       : field == FIELD_WRITTEN ? drive->written_sectors
                                                : drive->free_sectors;
    if (field == FIELD_FREE && sectors == USB_SCENE_FREE_UNKNOWN) {
        usb_screen_format_one(text, STR_USB_UNKNOWN, "");
        return;
    }
    usb_screen_size_text(text, sectors);
}

static void fill_link_field(const UsbScene *scene, uint8_t field, char *text)
{
    if (field == FIELD_PEAK || field == FIELD_AVERAGE) {
        fill_rate(text, field == FIELD_PEAK ? scene->meter.peak : usb_meter_average(&scene->meter));
    } else if (field == FIELD_BUSY) {
        format_counts(text, STR_POWER_PERCENT, scene->link.busy_percent, 0);
    } else if (field == FIELD_ERRORS) {
        fill_errors(&scene->link, text);
    } else if (field == FIELD_LINK) {
        format_counts(text, scene->high_speed ? STR_USB_LINK_HIGH : STR_USB_LINK_FULL,
                      scene->link.packet, 0);
    } else {
        usb_screen_time_text(text, scene->link.seconds);
    }
}

static void fill_dac_counts(const UsbSceneDac *dac, uint8_t field, char *text)
{
    if (field == FIELD_FORMAT) {
        format_counts(text, STR_USB_DAC_EXACT, dac->rate, dac->bits);
    } else if (field == FIELD_INTERFACE) {
        format_counts(text, dac->asynchronous ? STR_USB_DAC_UAC2 : STR_USB_DAC_UAC1, dac->alt,
                      dac->channels);
    } else if (field == FIELD_DATA) {
        format_counts(text, STR_USB_KB_S, dac->data_rate, 0);
    } else if (field == FIELD_DAC_TIME) {
        usb_screen_time_text(text, dac->seconds);
    } else {
        usb_screen_number_text(text, field == FIELD_UNDERRUNS ? dac->underruns : dac->overruns);
    }
}

static void fill_dac_field(const UsbSceneDac *dac, uint8_t field, char *text)
{
    switch (field) {
    case FIELD_BUFFER:
        fill_buffer(dac, text);
        return;
    case FIELD_CLOCK:
        fill_clock(dac, text);
        return;
    case FIELD_FEEDBACK:
        fill_feedback(dac, text);
        return;
    case FIELD_OUTPUT:
        fill_output(dac, text);
        return;
    case FIELD_GAIN:
        fill_gain(dac, text);
        return;
    case FIELD_HOST:
        fill_host(dac, text);
        return;
    default:
        fill_dac_counts(dac, field, text);
        return;
    }
}

static void fill_field(const UsbPainter *painter, const StatSpec *spec, char *text)
{
    if (spec->field >= FIELD_FORMAT) {
        fill_dac_field(&painter->scene->dac, spec->field, text);
    } else if (spec->field >= FIELD_PEAK) {
        fill_link_field(painter->scene, spec->field, text);
    } else {
        fill_drive_field(usage_of(painter, spec->lun), spec->field, text);
    }
}

static StatTable table_of(const UsbPainter *painter)
{
    if (painter->status.view == APP_USB_DAC) {
        return (StatTable){DAC_ROWS, (int)(sizeof DAC_ROWS / sizeof DAC_ROWS[0])};
    }
    return (StatTable){STORAGE_ROWS, (int)(sizeof STORAGE_ROWS / sizeof STORAGE_ROWS[0])};
}

static bool shown(const UsbPainter *painter, const StatSpec *spec)
{
    return spec->kind != ROW_VALUE || spec->field == FIELD_NONE || spec->field >= FIELD_PEAK ||
           drive_of(painter, spec->lun)->state != USB_SCENE_DRIVE_ABSENT;
}

static StatGrid grid_of(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    StatGrid grid = {.area = usb_screen_content(theme, &painter->layout),
                     .columns =
                         BOARD_COMPACT_DISPLAY || theme_is_portrait(theme) ? 1 : WIDE_COLUMNS,
                     .line = font_line_height(theme->fonts.small)};
    grid.lines = grid.area.height / grid.line;
    grid.lines = grid.lines < 1 ? 1 : grid.lines;
    grid.width = (grid.area.width - (grid.columns - 1) * theme->metrics.padding) / grid.columns;
    return grid;
}

static void next_column(StatPlace *place, const StatGrid *grid)
{
    place->line = 0;
    place->column++;
    if (place->column == grid->columns) {
        place->column = 0;
        place->page++;
    }
}

static int line_span(const UsbPainter *painter, const StatSpec *spec, const StatGrid *grid)
{
    bool narrow = BOARD_COMPACT_DISPLAY && theme_is_portrait(painter->theme) && grid->lines >= 2;
    bool long_value = (HAL_DISPLAY_SHORT_SIDE == 170 && spec->field == FIELD_COMMANDS) ||
                      spec->field == FIELD_ERRORS || spec->field == FIELD_LINK;
    return narrow && long_value ? 2 : 1;
}

static int section_length(const UsbPainter *painter, StatTable table, int first,
                          const StatGrid *grid)
{
    int length = 0;
    for (int index = first; index < table.count; index++) {
        if (index > first && table.rows[index].kind != ROW_VALUE) {
            break;
        }
        const StatSpec *spec = &table.rows[index];
        length += shown(painter, spec) ? line_span(painter, spec, grid) : 0;
    }
    return length;
}

static void place_row(const UsbPainter *painter, StatTable table, int index, StatPlace *place,
                      const StatGrid *grid)
{
    bool opens = table.rows[index].kind != ROW_VALUE;
    int span = opens ? section_length(painter, table, index, grid)
                     : line_span(painter, &table.rows[index], grid);
    if (place->line > 0 && place->line + span > grid->lines) {
        next_column(place, grid);
    }
}

static void advance(StatPlace *place, const StatGrid *grid, int span)
{
    place->line += span;
    if (place->line == grid->lines) {
        next_column(place, grid);
    }
}

static void heading_note(const UsbPainter *painter, uint8_t lun, char *text)
{
    const UsbSceneDrive *drive = drive_of(painter, lun);
    text[0] = '\0';
    if (drive->state == USB_SCENE_DRIVE_ABSENT) {
        usb_screen_format_one(text, STR_USB_NO_CARD, "");
    } else if (drive->state == USB_SCENE_DRIVE_EJECTED) {
        usb_screen_format_one(text, STR_USB_EJECTED, "");
    }
}

static void draw_heading(const UsbPainter *painter, Rect row, const StatSpec *spec)
{
    const Theme *theme = painter->theme;
    char note[USB_SCREEN_TEXT_CAPACITY];
    heading_note(painter, spec->lun, note);
    Color ink = usb_screen_tint(theme->colors.accent, theme->colors.text);
    const Font *font = theme->fonts.small;
    int width = text_width(font, note);
    width = width < row.width ? width : row.width;
    Rect name = row;
    if (width > 0) {
        name.width -= width + theme->metrics.padding / 2;
    }
    usb_screen_text(painter, name, (TextStyle){font, ink, false}, i18n_text(spec->name));
    canvas_fill_rect(painter->canvas, (Rect){row.x, row.y + row.height - 1, row.width, 1},
                     usb_screen_tint(theme->colors.divider, theme->colors.accent));
    if (width > 0) {
        usb_screen_text(painter, (Rect){row.x + row.width - width, row.y, width, row.height},
                        (TextStyle){font, theme->colors.text_secondary, false}, note);
    }
}

static void draw_row(const UsbPainter *painter, Rect row, const StatSpec *spec)
{
    if (spec->kind == ROW_HEADING) {
        draw_heading(painter, row, spec);
        return;
    }
    char value[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_service(painter->scene);
    fill_field(painter, spec, value);
    const char *name = i18n_text(spec->name);
#if BOARD_COMPACT_DISPLAY
    const Theme *theme = painter->theme;
    const Font *font = theme->fonts.small;
    int line = font_line_height(font);
    if (row.height > line) {
        Rect title = {row.x, row.y, row.width, line};
        usb_screen_text(painter, title, (TextStyle){font, theme->colors.text_secondary, false},
                        name);
        row.y += line;
        row.height -= line;
        name = "";
    }
#endif
    usb_screen_row(painter, row, name, value);
}

static Rect cell_at(const StatGrid *grid, StatPlace place, int gap, int span)
{
    return (Rect){grid->area.x + place.column * (grid->width + gap),
                  grid->area.y + place.line * grid->line, grid->width, span * grid->line};
}

static int lay_out(const UsbPainter *painter, int page)
{
    StatTable table = table_of(painter);
    StatGrid grid = grid_of(painter);
    StatPlace place = {0, 0, 0};
    for (int index = 0; index < table.count; index++) {
        const StatSpec *spec = &table.rows[index];
        if (!shown(painter, spec)) {
            continue;
        }
        place_row(painter, table, index, &place, &grid);
        int span = line_span(painter, spec, &grid);
        Rect cell = cell_at(&grid, place, painter->theme->metrics.padding, span);
        if (place.page == page && painter->canvas != NULL && usb_screen_touches(painter, cell)) {
            draw_row(painter, cell, spec);
        }
        advance(&place, &grid, span);
    }
    return place.line == 0 && place.column == 0 ? place.page : place.page + 1;
}

int usb_screen_stats_pages(const UsbPainter *painter)
{
    return lay_out(painter, -1);
}

void usb_screen_draw_stats(const UsbPainter *painter)
{
    if (usb_screen_touches(painter, usb_screen_content(painter->theme, &painter->layout))) {
        lay_out(painter, painter->scene->page - 1);
    }
}
