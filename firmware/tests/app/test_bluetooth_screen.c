#include <string.h>

#include "bluetooth_link.h"
#include "bluetooth_store.h"
#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/canvas.h"
#include "hal/display.h"
#include "screens/bluetooth_screen.h"
#include "ui/label.h"

#if BOARD_INPUT_HAS_WHEEL
#define ACTION_KEY "Center"
#else
#define ACTION_KEY "Play"
#endif

enum {
    START_MS = 1000
};

static const HalBluetoothDevice BUDS = {.address = {0x5C, 0x17, 0xCF, 1, 2, 3},
                                        .name = "OnePlus Buds 3"};

static BluetoothLink link;
static Toast toast;
static BluetoothScreen bluetooth;

static Screen *open_screen(bool enabled, const HalBluetoothDevice *saved, bool details)
{
    fake_hal_reset();
    BluetoothSaved stored = {.enabled = enabled, .count = saved != NULL ? 1 : 0};
    if (saved != NULL) {
        stored.devices[0] = *saved;
    }
    bluetooth_store_save(&stored);
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, &BOARD_THEME);
    ScreenAction open =
        details ? bluetooth_screen_open_details(&bluetooth) : bluetooth_screen_open(&bluetooth);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, open.type);
    CHECK(open.target == screen);
    screen->enter(screen->context, START_MS);
    return screen;
}

static void press(Screen *screen, Key key, KeyGesture gesture, uint32_t now_ms)
{
    screen->handle_key(screen->context, (KeyEvent){.key = key, .gesture = gesture}, now_ms);
}

static void tap(Screen *screen, Key key, uint32_t now_ms)
{
    press(screen, key, KEY_GESTURE_PRESS, now_ms);
}

static bool row_is(int index, const char *label, const char *value)
{
    return strcmp(label, bluetooth_screen_row(&bluetooth, index)) == 0 &&
           strcmp(value, bluetooth_screen_row_value(&bluetooth, index)) == 0;
}

static bool line_is(int index, const char *text)
{
    return strcmp(text, bluetooth_screen_line(&bluetooth, index)) == 0;
}

static void find_two_devices(void)
{
    HalBluetoothStatus *status = fake_hal_bluetooth();
    status->state = HAL_BLUETOOTH_SCANNING;
    status->device_count = 2;
    status->devices[0] = BUDS;
    strcpy(status->devices[1].name, "Kitchen");
    status->devices[1].address[0] = 0x22;
}

static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_WIDTH];

static int inked_rows(const Canvas *canvas, const Theme *theme, int first, int last)
{
    int rows = 0;
    for (int y = first; y < last; y++) {
        for (int x = 0; x < theme->metrics.screen_width; x++) {
            if (canvas_pixel_at(canvas, x, y) != theme->colors.background) {
                rows++;
                break;
            }
        }
    }
    return rows;
}

static Canvas blank_screen(const Theme *theme)
{
    Rect whole = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    Canvas canvas = canvas_make(pixels, whole);
    canvas_clear(&canvas, theme->colors.background);
    return canvas;
}

static int rows_of_the_hint_alone(const Theme *theme)
{
    Canvas canvas = blank_screen(theme);
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    const char *hint = bluetooth_screen_line(&bluetooth, 0);
    int line = font_line_height(style.font);
    int width = theme->metrics.screen_width - 2 * theme->metrics.padding;
    int lines = label_wrap_count(style.font, hint, width);
    label_draw_paragraph(&canvas, style,
                         (Label){.area = {0, 0, width, lines * line}, .text = hint});
    return inked_rows(&canvas, theme, (lines - 1) * line, lines * line);
}

static int rows_of_the_hint_on_screen(const Theme *theme)
{
    fake_hal_reset();
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, theme);
    screen->enter(screen->context, START_MS);
    screen->update(screen->context, START_MS + 100);
    Canvas canvas = blank_screen(theme);
    screen->draw(screen->context, &canvas);
    int bottom = theme->metrics.screen_height;
    return inked_rows(&canvas, theme, bottom - font_line_height(theme->fonts.small), bottom);
}

