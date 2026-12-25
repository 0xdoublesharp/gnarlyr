#include <stdio.h>
#include <string.h>

#include "bluetooth_link.h"
#include "bluetooth_store.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/canvas.h"
#include "hal/display.h"
#include "screens/bluetooth_screen.h"
#include "sim_glyphs.h"

enum {
    SIDE = 480,
    START_MS = 1000
};

static const char *const SIZE_NAMES[] = {"small", "medium", "large"};
static const char *const ORIENTATION_NAMES[] = {"landscape", "portrait"};

static const HalBluetoothDevice SAVED[] = {
    {.address = {0x5C, 0x17, 0xCF, 1, 2, 3}, .name = "Soundcore Liberty 4 NC"},
    {.address = {0x0C, 0x1D, 0x2E, 0x3F, 0x7E, 0x21}, .name = "NO NAME"},
};

static const HalBluetoothDevice FOUND[] = {
    {.address = {0x22, 1, 2, 3, 4, 5}, .name = "Kitchen speaker"},
    {.address = {0x0C, 0x1D, 0x2E, 0x3F, 0xA4, 0x3B}, .name = "NO NAME"},
    {.address = {0x0C, 0x1D, 0x2E, 0x3F, 0x51, 0x07}, .name = ""},
};

static Color pixels[SIDE * SIDE];
static BluetoothLink link;
static Toast toast;
static BluetoothScreen bluetooth;

static void write_canvas(const Canvas *canvas, const char *directory, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.ppm", directory, name);
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return;
    }
    fprintf(file, "P6\n%d %d\n255\n", canvas->bounds.width, canvas->bounds.height);
    for (int y = 0; y < canvas->bounds.height; y++) {
        for (int x = 0; x < canvas->bounds.width; x++) {
            Color color = canvas_pixel_at(canvas, x, y);
            uint8_t rgb[] = {(uint8_t)((color >> 11) * 255 / 31),
                             (uint8_t)((color >> 5 & 63) * 255 / 63),
                             (uint8_t)((color & 31) * 255 / 31)};
            fwrite(rgb, 1, sizeof rgb, file);
        }
    }
    fclose(file);
}

static Screen *open_screen(const Theme *theme)
{
    fake_hal_reset();
    BluetoothSaved stored = {.enabled = true, .count = 2, .devices = {SAVED[0], SAVED[1]}};
    bluetooth_store_save(&stored);
    toast = (Toast){0};
    bluetooth_link_start(&link, &toast, START_MS);
    Screen *screen = bluetooth_screen_init(&bluetooth, &link, theme);
    bluetooth_screen_open(&bluetooth);
    screen->enter(screen->context, START_MS);
    return screen;
}

static void find_devices(void)
{
    HalBluetoothStatus *status = fake_hal_bluetooth();
    status->state = HAL_BLUETOOTH_SCANNING;
    status->device_count = sizeof FOUND / sizeof FOUND[0];
    memcpy(status->devices, FOUND, sizeof FOUND);
}

static void select_row(Screen *screen, int row, uint32_t now_ms)
{
    for (int step = 0; step < 2 * SIDE && bluetooth.list.selected != row; step++) {
        screen->handle_key(screen->context,
                           (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, now_ms);
    }
}

static void capture(const Theme *theme, Screen *screen, const char *directory, const char *name)
{
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
    canvas_clear(&canvas, theme->colors.background);
    screen->draw(screen->context, &canvas);
    write_canvas(&canvas, directory, name);
}

static void capture_layout(const char *directory, int orientation, int size)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    char name[128];
    Screen *screen = open_screen(&theme);
    find_devices();
    screen->update(screen->context, START_MS + 100);
    select_row(screen, 4, START_MS + 200);
    snprintf(name, sizeof name, "bluetooth-%s-%s-search", ORIENTATION_NAMES[orientation],
             SIZE_NAMES[size]);
    capture(&theme, screen, directory, name);
    select_row(screen, 8, START_MS + 300);
    snprintf(name, sizeof name, "bluetooth-%s-%s-nearby", ORIENTATION_NAMES[orientation],
             SIZE_NAMES[size]);
    capture(&theme, screen, directory, name);
    link.dozing = true;
    fake_hal_bluetooth()->device_count = 0;
    screen->enter(screen->context, START_MS + 400);
    select_row(screen, 2, START_MS + 500);
    snprintf(name, sizeof name, "bluetooth-%s-%s-dozing", ORIENTATION_NAMES[orientation],
             SIZE_NAMES[size]);
    capture(&theme, screen, directory, name);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <directory>\n", argv[0]);
        return 2;
    }
    sim_glyphs_attach();
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < 3; size++) {
            capture_layout(argv[1], orientation, size);
        }
    }
    return 0;
}
