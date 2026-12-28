#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "test_pack.h"
#include "ui/header.h"
#include "ui/status_bar.h"
#include "ui/wheel_header.h"

enum {
    HEADER_CAPTURE_PIXELS = HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE
};

static StatusBarState all_items(void)
{
    return (StatusBarState){.playback = STATUS_PLAYBACK_PLAYING,
                            .battery_known = true,
                            .battery_percent = 50,
                            .volume = "47",
                            .position = "3/12",
                            .clock = "09:41",
                            .repeat = 1,
                            .percent = "50%"};
}

static const uint16_t PORTRAIT_ORDER[] = {
    STATUS_BAR_BLUETOOTH, STATUS_BAR_CLOCK,   STATUS_BAR_VOLUME,   STATUS_BAR_POSITION,
    STATUS_BAR_REPEAT,    STATUS_BAR_PERCENT, STATUS_BAR_PLAYBACK, STATUS_BAR_SHUFFLE};

static const uint16_t LANDSCAPE_ORDER[] = {
    STATUS_BAR_BLUETOOTH, STATUS_BAR_VOLUME,  STATUS_BAR_POSITION, STATUS_BAR_CLOCK,
    STATUS_BAR_REPEAT,    STATUS_BAR_PERCENT, STATUS_BAR_PLAYBACK, STATUS_BAR_SHUFFLE};

static const uint16_t *order_for(const Theme *theme)
{
    return theme_is_portrait(theme) ? PORTRAIT_ORDER : LANDSCAPE_ORDER;
}

static void publish(Theme *theme, const StatusBarState *state)
{
    Rect area = status_bar_title_area(theme, state);
    theme->header_room = (HeaderRoom){(int16_t)area.x, (int16_t)(area.x + area.width), 0};
}

static StatusBarState everything(void)
{
    StatusBarState state = all_items();
    state.locked = true;
    state.bluetooth = STATUS_BLUETOOTH_CONNECTED;
    state.shuffle = STATUS_SHUFFLE_ALBUMS;
    return state;
}

static StatusBarState without(StatusBarState state, uint16_t item)
{
    state.clock = item == STATUS_BAR_CLOCK ? NULL : state.clock;
    state.playback = item == STATUS_BAR_PLAYBACK ? STATUS_PLAYBACK_NONE : state.playback;
    state.bluetooth = item == STATUS_BAR_BLUETOOTH ? STATUS_BLUETOOTH_OFF : state.bluetooth;
    state.shuffle = item == STATUS_BAR_SHUFFLE ? STATUS_SHUFFLE_OFF : state.shuffle;
    state.volume = item == STATUS_BAR_VOLUME ? NULL : state.volume;
    state.position = item == STATUS_BAR_POSITION ? NULL : state.position;
    state.repeat = item == STATUS_BAR_REPEAT ? 0 : state.repeat;
    state.percent = item == STATUS_BAR_PERCENT ? NULL : state.percent;
    return state;
}

static Theme theme_for(int orientation, int size, bool compact)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    default_theme_set_status_bar(&theme, compact);
    return theme;
}

static void check_greedy(const Theme *theme, StatusBarState state, const uint16_t *order, int count)
{
    uint16_t chosen = status_bar_items(theme, &state);
    for (int index = count - 1; index >= 0; index--) {
        state = without(state, order[index]);
        chosen &= (uint16_t)~order[index];
        CHECK_EQUAL(chosen, status_bar_items(theme, &state));
    }
}

static void check_separate(const Theme *theme, const StatusBarState *state, int top, int bottom)
{
    StatusBarLayout layout;
    status_bar_layout(theme, state, &layout);
    Rect battery = status_bar_battery_area(theme);
    for (int slot = 0; slot < STATUS_BAR_SLOTS; slot++) {
        if ((layout.items & (1u << slot)) == 0) {
            continue;
        }
        Rect area = layout.areas[slot];
        CHECK(area.width > 0);
        CHECK(area.x >= theme->metrics.padding);
        CHECK(area.y >= top);
        CHECK(area.y + area.height <= bottom);
        CHECK(rect_is_empty(rect_intersection(area, battery)));
        for (int other = slot + 1; other < STATUS_BAR_SLOTS; other++) {
            if ((layout.items & (1u << other)) != 0) {
                CHECK(rect_is_empty(rect_intersection(area, layout.areas[other])));
            }
        }
    }
}

static void every_orientation_and_text_size_respects_fitting_priority(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                for (int width = 160; width <= theme.metrics.screen_width; width++) {
                    Theme narrow = theme;
                    narrow.metrics.screen_width = width;
                    StatusBarState state = everything();
                    state.logo = true;
                    check_separate(&narrow, &state, 0, narrow.metrics.header_height);
                    check_greedy(&narrow, state, order_for(&narrow), 8);
                }
            }
        }
    }
}

