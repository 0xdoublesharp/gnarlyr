#include "charge_rate.h"
#include "charge_screen.h"

#include "core/i18n.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "hal/power.h"
#include "plug_modes.h"
#include "ui/brand_mark.h"
#include "ui/footer_hints.h"
#include "ui/icons.h"
#include "ui/label.h"

enum {
    FULL_PERCENT = 100,
    READOUT_SCALE = 2,
    TEXT_CAPACITY = 64,
    METER_STEPS = 40,
    TINT_STEPS = 3,
    GLOW_STEPS = CHARGE_SCREEN_PHASES,
    SUN_STEPS = 256,
    SUN_MIDDLE = 120,
    HORIZON_HEIGHT = 2
};

static const FooterHint KEYS[] = {{BOARD_INPUT_HAS_WHEEL ? FOOTER_KEY_PLAY : FOOTER_KEY_MENU,
                                   BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_MODE},
                                  {FOOTER_KEY_HOLD_POWER, STR_HINT_TURN_ON}};
static const FooterHints HINTS = {.items = KEYS, .count = 2, .align = FOOTER_ALIGN_CENTER};
static ChargeRate charging_rate;

void charge_art_observe(HalBattery battery, uint32_t now_ms)
{
    charge_rate_update(&charging_rate, battery, now_ms, hal_power_usb_host());
}

typedef struct ChargeArt {
    Canvas *canvas;
    const Theme *theme;
    HalBattery battery;
    ChargeScreenLayout layout;
    int glow;
} ChargeArt;

static int smaller(int first, int second)
{
    return first < second ? first : second;
}

static int shown_percent(HalBattery battery)
{
    return smaller(battery.percent, FULL_PERCENT);
}

static bool flowing(HalBattery battery)
{
    return battery.usb_power && battery.charging;
}

static bool full(HalBattery battery)
{
    return battery.known && !battery.charge_disabled && !battery.charge_idle &&
           shown_percent(battery) == FULL_PERCENT;
}

static int glow_at(HalBattery battery, uint32_t now_ms)
{
    if (!flowing(battery)) {
        return 0;
    }
    int phase = (int)(now_ms / CHARGE_SCREEN_FRAME_MS % CHARGE_SCREEN_PHASES);
    return phase <= CHARGE_SCREEN_PHASES / 2 ? phase : CHARGE_SCREEN_PHASES - phase;
}

static bool shows_sun(const Theme *theme)
{
    return theme->appearance == APPEARANCE_SLEEVE;
}

static Theme charging_theme(const Theme *theme)
{
    Theme charging = *theme;
    if (theme->status_bar_compact) {
        charging.fonts.header = BOARD_THEME.fonts.header;
    }
    charging.metrics.header_height = font_line_height(charging.fonts.header) + 2;
    if (theme_is_portrait(theme)) {
        charging.metrics.header_height += font_line_height(theme->fonts.small);
    }
    if (shows_sun(theme)) {
        charging.metrics.header_height = 0;
    }
    return charging;
}

static bool stacks_trend(const Theme *theme)
{
    return theme_is_portrait(theme) && charging_rate.minutes != 0;
}

static ChargeScreenLayout layout_of(const Theme *theme)
{
    int pad = theme->metrics.padding;
    int width = theme->metrics.screen_width;
    int line = font_line_height(theme->fonts.title);
    int header = theme->metrics.header_height;
    int footer = footer_hints_height(theme, HINTS);
    int bottom = theme->metrics.screen_height - footer;
    int room = bottom - header;
    int trend = charging_rate.rate != 0 ? font_line_height(theme->fonts.small) : 0;
    trend <<= stacks_trend(theme);
    int meter = pad + 16;
    int hero = room - meter - trend >= 3 * line ? 2 * line : line;
    int top = header + (room - hero - line - meter - trend) / 2;
    int span = (width - 4 * pad) / METER_STEPS * METER_STEPS;
    Rect hint = {0, bottom, width, footer};
    return (ChargeScreenLayout){
        .header = {pad, 0, width - 2 * pad, header},
        .percent = {pad, top, width - 2 * pad, hero},
        .status = {pad / 2, top + hero, width - pad, line},
        .battery = {(width - span) / 2, top + hero + line + pad, span, meter - pad},
        .detail = {0, bottom - trend, width, trend + footer},
        .hint = hint};
}

