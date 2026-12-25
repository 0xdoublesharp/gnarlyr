#pragma once

#include "hal/bluetooth.h"
#include "overlay.h"

#define BLUETOOTH_MODULE_NUMBER 21u
#define BLUETOOTH_MODULE_MAGIC (MODULE_MAGIC | (BLUETOOTH_MODULE_NUMBER << MODULE_MAGIC_SHIFT))

typedef struct BluetoothModuleEntry {
    uint32_t magic;
    bool (*routed)(void);
    bool (*settling)(void);
    bool (*powered)(void);
    void (*drain)(void);
    void (*power)(bool on);
    void (*scan)(void);
    void (*stop_scan)(void);
    void (*connect)(const HalBluetoothDevice *device);
    void (*disconnect)(void);
    void (*service)(void);
    void (*forget_found)(void);
    void (*stream)(bool on);
    const HalBluetoothStatus *(*status)(void);
} BluetoothModuleEntry;
