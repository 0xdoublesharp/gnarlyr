#include "device/panel.h"

#include <stddef.h>

#include "core/seam.h"

enum {
    STEP_END = 0xFF,
    SLEEP_OUT_DELAY_MS = 120,
    SLEEP_IN_DELAY_MS = 5,
    COMMAND_SLEEP_IN = 0x10,
    COMMAND_SLEEP_OUT = 0x11,
    COMMAND_DISPLAY_OFF = 0x28,
    COMMAND_DISPLAY_ON = 0x29,
    COMMAND_COLUMNS = 0x2A,
    COMMAND_ROWS = 0x2B,
    COMMAND_WRITE = 0x2C,
    COMMAND_MEMORY_ACCESS = 0x36,
    COMMAND_SET = 0xF0,
    COMMAND_SET_OPEN_FIRST = 0xC3,
    COMMAND_SET_OPEN_SECOND = 0x96,
    COMMAND_SET_CLOSE_FIRST = 0x3C,
    COMMAND_SET_CLOSE_SECOND = 0x69,
    PORTRAIT_BASE = PANEL_ECHO_MADCTL & ~PANEL_MADCTL_SWAP
};

static const uint8_t MEMORY_ACCESS_FOR[PANEL_ROTATION_COUNT] = {
    PANEL_ECHO_MADCTL, PORTRAIT_BASE ^ PANEL_MADCTL_MIRROR_Y, PORTRAIT_BASE ^ PANEL_MADCTL_MIRROR_X,
    PANEL_ECHO_MADCTL ^ (PANEL_MADCTL_MIRROR_X | PANEL_MADCTL_MIRROR_Y)};

static const uint8_t MINI_MEMORY_ACCESS_FOR[PANEL_ROTATION_COUNT] = {0x60, 0xC0, 0x00, 0xA0};
static const uint8_t NEO_MEMORY_ACCESS_FOR[PANEL_ROTATION_COUNT] = {0x60, 0x00, 0xC0, 0xA0};

static const uint8_t NEO_ST7789V_STEPS[] = {
    0x11, 0,    0x36, 1,    0x60, 0x3A, 1,    0x05, 0x21, 0,        0xB2, 5,    0x05, 0x05,
    0x00, 0x33, 0x33, 0xB7, 1,    0x64, 0xBB, 1,    0x2A, 0xC0,     1,    0x2C, 0xC2, 1,
    0x01, 0xC3, 1,    0x13, 0xC4, 1,    0x20, 0xC6, 1,    0x11,     0xD0, 2,    0xA4, 0xA1,
    0xD6, 1,    0xA1, 0xE0, 14,   0xD0, 0x06, 0x06, 0x0E, 0x0D,     0x06, 0x2F, 0x3A, 0x47,
    0x08, 0x15, 0x14, 0x2C, 0x33, 0xE1, 14,   0xD0, 0x06, 0x06,     0x0E, 0x0D, 0x06, 0x2F,
    0x3B, 0x47, 0x08, 0x15, 0x14, 0x2C, 0x33, 0x2A, 4,    0x00,     0x00, 0x01, 0x3F, 0x2B,
    4,    0x00, 0x00, 0x00, 0xEF, 0x29, 0,    0x2C, 0,    STEP_END,
};

static const uint8_t ST7796S_STEPS[] = {
    0x11, 0,        0xF0, 1,    0xC3, 0xF0, 1,    0x96, 0x36, 1,    PANEL_ECHO_MADCTL,
    0x3A, 1,        0x55, 0xB4, 1,    0x01, 0xB6, 3,    0x20, 0x02, 0x3B,
    0xB7, 1,        0xC6, 0xB9, 2,    0x02, 0xE0, 0xC0, 2,    0xC0, 0x64,
    0xC1, 1,        0x1D, 0xC2, 1,    0xA7, 0xC5, 1,    0x28, 0xE8, 8,
    0x40, 0x8A,     0x00, 0x00, 0x29, 0x19, 0xA5, 0x33, 0xE0, 14,   0xF0,
    0x0B, 0x12,     0x09, 0x0A, 0x26, 0x39, 0x54, 0x4E, 0x38, 0x13, 0x13,
    0x2E, 0x34,     0xE1, 14,   0xF0, 0x10, 0x15, 0x0D, 0x0C, 0x07, 0x38,
    0x43, 0x4D,     0x3A, 0x16, 0x15, 0x30, 0x35, 0xF0, 1,    0x3C, 0xF0,
    1,    0x69,     0x35, 1,    0x00, 0x29, 0,    0x21, 0,    0x2A, 4,
    0x00, 0x31,     0x01, 0x0E, 0x2B, 4,    0x00, 0x00, 0x01, 0xDF, 0x2C,
    0,    STEP_END,
};