static void the_hint_is_one_whole_line_in_landscape(void)
{
    int on_screen = rows_of_the_hint_on_screen(&BOARD_THEME);
    CHECK_EQUAL(1, bluetooth.hint_lines);
    CHECK(on_screen > 0);
    CHECK_EQUAL(rows_of_the_hint_alone(&BOARD_THEME), on_screen);
}

static void in_portrait_the_hint_gets_the_lines_its_longest_text_needs(void)
{
    Theme portrait = BOARD_THEME;
    default_theme_set_orientation(&portrait, ORIENTATION_PORTRAIT);
    int line = font_line_height(portrait.fonts.small);
    int on_screen = rows_of_the_hint_on_screen(&portrait);
    CHECK_EQUAL(2, bluetooth.hint_lines);
    CHECK_EQUAL(rows_of_the_hint_alone(&portrait), on_screen);
    CHECK_EQUAL((theme_content_area(&portrait).height - 4 - 2 * line) / portrait.metrics.row_height,
                bluetooth.list.visible_rows);
}

static void off_shows_only_the_switch(void)
{
    Screen *screen = open_screen(false, NULL, false);
    screen->update(screen->context, START_MS + 100);
    CHECK_EQUAL(1, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(0, "Bluetooth", "Off"));
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY " turns Bluetooth on"));
    CHECK(!fake_hal_bluetooth_powered());
}

static void play_on_the_switch_turns_bluetooth_on_and_off(void)
{
    Screen *screen = open_screen(false, NULL, false);
    tap(screen, KEY_PLAY, START_MS + 100);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(row_is(0, "Bluetooth", "On"));
    tap(screen, KEY_PLAY, START_MS + 200);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(row_is(0, "Bluetooth", "Off"));
}

static void step_link(uint32_t now_ms)
{
    static Player idle;
    bluetooth_link_step(&link, &idle, now_ms);
}

static void a_ready_module_searches_while_the_screen_is_open(void)
{
    Screen *screen = open_screen(true, NULL, false);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    screen->update(screen->context, START_MS + 100);
    CHECK(row_is(1, "Pair new device", "Searching…"));
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, "Searching… pair your headphones"));
}

static bool row_is_section(int index, const char *label)
{
    const ListModel *model = &bluetooth.model;
    return model->role(model->context, index) == LIST_ROW_SECTION &&
           strcmp(label, bluetooth_screen_row(&bluetooth, index)) == 0;
}

static bool toast_is(const char *text)
{
    return toast.visible && strcmp(text, toast.text) == 0;
}

static void found_devices_are_listed_below_the_saved_one(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    CHECK_EQUAL(6, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(0, "Bluetooth", "On"));
    CHECK(row_is_section(1, "Saved"));
    CHECK(row_is(2, "OnePlus Buds 3", "Nearby"));
    CHECK(row_is(3, "Pair new device", "Searching…"));
    CHECK(row_is_section(4, "Nearby"));
    CHECK(row_is(5, "Kitchen", ""));
}

static void moving_through_the_list_skips_the_section_titles(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    CHECK_EQUAL(2, bluetooth.list.selected);
    tap(screen, KEY_VOLUME_UP, START_MS + 300);
    CHECK_EQUAL(3, bluetooth.list.selected);
    tap(screen, KEY_VOLUME_UP, START_MS + 400);
    CHECK_EQUAL(5, bluetooth.list.selected);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY " pairs with this device"));
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 500);
    CHECK_EQUAL(1, link.saved.count);
    tap(screen, KEY_VOLUME_DOWN, START_MS + 600);
    CHECK_EQUAL(3, bluetooth.list.selected);
    tap(screen, KEY_VOLUME_DOWN, START_MS + 700);
    tap(screen, KEY_VOLUME_DOWN, START_MS + 800);
    CHECK_EQUAL(0, bluetooth.list.selected);
}

static void without_saved_devices_there_is_no_saved_title(void)
{
    Screen *screen = open_screen(true, NULL, false);
    screen->update(screen->context, START_MS + 100);
    CHECK_EQUAL(2, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(1, "Pair new device", ""));
    find_two_devices();
    screen->update(screen->context, START_MS + 200);
    CHECK_EQUAL(5, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is_section(2, "Nearby"));
    CHECK(row_is(3, "OnePlus Buds 3", ""));
}

