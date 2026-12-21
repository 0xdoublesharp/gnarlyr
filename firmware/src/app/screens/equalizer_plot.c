#include "equalizer_plot.h"

#include "core/i18n.h"
#include "ui/label.h"

enum {
    NUMBER_CAPACITY = 24,
    CAPTION_CAPACITY = 64,
    LOG_BITS = 8,
    LOG_UNIT = 1 << LOG_BITS,
    LOG_NORMAL_BITS = 16,
    MIDDLE_LABEL_ROOM = 180
};

static const void *response_owner;
static EqualizerResponse response_buffer;

EqualizerResponse *equalizer_plot_response(const void *owner)
{
    response_owner = owner;
    return &response_buffer;
}

bool equalizer_plot_current(const void *owner)
{
    return owner == response_owner;
}

static const char *const BAND_LABELS[SETTINGS_EQUALIZER_BANDS] = {
    "31 Hz", "62 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz"};

const char *equalizer_plot_band_name(int band)
{
    return BAND_LABELS[band];
}

static void decimal(char *text, int tenth_db)
{
    StringBuilder builder = string_builder_make(text, NUMBER_CAPACITY);
    int magnitude = tenth_db < 0 ? -tenth_db : tenth_db;
    if (tenth_db == 0) {
        string_builder_append_unsigned(&builder, 0);
        return;
    }
    string_builder_append_char(&builder, tenth_db < 0 ? '-' : '+');
    string_builder_append_unsigned(&builder, (uint32_t)(magnitude / 10));
    string_builder_append_char(&builder, '.');
    string_builder_append_unsigned(&builder, (uint32_t)(magnitude % 10));
}

void equalizer_plot_gain(char *text, size_t capacity, int tenth_db)
{
    char number[NUMBER_CAPACITY];
    decimal(number, tenth_db);
    StringBuilder builder = string_builder_make(text, capacity);
    i18n_format_text(&builder, STR_EQ_GAIN, number);
}

static int figure_width(const Font *font, const char *text)
{
    return text_style_width((TextStyle){.font = font, .tabular = true}, text);
}

static int preamp_width(const Font *font)
{
    char caption[CAPTION_CAPACITY];
    StringBuilder builder = string_builder_make(caption, sizeof caption);
    i18n_format_text(&builder, STR_EQ_PREAMP, "-60.0");
    return figure_width(font, caption);
}

static void place_preamp(const Theme *theme, FooterHints hints, EqualizerPlotLayout *layout)
{
    int pad = theme->metrics.padding;
    int small = layout->reference.height;
    Rect bar = layout->hint;
    layout->preamp = layout->reference;
    if (bar.height == 0 || BOARD_DISPLAY_WIDTH * 3 <= BOARD_DISPLAY_HEIGHT * 4) {
        layout->preamp.y -= small;
        return;
    }
    int room = layout->list.width - pad;
    int caption = preamp_width(theme->fonts.small);
    room = caption > room ? caption : room;
    if (footer_hints_lines(theme, hints, bar.width - 3 * pad - room) == 1) {
        layout->preamp = (Rect){pad, bar.y + (bar.height - small) / 2, room, small};
    } else {
        layout->reference.width = 0;
    }
}

static void landscape_layout(const Theme *theme, FooterHints hints, bool browser,
                             EqualizerPlotLayout *layout)
{
    int pad = theme->metrics.padding;
    int title = layout->primary.height;
    int top = layout->primary.y;
    int column = theme->metrics.screen_width * 3 / 8;
    int right = column + pad;
    int chart_width = theme->metrics.screen_width - right - pad;
    int chart = browser ? top + title + pad : top;
    layout->list = (Rect){0, top - pad, column, layout->hint.y - top + pad};
    layout->secondary = (Rect){pad, top + title + pad / 2, column - 2 * pad, title};
    layout->primary = browser ? (Rect){right, top, chart_width, title}
                              : (Rect){pad, top, column - 2 * pad, title};
    layout->reference.x = right;
    layout->reference.width = chart_width;
    place_preamp(theme, hints, layout);
    int floor = layout->preamp.y < layout->reference.y ? layout->preamp.y : layout->reference.y;
    layout->plot = (Rect){right, chart, chart_width, floor - pad / 2 - chart};
}