static const uint8_t MINI_B_STEPS[] = {
    0x11, 0,    0x36, 1,    0x60, 0x3A, 1,    0x05, 0xA4, 2,    0x44, 0x44, 0xB2, 5,
    0x0C, 0x0C, 0x00, 0x33, 0x33, 0xB7, 1,    0x35, 0xBB, 1,    0x1A, 0xC0, 1,    0x2C,
    0xC2, 1,    0x01, 0xC3, 1,    0x0B, 0xC4, 1,    0x20, 0xC6, 1,    0x0F, 0xD0, 2,
    0xA4, 0xA1, 0xD6, 1,    0xA1, 0xE0, 14,   0xF0, 0x06, 0x0B, 0x07, 0x07, 0x24, 0x2E,
    0x32, 0x46, 0x37, 0x13, 0x13, 0x2D, 0x33, 0xE1, 14,   0xF0, 0x02, 0x06, 0x09, 0x08,
    0x05, 0x29, 0x44, 0x42, 0x38, 0x14, 0x14, 0x2A, 0x30, 0x2A, 4,    0x00, 0x00, 0x00,
    0xEF, 0x2B, 4,    0x00, 0x23, 0x00, 0xCC, 0x21, 0,    0x29, 0,    0x2C, 0,    STEP_END,
};

static const uint8_t MINI_A_STEPS[] = {
    0x11, 0,    0xDF, 4,    0x5A, 0x69, 0x02, 0x01, 0x36, 1,    0x60, 0x3A, 1,
    0x05, 0xB2, 5,    0x0B, 0x0B, 0x00, 0x33, 0x33, 0xB7, 1,    0x75, 0xBB, 1,
    0x28, 0xC0, 1,    0x2C, 0xC2, 1,    0x01, 0xC3, 1,    0x1F, 0xC5, 1,    0x2A,
    0xC6, 1,    0x13, 0xD0, 1,    0xA7, 0xD0, 2,    0xA4, 0xA1, 0xD6, 1,    0xA1,
    0xE0, 14,   0xF0, 0x05, 0x0A, 0x06, 0x06, 0x03, 0x2B, 0x32, 0x43, 0x36, 0x11,
    0x10, 0x2B, 0x32, 0xE1, 14,   0xF0, 0x08, 0x0C, 0x0B, 0x09, 0x24, 0x2B, 0x22,
    0x43, 0x38, 0x15, 0x16, 0x2F, 0x37, 0x21, 0,    0x29, 0,    0x2C, 0,    STEP_END,
};

static size_t send_step(const PanelBus *bus, const uint8_t *step)
{
    uint8_t count = step[1];
    bus->command(bus->context, step[0]);
    for (uint8_t index = 0; index < count; index++) {
        bus->data(bus->context, step[2 + index]);
    }
    if (step[0] == COMMAND_SLEEP_OUT) {
        bus->delay_ms(bus->context, SLEEP_OUT_DELAY_MS);
    }
    return 2u + count;
}

static void send_init(const PanelBus *bus, const uint8_t *step)
{
    while (*step != STEP_END) {
        step += send_step(bus, step);
    }
}

void panel_send_init(const PanelBus *bus)
{
    send_init(bus, ST7796S_STEPS);
}

void panel_mini_send_init(const PanelBus *bus, uint32_t id)
{
    send_init(bus, (id & 0xFF0000u) == 0xE80000u ? MINI_A_STEPS : MINI_B_STEPS);
}

