#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/text.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "plug_modes.h"
#include "screen_modules.h"
#include "screen_snapshot.h"
#include "screens/charge_rate.h"
#include "screens/charge_screen.h"
#include "test_pack.h"
#include "text_spy.h"
#include "ui/brand_mark.h"
#include "ui/icons.h"
#include "ui/label.h"

static void usb_power_does_not_mean_the_battery_is_full(void)
{
    const char *text =
        charge_screen_text((HalBattery){.known = true, .percent = 64, .usb_power = true});
    CHECK(strcmp(text, i18n_text(STR_CHARGED)) != 0);
}

static void an_unknown_battery_is_never_reported_full(void)
{
    const char *text = charge_screen_text((HalBattery){.usb_power = true});
    CHECK(strcmp(text, i18n_text(STR_CHARGED)) != 0);
}

static void battery_power_is_never_reported_charging(void)
{
    const char *text = charge_screen_text((HalBattery){.known = true, .percent = 64});
    CHECK(strstr(text, i18n_text(STR_CHARGING)) == NULL);
}

static void a_known_full_battery_on_usb_is_reported_charged(void)
{
    const char *text =
        charge_screen_text((HalBattery){.known = true, .percent = 100, .usb_power = true});
    CHECK(strcmp(text, i18n_text(STR_CHARGED)) == 0);
}

static void idle_usb_preserves_the_level_without_claiming_a_finished_charge(void)
{
    HalBattery battery = {.known = true, .percent = 89, .usb_power = true, .charge_idle = true};
    char text[64];
    charge_screen_level_text(battery, text, sizeof text);
    CHECK(strcmp(text, "89%") == 0);
    CHECK(strcmp(charge_screen_text(battery), i18n_text(STR_CHARGING_SLOWLY)) == 0);
    battery.percent = 100;
    CHECK(strcmp(charge_screen_text(battery), i18n_text(STR_CHARGING_SLOWLY)) == 0);
    HalBattery full = battery;
    full.charge_idle = false;
    CHECK(app_usb_battery_changed(&battery, &full));
    CHECK(!app_usb_battery_changed(&battery, &battery));
}

static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static bool saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static void rect_fits(Rect area, const Theme *theme)
{
    CHECK(area.width > 0);
    CHECK(area.height > 0);
    CHECK(area.x >= 0);
    CHECK(area.y >= 0);
    CHECK(area.x + area.width <= theme->metrics.screen_width);
    CHECK(area.y + area.height <= theme->metrics.screen_height);
}

static bool battery_shows(const Theme *theme, Color color)
{
    Rect battery = charge_screen_art_layout(theme).battery;
    for (int y = battery.y; y < battery.y + battery.height; y++) {
        for (int x = battery.x; x < battery.x + battery.width; x++) {
            if (pixels[y * theme->metrics.screen_width + x] == color) {
                return true;
            }
        }
    }
    return false;
}

static void an_unknown_battery_has_no_invented_percent_or_voltage(void)
{
    Theme theme = BOARD_THEME;
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    text_spy_reset();
    charge_screen_draw_at(&canvas, &theme, (HalBattery){.usb_power = true},
                          hal_clock_milliseconds());
    CHECK(saw(i18n_text(STR_POWER_UNKNOWN)));
    CHECK(saw(i18n_text(STR_POWER_USB)));
    CHECK(!battery_shows(&theme, theme.colors.success));
    CHECK(!saw("0%"));
    CHECK(!saw("0 mV"));
    CHECK(!saw(i18n_text(STR_CHARGED)));
}

static uint32_t frame_hash(const Theme *theme)
{
    uint32_t hash = 2166136261u;
    for (int index = 0; index < theme->metrics.screen_width * theme->metrics.screen_height;
         index++) {
        hash = (hash ^ pixels[index]) * 16777619u;
    }
    return hash;
}

static uint32_t charging_frame(HalBattery battery, uint32_t now_ms)
{
    Theme theme = BOARD_THEME;
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    fake_hal_set_milliseconds(now_ms);
    charge_screen_draw_at(&canvas, &theme, battery, now_ms);
    return frame_hash(&theme);
}

static void actual_usb_charging_has_brief_clock_driven_energy_motion(void)
{
    HalBattery battery = {.known = true, .percent = 64, .charging = true, .usb_power = true};
    uint32_t first = charging_frame(battery, 0);
    CHECK_EQUAL(first, charging_frame(battery, CHARGE_SCREEN_FRAME_MS - 1));
    CHECK(first != charging_frame(battery, CHARGE_SCREEN_FRAME_MS));
    CHECK_EQUAL(first, charging_frame(battery, CHARGE_SCREEN_FRAME_MS * CHARGE_SCREEN_PHASES));
}

static void charged_battery_and_noncharging_power_states_stay_still(void)
{
    static const HalBattery states[] = {
        {.known = true, .percent = 100, .usb_power = true},
        {.known = true, .percent = 64, .usb_power = true},
        {.known = true, .percent = 64, .charging = true},
        {.usb_power = true},
    };
    for (size_t index = 0; index < sizeof states / sizeof states[0]; index++) {
        CHECK_EQUAL(charging_frame(states[index], 0), charging_frame(states[index], 200));
    }
}