static void a_long_title_leaves_room_for_the_logo_lock_bluetooth_and_battery(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = everything();
                state.logo = true;
                state.title_width = 600;
                check_separate(&theme, &state, 0, theme.metrics.header_height);
                CHECK_EQUAL(STATUS_BAR_LOGO | STATUS_BAR_LOCK | STATUS_BAR_BLUETOOTH,
                            status_bar_items(&theme, &state));
                Rect title = status_bar_title_area(&theme, &state);
                Rect lock = status_bar_item_area(&theme, &state, STATUS_BAR_LOCK);
                CHECK(title.x + title.width <= lock.x);
                CHECK(lock.x + lock.width <= status_bar_battery_body(&theme).x);
                state.battery_known = false;
                CHECK((status_bar_items(&theme, &state) & STATUS_BAR_LOCK) != 0);
            }
        }
    }
}

static void bluetooth_uses_distinct_colors_in_the_right_cluster(void)
{
    static Color pixels[HEADER_CAPTURE_PIXELS];
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = everything();
                state.title_width = theme.metrics.screen_width;
                for (int bluetooth = STATUS_BLUETOOTH_ON; bluetooth <= STATUS_BLUETOOTH_CONNECTED;
                     bluetooth++) {
                    state.bluetooth = (uint8_t)bluetooth;
                    check_separate(&theme, &state, 0, theme.metrics.header_height);
                    Rect icon = status_bar_item_area(&theme, &state, STATUS_BAR_BLUETOOTH);
                    Rect battery = status_bar_battery_body(&theme);
                    CHECK_EQUAL(battery.x - theme.metrics.padding / 2, icon.x + icon.width);
                    CHECK(icon.width > 0);
                    Canvas canvas = canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width,
                                                               theme.metrics.screen_height});
                    header_draw(&canvas, &theme, "");
                    status_bar_draw(&canvas, &theme, state);
                    Color ink = bluetooth == STATUS_BLUETOOTH_CONNECTED
                                    ? theme.colors.header_text
                                    : theme.colors.text_tertiary;
                    int painted = 0;
                    for (int y = icon.y; y < icon.y + icon.height; y++) {
                        for (int x = icon.x; x < icon.x + icon.width; x++) {
                            painted += canvas_pixel_at(&canvas, x, y) == ink;
                        }
                    }
                    CHECK(painted >= icon.height * 2);
                }
            }
        }
    }
}

static void the_title_outranks_every_optional_item(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(orientation, size, false);
            StatusBarState state = everything();
            state.logo = true;
            for (int width = 0; width <= theme.metrics.screen_width; width += 3) {
                state.title_width = width;
                uint16_t items = status_bar_items(&theme, &state);
                Rect title = status_bar_title_area(&theme, &state);
                bool optional =
                    (items & ~(STATUS_BAR_LOGO | STATUS_BAR_LOCK | STATUS_BAR_BLUETOOTH)) != 0;
                CHECK(!optional || width <= title.width);
                for (int slot = 0; slot < STATUS_BAR_SLOTS; slot++) {
                    Rect area = status_bar_item_area(&theme, &state, (uint16_t)(1u << slot));
                    if ((items & (1u << slot)) != 0 && (1u << slot) != STATUS_BAR_LOGO) {
                        CHECK(area.x >= title.x + (width < title.width ? width : title.width));
                    }
                }
            }
        }
    }
}

static void the_logo_leads_the_header_in_both_orientations(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = everything();
                state.logo = true;
                state.title_width = 60;
                StatusBarLayout layout;
                status_bar_layout(&theme, &state, &layout);
                Rect logo = layout.areas[5];
                CHECK((layout.items & STATUS_BAR_LOGO) != 0);
                CHECK_EQUAL(theme.metrics.padding, logo.x);
                CHECK_EQUAL(theme.metrics.status_icon_size, logo.width);
                CHECK(status_bar_title_area(&theme, &state).x >=
                      logo.x + logo.width + theme.metrics.padding);
                for (int slot = 0; slot < STATUS_BAR_SLOTS; slot++) {
                    if ((layout.items & (1u << slot)) != 0 && (1u << slot) != STATUS_BAR_LOGO) {
                        CHECK(layout.areas[slot].x > logo.x + logo.width);
                    }
                }
                state.logo = false;
                CHECK((status_bar_items(&theme, &state) & STATUS_BAR_LOGO) == 0);
            }
        }
    }
}

static Color header_pixels[HEADER_CAPTURE_PIXELS];

