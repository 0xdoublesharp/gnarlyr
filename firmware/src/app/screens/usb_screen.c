#include "usb_dac_plan.h"
#include "usb_screen_parts.h"

#include "core/i18n.h"
#include "core/seam.h"
#include "ui/brand_mark.h"
#include "ui/footer_hints.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/wire_figure.h"

enum {
    FULL_PERCENT = 100,
    TINT_STEPS = 3,
    LAMP_DIVISOR = 3,
    ART_COLUMN_SHARE = 3,
    STATE_LINES = 2,
    ART_TALL_PARTS = 5,
    ART_WIDE_PARTS = 8,
    SPAN_QUARTERS = 5,
    FIGURE_WIDE_TENTHS = 12,
    FIGURE_TALL_TENTHS = 8,
    QUARTERS = 4,
    BATTERY_WIDTH = 24,
    BATTERY_HEIGHT = 12,
    BATTERY_NUB = 2,
    TAG_LUMA_GAP = 64,
    MSC_BYTES_PER_SECTOR = 512,
    BYTES_PER_KIB = 1024,
    BYTES_PER_TENTH_MB = 100000,
    MB_PER_GB = 1000,
    TENTHS = 10,
    WHOLE_FROM = 1000,
    KB_PER_TENTH_MB = 100,
    MEMO_PRIME = 31,
    SECONDS_PER_MINUTE = 60,
    SECONDS_PER_HOUR = 3600
};

static int smaller(int first, int second)
{
    return first < second ? first : second;
}

static int larger(int first, int second)
{
    return first > second ? first : second;
}

const UsbScene *usb_screen_scene(AppUsbStatus status)
{
    static UsbScene plain;
    plain.state = status.view == APP_USB_CONNECTING ? USB_SCENE_STARTING : USB_SCENE_CONNECTED;
    return status.scene != NULL ? status.scene : &plain;
}

void usb_screen_service(const UsbScene *scene)
{
    if (scene->service != NULL) {
        scene->service();
    }
}

typedef struct WrappedMemo {
    const Font *font;
    const char *text;
    uint32_t sum;
    int width;
    int lines;
} WrappedMemo;

typedef struct FooterMemo {
    const Font *font;
    const FooterHint *items;
    int width;
    int padding;
    int count;
    int band;
    bool portrait;
} FooterMemo;

typedef struct FooterMemos {
    FooterMemo active;
#if BOARD_COMPACT_DISPLAY
    FooterMemo stats;
#endif
} FooterMemos;

static WrappedMemo detail_memo;
static WrappedMemo state_memo;
static FooterMemos *footer_memos;

uint32_t usb_screen_text_sum(const char *text)
{
    uint32_t sum = 0;
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        sum = sum * MEMO_PRIME + (uint8_t)*cursor;
    }
    return sum;
}

static int wrapped_lines(WrappedMemo *memo, const Font *font, Label label, const UsbScene *scene)
{
    uint32_t sum = usb_screen_text_sum(label.text);
    int width = label.area.width;
    if (memo->font != font || memo->text != label.text || memo->sum != sum ||
        memo->width != width) {
        usb_screen_service(scene);
        int lines = label_wrap_count(font, label.text, width);
        usb_screen_service(scene);
        *memo = (WrappedMemo){font, label.text, sum, width, lines};
    }
    return memo->lines;
}

#if BOARD_COMPACT_DISPLAY
static int hint_cell_width(const Theme *theme, FooterHint hint)
{
    const Font *font = theme->fonts.small;
    int chip = text_width(font, footer_hints_key_name((FooterKey)hint.key));
    return chip + 2 * FOOTER_CHIP_PADDING + FOOTER_CHIP_GAP +
           text_width(font, i18n_text((StringId)hint.verb));
}

static int inline_band(const Theme *theme, FooterHints hints)
{
    if (theme->hide_hints || !theme_is_portrait(theme)) {
        return 0;
    }
    int width = theme->metrics.screen_width - 2 * theme->metrics.padding;
    for (int index = 0; index < hints.count; index++) {
        if (hint_cell_width(theme, hints.items[index]) > width) {
            return 0;
        }
    }
    return hints.count * (font_line_height(theme->fonts.small) + FOOTER_LINE_SPACE);
}

static int measure_footer(const Theme *theme, FooterHints hints)
{
    int band = inline_band(theme, hints);
    return band > 0 ? band : footer_hints_height(theme, hints);
}
#endif

bool usb_screen_bare(AppUsbStatus status)
{
    const UsbScene *scene = status.scene;
    return status.view == APP_USB_DAC && scene != NULL && scene->menu == NULL && !scene->chrome &&
           scene->page == USB_SCENE_OVERVIEW && usb_dac_look_of(scene) != USB_DAC_LOOK_LEVELS;
}

static FooterHints footer_of(const UsbScene *scene)
{
    return (FooterHints){.items = scene->hints,
                         .count = scene->hint_count,
                         .align = FOOTER_ALIGN_START,
                         .service = scene->service};
}

static int footer_height(const Theme *theme, FooterHints hints, FooterMemo *memo)
{
    if (theme->hide_hints || hints.count == 0) {
        return 0;
    }
    const ThemeMetrics *metrics = &theme->metrics;
    if (memo == NULL) {
#if BOARD_COMPACT_DISPLAY
        return measure_footer(theme, hints);
#else
        return footer_hints_height(theme, hints);
#endif
    }
    bool portrait = theme_is_portrait(theme);
    if (memo->font != theme->fonts.small || memo->items != hints.items ||
        memo->width != metrics->screen_width || memo->padding != metrics->padding ||
        memo->count != hints.count || memo->portrait != portrait) {
#if BOARD_COMPACT_DISPLAY
        int band = measure_footer(theme, hints);
#else
        int band = footer_hints_height(theme, hints);
#endif
        *memo = (FooterMemo){theme->fonts.small,
                             hints.items,
                             metrics->screen_width,
                             metrics->padding,
                             hints.count,
                             band,
                             portrait};
    }
    return memo->band;
}