static void portrait_layout(const Theme *theme, bool browser, EqualizerPlotLayout *layout)
{
    Rect top = layout->primary;
    int pad = top.x;
    int list_height = browser ? 3 * theme->metrics.row_height : 0;
    layout->list = (Rect){pad, top.y, top.width, list_height};
    layout->primary.y += list_height + (browser ? pad : 0);
    layout->secondary =
        (Rect){pad, layout->primary.y + top.height + pad / 2, top.width, top.height};
    int chart = (browser ? layout->primary.y : layout->secondary.y) + top.height + pad;
    layout->plot = (Rect){pad, chart, top.width, layout->preamp.y - pad - chart};
}

EqualizerPlotLayout equalizer_plot_layout(const Theme *theme, FooterHints hints, bool browser)
{
    int pad = theme->metrics.padding;
    int width = theme->metrics.screen_width - 2 * pad;
    int small = font_line_height(theme->fonts.small);
    int hint_height = footer_hints_height(theme, hints);
    int bottom = theme->metrics.screen_height - hint_height - pad;
    EqualizerPlotLayout layout = {
        .hint = {0, bottom + pad, theme->metrics.screen_width, hint_height},
        .primary = {pad, theme->metrics.header_height + pad, width,
                    font_line_height(theme->fonts.title)},
        .preamp = {pad, bottom - 2 * small, width, small},
        .reference = {pad, bottom - small, width, small}};
    if (theme_is_portrait(theme)) {
        portrait_layout(theme, browser, &layout);
    } else {
        landscape_layout(theme, hints, browser, &layout);
    }
    return layout;
}

static int logarithm(uint16_t hz)
{
    uint32_t value = (uint32_t)hz << LOG_NORMAL_BITS;
    int result = 0;
    while (value >= (UINT32_C(2) << LOG_NORMAL_BITS)) {
        value >>= 1;
        result += LOG_UNIT;
    }
    for (int bit = LOG_UNIT / 2; bit > 0; bit >>= 1) {
        value = (uint32_t)((uint64_t)value * value >> LOG_NORMAL_BITS);
        if (value >= (UINT32_C(2) << LOG_NORMAL_BITS)) {
            value >>= 1;
            result += bit;
        }
    }
    return result;
}

static int frequency_x(Rect area, uint16_t hz)
{
    int low = logarithm(PARAMETRIC_MIN_HZ);
    int high = logarithm(PARAMETRIC_MAX_HZ);
    return area.x + (logarithm(hz) - low) * (area.width - 1) / (high - low);
}

static Point response_point(Rect area, const EqualizerResponse *response, int point)
{
    int half = (area.height - 1) / 2;
    int gain = response->gain_tenth_db[point];
    uint16_t hz = response->frequency_hz[point] != 0 ? response->frequency_hz[point]
                                                     : equalizer_response_frequency(point);
    return (Point){frequency_x(area, hz), area.y + half - gain * half / response->range_tenth_db};
}

static void segment(Canvas *canvas, Point from, Point to, Color color)
{
    int dx = to.x - from.x;
    int dy = to.y >= from.y ? to.y - from.y : from.y - to.y;
    int step = to.y >= from.y ? 1 : -1;
    int error = dx - dy;
    for (;;) {
        canvas_fill_rect(canvas, (Rect){from.x, from.y, 1, 1}, color);
        if (from.x == to.x && from.y == to.y) {
            return;
        }
        int twice = 2 * error;
        if (twice > -dy) {
            error -= dy;
            from.x++;
        }
        if (twice < dx) {
            error += dx;
            from.y += step;
        }
    }
}

static void frequency_label(Canvas *canvas, const Theme *theme, Rect area, int band)
{
    const char *text = BAND_LABELS[band];
    int width = figure_width(theme->fonts.small, text);
    int x = frequency_x(area, SETTINGS_EQUALIZER_BAND_HZ[band]) - width / 2;
    x = x < area.x ? area.x : x;
    x = x + width > area.x + area.width ? area.x + area.width - width : x;
    label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, true},
               (Label){{x, area.y, width, area.height}, text});
}

static int low_label_y(Rect chart, int small)
{
    int y = chart.y + chart.height - small;
    return BOARD_COMPACT_DISPLAY && y < chart.y + small ? chart.y + small : y;
}

static Rect frequency_row(const Theme *theme, Rect area, Rect chart)
{
    int small = font_line_height(theme->fonts.small);
    Rect row = {chart.x, area.y + area.height - small, chart.width, small};
    if (!BOARD_COMPACT_DISPLAY || chart.height < 2 * small) {
        return row;
    }
    int ends = figure_width(theme->fonts.small, BAND_LABELS[0]) + theme->metrics.padding / 2 +
               figure_width(theme->fonts.small, BAND_LABELS[SETTINGS_EQUALIZER_BANDS - 1]);
    int grow = ends - row.width;
    grow = grow < 0 ? 0 : grow > row.x - area.x ? row.x - area.x : grow;
    row.x -= grow;
    row.width += grow;
    return row;
}