static void usb_power_shows_a_plug_independent_of_the_rail_level(void)
{
    static Color reference[HEADER_CAPTURE_PIXELS];
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                Rect area = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
                Canvas canvas = canvas_make(header_pixels, area);
                StatusBarState state = {.battery_known = true,
                                        .battery_percent = 77,
                                        .usb_power = true,
                                        .charging_off = true,
                                        .segmented = compact != 0};
                size_t bytes = (size_t)area.width * (size_t)area.height * sizeof *header_pixels;
                canvas_fill_rect(&canvas, area, theme.colors.header_background);
                status_bar_draw(&canvas, &theme, state);
                memcpy(reference, header_pixels, bytes);
                state.battery_percent = 85;
                canvas_fill_rect(&canvas, area, theme.colors.header_background);
                status_bar_draw(&canvas, &theme, state);
                CHECK(memcmp(reference, header_pixels, bytes) == 0);
                screen_snapshot_write(&canvas, "status-usb-only",
                                      (compact * 2 + orientation) * TEXT_SIZE_COUNT + size);
            }
        }
    }
}

static void the_logo_is_drawn_once_at_the_left_of_the_header(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int compact = 0; compact < 2; compact++) {
            Theme theme = theme_for(orientation, TEXT_SIZE_MEDIUM, compact != 0);
            StatusBarState state = everything();
            state.logo = true;
            Canvas canvas = canvas_make(header_pixels, (Rect){0, 0, theme.metrics.screen_width,
                                                              theme.metrics.screen_height});
            header_draw(&canvas, &theme, "");
            status_bar_draw(&canvas, &theme, state);
            Rect logo = status_bar_item_area(&theme, &state, STATUS_BAR_LOGO);
            int size = theme.metrics.status_icon_size;
            int inside = 0;
            for (int y = 0; y < theme.metrics.header_height; y++) {
                for (int x = 0; x < logo.x + logo.width; x++) {
                    bool mark = canvas_pixel_at(&canvas, x, y) == theme.colors.header_text;
                    CHECK(!mark || (x >= logo.x && y >= logo.y && y < logo.y + logo.height));
                    inside += mark ? 1 : 0;
                }
            }
            CHECK(inside > size * size / 2);
        }
    }
}

static void the_position_sits_left_of_the_clock_in_both_orientations(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(orientation, size, false);
            StatusBarState state = all_items();
            state.playback = STATUS_PLAYBACK_NONE;
            state.volume = NULL;
            state.percent = NULL;
            state.logo = true;
            uint16_t items = status_bar_items(&theme, &state);
            CHECK((items & STATUS_BAR_POSITION) != 0);
            CHECK((items & STATUS_BAR_CLOCK) != 0);
            Rect area = status_bar_item_area(&theme, &state, STATUS_BAR_POSITION);
            CHECK(area.y + area.height <= theme.metrics.header_height);
            CHECK(area.x + area.width < status_bar_item_area(&theme, &state, STATUS_BAR_CLOCK).x);
        }
    }
}

static void queue_formatting_accepts_a_future_side_prefix_and_an_empty_queue(void)
{
    char text[32];
    StringBuilder builder = string_builder_make(text, sizeof text);
    status_bar_position_text(&builder, (StatusQueuePosition){3, 8, "A"});
    CHECK(strcmp(text, "A 3/8") == 0);
    builder = string_builder_make(text, sizeof text);
    status_bar_position_text(&builder, (StatusQueuePosition){65535, 65535, NULL});
    CHECK(strcmp(text, "65535/65535") == 0);
    builder = string_builder_make(text, sizeof text);
    status_bar_position_text(&builder, (StatusQueuePosition){0, 0, NULL});
    CHECK(strcmp(text, "") == 0);
}