static void found_unnamed_devices_show_the_end_of_their_address_and_pair(void)
{
    Screen *screen = open_screen(true, NULL, false);
    HalBluetoothStatus *status = fake_hal_bluetooth();
    static const HalBluetoothDevice FIRST = {.address = {1, 2, 3, 4, 0xA4, 0x3B},
                                             .name = "NO NAME"};
    static const HalBluetoothDevice SECOND = {.address = {1, 2, 3, 4, 0x51, 0x07},
                                              .name = "NO NAME"};
    static const HalBluetoothDevice SILENT = {.address = {1, 2, 3, 4, 0xFF, 0x0E}, .name = ""};
    status->state = HAL_BLUETOOTH_SCANNING;
    status->device_count = 3;
    status->devices[0] = FIRST;
    status->devices[1] = SECOND;
    status->devices[2] = SILENT;
    screen->update(screen->context, START_MS + 100);
    CHECK(row_is(3, "A4:3B (unnamed)", ""));
    CHECK(row_is(4, "51:07 (unnamed)", ""));
    CHECK(row_is(5, "FF:0E (unnamed)", ""));
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    tap(screen, KEY_VOLUME_UP, START_MS + 300);
    tap(screen, KEY_VOLUME_UP, START_MS + 400);
    tap(screen, KEY_PLAY, START_MS + 500);
    CHECK(row_is(4, "51:07 (unnamed)", "Connecting…"));
    status->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 600);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(memcmp(SECOND.address, fake_hal_bluetooth_connect_target()->address, 6) == 0);
    status->state = HAL_BLUETOOTH_CONNECTED;
    status->connected = SECOND;
    step_link(START_MS + 700);
    CHECK(toast_is("Connected to NO NAME"));
    CHECK(strcmp("51:07 (unnamed)", bluetooth_screen_summary(&bluetooth)) == 0);
    screen->update(screen->context, START_MS + 700);
    CHECK(row_is(2, "51:07 (unnamed)", "Connected"));
}

static void play_on_a_found_device_pairs_with_it(void)
{
    Screen *screen = open_screen(true, NULL, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    CHECK(row_is(4, "Kitchen", ""));
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    tap(screen, KEY_VOLUME_UP, START_MS + 300);
    tap(screen, KEY_VOLUME_UP, START_MS + 400);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY " pairs with this device"));
    tap(screen, KEY_PLAY, START_MS + 500);
    CHECK(row_is(4, "Kitchen", "Connecting…"));
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 600);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Kitchen", fake_hal_bluetooth_connect_target()->name) == 0);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step_link(START_MS + 700);
    screen->update(screen->context, START_MS + 700);
    CHECK(row_is(4, "Kitchen", "Didn't connect"));
}

static void the_connected_device_shows_its_state(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    find_two_devices();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step_link(START_MS + 100);
    screen->update(screen->context, START_MS + 100);
    CHECK_EQUAL(4, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(2, "OnePlus Buds 3", "Connected"));
    CHECK(row_is(3, "Pair new device", ""));
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY ": disconnect · hold to forget"));
    tap(screen, KEY_PLAY, START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
}

static void pair_new_device_disconnects_and_searches(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step_link(START_MS + 100);
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    tap(screen, KEY_VOLUME_UP, START_MS + 300);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY " searches for headphones"));
    tap(screen, KEY_PLAY, START_MS + 400);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 500);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
}

static void holding_play_on_the_saved_device_forgets_it(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step_link(START_MS + 100);
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    CHECK_EQUAL(2, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(1, "Pair new device", ""));
    CHECK_EQUAL(1, bluetooth.list.selected);
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK_EQUAL(0, saved.count);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 400);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
}