static Theme charge_theme(int size, int orientation)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    return theme;
}

static Canvas charge_canvas(const Theme *theme)
{
    return canvas_make(pixels,
                       (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
}

static void the_hint_sits_inside_the_detail_band(ChargeScreenLayout layout, const Theme *theme)
{
    rect_fits(layout.hint, theme);
    CHECK(layout.hint.x >= layout.detail.x);
    CHECK(layout.hint.y >= layout.detail.y);
    CHECK(layout.hint.x + layout.hint.width <= layout.detail.x + layout.detail.width);
    CHECK(layout.hint.y + layout.hint.height <= layout.detail.y + layout.detail.height);
}

static void layout_fits_without_overlap(const Theme *theme, int orientation)
{
    ChargeScreenLayout layout = charge_screen_art_layout(theme);
    rect_fits(layout.header, theme);
    rect_fits(layout.battery, theme);
    rect_fits(layout.percent, theme);
    rect_fits(layout.status, theme);
    rect_fits(layout.detail, theme);
    the_hint_sits_inside_the_detail_band(layout, theme);
    CHECK(layout.battery.height >= 2 * font_line_height(theme->fonts.small));
    CHECK(layout.header.y + layout.header.height <= layout.battery.y);
    CHECK(layout.header.y + layout.header.height <= layout.percent.y);
    CHECK(layout.percent.y + layout.percent.height <= layout.status.y);
    CHECK(layout.status.y + layout.status.height <= layout.detail.y - theme->metrics.padding);
    CHECK(layout.battery.y + layout.battery.height <= layout.detail.y - theme->metrics.padding);
    if (orientation == ORIENTATION_LANDSCAPE) {
        CHECK(layout.battery.x + layout.battery.width <= layout.percent.x);
    } else {
        CHECK(layout.battery.y + layout.battery.height <= layout.percent.y);
    }
}

static void graphical_charge_layout_fits_all_six_variants_without_text_overlap(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            layout_fits_without_overlap(&theme, orientation);
        }
    }
}

static bool shows_mark(const Canvas *canvas, Rect row, const Font *font)
{
    Rect mark = brand_mark_lead_area(row, font);
    int middle = mark.width / 2;
    return canvas_pixel_at(canvas, mark.x + middle, mark.y + middle) ==
           brand_mark_sun_row(middle, mark.width);
}

static void the_charge_header_leads_the_whole_name_with_the_mark_in_all_six_variants(void)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            Canvas canvas = charge_canvas(&theme);
            text_spy_reset();
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            int line = font_line_height(theme.fonts.header);
            int pad = theme.metrics.padding;
            bool portrait = theme_is_portrait(&theme);
            Rect row = {pad, 0, theme.metrics.screen_width - 2 * pad, portrait ? line : line + 1};
            CHECK(shows_mark(&canvas, row, theme.fonts.header));
            CHECK(saw(FIRMWARE_SHORT_NAME));
        }
    }
}

static void unknown_artwork_never_uses_a_stale_percentage(void)
{
    HalBattery unknown = {.usb_power = true, .charging = true, .percent = 1};
    uint32_t first = charging_frame(unknown, 0);
    unknown.percent = 99;
    CHECK_EQUAL(first, charging_frame(unknown, 0));
    CHECK(first != charging_frame(unknown, CHARGE_SCREEN_FRAME_MS));
    CHECK(!saw("1%"));
    CHECK(!saw("99%"));
}

static void values_above_full_render_as_full_instead_of_overflowing_the_battery(void)
{
    HalBattery full = {.known = true, .percent = 100, .usb_power = true};
    uint32_t first = charging_frame(full, 0);
    full.percent = 255;
    CHECK_EQUAL(first, charging_frame(full, 0));
}

static void charging_artwork_draws_identically_in_display_strips(void)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            Canvas canvas = charge_canvas(&theme);
            charge_screen_draw_at(&canvas, &theme, battery, CHARGE_SCREEN_FRAME_MS);
            screen_snapshot_write(&canvas, "charging", orientation * 3 + size);
            uint32_t first = frame_hash(&theme);
            canvas_clear(&canvas, COLOR_RGB(255, 0, 255));
            for (int y = 0; y < theme.metrics.screen_height; y += 23) {
                Canvas strip =
                    canvas_clipped(&canvas, (Rect){0, y, theme.metrics.screen_width, 23});
                charge_screen_draw_at(&strip, &theme, battery, CHARGE_SCREEN_FRAME_MS);
            }
            CHECK_EQUAL(first, frame_hash(&theme));
        }
    }
}