static void compact_reclaims_space_and_keeps_the_combined_battery(void)
{
    static Color pixels[480 * 480];
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_orientation(&theme, (Orientation)orientation);
            default_theme_set_text_size(&theme, (TextSize)size);
            int rows = theme_visible_rows(&theme);
            int height = theme.metrics.header_height;
            default_theme_set_status_bar(&theme, true);
            CHECK(theme.metrics.header_height < height);
            CHECK(theme_visible_rows(&theme) >= rows);
            if (orientation_is_portrait((Orientation)orientation) && size == TEXT_SIZE_LARGE) {
                CHECK_EQUAL(!BOARD_COMPACT_DISPLAY, theme_visible_rows(&theme) > rows);
            }
            CHECK(theme.metrics.row_height >= font_line_height(theme.fonts.body));
            CHECK(theme.metrics.status_icon_size < 14);
            StatusBarState state = all_items();
            state.battery_percent = 100;
            state.charging = true;
            state.usb_power = true;
            state.locked = true;
            state.bluetooth = STATUS_BLUETOOTH_CONNECTED;
            state.shuffle = STATUS_SHUFFLE_ALBUMS;
            Rect battery = status_bar_battery_body(&theme);
            CHECK(text_width(theme.fonts.small, "100%") <= battery.width - 21);
            CHECK(battery.y >= 0);
            CHECK(battery.y + battery.height <= theme.metrics.header_height);
            CHECK((status_bar_items(&theme, &state) & STATUS_BAR_PERCENT) == 0);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            canvas_fill_rect(&canvas, canvas.bounds, theme.colors.background);
            header_draw(&canvas, &theme, "");
            status_bar_draw(&canvas, &theme, state);
            for (int y = battery.y + 2; y < battery.y + battery.height - 4; y++) {
                CHECK_EQUAL(theme.colors.header_background,
                            canvas_pixel_at(&canvas, battery.x + 3, y));
            }
            int terminal = battery.x + battery.width;
            CHECK_EQUAL(theme.colors.header_background,
                        canvas_pixel_at(&canvas, terminal, battery.y + 4));
            CHECK(canvas_pixel_at(&canvas, terminal, battery.y + battery.height / 2) !=
                  theme.colors.header_background);
            CHECK_EQUAL(theme.colors.header_background,
                        canvas_pixel_at(&canvas, terminal, battery.y + battery.height - 5));
            screen_snapshot_write(&canvas, "compact", orientation * 3 + size);
            default_theme_set_status_bar(&theme, false);
            CHECK_EQUAL(height, theme.metrics.header_height);
        }
    }
}

static void a_title_starts_after_the_logo_in_both_orientations(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = BOARD_THEME;
        default_theme_set_orientation(&theme, (Orientation)orientation);
        const Font *font = theme.fonts.header;
        StatusBarState state = all_items();
        state.logo = true;
        state.title_width = text_width(font, "Settings");
        publish(&theme, &state);
        Rect area = header_title_area(&theme, font, "Settings");
        Rect logo = status_bar_item_area(&theme, &state, STATUS_BAR_LOGO);
        CHECK_EQUAL(logo.x + logo.width + theme.metrics.padding, area.x);
        Canvas canvas = canvas_make(
            header_pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        canvas_fill_rect(&canvas, canvas.bounds, theme.colors.background);
        header_draw(&canvas, &theme, "Settings");
        status_bar_draw(&canvas, &theme, state);
        screen_snapshot_write(&canvas, "header", orientation);
    }
}

static void attach_right_to_left(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ar", "RTL", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));
}

static int items_under_the_title(const Theme *theme, const StatusBarState *state, Rect title)
{
    StatusBarLayout layout;
    status_bar_layout(theme, state, &layout);
    int covered = !rect_is_empty(rect_intersection(title, status_bar_battery_area(theme)));
    for (int slot = 0; slot < STATUS_BAR_SLOTS; slot++) {
        covered += (layout.items & (1u << slot)) != 0 &&
                   !rect_is_empty(rect_intersection(title, layout.areas[slot]));
    }
    return covered;
}

static void check_title_is_clear(const Theme *theme, const char *title, unsigned hidden)
{
    Theme shown = *theme;
    StatusBarState state = everything();
    state.logo = true;
    state.title_width = text_width(theme->fonts.header, title);
    for (int item = 0; item < 8; item++) {
        if ((hidden & (1u << item)) != 0) {
            state = without(state, order_for(theme)[item]);
        }
    }
    publish(&shown, &state);
    Rect area = header_title_area(&shown, shown.fonts.header, title);
    CHECK_EQUAL(0, items_under_the_title(&shown, &state, area));
}

static void check_titles_are_clear_in_every_layout(void)
{
    for (int look = 0; look < 2 * ORIENTATION_COUNT * TEXT_SIZE_COUNT; look++) {
        Theme theme =
            theme_for(look / 2 % ORIENTATION_COUNT, look / 2 / ORIENTATION_COUNT, look % 2 != 0);
        for (unsigned hidden = 0; hidden < 1u << 8; hidden++) {
            check_title_is_clear(&theme, "Home", hidden);
            check_title_is_clear(&theme, "Sound and playback", hidden);
        }
    }
}

static void a_title_never_covers_a_status_item_in_either_reading_direction(void)
{
    check_titles_are_clear_in_every_layout();
    attach_right_to_left();
    check_titles_are_clear_in_every_layout();
    i18n_detach();
}