CORE_COLD void panel_neo_send_init(const PanelBus *bus)
{
    send_init(bus, NEO_ST7789V_STEPS);
}

CORE_COLD void panel_sleep(const PanelBus *bus)
{
    bus->command(bus->context, COMMAND_DISPLAY_OFF);
    bus->command(bus->context, COMMAND_SLEEP_IN);
    bus->delay_ms(bus->context, SLEEP_IN_DELAY_MS);
}

CORE_COLD void panel_wake(const PanelBus *bus)
{
    bus->command(bus->context, COMMAND_SLEEP_OUT);
    bus->delay_ms(bus->context, SLEEP_OUT_DELAY_MS);
    bus->command(bus->context, COMMAND_DISPLAY_ON);
}

static void send_range(const PanelBus *bus, uint8_t command, int first, int last)
{
    bus->command(bus->context, command);
    bus->data(bus->context, (uint8_t)(first >> 8));
    bus->data(bus->context, (uint8_t)first);
    bus->data(bus->context, (uint8_t)(last >> 8));
    bus->data(bus->context, (uint8_t)last);
}

CORE_COLD void panel_set_rotation(const PanelBus *bus, PanelRotation rotation)
{
    bus->command(bus->context, COMMAND_MEMORY_ACCESS);
    bus->data(bus->context, MEMORY_ACCESS_FOR[rotation < PANEL_ROTATION_COUNT ? rotation : 0]);
}

static void begin_write(const PanelBus *bus, PanelWindow window, int offset)
{
    bool portrait = window.rotation == PANEL_PORTRAIT || window.rotation == PANEL_PORTRAIT_FLIPPED;
    int column = window.x + (portrait ? offset : 0);
    int row = window.y + (portrait ? 0 : offset);
    send_range(bus, COMMAND_COLUMNS, column, column + window.width - 1);
    send_range(bus, COMMAND_ROWS, row, row + window.height - 1);
    bus->command(bus->context, COMMAND_WRITE);
}

void panel_begin_write(const PanelBus *bus, PanelWindow window)
{
    begin_write(bus, window, PANEL_FIRST_VISIBLE_ROW);
}

void panel_mini_begin_write(const PanelBus *bus, PanelWindow window)
{
    begin_write(bus, window, PANEL_MINI_FIRST_VISIBLE_ROW);
}

void panel_neo_begin_write(const PanelBus *bus, PanelWindow window)
{
    begin_write(bus, window, PANEL_NEO_FIRST_VISIBLE_ROW);
}

CORE_COLD void panel_mini_set_rotation(const PanelBus *bus, PanelRotation rotation)
{
    bus->command(bus->context, COMMAND_MEMORY_ACCESS);
    bus->data(bus->context, MINI_MEMORY_ACCESS_FOR[rotation < PANEL_ROTATION_COUNT ? rotation : 0]);
}

CORE_COLD void panel_neo_set_rotation(const PanelBus *bus, PanelRotation rotation)
{
    bus->command(bus->context, COMMAND_MEMORY_ACCESS);
    bus->data(bus->context, NEO_MEMORY_ACCESS_FOR[rotation < PANEL_ROTATION_COUNT ? rotation : 0]);
}

static void use_command_set(const PanelBus *bus, uint8_t first, uint8_t second)
{
    bus->command(bus->context, COMMAND_SET);
    bus->data(bus->context, first);
    bus->command(bus->context, COMMAND_SET);
    bus->data(bus->context, second);
}

CORE_COLD void panel_send_command(const PanelBus *bus, uint32_t command, uint32_t parameters)
{
    use_command_set(bus, COMMAND_SET_OPEN_FIRST, COMMAND_SET_OPEN_SECOND);
    bus->command(bus->context, (uint8_t)command);
    for (uint32_t count = command >> PANEL_PARAMETER_COUNT_SHIFT; count > 0; count--) {
        bus->data(bus->context, (uint8_t)parameters);
        parameters >>= 8;
    }
    use_command_set(bus, COMMAND_SET_CLOSE_FIRST, COMMAND_SET_CLOSE_SECOND);
}