static Color still[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static bool changes_stay_inside(const Theme *theme, Rect area)
{
    for (int y = 0; y < theme->metrics.screen_height; y++) {
        for (int x = 0; x < theme->metrics.screen_width; x++) {
            int index = y * theme->metrics.screen_width + x;
            if (pixels[index] != still[index] &&
                rect_is_empty(rect_intersection(area, (Rect){x, y, 1, 1}))) {
                return false;
            }
        }
    }
    return true;
}

static void charging_motion_redraws_only_the_inside_of_the_battery(void)
{
    static const HalBattery states[] = {
        {.known = true, .percent = 64, .charging = true, .usb_power = true},
        {.known = true, .percent = 2, .charging = true, .usb_power = true},
        {.charging = true, .usb_power = true},
    };
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            Canvas canvas = charge_canvas(&theme);
            Rect battery = charge_screen_art_layout(&theme).battery;
            for (size_t index = 0; index < sizeof states / sizeof states[0]; index++) {
                charge_screen_draw_at(&canvas, &theme, states[index], 0);
                memcpy(still, pixels, sizeof still);
                uint32_t peak = CHARGE_SCREEN_FRAME_MS * CHARGE_SCREEN_PHASES / 2;
                charge_screen_draw_at(&canvas, &theme, states[index], peak);
                CHECK(memcmp(still, pixels, sizeof still) != 0);
                CHECK(changes_stay_inside(&theme, battery));
            }
        }
    }
}

static void every_theme_paints_its_header_band_and_backdrop(void)
{
    HalBattery battery = {.known = true, .percent = 64, .charging = true, .usb_power = true};
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        Theme theme = BOARD_THEME;
        default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
        Canvas canvas = charge_canvas(&theme);
        charge_screen_draw_at(&canvas, &theme, battery, 0);
        CHECK_EQUAL(theme.colors.header_background, pixels[0]);
        CHECK_EQUAL(theme.colors.backdrop_top,
                    pixels[theme.metrics.header_height * theme.metrics.screen_width]);
        CHECK(battery_shows(&theme, theme.colors.success));
    }
}

static void a_nearly_empty_battery_still_shows_a_sliver_of_charge(void)
{
    Theme theme = BOARD_THEME;
    Canvas canvas = charge_canvas(&theme);
    charge_screen_draw_at(&canvas, &theme,
                          (HalBattery){.known = true, .percent = 1, .usb_power = true}, 0);
    CHECK(battery_shows(&theme, theme.colors.success));
    charge_screen_draw_at(&canvas, &theme, (HalBattery){.known = true, .usb_power = true}, 0);
    CHECK(!battery_shows(&theme, theme.colors.success));
}

static void explicit_frame_time_keeps_the_picture_independent_of_clock_reads(void)
{
    Theme theme = BOARD_THEME;
    Canvas canvas = charge_canvas(&theme);
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    fake_hal_set_milliseconds(0);
    charge_screen_draw_at(&canvas, &theme, battery, CHARGE_SCREEN_FRAME_MS);
    uint32_t first = frame_hash(&theme);
    fake_hal_set_milliseconds(9999);
    charge_screen_draw_at(&canvas, &theme, battery, CHARGE_SCREEN_FRAME_MS);
    CHECK_EQUAL(first, frame_hash(&theme));
}

static void wireframe_pulse_is_limited_to_one_frame_per_second(void)
{
    CHECK(CHARGE_SCREEN_FRAME_MS >= 1000);
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    CHECK_EQUAL(charging_frame(battery, 0), charging_frame(battery, CHARGE_SCREEN_FRAME_MS - 1));
    CHECK(charging_frame(battery, 0) != charging_frame(battery, CHARGE_SCREEN_FRAME_MS));
}

static Color reference_pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static void the_power_title_sits_on_the_name_baseline_in_landscape(void)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    for (int compact = 0; compact < 2; compact++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, ORIENTATION_LANDSCAPE);
            default_theme_set_status_bar(&theme, compact != 0);
            Canvas canvas = charge_canvas(&theme);
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            Rect header = charge_screen_art_layout(&theme).header;
            const char *title = i18n_text(STR_POWER_TITLE);
            int width = text_width(theme.fonts.small, title);
            Rect band = {header.x + header.width - width, 0, width, header.height - 1};
            Canvas reference = canvas_make(reference_pixels, canvas.bounds);
            canvas_fill_rect(&reference, band, theme.colors.header_background);
            Rect name = {header.x, header.y, header.width, header.height - 1};
            int baseline = label_baseline(BOARD_THEME.fonts.header, name);
            text_draw(&reference, (TextStyle){theme.fonts.small, theme.colors.header_text, false},
                      (Point){band.x, baseline}, title);
            int differences = 0;
            for (int y = band.y; y < band.y + band.height; y++) {
                for (int x = band.x; x < band.x + band.width; x++) {
                    bool drawn = canvas_pixel_at(&canvas, x, y) != theme.colors.header_background;
                    bool expected =
                        canvas_pixel_at(&reference, x, y) != theme.colors.header_background;
                    differences += drawn != expected;
                }
            }
            CHECK_EQUAL(0, differences);
        }
    }
}

static void compact_status_does_not_compress_the_charge_header(void)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            Canvas canvas = charge_canvas(&theme);
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            uint32_t standard = frame_hash(&theme);
            default_theme_set_status_bar(&theme, true);
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            CHECK_EQUAL(standard, frame_hash(&theme));
        }
    }
}