static void forgetting_the_headphones_music_streams_to_pauses_it(void)
{
    static FixtureLibrary fixture;
    static Player player;
    Screen *screen = open_screen(true, &BUDS, false);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    player_init(&player, fixture_library_open(&fixture));
    bluetooth.player = &player;
    BrowseQuery album = {.kind = BROWSE_ALBUM_TRACKS,
                         .group = LIBRARY_ARTISTS,
                         .subject = 0,
                         .artist = LIBRARY_NONE};
    CHECK(player_play_list(&player, album, 0, 7));
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    bluetooth_link_step(&link, &player, START_MS + 100);
    bluetooth_link_step(&link, &player, START_MS + 120);
    CHECK(link.streamed);
    screen->update(screen->context, START_MS + 150);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 300);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    bluetooth_link_step(&link, &player, START_MS + 400);
    CHECK(!link.streamed);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    bluetooth_link_step(&link, &player, START_MS + 500);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
}

static void forgetting_one_of_two_saved_devices_selects_the_next(void)
{
    static const HalBluetoothDevice SPEAKER = {.address = {7, 7, 7, 7, 7, 7}, .name = "Speaker"};
    fake_hal_reset();
    BluetoothSaved stored = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&stored);
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, &BOARD_THEME);
    bluetooth_screen_open(&bluetooth);
    screen->enter(screen->context, START_MS);
    tap(screen, KEY_VOLUME_UP, START_MS + 100);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 200);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    CHECK(row_is_section(1, "Saved"));
    CHECK(strcmp("Speaker", bluetooth_screen_row(&bluetooth, 2)) == 0);
    CHECK_EQUAL(2, bluetooth.list.selected);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 300);
    CHECK(toast_is("Forgot Speaker"));
    CHECK_EQUAL(2, bluetooth_screen_row_count(&bluetooth));
    CHECK_EQUAL(1, bluetooth.list.selected);
    CHECK_EQUAL(0, bluetooth.list.top);
}

static const HalBluetoothDevice CAR = {.address = {7, 7, 7, 7, 7, 7}, .name = "Car"};

static Screen *open_with_saved(BluetoothSaved stored)
{
    fake_hal_reset();
    bluetooth_store_save(&stored);
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, &BOARD_THEME);
    bluetooth_screen_open(&bluetooth);
    screen->enter(screen->context, START_MS);
    return screen;
}

static void connect(const HalBluetoothDevice *device, uint32_t now_ms)
{
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = *device;
    step_link(now_ms);
}

static void a_connection_during_the_hold_never_changes_which_device_is_forgotten(void)
{
    for (int drawn = 0; drawn < 2; drawn++) {
        Screen *screen =
            open_with_saved((BluetoothSaved){.enabled = true, .count = 2, .devices = {BUDS, CAR}});
        tap(screen, KEY_VOLUME_UP, START_MS + 100);
        CHECK_EQUAL(2, bluetooth.list.selected);
        connect(&CAR, START_MS + 500);
        if (drawn != 0) {
            screen->update(screen->context, START_MS + 500);
            CHECK(row_is(bluetooth.list.selected, "OnePlus Buds 3", ""));
        }
        press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 800);
        CHECK(toast_is("Forgot OnePlus Buds 3"));
        CHECK_EQUAL(1, link.saved.count);
        CHECK(row_is(2, "Car", "Connected"));
    }
}

static void a_pairing_during_the_hold_never_forgets_a_saved_device(void)
{
    Screen *screen =
        open_with_saved((BluetoothSaved){.enabled = true, .count = 1, .devices = {CAR}});
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    while (!row_is(bluetooth.list.selected, "OnePlus Buds 3", "")) {
        tap(screen, KEY_VOLUME_UP, START_MS + 200);
    }
    bluetooth_link_pair(&link, &fake_hal_bluetooth()->devices[1], START_MS + 300);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 400);
    connect(&fake_hal_bluetooth()->devices[1], START_MS + 500);
    screen->update(screen->context, START_MS + 500);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 900);
    CHECK_EQUAL(2, link.saved.count);
}