static void crowded_status_icons_leave_long_titles_untouched(void)
{
    static Color before[HEADER_CAPTURE_PIXELS];
    const char *title = "A long album or settings title that needs the whole header";
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = everything();
                state.logo = true;
                state.title_width = text_width(theme.fonts.header, title);
                publish(&theme, &state);
                Canvas canvas = canvas_make(header_pixels, (Rect){0, 0, theme.metrics.screen_width,
                                                                  theme.metrics.screen_height});
                canvas_fill_rect(&canvas, canvas.bounds, theme.colors.background);
                header_draw(&canvas, &theme, title);
                memcpy(before, header_pixels, sizeof before);
                status_bar_draw(&canvas, &theme, state);
                Rect area = header_title_bounds(&theme);
                bool unchanged = true;
                for (int y = area.y; y < area.y + area.height; y++) {
                    for (int x = area.x; x < area.x + area.width; x++) {
                        int pixel = y * theme.metrics.screen_width + x;
                        unchanged = unchanged && before[pixel] == header_pixels[pixel];
                    }
                }
                CHECK(unchanged);
                screen_snapshot_write(&canvas, "long-title", compact * 9 + orientation * 3 + size);
            }
        }
    }
}

static Color strip_pixels[HEADER_CAPTURE_PIXELS];

static void draw_header_in(Canvas *canvas, const Theme *theme, const StatusBarState *state,
                           const char *title)
{
    canvas_fill_rect(canvas, canvas->clip, theme->colors.background);
    header_draw(canvas, theme, title);
    status_bar_draw(canvas, theme, *state);
}

static void the_header_draws_the_same_whole_or_in_strips(void)
{
    const char *title = "A long album or settings title that needs the whole header";
    static const int STRIPS[] = {23, 49, 7};
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            Theme theme = theme_for(orientation, TEXT_SIZE_MEDIUM, compact != 0);
            StatusBarState state = everything();
            state.logo = true;
            state.title_width = text_width(theme.fonts.header, title);
            publish(&theme, &state);
            theme.header_room.shift = 17;
            Rect screen = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
            Canvas whole = canvas_make(header_pixels, screen);
            draw_header_in(&whole, &theme, &state, title);
            for (int kind = 0; kind < 3; kind++) {
                Canvas strips = canvas_make(strip_pixels, screen);
                for (int y = 0; y < theme.metrics.header_height; y += STRIPS[kind]) {
                    Canvas strip =
                        canvas_clipped(&strips, (Rect){0, y, screen.width, STRIPS[kind]});
                    draw_header_in(&strip, &theme, &state, title);
                }
                int rows = theme.metrics.header_height * screen.width;
                CHECK(memcmp(header_pixels, strip_pixels, (size_t)rows * sizeof(Color)) == 0);
            }
        }
    }
}

static void official_battery_times_fit_compact_text_in_every_language_and_size(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    static const char *const PACKS[] = {"de", "es", "fr", "ja", "pt", "zh"};
    for (unsigned i = 0; i < sizeof PACKS / sizeof PACKS[0]; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.pack", ECHO_STATUS_PACKS, PACKS[i]);
        uint32_t bytes = test_pack_load(path, pack, sizeof pack);
        CHECK(i18n_attach(pack, bytes));
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(ORIENTATION_LANDSCAPE, size, true);
            char text[STATUS_BAR_PERCENT_CAPACITY];
            status_bar_battery_text(&theme, text,
                                    (StatusBatteryText){.minutes = 95, .percent = 50});
            CHECK(strcmp(text, "~95m") == 0);
            CHECK(text_width(theme.fonts.small, text) <= 47);
            status_bar_battery_text(
                &theme, text, (StatusBatteryText){.minutes = 9000, .hours = 99, .percent = 50});
            CHECK(strcmp(text, "~99h") == 0);
            CHECK(text_width(theme.fonts.small, text) <= 47);
        }
        i18n_detach();
    }
}

static void wide_time_text(char const *english, char *text, size_t capacity)
{
    snprintf(text, capacity, "%s", strcmp(english, "~{0}h") == 0 ? "{0}WWWWW" : english);
}

static void compact_uses_percent_when_time_text_exceeds_its_available_width(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t bytes = test_pack_build(pack, (TestPackLanguage){"en", "English", wide_time_text});
    CHECK(i18n_attach(pack, bytes));
    Theme theme = theme_for(ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM, false);
    char text[STATUS_BAR_PERCENT_CAPACITY];
    StatusBatteryText input = {.minutes = 120, .hours = 2, .percent = 50};
    status_bar_battery_text(&theme, text, input);
    CHECK(strcmp(text, "2WWWWW") == 0);
    CHECK(text_width(theme.fonts.small, text) > 47);
    default_theme_set_status_bar(&theme, true);
    status_bar_battery_text(&theme, text, input);
    CHECK(strcmp(text, "50%") == 0);
    i18n_detach();
}