#if USB_SCREEN_FOCUS
bool usb_screen_focus(AppUsbStatus status)
{
    const UsbScene *scene = usb_screen_scene(status);
    return status.view == APP_USB_STORAGE && status.scene != NULL &&
           usb_screen_shows_traffic(scene) && scene->page == USB_SCENE_OVERVIEW;
}

static FooterHints shown_hints(const UsbScene *scene)
{
    FooterHints hints = footer_of(scene);
    if (!scene->nudge || hints.count <= 1) {
        return hints;
    }
    static const FooterHint EJECT = {FOOTER_KEY_HOLD_PLAY, STR_HINT_EJECT_CARD};
    hints.items = scene->nudge == USB_NUDGE_EJECT ? &EJECT : hints.items + hints.count - 1;
    hints.count = 1;
    return hints;
}

static void lay_out_focus(const Theme *theme, const UsbScene *scene, UsbScreenLayout *layout)
{
    int pad = theme->metrics.padding;
    int band = measure_footer(theme, footer_of(scene));
    int bottom = theme->metrics.screen_height - band;
    layout->detail = (Rect){0, bottom, theme->metrics.screen_width, band};
    int top = layout->header.height + pad / 2;
    layout->state = (Rect){pad, top, layout->header.width, 0};
    layout->lines = (Rect){pad, top, layout->header.width, larger(0, bottom - pad / 2 - top)};
}
#endif

int usb_screen_page_kind(const UsbScene *scene, int pages)
{
    if (pages <= 1) {
        return USB_PAGE_ONLY;
    }
    if (scene->page == USB_SCENE_OVERVIEW) {
        return USB_PAGE_OVERVIEW;
    }
    return scene->page + 1 >= pages ? USB_PAGE_LAST : USB_PAGE_MIDDLE;
}

static Rect detail_area(const Theme *theme, const char *detail, Rect footer, const UsbScene *scene)
{
    int pad = theme->metrics.padding;
    int width = theme->metrics.screen_width - 2 * pad;
    Label label = {{0, 0, width, 0}, detail};
    int lines = detail == NULL ? 0 : wrapped_lines(&detail_memo, theme->fonts.small, label, scene);
    int height = lines * font_line_height(theme->fonts.small);
    int bottom = footer.height > 0 ? footer.y - pad / 2 : footer.y - pad;
    return (Rect){pad, bottom - height, width, height};
}

#if BOARD_COMPACT_DISPLAY
static int stats_bottom(const Theme *theme, AppUsbStatus status, const UsbScene *scene)
{
    static const FooterHint STORAGE[] = {{USB_STORAGE_STATS_KEY, STR_HINT_MORE_STATS},
                                         {USB_STORAGE_BACK_KEY, STR_HINT_RETURN}};
#if BOARD_INPUT_HAS_WHEEL
    static const FooterHint DAC[] = {{FOOTER_KEY_VOL, STR_HINT_MORE_STATS},
                                     {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}};
#else
    static const FooterHint DAC[] = {{FOOTER_KEY_MENU, STR_SETTINGS},
                                     {FOOTER_KEY_BACK, STR_HINT_MORE_STATS},
                                     {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}};
#endif
    const FooterHints hints =
        status.view == APP_USB_DAC
            ? (FooterHints){DAC, sizeof DAC / sizeof DAC[0], 0, scene->service}
            : (FooterHints){STORAGE, sizeof STORAGE / sizeof STORAGE[0], 0, scene->service};
    int band = footer_height(theme, hints, footer_memos == NULL ? NULL : &footer_memos->stats);
    Rect footer = {0, theme->metrics.screen_height - band, theme->metrics.screen_width, band};
    return detail_area(theme, status.detail, footer, scene).y;
}
#endif

static Rect figure_in(Rect art)
{
    int span = smaller(art.width, art.height * SPAN_QUARTERS / QUARTERS);
    int width = smaller(art.width, span * FIGURE_WIDE_TENTHS / TENTHS);
    int height = smaller(art.height, span * FIGURE_TALL_TENTHS / TENTHS);
    return (Rect){art.x + (art.width - width) / 2, art.y + (art.height - height) / 2, width,
                  height};
}

static void position_content(const Theme *theme, UsbScreenLayout *layout)
{
    int pad = theme->metrics.padding;
    Rect header = layout->header;
    int top = header.y + header.height + pad;
    int bottom = layout->detail.y - pad;
    int state = STATE_LINES * font_line_height(theme->fonts.title);
    if (theme_is_portrait(theme)) {
        int height = header.width * ART_TALL_PARTS / ART_WIDE_PARTS;
#if BOARD_COMPACT_DISPLAY
        int rows = font_line_height(theme->fonts.small) + state + pad + pad / 2;
        height = smaller(height, larger(0, bottom - top - rows));
#endif
        layout->art = (Rect){header.x, top, header.width, height};
        layout->state = (Rect){header.x, top + height + pad, header.width, state};
    } else {
        int width = header.width / ART_COLUMN_SHARE;
        layout->art = (Rect){header.x, top, width, bottom - top};
        layout->state = (Rect){header.x + width + pad, top, header.width - width - pad, state};
    }
    Rect lines = layout->state;
    lines.y += state + pad / 2;
    lines.height = bottom - lines.y;
    layout->lines = lines;
    layout->figure = figure_in(layout->art);
}

int usb_screen_header_height(const Theme *theme)
{
    int small = theme_is_portrait(theme) ? font_line_height(theme->fonts.small) : 0;
    return font_line_height(theme->fonts.header) + 2 + small;
}