static void a_device_dropped_from_the_list_during_the_hold_leaves_the_others_saved(void)
{
    BluetoothSaved stored = {.enabled = true, .count = BLUETOOTH_STORE_DEVICES};
    for (uint8_t index = 0; index < BLUETOOTH_STORE_DEVICES; index++) {
        stored.devices[index] = CAR;
        stored.devices[index].address[0] = (uint8_t)(index + 1);
    }
    Screen *screen = open_with_saved(stored);
    for (int moves = 0; moves < BLUETOOTH_STORE_DEVICES; moves++) {
        tap(screen, KEY_VOLUME_UP, START_MS + 100);
    }
    bluetooth_link_pair(&link, &BUDS, START_MS + 300);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 400);
    connect(&BUDS, START_MS + 500);
    CHECK_EQUAL(BLUETOOTH_STORE_DEVICES, link.saved.count);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 900);
    CHECK_EQUAL(BLUETOOTH_STORE_DEVICES, link.saved.count);
}

static void a_forgotten_device_that_could_not_be_saved_is_reported_and_saved_later(void)
{
    Screen *screen =
        open_with_saved((BluetoothSaved){.enabled = true, .count = 2, .devices = {BUDS, CAR}});
    tap(screen, KEY_VOLUME_UP, START_MS + 100);
    fake_hal_fail_file_writes(BLUETOOTH_STORE_PATH);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 900);
    CHECK(toast_is("Couldn't save: device may come back"));
    step_link(START_MS + BLUETOOTH_LINK_RETRY_MS);
    CHECK(link.unsaved);
    fake_hal_fail_file_writes(NULL);
    step_link(START_MS + BLUETOOTH_LINK_RETRY_MS + 100);
    CHECK(link.unsaved);
    step_link(START_MS + 2 * BLUETOOTH_LINK_RETRY_MS);
    CHECK(!link.unsaved);
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("Car", saved.devices[0].name) == 0);
}

static void a_pending_save_is_written_before_the_player_sleeps(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    tap(screen, KEY_VOLUME_UP, START_MS + 100);
    fake_hal_fail_file_writes(BLUETOOTH_STORE_PATH);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 900);
    fake_hal_fail_file_writes(NULL);
    bluetooth_link_sleep(&link);
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK_EQUAL(0, saved.count);
}

static void a_forgotten_device_that_reconnects_is_refused_until_paired_again(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    HalBluetoothStatus *status = fake_hal_bluetooth();
    status->state = HAL_BLUETOOTH_CONNECTED;
    status->connected = BUDS;
    step_link(START_MS + 100);
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, START_MS + 300);
    status->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 400);
    status->state = HAL_BLUETOOTH_CONNECTED;
    step_link(START_MS + 2000);
    CHECK_EQUAL(2, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(0, link.saved.count);
    CHECK(!link.connected);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    status->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 2100);
    tap(screen, KEY_PLAY, START_MS + 2200);
    find_two_devices();
    screen->update(screen->context, START_MS + 2300);
    CHECK(row_is(3, "OnePlus Buds 3", ""));
    tap(screen, KEY_VOLUME_UP, START_MS + 2400);
    tap(screen, KEY_PLAY, START_MS + 2500);
    status->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 2600);
    CHECK(strcmp("OnePlus Buds 3", fake_hal_bluetooth_connect_target()->name) == 0);
    status->state = HAL_BLUETOOTH_CONNECTED;
    status->connected = BUDS;
    step_link(START_MS + 2700);
    CHECK(link.connected);
    CHECK(toast_is("Connected to OnePlus Buds 3"));
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK_EQUAL(1, saved.count);
}