static Color reported_pixels[HEADER_CAPTURE_PIXELS];

static bool ui_area_is(const Canvas *canvas, Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (canvas_pixel_at(canvas, x, y) != color) {
                return false;
            }
        }
    }
    return true;
}

static StatusBarState reported_state(bool charging)
{
    return (StatusBarState){.battery_known = true,
                            .battery_percent = 67,
                            .usb_power = charging,
                            .charging = charging,
                            .volume = "35",
                            .position = "13/22",
                            .clock = "16:46",
                            .percent = "67%",
                            .logo = true};
}

static Canvas draw_reported(Theme *theme, StatusBarState state, const char *title)
{
    state.title_width = text_width(theme->fonts.header, title);
    publish(theme, &state);
    Canvas canvas = canvas_make(
        reported_pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
    canvas_fill_rect(&canvas, canvas.bounds, theme->colors.background);
    header_draw(&canvas, theme, title);
    status_bar_draw(&canvas, theme, state);
    return canvas;
}

static int lowest_ink_row(const Canvas *canvas, Rect area, Color background)
{
    int lowest = -1;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            lowest = canvas_pixel_at(canvas, x, y) != background ? y : lowest;
        }
    }
    return lowest;
}

static Rect right_half(const Theme *theme, Rect area)
{
    return (Rect){area.x + area.width / 2, 0, area.width - area.width / 2,
                  theme->metrics.header_height - 1};
}

static void status_text_sits_on_the_title_baseline(void)
{
    static const uint16_t TEXTS[] = {STATUS_BAR_VOLUME, STATUS_BAR_POSITION, STATUS_BAR_CLOCK,
                                     STATUS_BAR_PERCENT};
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = {.battery_known = true,
                                        .battery_percent = 50,
                                        .volume = "11",
                                        .position = "11",
                                        .clock = "11",
                                        .percent = "11"};
                state.title_width = text_width(theme.fonts.header, "H");
                Canvas canvas = draw_reported(&theme, state, "H");
                Color background = theme.colors.header_background;
                Rect title = header_title_area(&theme, theme.fonts.header, "H");
                int baseline = lowest_ink_row(&canvas, title, background);
                uint16_t items = status_bar_items(&theme, &state);
                CHECK(baseline > 0);
                for (int index = 0; index < 4; index++) {
                    if ((items & TEXTS[index]) != 0) {
                        Rect area = status_bar_item_area(&theme, &state, TEXTS[index]);
                        CHECK_EQUAL(baseline,
                                    lowest_ink_row(&canvas, right_half(&theme, area), background));
                    }
                }
            }
        }
    }
}

static int ink_pixels(const Canvas *canvas, Rect area, Color background)
{
    int count = 0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            count += canvas_pixel_at(canvas, x, y) != background;
        }
    }
    return count;
}

#if BOARD_INPUT_HAS_WHEEL
static void check_back_hint_stays_in_its_place(const char *hint)
{
    Theme theme = theme_for(ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM, false);
    StatusBarState state = {.logo = true, .back = hint};
    state.back_width = (int16_t)(WHEEL_HEADER_TEXT_X - theme.metrics.padding +
                                 text_width(theme.fonts.small, hint));
    Canvas canvas = draw_reported(&theme, state, "");
    Rect place = status_bar_item_area(&theme, &state, STATUS_BAR_LOGO);
    int right = place.x + place.width + 1;
    Rect hinted = {WHEEL_HEADER_TEXT_X, 0, right - WHEEL_HEADER_TEXT_X,
                   theme.metrics.header_height - 1};
    Rect rest = {right, 0, theme.metrics.screen_width - right, hinted.height};
    CHECK(ink_pixels(&canvas, hinted, theme.colors.header_background) > 0);
    CHECK_EQUAL(0, ink_pixels(&canvas, rest, theme.colors.header_background));
}

static void the_back_hint_stays_beside_its_arrow_in_either_reading_direction(void)
{
    check_back_hint_stays_in_its_place("Back");
    attach_right_to_left();
    check_back_hint_stays_in_its_place("\xd7\x97\xd7\x96\xd7\xa8\xd7\x94");
    i18n_detach();
}
#endif