UsbScreenLayout usb_screen_layout(const Theme *theme, AppUsbStatus status)
{
    const UsbScene *scene = usb_screen_scene(status);
    int pad = theme->metrics.padding;
    if (usb_screen_bare(status)) {
        int bottom = theme->metrics.screen_height - pad;
        return (UsbScreenLayout){.detail = {pad, bottom, theme->metrics.screen_width - 2 * pad, 0}};
    }
    int band =
        footer_height(theme, footer_of(scene), footer_memos == NULL ? NULL : &footer_memos->active);
    Rect footer = {0, theme->metrics.screen_height - band, theme->metrics.screen_width, band};
    UsbScreenLayout layout = {
        .header = {pad, 0, theme->metrics.screen_width - 2 * pad, usb_screen_header_height(theme)},
        .detail = detail_area(theme, status.detail, footer, scene)};
    layout.stats_bottom = layout.detail.y;
#if BOARD_COMPACT_DISPLAY
    if (status.view == APP_USB_STORAGE && status.scene != NULL && usb_screen_shows_traffic(scene)) {
        int top = layout.header.height + pad / 2;
        layout.state = (Rect){pad, top, layout.header.width, 0};
        layout.lines =
            (Rect){pad, top, layout.header.width, larger(0, layout.detail.y - pad - top)};
        layout.stats_bottom = stats_bottom(theme, status, scene);
#if USB_SCREEN_FOCUS
        if (usb_screen_focus(status)) {
            lay_out_focus(theme, scene, &layout);
        }
#endif
        return layout;
    }
    if (status.view == APP_USB_DAC && scene->menu == NULL) {
        layout.stats_bottom = stats_bottom(theme, status, scene);
    }
#endif
    if (status.view != APP_USB_DAC) {
        position_content(theme, &layout);
    }
    return layout;
}

Color usb_screen_tint(Color color, Color toward)
{
    return color_between(color, toward, 1, TINT_STEPS);
}

void usb_screen_text(const UsbPainter *painter, Rect area, TextStyle style, const char *text)
{
    usb_screen_service(painter->scene);
    label_draw_serviced(painter->canvas, style, (Label){area, text}, painter->scene->service);
    usb_screen_service(painter->scene);
}

static void draw_battery_icon(const UsbPainter *painter, Rect body)
{
    const ThemeColors *colors = &painter->theme->colors;
    HalBattery battery = painter->battery;
    Color ink = colors->header_text;
    Rect nub = {body.x + body.width, body.y + body.height / 3, BATTERY_NUB, body.height / 3};
    canvas_outline_rect(painter->canvas, body, ink);
    canvas_fill_rect(painter->canvas, nub, ink);
    if (!battery.known) {
        return;
    }
    Rect fill = {body.x + 2, body.y + 2, body.width - 4, body.height - 4};
    fill.width = larger(1, fill.width * smaller(battery.percent, FULL_PERCENT) / FULL_PERCENT);
    canvas_fill_rect(painter->canvas, fill, battery.usb_power ? colors->success : ink);
}

#if BOARD_COMPACT_DISPLAY
static int draw_plug(const UsbPainter *painter, Rect row)
{
    const Theme *theme = painter->theme;
    int size = theme->metrics.status_icon_size;
    int width = icon_width(ICON_PLUG, size);
    Rect plug = {row.x + row.width - width, row.y + (row.height - size) / 2, width, size};
    Color ink = theme->colors.header_text;
    icon_draw(painter->canvas, ICON_PLUG, plug, (IconInk){ink, ink});
    return plug.x - row.x;
}
#endif

static int draw_battery(const UsbPainter *painter, Rect row, int line, bool level)
{
    const Theme *theme = painter->theme;
    int left = row.x + row.width;
    bool usb_only = painter->battery.charge_disabled;
#if BOARD_COMPACT_DISPLAY
    if (usb_only) {
        return draw_plug(painter, row);
    }
#endif
    if (!usb_only) {
        Rect body = {left - BATTERY_WIDTH - BATTERY_NUB, row.y + (row.height - BATTERY_HEIGHT) / 2,
                     BATTERY_WIDTH, BATTERY_HEIGHT};
        draw_battery_icon(painter, body);
        left = body.x - theme->metrics.padding / 2;
    }
    if (level || usb_only) {
        char text[USB_SCREEN_TEXT_CAPACITY];
        charge_screen_level_text(painter->battery, text, sizeof text);
        int width = text_width(theme->fonts.small, text);
        left -= width;
        usb_screen_text(painter, (Rect){left, line, width, row.height},
                        (TextStyle){theme->fonts.small, theme->colors.header_text, false}, text);
    }
    return left - row.x;
}

typedef struct SpeedTag {
    bool shown;
    bool bolt;
    Color ink;
    int height;
    int width;
} SpeedTag;

static bool linked(const UsbPainter *painter)
{
    const UsbScene *scene = painter->scene;
    if (painter->status.scene == NULL) {
        return false;
    }
    if (painter->status.view == APP_USB_DAC) {
        return scene->state == USB_SCENE_DAC_READY || scene->state == USB_SCENE_DAC_PLAYING;
    }
    return painter->status.view == APP_USB_STORAGE && usb_screen_shows_traffic(scene);
}

static Color warning_ink(const ThemeColors *colors)
{
    int gap = color_luma(colors->danger) - color_luma(colors->header_background);
    gap = gap < 0 ? -gap : gap;
    return gap >= TAG_LUMA_GAP ? colors->danger
                               : color_between(colors->danger, colors->header_text, 1, 2);
}

static SpeedTag speed_tag(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    int height = BOARD_COMPACT_DISPLAY && theme_is_portrait(theme) ? theme->metrics.status_icon_size
                                                                   : theme->fonts.small->ascent;
    if (!linked(painter)) {
        return (SpeedTag){.shown = false};
    }
    const UsbScene *scene = painter->scene;
    int width = icon_width(ICON_USB, height);
    if (scene->high_speed) {
        width += theme->metrics.padding / 2 + icon_width(ICON_BOLT, height);
    }
    bool warn = !scene->high_speed && scene->fell_back;
    Color ink = warn ? warning_ink(&theme->colors) : theme->colors.header_text;
    return (SpeedTag){true, scene->high_speed, ink, height, width + theme->metrics.padding};
}