static void disabled_charging_is_shown_even_when_the_usb_rail_reads_full(void)
{
    char text[64];
    HalBattery battery = {
        .known = true, .usb_power = true, .percent = 100, .charge_disabled = true};
    charge_screen_level_text(battery, text, sizeof text);
    CHECK(strcmp(text, i18n_text(STR_USB)) == 0);
    CHECK(strcmp(charge_screen_text(battery), i18n_text(STR_CHARGE_DISABLED)) == 0);
    HalBattery before = battery;
    before.charge_disabled = false;
    CHECK(app_usb_battery_changed(&before, &battery));
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            ChargeScreenLayout layout = charge_screen_art_layout(&theme);
            CHECK(text_width(theme.fonts.title, text) <= layout.status.width);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            uint32_t full_rail = frame_hash(&theme);
            HalBattery settled = battery;
            settled.percent = 77;
            CHECK(!app_usb_battery_changed(&battery, &settled));
            charge_screen_draw_at(&canvas, &theme, settled, 0);
            CHECK_EQUAL(full_rail, frame_hash(&theme));
            screen_snapshot_write(&canvas, "charge-usb-only", orientation * TEXT_SIZE_COUNT + size);
        }
    }
}

static void the_fill_edge_matches_the_percentage_at_every_pulse_phase(void)
{
    static const int levels[] = {1, 40, 64, 80, 100};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            Canvas canvas = charge_canvas(&theme);
            Rect battery = charge_screen_art_layout(&theme).battery;
            int stroke = battery.height / 14;
            stroke = stroke < 2 ? 2 : stroke;
            int nub = battery.height / 8;
            nub = nub < 1 ? 1 : nub;
            Rect room = {battery.x + 2 * stroke, battery.y + 2 * stroke,
                         battery.width - nub - 4 * stroke, battery.height - 4 * stroke};
            for (uint32_t phase = 0; phase < CHARGE_SCREEN_PHASES; phase++) {
                uint32_t now = phase * CHARGE_SCREEN_FRAME_MS;
                HalBattery state = {.known = true, .usb_power = true, .charging = true};
                charge_screen_draw_at(&canvas, &theme, state, now);
                memcpy(still, pixels, sizeof still);
                for (size_t level = 0; level < sizeof levels / sizeof levels[0]; level++) {
                    state.percent = (uint8_t)levels[level];
                    charge_screen_draw_at(&canvas, &theme, state, now);
                    int edge = room.width * state.percent / 100;
                    edge = edge < 1 ? 1 : edge;
                    bool edge_matches = true;
                    int grid_step = (battery.height - 2 * stroke) / 4;
                    grid_step = grid_step < 6 ? 6 : grid_step;
                    for (int x = 0; x < room.width; x++) {
                        if ((x + stroke) % grid_step == 0) {
                            continue;
                        }
                        for (int y = room.y; y < room.y + room.height; y++) {
                            if ((y - battery.y - stroke) % grid_step == 0) {
                                continue;
                            }
                            int index = y * theme.metrics.screen_width + room.x + x;
                            edge_matches &= (x < edge) == (pixels[index] != still[index]);
                        }
                    }
                    CHECK(edge_matches);
                }
            }
        }
    }
}

static void rate_needs_a_window_and_updates_only_once_a_minute(void)
{
    ChargeRate rate = {0};
    HalBattery battery = {.known = true, .usb_power = true, .charging = true, .percent = 50};
    for (uint32_t minute = 0; minute <= 20; minute++) {
        battery.percent = (uint8_t)(50 + minute * 3 / 10);
        charge_rate_update(&rate, battery, minute * 60000, false);
        if (minute < 7) {
            CHECK_EQUAL(0, rate.rate);
            CHECK_EQUAL(0, rate.minutes);
        }
    }
    CHECK_EQUAL(18, rate.rate);
    CHECK(rate.minutes > 0);
    CHECK_EQUAL(0, rate.minutes % 5);
    uint16_t minutes = rate.minutes;
    battery.percent = 80;
    charge_rate_update(&rate, battery, 20 * 60000 + 59000, false);
    CHECK_EQUAL(18, rate.rate);
    CHECK_EQUAL(minutes, rate.minutes);
    charge_rate_update(&rate, battery, 21 * 60000, false);
    CHECK_EQUAL(0, rate.rate);
    CHECK_EQUAL(0, rate.minutes);
}

static void stale_samples_drops_sources_and_power_changes_restart_the_window(void)
{
    HalBattery battery = {.known = true, .usb_power = true, .charging = true, .percent = 40};
    ChargeRate rate = {0};
    for (uint32_t minute = 0; minute <= 12; minute++) {
        battery.percent = (uint8_t)(40 + minute / 2);
        charge_rate_update(&rate, battery, minute * 60000, false);
    }
    CHECK(rate.rate > 0);
    ChargeRate stable = rate;
    charge_rate_update(&rate, battery, 12 * 60000 + 1, true);
    CHECK_EQUAL(0, rate.rate);
    CHECK(rate.computer);
    rate = stable;
    battery.percent--;
    charge_rate_update(&rate, battery, 13 * 60000, false);
    CHECK_EQUAL(0, rate.rate);
    rate = stable;
    charge_rate_update(&rate, battery, 14 * 60000, false);
    CHECK_EQUAL(0, rate.rate);
    rate = stable;
    battery.known = false;
    charge_rate_update(&rate, battery, 12 * 60000 + 1, false);
    CHECK(!rate.active);
    CHECK_EQUAL(0, rate.rate);
    rate = stable;
    battery.known = true;
    battery.usb_power = false;
    charge_rate_update(&rate, battery, 12 * 60000 + 1, false);
    CHECK(!rate.active);
    rate = stable;
    battery.usb_power = true;
    battery.charging = false;
    battery.charge_idle = true;
    charge_rate_update(&rate, battery, 12 * 60000 + 1, false);
    CHECK_EQUAL(0, rate.rate);
    CHECK_EQUAL(0, rate.minutes);
    CHECK(!rate.active);
}