static void turning_bluetooth_off_clears_the_devices_found(void)
{
    Screen *screen = open_screen(true, NULL, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    CHECK_EQUAL(5, bluetooth_screen_row_count(&bluetooth));
    tap(screen, KEY_PLAY, START_MS + 200);
    CHECK_EQUAL(0, fake_hal_bluetooth()->device_count);
    tap(screen, KEY_PLAY, START_MS + 300);
    CHECK(row_is(0, "Bluetooth", "On"));
    CHECK_EQUAL(2, bluetooth_screen_row_count(&bluetooth));
}

static void pair_new_device_starts_from_an_empty_list(void)
{
    Screen *screen = open_screen(true, NULL, false);
    find_two_devices();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    tap(screen, KEY_PLAY, START_MS + 300);
    CHECK_EQUAL(0, fake_hal_bluetooth()->device_count);
    CHECK_EQUAL(2, bluetooth_screen_row_count(&bluetooth));
    CHECK(row_is(1, "Pair new device", "Searching…"));
}

static void a_found_device_that_gets_saved_never_leaves_the_cursor_on_a_title(void)
{
    Screen *screen = open_screen(true, NULL, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    tap(screen, KEY_VOLUME_UP, START_MS + 300);
    tap(screen, KEY_VOLUME_UP, START_MS + 400);
    CHECK_EQUAL(4, bluetooth.list.selected);
    tap(screen, KEY_PLAY, START_MS + 500);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 600);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = *fake_hal_bluetooth_connect_target();
    step_link(START_MS + 700);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 800);
    screen->update(screen->context, START_MS + 800);
    CHECK(row_is_section(1, "Saved"));
    CHECK(row_is(2, "Kitchen", "Nearby"));
    CHECK(row_is_section(4, "Nearby"));
    CHECK_EQUAL(5, bluetooth.list.selected);
    CHECK(row_is(5, "OnePlus Buds 3", ""));
}