static ChargeScreenLayout sun_layout(const Theme *theme)
{
    bool upright = theme_is_portrait(theme);
    int pad = theme->metrics.padding;
    int width = theme->metrics.screen_width;
    int line = font_line_height(theme->fonts.title);
    int footer = footer_hints_height(theme, HINTS);
    int bottom = theme->metrics.screen_height - footer;
    int trend = font_line_height(theme->fonts.small) << upright;
    int status = bottom - trend - line;
    int horizon = status - HORIZON_HEIGHT - (upright ? 2 * line : 0);
    int half = upright ? width : width / 2;
    int size = smaller(horizon - pad, half - 2 * pad) & ~1;
    int percent = (upright ? status : horizon) - 2 * line;
    return (ChargeScreenLayout){
        .percent = {pad, percent, half - 2 * pad, 2 * line},
        .status = {pad / 2, status, width - pad, line},
        .battery = {width - half + (half - size) / 2, horizon - size, size, size + HORIZON_HEIGHT},
        .detail = {0, bottom - trend, width, trend + footer},
        .hint = {0, bottom, width, footer}};
}

static ChargeScreenLayout art_layout(const Theme *theme)
{
    return shows_sun(theme) ? sun_layout(theme) : layout_of(theme);
}

ChargeScreenLayout charge_screen_art_layout(const Theme *theme)
{
    Theme charging = charging_theme(theme);
    return art_layout(&charging);
}

static Color tint(Color color, Color toward)
{
    return color_between(color, toward, 1, TINT_STEPS);
}

static void draw_label(const ChargeArt *art, Rect area, TextStyle style, const char *text)
{
    area = label_centered_area(style.font, area, text);
    label_draw(art->canvas, style, (Label){area, text});
}

static void draw_header(const ChargeArt *art)
{
    const Theme *theme = art->theme;
    Rect band = {0, 0, theme->metrics.screen_width, theme->metrics.header_height};
    canvas_fill_rect(art->canvas, band, theme->colors.header_background);
    Rect rule = {0, band.height - 1, band.width, 1};
    canvas_fill_rect(art->canvas, rule,
                     theme->header_rule ? theme->colors.accent : theme->colors.divider);
    Rect name = art->layout.header;
    name.height -= 1;
    Rect title = name;
    const char *text = i18n_text(STR_POWER_TITLE);
    if (theme_is_portrait(theme)) {
        name.height = font_line_height(theme->fonts.header);
        title.y += name.height;
        title.height -= name.height;
    } else {
        title.width = text_width(theme->fonts.small, text);
        title.x += name.width - title.width;
        title.y +=
            label_baseline(theme->fonts.header, name) - label_baseline(theme->fonts.small, name);
    }
    Color ink = theme->colors.header_text;
    if (!theme_is_portrait(theme)) {
        name.width = title.x - theme->metrics.padding - name.x;
    }
    Rect mark = brand_mark_lead_area(name, theme->fonts.header);
    int step = brand_mark_lead_step(mark);
    if (name.width - step >= text_width(theme->fonts.header, FIRMWARE_SHORT_NAME)) {
        brand_mark_draw(art->canvas, (BrandMark){mark, 0, UINT8_MAX, ink});
        name.x += step;
        name.width -= step;
    }
    label_draw(art->canvas, (TextStyle){theme->fonts.header, ink, false},
               (Label){name, FIRMWARE_SHORT_NAME});
    label_draw(art->canvas, (TextStyle){theme->fonts.small, tint(theme->colors.accent, ink), false},
               (Label){title, text});
}

static void draw_stage(const ChargeArt *art)
{
    const Theme *theme = art->theme;
    int top = theme->metrics.header_height;
    Rect stage = {0, top, theme->metrics.screen_width, art->layout.hint.y - top};
    canvas_fill_gradient(art->canvas, stage, theme->colors.backdrop_top,
                         theme->colors.backdrop_bottom);
}

static int shown_level(HalBattery battery)
{
    return battery.known && !battery.charge_disabled ? shown_percent(battery) : 0;
}

static Color sun_color(const ThemeColors *colors, int step)
{
    return step < SUN_MIDDLE ? color_between(colors->accent_alt, colors->accent, step, SUN_MIDDLE)
                             : color_between(colors->accent, COLOR_RGB(239, 85, 189),
                                             step - SUN_MIDDLE, SUN_STEPS - SUN_MIDDLE);
}

static bool sun_gap(int step)
{
    return (step >= 157 && step < 172) || (step >= 205 && step < 223);
}

static int sun_half(int half, int room)
{
    while (half * half < room) {
        half++;
    }
    while (half * half > room) {
        half--;
    }
    return half;
}

static void draw_sun(const ChargeArt *art)
{
    const ThemeColors *colors = &art->theme->colors;
    Rect sun = art->layout.battery;
    int rise = sun.width * shown_level(art->battery) / FULL_PERCENT;
    int top = sun.y + sun.width - rise;
    int half = 0;
    for (int row = 0; row < rise; row++) {
        half = sun_half(half, row * (sun.width - row));
        int step = row * SUN_STEPS / sun.width;
        if (!sun_gap(step)) {
            Rect line = {sun.x + sun.width / 2 - half, top + row, half * 2, 1};
            canvas_fill_rect(art->canvas, line, sun_color(colors, step));
        }
    }
}