static void rate_uses_elapsed_time_and_survives_clock_wrap(void)
{
    ChargeRate rate = {0};
    HalBattery battery = {.known = true, .usb_power = true, .charging = true};
    uint32_t start = UINT32_MAX - 120000;
    for (uint32_t index = 0; index <= 20; index++) {
        battery.percent = (uint8_t)(30 + index / 2);
        charge_rate_update(&rate, battery, start + index * 75000, false);
    }
    CHECK_EQUAL(24, rate.rate);
    CHECK(rate.minutes > 0);
}

static void rate_contact_sheets_cover_warmup_normal_near_full_and_full(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            default_theme_set_appearance(&theme, APPEARANCE_NEON_NOIR);
            Canvas canvas = charge_canvas(&theme);
            fake_hal_set_charging_host(orientation == ORIENTATION_LANDSCAPE);
            HalBattery battery = {.known = true, .usb_power = false};
            charge_art_observe(battery, 0);
            battery =
                (HalBattery){.known = true, .usb_power = true, .charging = true, .percent = 50};
            text_spy_reset();
            charge_screen_draw_at(&canvas, &theme, battery, 0);
            CHECK(saw(i18n_text(STR_CHARGING)));
            screen_snapshot_write(&canvas, "rate-measuring", orientation * 3 + size);
            for (uint32_t minute = 1; minute <= 20; minute++) {
                battery.percent = (uint8_t)(50 + minute * 3 / 10);
                charge_art_observe(battery, minute * 60000);
            }
            charge_screen_draw_at(&canvas, &theme, battery, 20 * 60000);
            screen_snapshot_write(&canvas, "rate-normal", orientation * 3 + size);
            battery.usb_power = false;
            charge_art_observe(battery, 0);
            battery.usb_power = true;
            for (uint32_t minute = 0; minute <= 20; minute++) {
                battery.percent = (uint8_t)(90 + minute * 3 / 10);
                charge_art_observe(battery, minute * 60000);
            }
            charge_screen_draw_at(&canvas, &theme, battery, 20 * 60000);
            screen_snapshot_write(&canvas, "rate-near-full", orientation * 3 + size);
            battery.charging = false;
            battery.charge_idle = true;
            text_spy_reset();
            charge_screen_draw_at(&canvas, &theme, battery, 20 * 60000 + 1);
            CHECK(saw(i18n_text(STR_CHARGING_SLOWLY)));
            CHECK(!saw(i18n_text(STR_CHARGING)));
            CHECK(!saw(i18n_text(STR_CHARGED)));
            screen_snapshot_write(&canvas, "rate-idle", orientation * 3 + size);
            battery.charge_idle = false;
            battery.percent = 100;
            charge_screen_draw_at(&canvas, &theme, battery, 21 * 60000);
            screen_snapshot_write(&canvas, "rate-full", orientation * 3 + size);
        }
    }
    fake_hal_set_charging_host(false);
}

static int text_pixels_in(const Canvas *canvas, Rect area, Color color)
{
    int count = 0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            count += canvas_pixel_at(canvas, x, y) == color ? 1 : 0;
        }
    }
    return count;
}

static int sign_pixels(HalBattery battery)
{
    Theme theme = BOARD_THEME;
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    charge_screen_draw_at(&canvas, &theme, battery, 0);
    return text_pixels_in(&canvas, charge_screen_art_layout(&theme).status, theme.colors.accent);
}

static void only_charging_off_shows_a_plug_and_slow_charging_keeps_the_bolt(void)
{
    HalBattery resting = {.known = true, .usb_power = true, .percent = 70};
    HalBattery held_off = resting;
    held_off.charge_disabled = true;
    HalBattery idle = resting;
    idle.charge_idle = true;
    HalBattery charging = resting;
    charging.charging = true;
    int plain = sign_pixels(resting);
    CHECK(sign_pixels(held_off) > plain);
    CHECK(sign_pixels(idle) > plain);
    CHECK(sign_pixels(idle) != sign_pixels(held_off));
    CHECK(sign_pixels(charging) > plain);
    CHECK(sign_pixels(held_off) != sign_pixels(charging));
}

static int spill_pixels(Theme *theme, HalBattery battery)
{
    enum {
        SPILL = 64
    };
    static Color wide[(HAL_DISPLAY_LONG_SIDE + SPILL) * HAL_DISPLAY_LONG_SIDE];
    int width = theme->metrics.screen_width + SPILL;
    Canvas canvas = canvas_make(wide, (Rect){0, 0, width, theme->metrics.screen_height});
    charge_screen_draw_at(&canvas, theme, battery, 0);
    Rect status = charge_screen_art_layout(theme).status;
    int right = status.x + status.width;
    Rect beyond = {right, status.y, width - right, status.height};
    return text_pixels_in(&canvas, beyond, theme->colors.accent);
}