static void play_on_a_disconnected_saved_device_reconnects(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    screen->update(screen->context, START_MS + 100);
    tap(screen, KEY_VOLUME_UP, START_MS + 200);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY ": connect · hold to forget"));
    tap(screen, KEY_PLAY, START_MS + 300);
    CHECK(row_is(2, "OnePlus Buds 3", "Connecting…"));
    step_link(START_MS + 400);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("OnePlus Buds 3", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void leaving_keeps_the_module_on_and_stops_browsing(void)
{
    Screen *screen = open_screen(true, NULL, false);
    CHECK(link.browsing);
    tap(screen, KEY_BACK, START_MS + 100);
    CHECK(!link.browsing);
    CHECK(fake_hal_bluetooth_powered());
}

static void details_show_the_link(void)
{
    Screen *screen = open_screen(true, NULL, true);
    HalBluetoothStatus *status = fake_hal_bluetooth();
    status->state = HAL_BLUETOOTH_READY;
    status->version = '5';
    status->link.received = 123;
    status->link.frames = 9;
    status->link.overruns = 2;
    status->link.fifo_peak = 7;
    status->link.fifo_depth = 16;
    status->link.events[0][0] = 'C';
    status->link.events[0][1] = '.';
    status->link.event_count = 1;
    screen->update(screen->context, START_MS + 100);
    CHECK(line_is(1, "Ready · v5"));
    CHECK(line_is(2, "RX 123 · 9 frames · OE 2 · FIFO 7/16"));
    CHECK(line_is(3, "Msgs CC."));
    CHECK(line_is(4, ""));
}

static void details_spread_a_long_message_log_over_two_lines(void)
{
    static const char LETTERS[] = "VSKQLHTSPQOX";
    Screen *screen = open_screen(true, NULL, true);
    HalBluetoothStatus *status = fake_hal_bluetooth();
    for (int index = 0; index < HAL_BLUETOOTH_EVENT_CAPACITY; index++) {
        status->link.events[index][0] = index % 3 == 0 ? '>' : 'C';
        status->link.events[index][1] = LETTERS[index];
        status->link.gaps[index] = (uint8_t)index;
    }
    status->link.event_count = HAL_BLUETOOTH_EVENT_CAPACITY;
    screen->update(screen->context, START_MS + 100);
    CHECK(line_is(3, "Msgs >V CCS+1 CCK+2 >Q+3 CCL+4 CCH+5"));
    CHECK(line_is(4, " >T+6 CCS+7 CCP+8 >Q+9 CCO+10 CCX+11"));
}

static void pair_new_device_shows_searching_while_the_module_restarts(void)
{
    Screen *screen = open_screen(true, &BUDS, false);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step_link(START_MS + 200);
    CHECK(!fake_hal_bluetooth_powered());
    screen->update(screen->context, START_MS + 200);
    CHECK(row_is(2, "OnePlus Buds 3", ""));
    CHECK(row_is(3, "Pair new device", "Searching…"));
    CHECK(strcmp("Searching…", bluetooth_screen_summary(&bluetooth)) == 0);
    step_link(START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    CHECK(fake_hal_bluetooth_powered());
    screen->update(screen->context, START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    CHECK(row_is(2, "OnePlus Buds 3", ""));
    CHECK(row_is(3, "Pair new device", "Searching…"));
}

static void the_settings_row_summarises_the_link(void)
{
    open_screen(false, &BUDS, false);
    CHECK(strcmp("Off", bluetooth_screen_summary(&bluetooth)) == 0);
    bluetooth_link_set_enabled(&link, true, START_MS + 100);
    bluetooth_link_pair(&link, &BUDS, START_MS + 150);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step_link(START_MS + 200);
    CHECK(strcmp("OnePlus Buds 3", bluetooth_screen_summary(&bluetooth)) == 0);
}

static void a_connection_is_saved_once(void)
{
    Screen *screen = open_screen(true, NULL, false);
    find_two_devices();
    screen->update(screen->context, START_MS + 50);
    tap(screen, KEY_VOLUME_UP, START_MS + 60);
    tap(screen, KEY_VOLUME_UP, START_MS + 70);
    tap(screen, KEY_PLAY, START_MS + 80);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + 90);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step_link(START_MS + 100);
    CHECK_EQUAL(1, link.saved.count);
    int writes = fake_hal_write_count();
    step_link(START_MS + 200);
    screen->update(screen->context, START_MS + 200);
    CHECK_EQUAL(writes, fake_hal_write_count());
}

static void a_damaged_store_is_ignored(void)
{
    fake_hal_reset();
    static const uint8_t junk[] = {'X', 'Y', 1, 1, 2, 3, 4, 5, 6};
    fake_hal_add_file(BLUETOOTH_STORE_PATH, junk, sizeof junk);
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK(!saved.enabled);
    CHECK_EQUAL(0, saved.count);
}

static Screen *open_dozing_screen(uint32_t now_ms)
{
    fake_hal_reset();
    BluetoothSaved stored = {.enabled = true, .count = 1, .devices = {BUDS}};
    bluetooth_store_save(&stored);
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(!fake_hal_bluetooth_powered());
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, &BOARD_THEME);
    bluetooth_screen_open(&bluetooth);
    screen->enter(screen->context, now_ms);
    screen->update(screen->context, now_ms);
    return screen;
}

static void bluetooth_switched_off_to_save_battery_says_so_until_play(void)
{
    uint32_t now_ms = START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 100;
    Screen *screen = open_dozing_screen(now_ms);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(row_is(0, "Bluetooth", "On"));
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, "Power save · " ACTION_KEY ": reconnect"));
    tap(screen, KEY_VOLUME_UP, now_ms + 50);
    CHECK_EQUAL(2, bluetooth.list.selected);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY ": connect · hold to forget"));
    tap(screen, KEY_VOLUME_UP, now_ms + 55);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, "Power save · " ACTION_KEY ": reconnect"));
    tap(screen, KEY_VOLUME_DOWN, now_ms + 57);
    tap(screen, KEY_VOLUME_DOWN, now_ms + 60);
    CHECK_EQUAL(0, bluetooth.list.selected);
    int tries = fake_hal_bluetooth_connect_count();
    tap(screen, KEY_PLAY, now_ms + 100);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(link.saved.enabled);
    CHECK(row_is(0, "Bluetooth", "On"));
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ACTION_KEY " turns Bluetooth off"));
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step_link(now_ms + 200);
    CHECK_EQUAL(tries + 1, fake_hal_bluetooth_connect_count());
}

static void play_on_saved_headphones_while_switched_off_wakes_and_connects_them(void)
{
    uint32_t now_ms = START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 100;
    Screen *screen = open_dozing_screen(now_ms);
    tap(screen, KEY_VOLUME_UP, now_ms + 50);
    tap(screen, KEY_PLAY, now_ms + 100);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(row_is(2, "OnePlus Buds 3", "Connecting…"));
}