static void selected_band(Canvas *canvas, const Theme *theme, Rect area, EqualizerPlotView view)
{
    if (view.selected_band < 0 || view.selected_band >= SETTINGS_EQUALIZER_BANDS) {
        return;
    }
    uint16_t hz = SETTINGS_EQUALIZER_BAND_HZ[view.selected_band];
    int point = 0;
    while (point < EQUALIZER_RESPONSE_POINTS - 1 && equalizer_response_frequency(point) < hz) {
        point++;
    }
    Point selected = response_point(area, view.response, point);
    Color ink = view.adjusting ? theme->colors.accent_alt : theme->colors.accent;
    canvas_fill_rect(canvas, (Rect){selected.x, area.y, 1, area.height}, theme->colors.divider);
    int edge = theme->metrics.scrollbar_inset;
    canvas_fill_rect(canvas,
                     (Rect){selected.x - edge, selected.y - edge, 2 * edge + 1, 2 * edge + 1}, ink);
}

static int axis_width(const Theme *theme, const char *high, const char *low)
{
    int top = figure_width(theme->fonts.small, high);
    int bottom = figure_width(theme->fonts.small, low);
    return (top > bottom ? top : bottom) + theme->metrics.padding / 2;
}

void equalizer_plot_draw(Canvas *canvas, const Theme *theme, Rect area, EqualizerPlotView view)
{
    int small = font_line_height(theme->fonts.small);
    char high[NUMBER_CAPACITY];
    char low[NUMBER_CAPACITY];
    equalizer_plot_gain(high, sizeof high, view.response->range_tenth_db);
    equalizer_plot_gain(low, sizeof low, -view.response->range_tenth_db);
    int axis = axis_width(theme, high, low);
    Rect chart = {area.x + axis, area.y, area.width - axis, area.height - small};
    TextStyle scale = {theme->fonts.small, theme->colors.text_secondary, true};
    label_draw(canvas, scale, (Label){{area.x, chart.y, axis, small}, high});
    label_draw(canvas, scale, (Label){{area.x, low_label_y(chart, small), axis, small}, low});
    if (chart.height >= 3 * small) {
        char zero[NUMBER_CAPACITY];
        equalizer_plot_gain(zero, sizeof zero, 0);
        label_draw(canvas, scale,
                   (Label){{area.x, chart.y + (chart.height - small) / 2, axis, small}, zero});
    }
    Canvas clipped = canvas_clipped(canvas, chart);
    int half = (chart.height - 1) / 2;
    canvas_fill_rect(&clipped, (Rect){chart.x, chart.y + half, chart.width, 1},
                     theme->colors.text_tertiary);
    canvas_fill_rect(&clipped, (Rect){chart.x, chart.y + half / 2, chart.width, 1},
                     theme->colors.divider);
    canvas_fill_rect(&clipped, (Rect){chart.x, chart.y + half + half / 2, chart.width, 1},
                     theme->colors.divider);
    for (int point = 1; point < EQUALIZER_RESPONSE_POINTS; point++) {
        segment(&clipped, response_point(chart, view.response, point - 1),
                response_point(chart, view.response, point), theme->colors.accent);
    }
    selected_band(&clipped, theme, chart, view);
    Rect labels = frequency_row(theme, area, chart);
    frequency_label(canvas, theme, labels, 0);
    if (labels.width >= MIDDLE_LABEL_ROOM) {
        frequency_label(canvas, theme, labels, 5);
    }
    frequency_label(canvas, theme, labels, 9);
}

void equalizer_plot_caption(Canvas *canvas, const Theme *theme, Rect area,
                            const EqualizerResponse *response)
{
    char number[NUMBER_CAPACITY];
    char caption[CAPTION_CAPACITY];
    decimal(number, response->preamp_tenth_db);
    StringBuilder builder = string_builder_make(caption, sizeof caption);
    if (response->muted) {
        string_builder_append(&builder, i18n_text(STR_PEQ_MUTED));
    } else {
        i18n_format_text(&builder, STR_EQ_PREAMP, number);
        if (figure_width(theme->fonts.small, caption) > area.width) {
            equalizer_plot_gain(caption, sizeof caption, response->preamp_tenth_db);
        }
    }
    label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text, true},
               (Label){area, caption});
}