static void the_state_sign_stays_inside_the_status_area_in_all_six_variants(void)
{
    HalBattery off = {.known = true, .usb_power = true, .percent = 70, .charge_disabled = true};
    HalBattery slow = {.known = true, .usb_power = true, .percent = 70, .charge_idle = true};
    HalBattery charging = {.known = true, .usb_power = true, .percent = 70, .charging = true};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            CHECK_EQUAL(0, spill_pixels(&theme, off));
            CHECK_EQUAL(0, spill_pixels(&theme, slow));
            CHECK_EQUAL(0, spill_pixels(&theme, charging));
            hal_power_use_battery_care(PLUG_CARE_FULL_ONCE);
            CHECK_EQUAL(0, spill_pixels(&theme, charging));
            hal_power_use_battery_care(PLUG_CARE_FULL);
        }
    }
}

static int pixels_after_text(Theme *theme, HalBattery battery, const char *text)
{
    Canvas canvas = charge_canvas(theme);
    charge_screen_draw_at(&canvas, theme, battery, 0);
    Rect status = charge_screen_art_layout(theme).status;
    int left = status.x + (status.width + text_width(theme->fonts.small, text)) / 2;
    Rect after = {left, status.y, status.x + status.width - left, status.height};
    return text_pixels_in(&canvas, after, theme->colors.accent);
}

static int sign_need(const Theme *theme, const char *text, IconId sign)
{
    const Font *small = theme->fonts.small;
    int icon = icon_width(sign, font_line_height(small));
    return text_width(small, text) + theme->metrics.padding / 2 + icon;
}

static void check_sign_or_none(Theme *theme, const uint8_t *pack, StringId id, HalBattery battery)
{
    IconId sign = battery.charge_disabled ? ICON_PLUG : ICON_BOLT;
    int width = charge_screen_art_layout(theme).status.width;
    const char *text = test_pack_text(pack, id);
    if (sign_need(theme, text, sign) > width) {
        CHECK_EQUAL(0, pixels_after_text(theme, battery, text));
    }
}

static void check_state_room(Theme *theme, const uint8_t *pack)
{
    static const StringId BOLT[] = {STR_CHARGING, STR_CHARGING_SLOWLY};
    HalBattery on_usb = {.known = true, .usb_power = true, .percent = 70};
    int width = charge_screen_art_layout(theme).status.width;
    for (size_t index = 0; index < sizeof BOLT / sizeof BOLT[0]; index++) {
        CHECK(sign_need(theme, test_pack_text(pack, BOLT[index]), ICON_BOLT) <= width);
    }
    HalBattery off = on_usb;
    off.charge_disabled = true;
    check_sign_or_none(theme, pack, STR_CHARGE_DISABLED, off);
    HalBattery charging = on_usb;
    charging.charging = true;
    hal_power_use_battery_care(PLUG_CARE_FULL_ONCE);
    check_sign_or_none(theme, pack, STR_CHARGE_TO_FULL, charging);
    hal_power_use_battery_care(PLUG_CARE_FULL);
}

static void every_state_label_keeps_its_sign_only_where_both_fit_in_every_built_in_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        i18n_detach();
        CHECK(i18n_attach(pack, size));
        uint32_t segment = test_pack_segment_of(STR_CHARGE_TO_FULL);
        CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
                Theme theme = charge_theme(text, orientation);
                check_state_room(&theme, pack);
            }
        }
    }
    i18n_detach();
}

typedef struct StateCase {
    StringId id;
    HalBattery battery;
    uint8_t care;
} StateCase;

static const StateCase STATES[] = {
    {STR_CHARGING,
     {.known = true, .usb_power = true, .percent = 70, .charging = true},
     PLUG_CARE_FULL},
    {STR_CHARGE_TO_FULL,
     {.known = true, .usb_power = true, .percent = 70, .charging = true},
     PLUG_CARE_FULL_ONCE},
    {STR_CHARGING_SLOWLY,
     {.known = true, .usb_power = true, .percent = 70, .charge_idle = true},
     PLUG_CARE_FULL},
    {STR_CHARGE_DISABLED,
     {.known = true, .usb_power = true, .percent = 70, .charge_disabled = true},
     PLUG_CARE_FULL},
    {STR_CHARGED, {.known = true, .usb_power = true, .percent = 100}, PLUG_CARE_FULL},
    {STR_POWER_USB, {.known = true, .usb_power = true, .percent = 70}, PLUG_CARE_FULL},
    {STR_POWER_BATTERY, {.known = true, .percent = 70}, PLUG_CARE_FULL}};

static int narrowest_keeping_lines(const Font *font, const char *paragraph, int width)
{
    int lines = label_wrap_count(font, paragraph, width);
    while (width > 1 && label_wrap_count(font, paragraph, width - 1) == lines) {
        width--;
    }
    return width;
}