static void draw_horizon(const ChargeArt *art)
{
    const ThemeColors *colors = &art->theme->colors;
    Rect sun = art->layout.battery;
    Rect line = {0, sun.y + sun.width, art->theme->metrics.screen_width, HORIZON_HEIGHT};
    canvas_fill_rect(art->canvas, line, colors->text);
    line.x = sun.x;
    line.width = sun.width;
    canvas_fill_rect(art->canvas, line,
                     color_between(colors->text, colors->accent, art->glow, GLOW_STEPS));
}

static void draw_battery(const ChargeArt *art)
{
    const ThemeColors *colors = &art->theme->colors;
    Rect meter = art->layout.battery;
    int step = meter.width / METER_STEPS;
    int edge = meter.width * shown_level(art->battery) / FULL_PERCENT;
    Color rest = color_between(colors->backdrop_bottom, colors->text,
                               2 + (!art->battery.known ? art->glow : 0), 8);
    Color lit = color_between(colors->accent, colors->text, art->glow, GLOW_STEPS);
    for (int index = 0; index < METER_STEPS; index++) {
        int x = index * step;
        Rect bar = {meter.x + x, meter.y, step - 2, 4};
        canvas_fill_rect(art->canvas, bar, rest);
        if (x < edge) {
            bar.width = smaller(bar.width, edge - x);
            canvas_fill_rect(art->canvas, bar, lit);
        }
        canvas_fill_rect(art->canvas, (Rect){bar.x, meter.y + 7, 1, index % 5 == 0 ? 4 : 2},
                         colors->text_tertiary);
    }
}

static IconId sign_of(HalBattery battery)
{
    return battery.usb_power && battery.charge_disabled ? ICON_PLUG : ICON_BOLT;
}

static void draw_scaled(const ChargeArt *art, Rect area, const char *text)
{
    const Font *font = art->theme->fonts.title;
    TextStyle style = {font, art->theme->colors.text, true};
    int width = text_style_width(style, text);
    bool fits = width * READOUT_SCALE <= area.width &&
                font_line_height(font) * READOUT_SCALE <= area.height;
    int scale = fits ? READOUT_SCALE : 1;
    int x = area.x + (area.width - width * scale) / 2;
    Canvas clipped = canvas_clipped(art->canvas, area);
    const char *cursor = text;
    for (uint32_t codepoint = utf8_next(&cursor); codepoint != 0; codepoint = utf8_next(&cursor)) {
        const Glyph *glyph = font_find_glyph(font, codepoint);
        if (glyph != NULL) {
            int advance = text_cell_width(style, codepoint, glyph->advance) * scale;
            text_draw_glyph_scaled(&clipped, style, (Rect){x, area.y, advance, area.height},
                                   codepoint, scale);
            x += advance;
        }
    }
}

static void draw_percent(const ChargeArt *art)
{
    char text[TEXT_CAPACITY];
    charge_screen_level_text(art->battery, text, sizeof text);
    if (art->battery.known || art->battery.charge_disabled) {
        draw_scaled(art, art->layout.percent, text);
        return;
    }
    const Theme *theme = art->theme;
    draw_label(art, art->layout.percent,
               (TextStyle){theme->fonts.title, theme->colors.text_secondary, false}, text);
}

static Color state_color(const ChargeArt *art)
{
    const ThemeColors *colors = &art->theme->colors;
    if (art->battery.usb_power && full(art->battery)) {
        return tint(colors->success, colors->text);
    }
    return colors->text;
}

static const char *state_text(HalBattery battery)
{
    if (battery.charging && hal_power_battery_care() == PLUG_CARE_FULL_ONCE) {
        return i18n_text(STR_CHARGE_TO_FULL);
    }
    return charge_screen_text(battery);
}

static Rect sign_room(const ChargeArt *art, Rect status, int text, int icon)
{
    int overflow =
        (status.width + text) / 2 + art->theme->metrics.padding / 2 + icon - status.width;
    status.x -= overflow > 0 ? overflow : 0;
    return status;
}

static void draw_sign(const ChargeArt *art, Rect area, int text, IconId sign)
{
    int height = font_line_height(art->theme->fonts.small);
    int icon = icon_width(sign, height);
    area.x += (area.width + text) / 2 + art->theme->metrics.padding / 2;
    area.y += (area.height - height) / 2;
    area.width = icon;
    area.height = height;
    icon_draw(art->canvas, sign, area,
              (IconInk){art->theme->colors.accent, art->theme->colors.accent});
}

