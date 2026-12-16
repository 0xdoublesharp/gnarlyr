#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/bluetooth.h"

enum {
    BLUETOOTH_STORE_DEVICES = 6,
    BLUETOOTH_STORE_PREFER_BLUETOOTH = 0xB1
};

extern const char BLUETOOTH_STORE_PATH[];

typedef struct BluetoothSaved {
    bool enabled;
    bool on_bluetooth;
    bool prefer_bluetooth;
    uint8_t count;
    HalBluetoothDevice devices[BLUETOOTH_STORE_DEVICES];
} BluetoothSaved;

void bluetooth_store_load(BluetoothSaved *saved);
bool bluetooth_store_save(const BluetoothSaved *saved);