static void each_hint_line_wraps_balanced(const Theme *theme, const char *paragraph, int width)
{
    const Font *font = theme->fonts.small;
    int balanced = narrowest_keeping_lines(font, paragraph, width);
    for (const char *text = paragraph; *text != '\0';) {
        char line[TEST_PACK_TEXT_CAPACITY];
        size_t length = label_wrap_line(font, text, balanced);
        CHECK(length > 0);
        snprintf(line, sizeof line, "%.*s", (int)length, text);
        while (strlen(line) > 0 && line[strlen(line) - 1] == ' ') {
            line[strlen(line) - 1] = '\0';
        }
        CHECK(saw(line));
        text += length > 0 ? length : strlen(text);
        text += strspn(text, " ");
    }
}

static void each_hint_line_was_drawn_whole(const Theme *theme, const uint8_t *pack)
{
    static const StringId hints[] = {STR_CHARGE_MENU_HINT, STR_CHARGE_POWER_HINT};
    Rect area = charge_screen_art_layout(theme).hint;
    int lines = 0;
    for (size_t index = 0; index < sizeof hints / sizeof hints[0]; index++) {
        char hint[TEST_PACK_TEXT_CAPACITY];
        snprintf(hint, sizeof hint, "%s", test_pack_text(pack, hints[index]));
        lines += label_wrap_count(theme->fonts.small, hint, area.width);
        each_hint_line_wraps_balanced(theme, hint, area.width);
    }
    CHECK(lines * font_line_height(theme->fonts.small) <= area.height);
}

static void the_hint_lines_match_the_usb_screen_hint(const uint8_t *pack)
{
    char lines[2 * TEST_PACK_TEXT_CAPACITY];
    snprintf(lines, sizeof lines, "%s\n", test_pack_text(pack, STR_CHARGE_MENU_HINT));
    strncat(lines, test_pack_text(pack, STR_CHARGE_POWER_HINT), TEST_PACK_TEXT_CAPACITY);
    CHECK(strcmp(lines, test_pack_text(pack, STR_CHARGE_MODE_HINT)) == 0);
}

static void the_state_and_hint_show_whole(Theme *theme, const uint8_t *pack, size_t index, int shot)
{
    const StateCase *state = &STATES[index];
    hal_power_use_battery_care(state->care);
    Canvas canvas = charge_canvas(theme);
    text_spy_reset();
    charge_screen_draw_at(&canvas, theme, state->battery, 0);
    hal_power_use_battery_care(PLUG_CARE_FULL);
    screen_snapshot_write(&canvas, "charge-states", shot);
    char text[TEST_PACK_TEXT_CAPACITY];
    snprintf(text, sizeof text, "%s", test_pack_text(pack, state->id));
    CHECK(saw(text));
    int status = charge_screen_art_layout(theme).status.width;
    CHECK(text_width(theme->fonts.small, text) <= status);
    CHECK(theme_is_portrait(theme) || sign_need(theme, text, ICON_BOLT) <= status);
    each_hint_line_was_drawn_whole(theme, pack);
}

static void every_state_shows_whole_in_every_variant(const uint8_t *pack, int language)
{
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        Theme theme = charge_theme(variant % TEXT_SIZE_COUNT, variant / TEXT_SIZE_COUNT);
        for (size_t state = 0; state < sizeof STATES / sizeof STATES[0]; state++) {
            int shot = language * 100 + variant * 10 + (int)state;
            the_state_and_hint_show_whole(&theme, pack, state, shot);
        }
    }
}

static void no_state_label_is_cut_and_each_hint_line_wraps_balanced_in_every_built_in_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    int language = 0;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        i18n_detach();
        CHECK(i18n_attach(pack, size));
        the_hint_lines_match_the_usb_screen_hint(pack);
        uint32_t segment = test_pack_segment_of(STR_CHARGE_TO_FULL);
        CHECK(test_pack_segment_of(STR_CHARGE_MENU_HINT) == segment);
        CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
        every_state_shows_whole_in_every_variant(pack, language++);
    }
    i18n_detach();
}

static void measuring_trend_shows_whole_in_landscape(Theme *theme, bool computer)
{
    fake_hal_set_charging_host(computer);
    charge_art_observe((HalBattery){.known = true, .usb_power = false}, 0);
    HalBattery battery = {.known = true, .usb_power = true, .charging = true, .percent = 50};
    Canvas canvas = charge_canvas(theme);
    text_spy_reset();
    charge_screen_draw_at(&canvas, theme, battery, 0);
    char summary[TEST_PACK_TEXT_CAPACITY];
    StringBuilder text = string_builder_make(summary, sizeof summary);
    const char *args[] = {i18n_text(computer ? STR_CHARGE_COMPUTER : STR_CHARGE_CHARGER),
                          i18n_text(STR_CHARGE_MEASURING)};
    i18n_format(&text, STR_CHARGE_SUMMARY, args, 2);
    CHECK(saw(summary));
}

static void check_rate_summary_whole(void)
{
    char rate[32];
    StringBuilder value = string_builder_make(rate, sizeof rate);
    i18n_format_counts(&value, STR_CHARGE_RATE, 18, 0);
    char summary[TEST_PACK_TEXT_CAPACITY];
    StringBuilder text = string_builder_make(summary, sizeof summary);
    const char *args[] = {i18n_text(STR_CHARGE_CHARGER), rate};
    i18n_format(&text, STR_CHARGE_SUMMARY, args, 2);
    CHECK(saw(summary));
}