static void the_header_title_keeps_its_accents_and_descenders(void)
{
    static const char *const TITLES[] = {"Playing", "\xc3\x89g\xc3\xa5y"};
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            Theme theme = theme_for(orientation, TEXT_SIZE_MEDIUM, compact != 0);
            for (int index = 0; index < 2; index++) {
                const char *title = TITLES[index];
                Canvas header = draw_reported(&theme, (StatusBarState){0}, title);
                Rect area = header_title_area(&theme, theme.fonts.header, title);
                int shown = ink_pixels(&header, area, theme.colors.header_background);
                Rect free = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
                Canvas whole = canvas_make(reported_pixels, free);
                canvas_fill_rect(&whole, free, theme.colors.header_background);
                TextStyle style = {theme.fonts.header, theme.colors.header_text, false};
                text_draw(&whole, style, (Point){area.x, 2 * theme.metrics.header_height}, title);
                CHECK_EQUAL(ink_pixels(&whole, free, theme.colors.header_background), shown);
            }
        }
    }
}

static void adjacent_status_texts_stand_a_full_padding_apart(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = reported_state(false);
                state.title_width = text_width(theme.fonts.header, "Home");
                int pad = theme.metrics.padding;
                uint16_t items = status_bar_items(&theme, &state);
                Rect position = status_bar_item_area(&theme, &state, STATUS_BAR_POSITION);
                Rect clock = status_bar_item_area(&theme, &state, STATUS_BAR_CLOCK);
                Rect percent = status_bar_item_area(&theme, &state, STATUS_BAR_PERCENT);
                bool landscape = !orientation_is_portrait((Orientation)orientation);
                CHECK(!landscape || (items & STATUS_BAR_POSITION) != 0);
                CHECK(!landscape || compact != 0 || (items & STATUS_BAR_PERCENT) != 0);
                if ((items & STATUS_BAR_POSITION) != 0 && (items & STATUS_BAR_CLOCK) != 0) {
                    CHECK(position.x + position.width + pad <= clock.x);
                }
                if ((items & STATUS_BAR_PERCENT) != 0 && (items & STATUS_BAR_CLOCK) != 0) {
                    CHECK(clock.x + clock.width + pad <= percent.x);
                }
            }
        }
    }
}

static void the_leading_items_stand_two_paddings_from_the_title(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(orientation, size, compact != 0);
                StatusBarState state = reported_state(false);
                state.title_width = text_width(theme.fonts.header, "Home");
                Rect title = status_bar_title_area(&theme, &state);
                Rect volume = status_bar_item_area(&theme, &state, STATUS_BAR_VOLUME);
                bool shown = (status_bar_items(&theme, &state) & STATUS_BAR_VOLUME) != 0;
                CHECK(shown || orientation_is_portrait((Orientation)orientation));
                CHECK(!shown ||
                      volume.x >= title.x + state.title_width + 2 * theme.metrics.padding);
            }
        }
    }
}

static Color plain_pixels[HEADER_CAPTURE_PIXELS];

static Rect text_ink(const Canvas *with, const Canvas *without, Rect body)
{
    int left = body.x + body.width;
    int top = body.y + body.height;
    int right = body.x;
    int bottom = body.y;
    for (int y = body.y; y < body.y + body.height; y++) {
        for (int x = body.x; x < body.x + body.width; x++) {
            if (canvas_pixel_at(with, x, y) != canvas_pixel_at(without, x, y)) {
                left = x < left ? x : left;
                right = x > right ? x : right;
                top = y < top ? y : top;
                bottom = y > bottom ? y : bottom;
            }
        }
    }
    return (Rect){left, top, right - left + 1, bottom - top + 1};
}

static void check_battery_text_clear(Theme *theme, StatusBarState state)
{
    Rect body = status_bar_battery_body(theme);
    Canvas drawn = draw_reported(theme, state, "");
    memcpy(plain_pixels, reported_pixels, sizeof plain_pixels);
    Canvas with = canvas_make(plain_pixels, drawn.bounds);
    state.percent = NULL;
    Canvas without = draw_reported(theme, state, "");
    Rect ink = text_ink(&with, &without, body);
    CHECK(ink.width > 0 && ink.height >= 11);
    Rect margin = {ink.x - 1, ink.y - 1, ink.width + 2, ink.height + 2};
    CHECK(ui_area_is(&without, margin, theme->colors.header_background));
}

static void the_compact_battery_text_clears_the_outline_fill_and_bolt(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(orientation, size, true);
            for (int charging = 0; charging < 2; charging++) {
                StatusBarState state = reported_state(charging != 0);
                state.battery_percent = 100;
                state.percent = "100%";
                check_battery_text_clear(&theme, state);
                state.battery_percent = 67;
                state.percent = "67%";
                check_battery_text_clear(&theme, state);
            }
        }
    }
}