static void draw_tag(const UsbPainter *painter, Rect row, int after, SpeedTag tag)
{
    if (!tag.shown) {
        return;
    }
    int left = after + painter->theme->metrics.padding;
    int top = row.y + (row.height - tag.height) / 2;
    Rect usb = {left, top, icon_width(ICON_USB, tag.height), tag.height};
    IconInk ink = {tag.ink, tag.ink};
    icon_draw(painter->canvas, ICON_USB, usb, ink);
    usb_screen_service(painter->scene);
    if (tag.bolt) {
        Rect bolt = {usb.x + usb.width + painter->theme->metrics.padding / 2, top,
                     icon_width(ICON_BOLT, tag.height), tag.height};
        icon_draw(painter->canvas, ICON_BOLT, bolt, ink);
    }
}

static Rect header_band(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    Rect band = {0, 0, theme->metrics.screen_width, painter->layout.header.height};
    canvas_fill_rect(painter->canvas, band, theme->colors.header_background);
    canvas_fill_rect(painter->canvas, (Rect){0, band.height - 1, band.width, 1},
                     theme->header_rule ? theme->colors.accent : theme->colors.divider);
    Rect row = painter->layout.header;
    row.height -= 1;
    return row;
}

static const char *header_title(const UsbPainter *painter, const char *title)
{
    AppUsbView view = painter->status.view;
    if (view == APP_USB_DAC && painter->scene->menu_title != NULL) {
        return painter->scene->menu_title;
    }
    return view == APP_USB_STORAGE || view == APP_USB_CONNECTING
               ? i18n_text(BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_STORAGE)
           : view == APP_USB_DAC ? i18n_text(STR_PLUG_DAC_SHORT)
                                 : title;
}

#if BOARD_INPUT_HAS_WHEEL
enum {
    BACK_ARROW = 5,
    BACK_TEXT_X = 18,
    BACK_BAR = 2
};

static int draw_back(const UsbPainter *painter, Rect area)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    const char *text =
        i18n_text(scene->double_back && !scene->back_focused ? STR_CHIP_BACK_TWICE : STR_CHIP_BACK);
    Rect item = {0, area.y, BACK_TEXT_X + text_width(theme->fonts.small, text) + BACK_ARROW,
                 area.height};
    Color ink = theme->colors.header_text;
    if (scene->back_focused) {
        ink = theme->colors.selection_text;
        canvas_fill_rect(painter->canvas, item, theme_selection_fill(theme));
        canvas_fill_rect(painter->canvas, (Rect){0, item.y, BACK_BAR, item.height},
                         theme->colors.accent);
    }
    int middle = item.y + item.height / 2;
    for (int step = 0; step <= BACK_ARROW; step++) {
        int x = 1 + BACK_ARROW + (i18n_is_rtl() ? BACK_ARROW - step : step);
        canvas_fill_rect(painter->canvas, (Rect){x, middle - step, 2, 1}, ink);
        canvas_fill_rect(painter->canvas, (Rect){x, middle + step, 2, 1}, ink);
    }
    usb_screen_text(painter, (Rect){BACK_TEXT_X, item.y, item.width, item.height},
                    (TextStyle){theme->fonts.small, ink, false}, text);
    return item.width + BACK_ARROW - area.x;
}
#endif

static void draw_name(const UsbPainter *painter, Rect area, const char *title)
{
    TextStyle style = {painter->theme->fonts.header, painter->theme->colors.header_text, false};
    usb_screen_service(painter->scene);
#if BOARD_INPUT_HAS_WHEEL
    if (painter->status.view == APP_USB_DAC) {
        int step = draw_back(painter, area);
        area.x += step;
        area.width -= step;
        if (text_width(style.font, title) <= area.width) {
            usb_screen_text(painter, area, style, title);
        }
        return;
    }
#endif
    Rect mark = brand_mark_lead_area(area, style.font);
    int step = brand_mark_lead_step(mark);
    int width = text_width(style.font, title);
    usb_screen_service(painter->scene);
    if (area.width - step >= width) {
        brand_mark_draw(painter->canvas,
                        (BrandMark){mark, 0, UINT8_MAX, painter->theme->colors.header_text});
        area.x += step;
        area.width -= step;
    }
    usb_screen_text(painter, area, style, title);
}

#if BOARD_COMPACT_DISPLAY
static bool level_fits(const UsbPainter *painter, Rect row, const char *title)
{
    const Theme *theme = painter->theme;
    if (!painter->battery.known) {
        return false;
    }
    char text[USB_SCREEN_TEXT_CAPACITY];
    charge_screen_level_text(painter->battery, text, sizeof text);
    int step = brand_mark_lead_step(brand_mark_lead_area(row, theme->fonts.header));
    int level = text_width(theme->fonts.small, text) + BATTERY_WIDTH + BATTERY_NUB +
                theme->metrics.padding * 3 / 2;
    return step + text_width(theme->fonts.header, title) + level <= row.width;
}

static int place_battery(const UsbPainter *painter, Rect *row, Rect status, int line,
                         const char *title)
{
    const Theme *theme = painter->theme;
    if (!theme_is_portrait(theme)) {
        return draw_battery(painter, status, line, painter->battery.known);
    }
    int title_line = row->y + label_baseline(theme->fonts.header, *row) -
                     label_baseline(theme->fonts.small, *row);
    bool level = level_fits(painter, *row, title);
    row->width = draw_battery(painter, *row, title_line, level) - theme->metrics.padding;
    return status.width + theme->metrics.padding;
}
#endif