static void warmed_layout_and_rate_fit_without_overlap(Theme *theme, int orientation, int shot)
{
    fake_hal_set_charging_host(false);
    charge_art_observe((HalBattery){.known = true, .usb_power = false}, 0);
    HalBattery battery = {.known = true, .usb_power = true, .charging = true, .percent = 50};
    for (uint32_t minute = 0; minute <= 20; minute++) {
        battery.percent = (uint8_t)(50 + minute * 3 / 10);
        charge_art_observe(battery, minute * 60000);
    }
    layout_fits_without_overlap(theme, orientation);
    ChargeScreenLayout layout = charge_screen_art_layout(theme);
    if (layout.hint.y > layout.detail.y) {
        CHECK(layout.hint.y >= layout.detail.y + 2 * font_line_height(theme->fonts.small));
    }
    Canvas canvas = charge_canvas(theme);
    text_spy_reset();
    charge_screen_draw_at(&canvas, theme, battery, 20 * 60000);
    screen_snapshot_write(&canvas, "charge-rate-lang", shot);
    if (orientation == ORIENTATION_LANDSCAPE) {
        check_rate_summary_whole();
    }
}

static void check_language_layouts_and_trends(int language)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = charge_theme(size, orientation);
            charge_art_observe((HalBattery){.known = true, .usb_power = false}, 0);
            layout_fits_without_overlap(&theme, orientation);
            if (orientation == ORIENTATION_LANDSCAPE) {
                measuring_trend_shows_whole_in_landscape(&theme, false);
                measuring_trend_shows_whole_in_landscape(&theme, true);
            }
            int shot = language * 10 + orientation * TEXT_SIZE_COUNT + size;
            warmed_layout_and_rate_fit_without_overlap(&theme, orientation, shot);
        }
    }
}

static void charge_layout_and_trend_fit_all_built_in_languages_and_variants(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    int language = 0;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        i18n_detach();
        CHECK(i18n_attach(pack, size));
        uint32_t segment = test_pack_segment_of(STR_CHARGE_TO_FULL);
        CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
        check_language_layouts_and_trends(language++);
    }
    fake_hal_set_charging_host(false);
    charge_art_observe((HalBattery){.known = true, .usb_power = false}, 0);
    i18n_detach();
}

int main(void)
{
    fake_hal_reset();
    i18n_detach();
    static const TestCase cases[] = {
        TEST_CASE(rate_needs_a_window_and_updates_only_once_a_minute),
        TEST_CASE(stale_samples_drops_sources_and_power_changes_restart_the_window),
        TEST_CASE(rate_uses_elapsed_time_and_survives_clock_wrap),
        TEST_CASE(rate_contact_sheets_cover_warmup_normal_near_full_and_full),
        TEST_CASE(the_fill_edge_matches_the_percentage_at_every_pulse_phase),
        TEST_CASE(compact_status_does_not_compress_the_charge_header),
        TEST_CASE(the_power_title_sits_on_the_name_baseline_in_landscape),
        TEST_CASE(wireframe_pulse_is_limited_to_one_frame_per_second),
        TEST_CASE(disabled_charging_is_shown_even_when_the_usb_rail_reads_full),
        TEST_CASE(only_charging_off_shows_a_plug_and_slow_charging_keeps_the_bolt),
        TEST_CASE(the_state_sign_stays_inside_the_status_area_in_all_six_variants),
        TEST_CASE(every_state_label_keeps_its_sign_only_where_both_fit_in_every_built_in_language),
        TEST_CASE(
            no_state_label_is_cut_and_each_hint_line_wraps_balanced_in_every_built_in_language),
        TEST_CASE(charge_layout_and_trend_fit_all_built_in_languages_and_variants),
        TEST_CASE(an_unknown_battery_has_no_invented_percent_or_voltage),
        TEST_CASE(usb_power_does_not_mean_the_battery_is_full),
        TEST_CASE(an_unknown_battery_is_never_reported_full),
        TEST_CASE(battery_power_is_never_reported_charging),
        TEST_CASE(a_known_full_battery_on_usb_is_reported_charged),
        TEST_CASE(idle_usb_preserves_the_level_without_claiming_a_finished_charge),
        TEST_CASE(actual_usb_charging_has_brief_clock_driven_energy_motion),
        TEST_CASE(charged_battery_and_noncharging_power_states_stay_still),
        TEST_CASE(graphical_charge_layout_fits_all_six_variants_without_text_overlap),
        TEST_CASE(the_charge_header_leads_the_whole_name_with_the_mark_in_all_six_variants),
        TEST_CASE(unknown_artwork_never_uses_a_stale_percentage),
        TEST_CASE(values_above_full_render_as_full_instead_of_overflowing_the_battery),
        TEST_CASE(charging_artwork_draws_identically_in_display_strips),
        TEST_CASE(explicit_frame_time_keeps_the_picture_independent_of_clock_reads),
        TEST_CASE(charging_motion_redraws_only_the_inside_of_the_battery),
        TEST_CASE(every_theme_paints_its_header_band_and_backdrop),
        TEST_CASE(a_nearly_empty_battery_still_shows_a_sliver_of_charge),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