static void the_compact_battery_digits_share_the_clock_baseline(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(orientation, size, true);
            StatusBarState state = {
                .battery_known = true, .battery_percent = 50, .clock = "11", .percent = "11"};
            Rect body = status_bar_battery_body(&theme);
            Canvas drawn = draw_reported(&theme, state, "");
            memcpy(plain_pixels, reported_pixels, sizeof plain_pixels);
            Canvas with = canvas_make(plain_pixels, drawn.bounds);
            state.percent = NULL;
            Canvas without = draw_reported(&theme, state, "");
            Rect ink = text_ink(&with, &without, body);
            Rect clock = status_bar_item_area(&theme, &state, STATUS_BAR_CLOCK);
            CHECK((status_bar_items(&theme, &state) & STATUS_BAR_CLOCK) != 0);
            CHECK_EQUAL(
                lowest_ink_row(&without, right_half(&theme, clock), theme.colors.header_background),
                ink.y + ink.height - 1);
        }
    }
}

static void the_compact_fill_shows_below_the_text_and_the_bolt(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(orientation, size, true);
            StatusBarState state = reported_state(false);
            Rect body = status_bar_battery_body(&theme);
            Canvas canvas = draw_reported(&theme, state, "");
            Color fill = status_bar_battery_look(&theme, state).fill;
            int x = body.x + body.width / 4;
            int empty = body.x + body.width - 4;
            int shown = 0;
            for (int y = body.y + body.height / 2; y < body.y + body.height; y++) {
                shown += canvas_pixel_at(&canvas, x, y) == fill &&
                         canvas_pixel_at(&canvas, empty, y) == theme.colors.header_background;
            }
            CHECK(shown >= 1);
            state = reported_state(true);
            state.battery_percent = 100;
            canvas = draw_reported(&theme, state, "");
            fill = status_bar_battery_look(&theme, state).fill;
            int rows = 0;
            for (int y = body.y; y < body.y + body.height; y++) {
                bool full = true;
                for (int column = body.x + 3; column < body.x + body.width - 3; column++) {
                    full = full && canvas_pixel_at(&canvas, column, y) == fill;
                }
                rows += full;
            }
            CHECK(rows >= 2);
        }
    }
}

static void the_reported_header_draws_in_every_layout(void)
{
    for (int charging = 0; charging < 2; charging++) {
        for (int compact = 0; compact < 2; compact++) {
            for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
                for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                    Theme theme = theme_for(orientation, size, compact != 0);
                    StatusBarState state = reported_state(charging != 0);
                    Canvas canvas = draw_reported(&theme, state, "Playing");
                    state.title_width = text_width(theme.fonts.header, "Playing");
                    check_separate(&theme, &state, 0, theme.metrics.header_height);
                    screen_snapshot_write(&canvas, "reported",
                                          charging * 18 + compact * 9 + orientation * 3 + size);
                }
            }
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(usb_power_shows_a_plug_independent_of_the_rail_level),
        TEST_CASE(the_reported_header_draws_in_every_layout),
        TEST_CASE(status_text_sits_on_the_title_baseline),
        TEST_CASE(the_header_title_keeps_its_accents_and_descenders),
        TEST_CASE(adjacent_status_texts_stand_a_full_padding_apart),
        TEST_CASE(the_leading_items_stand_two_paddings_from_the_title),
        TEST_CASE(the_compact_battery_text_clears_the_outline_fill_and_bolt),
        TEST_CASE(the_compact_fill_shows_below_the_text_and_the_bolt),
        TEST_CASE(the_compact_battery_digits_share_the_clock_baseline),
        TEST_CASE(crowded_status_icons_leave_long_titles_untouched),
        TEST_CASE(the_header_draws_the_same_whole_or_in_strips),
        TEST_CASE(compact_reclaims_space_and_keeps_the_combined_battery),
        TEST_CASE(official_battery_times_fit_compact_text_in_every_language_and_size),
        TEST_CASE(compact_uses_percent_when_time_text_exceeds_its_available_width),
        TEST_CASE(every_orientation_and_text_size_respects_fitting_priority),
        TEST_CASE(a_long_title_leaves_room_for_the_logo_lock_bluetooth_and_battery),
        TEST_CASE(the_title_outranks_every_optional_item),
        TEST_CASE(bluetooth_uses_distinct_colors_in_the_right_cluster),
        TEST_CASE(the_logo_leads_the_header_in_both_orientations),
        TEST_CASE(the_logo_is_drawn_once_at_the_left_of_the_header),
        TEST_CASE(the_position_sits_left_of_the_clock_in_both_orientations),
        TEST_CASE(a_title_starts_after_the_logo_in_both_orientations),
        TEST_CASE(a_title_never_covers_a_status_item_in_either_reading_direction),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(the_back_hint_stays_beside_its_arrow_in_either_reading_direction),
#endif
        TEST_CASE(queue_formatting_accepts_a_future_side_prefix_and_an_empty_queue),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