static void draw_header(const UsbPainter *painter, const char *mode_title)
{
    const Theme *theme = painter->theme;
    Rect row = header_band(painter);
    Rect status = row;
    if (theme_is_portrait(theme)) {
        row.height = font_line_height(theme->fonts.header);
        status.y += row.height;
        status.height -= row.height;
    }
    int line = status.y + label_baseline(theme->fonts.header, row) -
               label_baseline(theme->fonts.small, row);
#if BOARD_COMPACT_DISPLAY
    int room = place_battery(painter, &row, status, line, header_title(painter, mode_title));
#else
    int room = draw_battery(painter, status, line, !theme_is_portrait(theme));
#endif
    usb_screen_service(painter->scene);
    SpeedTag tag = speed_tag(painter);
    int tag_x = status.x + room - tag.width - theme->metrics.padding;
    draw_tag(painter, status, tag_x, tag);
    usb_screen_service(painter->scene);
    bool connected = linked(painter) && painter->status.view == APP_USB_STORAGE;
    const char *state = connected ? i18n_text(STR_USB_STATE_CONNECTED) : "";
    Rect words = {status.x, status.y, tag_x - status.x, status.height};
    if (!theme_is_portrait(theme)) {
        words.y = line;
        words.width = text_width(theme->fonts.small, state);
        words.x = tag_x - words.width;
        row.width = words.x - theme->metrics.padding - row.x;
    }
    Color ink = usb_screen_tint(theme->colors.accent, theme->colors.header_text);
    usb_screen_text(painter, words, (TextStyle){theme->fonts.small, ink, false}, state);
    if (usb_screen_touches(painter, row)) {
        draw_name(painter, row, header_title(painter, mode_title));
    }
}

static bool quiet(const UsbPainter *painter)
{
    return painter->status.view == APP_USB_DAC && !painter->details &&
           painter->scene->dac.look == USB_DAC_LOOK_QUIET;
}

static int stage_floor(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    Rect detail = painter->layout.detail;
    if (usb_screen_bare(painter->status)) {
        return theme->metrics.screen_height;
    }
#if USB_SCREEN_FOCUS
    if (usb_screen_focus(painter->status)) {
        return detail.y;
    }
#endif
    if (painter->status.view != APP_USB_DAC || painter->details || detail.height > 0) {
        return detail.y - theme->metrics.padding;
    }
    bool hints = !theme->hide_hints && painter->scene->hint_count > 0;
    return hints ? detail.y + theme->metrics.padding / 2 : theme->metrics.screen_height;
}

static void fill_backdrop(const UsbPainter *painter, Rect area, Color top, Color bottom)
{
    Rect clip = painter->canvas->clip;
    for (int row = 0; row < clip.height; row += USB_SCREEN_BACKDROP_ROWS) {
        Rect slice = {clip.x, clip.y + row, clip.width, USB_SCREEN_BACKDROP_ROWS};
        Canvas canvas = canvas_clipped(painter->canvas, slice);
        canvas_fill_gradient(&canvas, area, top, bottom);
        usb_screen_service(painter->scene);
    }
}

static void draw_stage(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    const ThemeColors *colors = &theme->colors;
    int top = painter->layout.header.height;
    int rule = stage_floor(painter);
    int width = theme->metrics.screen_width;
    if (painter->scene->menu == NULL) {
        bool black = quiet(painter);
        fill_backdrop(painter, (Rect){0, top, width, rule - top}, black ? 0 : colors->backdrop_top,
                      black ? 0 : colors->backdrop_bottom);
    }
    Rect bottom = {0, rule, width, theme->metrics.screen_height - rule};
    if (usb_screen_touches(painter, bottom)) {
        canvas_fill_rect(painter->canvas, bottom, colors->background);
        canvas_fill_rect(painter->canvas,
                         (Rect){painter->layout.detail.x, rule, painter->layout.detail.width, 1},
                         colors->divider);
    }
}

static bool warning(const UsbScene *scene)
{
    return scene->state == USB_SCENE_UNPLUGGED || scene->state == USB_SCENE_STOPPED ||
           scene->state == USB_SCENE_DAC_FAILED;
}

Color usb_screen_lamp_color(const Theme *theme, const UsbScene *scene)
{
    const ThemeColors *colors = &theme->colors;
    switch (scene->state) {
    case USB_SCENE_WRITING:
    case USB_SCENE_DAC_PLAYING:
        return colors->success;
    case USB_SCENE_READING:
    case USB_SCENE_WAITING:
    case USB_SCENE_LEAVING:
    case USB_SCENE_STARTING:
        return colors->accent;
    default:
        break;
    }
    return warning(scene) ? colors->danger : colors->text_tertiary;
}

static void draw_cassette(const UsbPainter *painter)
{
    Theme ink = *painter->theme;
    if (warning(painter->scene)) {
        ink.colors.accent = ink.colors.danger;
    }
    WireFigureFrame frame = {WIRE_SHAPE_CASSETTE, painter->scene->turn, WIRE_FIGURE_ENDLESS};
    Canvas figure = canvas_clipped(painter->canvas, painter->layout.figure);
    wire_figure_draw(&figure, &ink, painter->layout.art, frame);
}

static StringId state_text(const UsbScene *scene)
{
    if (scene->waiting_for_eject) {
        return STR_USB_EJECT_FIRST;
    }
    static const StringId TEXTS[] = {
        [USB_SCENE_STARTING] = STR_POWER_CONNECTING,
        [USB_SCENE_CONNECTED] = STR_USB_STATE_CONNECTED,
        [USB_SCENE_READING] = STR_USB_STATE_READING,
        [USB_SCENE_WRITING] = STR_USB_STATE_WRITING,
        [USB_SCENE_WAITING] = STR_USB_STATE_LEAVING,
        [USB_SCENE_LEAVING] = STR_USB_STATE_LEAVING,
        [USB_SCENE_UNPLUGGED] = STR_USB_UNPLUGGED,
        [USB_SCENE_STOPPED] = STR_USB_STOPPED,
    };
    return scene->state < sizeof TEXTS / sizeof TEXTS[0] ? TEXTS[scene->state]
                                                         : STR_USB_STATE_CONNECTED;
}