static void holding_play_on_saved_headphones_while_switched_off_forgets_them(void)
{
    uint32_t now_ms = START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 100;
    Screen *screen = open_dozing_screen(now_ms);
    tap(screen, KEY_VOLUME_UP, now_ms + 50);
    press(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, now_ms + 100);
    CHECK(toast_is("Forgot OnePlus Buds 3"));
    CHECK_EQUAL(0, link.saved.count);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    CHECK(row_is(1, "Pair new device", ""));
}

static void hiding_hints_reclaims_static_footer_rows_while_keeping_live_status(void)
{
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    rows_of_the_hint_on_screen(&theme);
    int with_hints = bluetooth.list.visible_rows;
    theme.hide_hints = true;
    CHECK_EQUAL(0, rows_of_the_hint_on_screen(&theme));
    int without_hints = bluetooth.list.visible_rows;
    CHECK(without_hints > with_hints);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, ""));
    bluetooth_link_set_enabled(&link, true, START_MS + 200);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_SCANNING;
    bluetooth.screen.update(bluetooth.screen.context, START_MS + 300);
    tap(&bluetooth.screen, KEY_VOLUME_UP, START_MS + 350);
    CHECK(bluetooth.list.visible_rows < without_hints);
    CHECK(line_is(BLUETOOTH_SCREEN_HINT_LINE, "Searching… pair your headphones"));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(off_shows_only_the_switch),
        TEST_CASE(play_on_the_switch_turns_bluetooth_on_and_off),
        TEST_CASE(a_ready_module_searches_while_the_screen_is_open),
        TEST_CASE(found_devices_are_listed_below_the_saved_one),
        TEST_CASE(moving_through_the_list_skips_the_section_titles),
        TEST_CASE(without_saved_devices_there_is_no_saved_title),
        TEST_CASE(found_unnamed_devices_show_the_end_of_their_address_and_pair),
        TEST_CASE(play_on_a_found_device_pairs_with_it),
        TEST_CASE(the_connected_device_shows_its_state),
        TEST_CASE(pair_new_device_disconnects_and_searches),
        TEST_CASE(holding_play_on_the_saved_device_forgets_it),
        TEST_CASE(forgetting_the_headphones_music_streams_to_pauses_it),
        TEST_CASE(forgetting_one_of_two_saved_devices_selects_the_next),
        TEST_CASE(a_connection_during_the_hold_never_changes_which_device_is_forgotten),
        TEST_CASE(a_pairing_during_the_hold_never_forgets_a_saved_device),
        TEST_CASE(a_device_dropped_from_the_list_during_the_hold_leaves_the_others_saved),
        TEST_CASE(a_forgotten_device_that_could_not_be_saved_is_reported_and_saved_later),
        TEST_CASE(a_pending_save_is_written_before_the_player_sleeps),
        TEST_CASE(a_forgotten_device_that_reconnects_is_refused_until_paired_again),
        TEST_CASE(turning_bluetooth_off_clears_the_devices_found),
        TEST_CASE(pair_new_device_starts_from_an_empty_list),
        TEST_CASE(a_found_device_that_gets_saved_never_leaves_the_cursor_on_a_title),
        TEST_CASE(play_on_a_disconnected_saved_device_reconnects),
        TEST_CASE(leaving_keeps_the_module_on_and_stops_browsing),
        TEST_CASE(details_show_the_link),
        TEST_CASE(details_spread_a_long_message_log_over_two_lines),
        TEST_CASE(pair_new_device_shows_searching_while_the_module_restarts),
        TEST_CASE(the_settings_row_summarises_the_link),
        TEST_CASE(a_connection_is_saved_once),
        TEST_CASE(a_damaged_store_is_ignored),
        TEST_CASE(bluetooth_switched_off_to_save_battery_says_so_until_play),
        TEST_CASE(play_on_saved_headphones_while_switched_off_wakes_and_connects_them),
        TEST_CASE(holding_play_on_saved_headphones_while_switched_off_forgets_them),
        TEST_CASE(the_hint_is_one_whole_line_in_landscape),
        TEST_CASE(in_portrait_the_hint_gets_the_lines_its_longest_text_needs),
        TEST_CASE(hiding_hints_reclaims_static_footer_rows_while_keeping_live_status),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
