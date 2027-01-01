#include "bluetooth_module.h"

#include <stddef.h>

#include "bluetooth_pins.h"
#include "board.h"
#include "core/seam.h"

extern uint8_t device_data_limit[];
extern const uint8_t device_bluetooth_bytes[];

static const BluetoothModuleEntry *radio;
static HalBluetoothStatus idle;

CORE_COLD static const BluetoothModuleEntry *load_radio(void)
{
    const BoardOverlay overlay = {.magic = BLUETOOTH_MODULE_MAGIC,
                                  .base = device_data_limit,
                                  .capacity = (uint32_t)(uintptr_t)device_bluetooth_bytes,
                                  .module = BLUETOOTH_MODULE_NUMBER};
    const BluetoothModuleEntry *entry =
        (const BluetoothModuleEntry *)(device_data_limit + OVERLAY_HEADER_BYTES);
    return board_overlay_load(&overlay) && entry->magic == overlay.magic ? entry : NULL;
}

CORE_COLD void board_bluetooth_off(void)
{
    pins_off();
    gpio_configure(BT_OUTPUT, 0);
}

bool board_bluetooth_pin(bool mute_pin, bool level)
{
    (void)mute_pin;
    return level;
}

bool board_bluetooth_powered(void)
{
    return radio != NULL && radio->powered();
}

bool board_bluetooth_routed(void)
{
    return radio != NULL && radio->routed();
}

bool board_bluetooth_settling(void)
{
    return radio != NULL && radio->settling();
}

void board_bluetooth_drain(void)
{
    if (radio != NULL) {
        radio->drain();
    }
}

void hal_bluetooth_set_power(bool on)
{
    if (on && radio == NULL) {
        radio = load_radio();
    }
    if (radio != NULL) {
        radio->power(on);
    } else {
        idle.state = on ? HAL_BLUETOOTH_NO_REPLY : HAL_BLUETOOTH_OFF;
    }
}

const HalBluetoothStatus *hal_bluetooth_status(void)
{
    return radio == NULL ? &idle : radio->status();
}

void hal_bluetooth_scan(void)
{
    if (radio != NULL) {
        radio->scan();
    }
}

void hal_bluetooth_stop_scan(void)
{
    if (radio != NULL) {
        radio->stop_scan();
    }
}

void hal_bluetooth_connect(const HalBluetoothDevice *device)
{
    if (radio != NULL) {
        radio->connect(device);
    }
}

void hal_bluetooth_disconnect(void)
{
    if (radio != NULL) {
        radio->disconnect();
    }
}

void hal_bluetooth_service(void)
{
    if (radio != NULL) {
        radio->service();
    }
}

void hal_bluetooth_forget_found(void)
{
    if (radio != NULL) {
        radio->forget_found();
    }
}

void hal_bluetooth_set_stream(bool on)
{
    if (radio != NULL) {
        radio->stream(on);
    }
}