int usb_screen_draw_state(const UsbPainter *painter, const char *text)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    Rect area = painter->layout.state;
    const Font *font = scene->waiting_for_eject ? theme->fonts.small : theme->fonts.title;
    int line = font_line_height(font);
    int lamp = larger(4, line / LAMP_DIVISOR);
    int indent = lamp + theme->metrics.padding / 2;
    Rect words = {area.x + indent, area.y, area.width - indent, 0};
    int lines = wrapped_lines(&state_memo, font, (Label){words, text}, scene);
    words.height = smaller(STATE_LINES, lines) * line;
    area.height = larger(area.height, words.height);
    if (painter->canvas == NULL || !usb_screen_touches(painter, area)) {
        return words.y + words.height;
    }
    Rect dot = {area.x, area.y + (line - lamp) / 2, lamp, lamp};
    canvas_fill_rect(painter->canvas, dot, usb_screen_lamp_color(theme, scene));
    if (usb_screen_touches(painter, words)) {
        Color ink = warning(scene) ? usb_screen_tint(theme->colors.danger, theme->colors.text)
                                   : theme->colors.text;
        TextStyle style = {font, ink, false};
        if (lines == 1) {
            usb_screen_text(painter, words, style, text);
        } else {
            usb_screen_service(scene);
            label_draw_paragraph(painter->canvas, style, (Label){words, text});
            usb_screen_service(scene);
        }
    }
    return words.y + words.height;
}

void usb_screen_append_tenths(StringBuilder *builder, uint32_t tenths)
{
    string_builder_append_unsigned(builder, tenths / TENTHS);
    if (tenths < WHOLE_FROM) {
        string_builder_append_char(builder, '.');
        string_builder_append_unsigned(builder, tenths % TENTHS);
    }
}

static void amount_text(char *text, uint32_t tenths_mb)
{
    char number[USB_SCREEN_NUMBER_CAPACITY];
    StringBuilder digits = string_builder_make(number, sizeof number);
    bool gigabytes = tenths_mb >= TENTHS * MB_PER_GB;
    usb_screen_append_tenths(&digits, gigabytes ? tenths_mb / MB_PER_GB : tenths_mb);
    usb_screen_format_one(text, gigabytes ? STR_USB_GB : STR_USB_MB, number);
}

void usb_screen_size_text(char *text, uint32_t sectors)
{
    uint32_t tenths = (uint32_t)((uint64_t)sectors * MSC_BYTES_PER_SECTOR / BYTES_PER_TENTH_MB);
    amount_text(text, tenths == 0 && sectors != 0 ? 1 : tenths);
}

void usb_screen_number_text(char *text, uint32_t value)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_NUMBER_CAPACITY);
    string_builder_append_unsigned(&builder, value);
}

void usb_screen_format_one(char *text, StringId id, const char *argument)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    i18n_format_text(&builder, id, argument);
}

void usb_screen_rate_text(char *text, uint32_t kilobytes_per_second)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_NUMBER_CAPACITY);
    uint32_t tenths = (kilobytes_per_second + KB_PER_TENTH_MB / 2) / KB_PER_TENTH_MB;
    string_builder_append_unsigned(&builder, tenths / TENTHS);
    string_builder_append_char(&builder, '.');
    string_builder_append_unsigned(&builder, tenths % TENTHS);
}

static void append_two_digits(StringBuilder *builder, uint32_t value)
{
    string_builder_append_char(builder, (char)('0' + value / TENTHS));
    string_builder_append_char(builder, (char)('0' + value % TENTHS));
}

void usb_screen_time_text(char *text, uint32_t seconds)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    uint32_t hours = seconds / SECONDS_PER_HOUR;
    uint32_t minutes = seconds / SECONDS_PER_MINUTE % SECONDS_PER_MINUTE;
    if (hours > 0) {
        string_builder_append_unsigned(&builder, hours);
        string_builder_append_char(&builder, ':');
        append_two_digits(&builder, minutes);
    } else {
        string_builder_append_unsigned(&builder, minutes);
    }
    string_builder_append_char(&builder, ':');
    append_two_digits(&builder, seconds % SECONDS_PER_MINUTE);
}

void usb_screen_row(const UsbPainter *painter, Rect row, const char *name, const char *value)
{
    const Theme *theme = painter->theme;
    const Font *font = theme->fonts.small;
    TextStyle figures = {font, theme->colors.text, true};
    int value_width = smaller(text_style_width(figures, value), row.width);
    Rect right = {row.x + row.width - value_width, row.y, value_width, row.height};
    int room = row.width - value_width - theme->metrics.padding / 2;
    Rect left = {row.x, row.y, smaller(text_width(font, name), room), row.height};
    usb_screen_text(painter, left, (TextStyle){font, theme->colors.text_secondary, false}, name);
    usb_screen_text(painter, right, figures, value);
}

static void draw_drive(const UsbPainter *painter, Rect row, StringId name, UsbSceneDrive drive)
{
    char size[USB_SCREEN_TEXT_CAPACITY];
    if (drive.state == USB_SCENE_DRIVE_EJECTED) {
        usb_screen_row(painter, row, i18n_text(name), i18n_text(STR_USB_EJECTED));
        return;
    }
    usb_screen_size_text(size, drive.sectors);
    usb_screen_row(painter, row, i18n_text(name), size);
}

static void next_row(Rect *row)
{
    row->y += row->height;
}

static bool copy_total_fits(const UsbPainter *painter, Rect area, int line)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return area.height >= line;
    }
    int rows = 1;
    for (int lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        rows += painter->scene->drives[lun].state != USB_SCENE_DRIVE_ABSENT;
    }
    return area.height >= rows * line;
}