static bool sign_fits(const ChargeArt *art, int text, int icon)
{
    return text + art->theme->metrics.padding / 2 + icon <= art->layout.status.width;
}

static void draw_state(const ChargeArt *art)
{
    const char *text = state_text(art->battery);
    IconId sign = sign_of(art->battery);
    bool slow = art->battery.usb_power && art->battery.charge_idle;
    bool signed_state = flowing(art->battery) || slow || sign == ICON_PLUG;
    int icon = icon_width(sign, font_line_height(art->theme->fonts.small));
    int reserve = signed_state ? art->theme->metrics.padding + 2 * icon : 0;
    const Font *font = art->theme->fonts.title;
    if (text_width(font, text) + reserve > art->layout.status.width) {
        font = art->theme->fonts.small;
    }
    int width = text_width(font, text);
    signed_state = signed_state && sign_fits(art, width, icon);
    Rect status =
        signed_state ? sign_room(art, art->layout.status, width, icon) : art->layout.status;
    draw_label(art, status, (TextStyle){font, state_color(art), false}, text);
    if (signed_state) {
        draw_sign(art, status, width, sign);
    }
}

static void draw_estimate(const ChargeArt *art, Rect area, TextStyle style, const char *summary)
{
    char eta[TEXT_CAPACITY];
    StringBuilder text = string_builder_make(eta, sizeof eta);
    uint32_t minutes = charging_rate.minutes;
    StringId pattern = minutes >= 60 ? STR_CHARGE_FULL_IN : STR_CHARGE_FULL_MINUTES;
    i18n_format_counts(&text, pattern, minutes >= 60 ? minutes / 60 : minutes, minutes % 60);
    int pad = art->theme->metrics.padding;
    int eta_width = text_width(style.font, eta);
    int summary_width = text_width(style.font, summary);
    bool stacked = stacks_trend(art->theme);
    if (eta_width + (stacked ? 0 : summary_width + 3 * pad) > area.width) {
        text = string_builder_make(eta, sizeof eta);
        i18n_format_counts(&text, STR_BATTERY_MINUTES_SHORT, minutes, 0);
        eta_width = text_width(style.font, eta);
    }
    if (stacked) {
        area.height /= 2;
        draw_label(art, area, style, summary);
        area.y += area.height;
        draw_label(art, area, style, eta);
    } else if (minutes == 0 || summary_width + eta_width + 3 * pad > area.width) {
        draw_label(art, area, style, minutes ? eta : summary);
    } else {
        bool rtl = i18n_is_rtl();
        int right = area.x + area.width - pad;
        int left = area.x + pad;
        area.width = summary_width;
        area.x = rtl ? right - summary_width : left;
        draw_label(art, area, style, summary);
        area.width = eta_width;
        area.x = rtl ? left : right - eta_width;
        draw_label(art, area, style, eta);
    }
}

static void draw_trend(const ChargeArt *art)
{
    const Theme *theme = art->theme;
    footer_hints_draw(art->canvas, theme, art->layout.hint, HINTS);
    if (!flowing(art->battery) || charging_rate.rate == 0) {
        return;
    }
    char rate[TEXT_CAPACITY];
    StringBuilder value = string_builder_make(rate, sizeof rate);
    i18n_format_counts(&value, STR_CHARGE_RATE, charging_rate.rate, 0);
    char summary[TEXT_CAPACITY];
    StringBuilder text = string_builder_make(summary, sizeof summary);
    StringId source = charging_rate.computer ? STR_CHARGE_COMPUTER : STR_CHARGE_CHARGER;
    const char *arguments[] = {i18n_text(source), rate};
    i18n_format(&text, STR_CHARGE_SUMMARY, arguments, 2);
    Rect area = art->layout.detail;
    area.height -= art->layout.hint.height;
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    draw_estimate(art, area, style, summary);
}

void charge_art_draw(Canvas *canvas, const Theme *theme, HalBattery battery, uint32_t now_ms)
{
    charge_art_observe(battery, now_ms);
    Theme charging = charging_theme(theme);
    theme = &charging;
    ChargeArt art = {.canvas = canvas,
                     .theme = theme,
                     .battery = battery,
                     .layout = art_layout(theme),
                     .glow = glow_at(battery, now_ms)};
    draw_stage(&art);
    if (shows_sun(theme)) {
        draw_sun(&art);
        draw_horizon(&art);
    } else {
        draw_header(&art);
        draw_battery(&art);
    }
    draw_percent(&art);
    draw_state(&art);
    draw_trend(&art);
}