static void draw_storage_lines(const UsbPainter *painter, Rect area)
{
    const UsbScene *scene = painter->scene;
    int bottom = area.y + area.height;
    Rect row = {area.x, area.y, area.width, font_line_height(painter->theme->fonts.small)};
    char text[USB_SCREEN_TEXT_CAPACITY];
    if (scene->written_kib > 0 && !warning(scene) && copy_total_fits(painter, area, row.height)) {
        amount_text(text,
                    (uint32_t)((uint64_t)scene->written_kib * BYTES_PER_KIB / BYTES_PER_TENTH_MB));
        usb_screen_row(painter, row, i18n_text(STR_USB_COPIED), text);
        next_row(&row);
    }
    static const StringId NAMES[USB_SCENE_DRIVES] = {
        BOARD_COMPACT_DISPLAY ? STR_USB_STAT_INTERNAL : STR_POWER_INTERNAL,
        BOARD_COMPACT_DISPLAY ? STR_USB_STAT_CARD : STR_USB_CARD};
    for (int lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        UsbSceneDrive drive = scene->drives[lun];
        if (drive.state != USB_SCENE_DRIVE_ABSENT && row.y + row.height <= bottom) {
            draw_drive(painter, row, NAMES[lun], drive);
            next_row(&row);
        }
    }
    if (!warning(scene) && row.y + row.height <= bottom) {
        usb_screen_row(painter, row, i18n_text(STR_USB),
                       i18n_text(scene->high_speed ? STR_USB_HIGH_SPEED : STR_USB_FULL_SPEED));
    }
}

bool usb_screen_touches(const UsbPainter *painter, Rect area)
{
    Rect clip = painter->canvas->clip;
    return area.width > 0 && area.height > 0 && clip.x < area.x + area.width &&
           area.x < clip.x + clip.width && clip.y < area.y + area.height &&
           area.y < clip.y + clip.height;
}

static void show_row(AppUsbStatus status, Rect row, int piece)
{
    const UsbScene *scene = usb_screen_scene(status);
    for (int left = row.x; left < row.x + row.width; left += piece) {
        int width = row.x + row.width - left;
        usb_screen_service(scene);
        app_show_usb_area(status, (Rect){left, row.y, width < piece ? width : piece, row.height});
        usb_screen_service(scene);
    }
}

CORE_SEAM void usb_screen_show_in_bands(AppUsbStatus status, Rect area)
{
    if (rect_is_empty(area)) {
        return;
    }
    bool themed = app_theme_pack_active();
    bool streaming = status.view == APP_USB_DAC && usb_screen_scene(status)->high_speed;
    int band = streaming ? USB_SCREEN_STREAM_BAND_HEIGHT : USB_SCREEN_BAND_HEIGHT;
    int piece = streaming ? USB_SCREEN_BAND_WIDTH : area.width;
    FooterMemos footer = {0};
    FooterMemos *previous = footer_memos;
    footer_memos = &footer;
    for (int top = area.y; top < area.y + area.height; top += band) {
        int height = area.y + area.height - top;
        height = height < band ? height : band;
        show_row(status, (Rect){area.x, top, area.width, height}, piece);
    }
    footer_memos = previous;
    if (themed && !app_theme_pack_active()) {
        app_show_usb_status(status);
    }
}

Rect usb_screen_graph(const Theme *theme, const UsbScreenLayout *layout)
{
    int inset = theme->metrics.padding / 2;
    Rect art = layout->art;
    int height = art.height - 2 * inset;
    return (Rect){art.x, art.y + inset, art.width,
                  BOARD_COMPACT_DISPLAY ? larger(0, height) : height};
}

Rect usb_screen_content(const Theme *theme, const UsbScreenLayout *layout)
{
    int top = layout->header.y + layout->header.height + theme->metrics.padding;
    int bottom = layout->stats_bottom - theme->metrics.padding - theme->metrics.padding / 2;
    return (Rect){layout->header.x, top, layout->header.width, larger(0, bottom - top)};
}

typedef struct PageMemo {
    int height;
    int line;
    unsigned flags;
    int pages;
} PageMemo;

enum {
    PAGE_DAC = 1,
    PAGE_PORTRAIT = 2,
    PAGE_INTERNAL = 4,
    PAGE_CARD = 8
};

static PageMemo page_memo;

static bool has_details(AppUsbStatus status, const UsbScene *scene)
{
    bool storage = status.view == APP_USB_STORAGE && usb_screen_shows_traffic(scene);
    bool dac = status.view == APP_USB_DAC && scene->menu == NULL;
    return status.scene != NULL && (storage || dac);
}

static int pages_of(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    int height = usb_screen_content(theme, &painter->layout).height;
    int line = font_line_height(theme->fonts.small);
    unsigned flags = (painter->status.view == APP_USB_DAC ? PAGE_DAC : 0u) |
                     (theme_is_portrait(theme) ? PAGE_PORTRAIT : 0u) |
                     (scene->drives[0].state != USB_SCENE_DRIVE_ABSENT ? PAGE_INTERNAL : 0u) |
                     (scene->drives[1].state != USB_SCENE_DRIVE_ABSENT ? PAGE_CARD : 0u);
    PageMemo *memo = &page_memo;
    if (memo->height != height || memo->line != line || memo->flags != flags) {
        int pages = 1 + usb_screen_stats_pages(painter);
        *memo = (PageMemo){height, line, flags, pages};
    }
    return memo->pages;
}

int usb_screen_pages(const Theme *theme, AppUsbStatus status)
{
    const UsbScene *scene = usb_screen_scene(status);
    if (!has_details(status, scene)) {
        return 1;
    }
    UsbPainter painter = {.theme = theme,
                          .status = status,
                          .scene = scene,
                          .layout = usb_screen_layout(theme, status)};
    return pages_of(&painter);
}

CORE_SEAM Rect usb_screen_column(const UsbScreenLayout *layout)
{
    return (Rect){layout->lines.x, layout->state.y, layout->lines.width,
                  layout->lines.y + layout->lines.height - layout->state.y};
}

#if !USB_SCREEN_FOCUS
static const char *key_text(FooterHint hint)
{
    static char text[USB_SCREEN_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    string_builder_append(&builder, footer_hints_key_name((FooterKey)hint.key));
    string_builder_append(&builder, ": ");
    string_builder_append(&builder, i18n_text((StringId)hint.verb));
    return text;
}
#endif

const char *usb_screen_nudge_text(int nudge)
{
#if BOARD_INPUT_HAS_WHEEL
    static const FooterHint TEXTS[] = {
        [USB_NUDGE_NONE] = {FOOTER_KEY_VOL_DOWN, STR_HINT_RETURN},
        [USB_NUDGE_LEAVE] = {FOOTER_KEY_HOLD_VOL_DOWN, STR_HINT_DISCONNECT},
        [USB_NUDGE_EJECT] = {FOOTER_KEY_HOLD_PLAY, STR_HINT_EJECT_CARD}};
    return key_text(TEXTS[nudge]);
#else
#if !USB_SCREEN_FOCUS
    if (nudge == USB_NUDGE_EJECT) {
        return key_text((FooterHint){FOOTER_KEY_HOLD_PLAY, STR_HINT_EJECT_CARD});
    }
#endif
    return i18n_text(nudge ? STR_USB_HOLD_BACK_HINT : STR_USB_WAITING_HINT);
#endif
}

static const char *detail_text(const UsbPainter *painter)
{
    bool nudge = !USB_SCREEN_FOCUS && painter->status.view == APP_USB_STORAGE &&
                 painter->scene->nudge != USB_NUDGE_NONE;
    return nudge ? usb_screen_nudge_text(painter->scene->nudge) : painter->status.detail;
}

#if BOARD_COMPACT_DISPLAY
static void draw_inline_hints(const UsbPainter *painter, Rect band, FooterHints hints)
{
    const Theme *theme = painter->theme;
    canvas_fill_rect(painter->canvas, band, theme->colors.background);
    canvas_fill_rect(painter->canvas, (Rect){band.x, band.y, band.width, 1}, theme->colors.divider);
    int pad = theme->metrics.padding;
    int line = font_line_height(theme->fonts.small) + FOOTER_LINE_SPACE;
    Rect row = {band.x + pad, band.y, band.width - 2 * pad, line};
    for (int index = 0; index < hints.count; index++) {
        FooterHints one = hints;
        one.items = &hints.items[index];
        one.count = 1;
        footer_hints_draw_inline(painter->canvas, theme, row, one);
        usb_screen_service(painter->scene);
        row.y += line;
    }
}
#endif

static void draw_footer_band(const UsbPainter *painter, Rect band, FooterHints hints)
{
    const Theme *theme = painter->theme;
#if BOARD_COMPACT_DISPLAY
    if (inline_band(theme, footer_of(painter->scene)) > 0) {
        draw_inline_hints(painter, band, hints);
        return;
    }
#endif
    footer_hints_draw(painter->canvas, theme, band, hints);
}

void usb_screen_draw_frame(const UsbPainter *painter, const char *title)
{
    draw_stage(painter);
    usb_screen_service(painter->scene);
    const Theme *theme = painter->theme;
    if (usb_screen_touches(painter, painter->layout.header)) {
        draw_header(painter, title);
    }
#if USB_SCREEN_FOCUS
    if (usb_screen_focus(painter->status)) {
        if (usb_screen_touches(painter, painter->layout.detail)) {
            draw_footer_band(painter, painter->layout.detail, shown_hints(painter->scene));
        }
        return;
    }
#endif
    if (usb_screen_touches(painter, painter->layout.detail)) {
        label_draw_wrapped_serviced(
            painter->canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
            (Label){painter->layout.detail, detail_text(painter)}, painter->scene->service);
    }
    Rect detail = painter->layout.detail;
    int top = detail.y + detail.height + theme->metrics.padding / 2;
    Rect band = {0, top, theme->metrics.screen_width, theme->metrics.screen_height - top};
    if (usb_screen_bare(painter->status)) {
        return;
    }
    if (!theme->hide_hints && painter->scene->hint_count > 0 && usb_screen_touches(painter, band)) {
        draw_footer_band(painter, band, footer_of(painter->scene));
    }
}

bool usb_screen_shows_traffic(const UsbScene *scene)
{
    return scene->state == USB_SCENE_CONNECTED || scene->state == USB_SCENE_READING ||
           scene->state == USB_SCENE_WRITING;
}

static void draw_storage(const UsbPainter *painter)
{
    if (painter->status.view == APP_USB_STORAGE && usb_screen_shows_traffic(painter->scene) &&
        painter->status.scene != NULL) {
        usb_screen_draw_traffic(painter);
        return;
    }
    usb_screen_draw_frame(painter, charge_screen_usb_title(painter->status.view));
    if (usb_screen_touches(painter, painter->layout.figure)) {
        draw_cassette(painter);
    }
    if (usb_screen_touches(painter, usb_screen_column(&painter->layout))) {
        int below = usb_screen_draw_state(painter, i18n_text(state_text(painter->scene)));
        draw_storage_lines(painter, usb_screen_lines_below(painter, below));
    }
}

Rect usb_screen_lines_below(const UsbPainter *painter, int below)
{
    Rect lines = painter->layout.lines;
    int top = below + painter->theme->metrics.padding / 2;
    return (Rect){lines.x, top, lines.width, lines.y + lines.height - top};
}

void usb_screen_draw(Canvas *canvas, const Theme *theme, HalBattery battery, AppUsbStatus status)
{
    usb_screen_service(usb_screen_scene(status));
    const UsbScene *scene = usb_screen_scene(status);
    UsbPainter painter = {
        .canvas = canvas, .theme = theme, .battery = battery, .status = status, .scene = scene};
    painter.layout = scene->fixed != NULL ? *scene->fixed : usb_screen_layout(theme, status);
    usb_screen_service(painter.scene);
    painter.details = painter.scene->page != USB_SCENE_OVERVIEW &&
                      has_details(status, painter.scene) &&
                      painter.scene->page < pages_of(&painter);
    usb_screen_service(painter.scene);
    if (status.view == APP_USB_DAC) {
        usb_screen_draw_dac(&painter);
    } else if (status.view != APP_USB_POWER) {
        draw_storage(&painter);
    }
}
