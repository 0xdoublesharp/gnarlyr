#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/extension.h"
#include "bluetooth_link.h"
#include "bluetooth_link_internal.h"
#include "device/usb_live_eq.h"
#include "device/volume_space.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/system.h"
#include "library/sort_key.h"
#include "listening_store.h"
#include "spoken_store.h"

#ifdef ECHO_DEBUG_LOOP
#include "frame_overlay.h"
#endif

#define EXTENSION2_MODULE_MAGIC (0x004D5344u | (EXTENSION2_MODULE_NUMBER << 24))

typedef struct Extension2ModuleEntry {
    ExtensionModuleHead head;
    StoreLoad (*log_reload)(ListeningLog *log);
    StoreResult (*log_publish)(ListeningLog *log, const ListeningRoot *root);
    bool (*listening_note_boot)(ListeningStore *store);
    void (*listening_save)(ListeningStore *store, uint32_t now_ms);
    void (*spoken_begin)(SpokenStore *store, uint16_t track);
    uint32_t (*free_sectors)(BlockDevice device, VolumeSpaceBuffer buffer);
    uint32_t (*live_begin)(UsbLiveEq *live, uint32_t *image, uint32_t capacity);
    bool (*live_start)(const uint32_t *image, uint32_t bytes, void (*service)(void));
    bool (*live_receive)(UsbLiveEq *live, const uint8_t *report);
    void (*live_curve)(const UsbLiveEq *live, HalAudioEqualizer *result, void (*service)(void));
    size_t (*sort_make)(const char *text, char *key, size_t capacity);
    char (*sort_initial)(const char *text);
    int (*sort_compare)(const char *left, const char *right);
    int (*sort_path_compare)(const uint8_t *left, size_t left_length, const uint8_t *right,
                             size_t right_length);
    size_t (*case_fold)(const char *text, size_t length, char *folded, size_t capacity);
    bool (*bt_same_address)(const HalBluetoothDevice *first, const HalBluetoothDevice *second);
    int (*bt_find_known)(const BluetoothLink *link, const HalBluetoothDevice *device);
    void (*bt_reset_session)(BluetoothLink *link, uint32_t now_ms);
    void (*bt_wake)(BluetoothLink *link, uint32_t now_ms);
    void (*bt_start)(BluetoothLink *link, Toast *toast, uint32_t now_ms);
    void (*bt_resume)(BluetoothLink *link, Toast *toast, uint32_t now_ms);
    void (*bt_sleep)(BluetoothLink *link);
    void (*bt_power_off)(BluetoothLink *link);
    bool (*bt_save)(BluetoothLink *link);
    void (*bt_step)(BluetoothLink *link, Player *player, uint32_t now_ms);
    HalHighRamTest (*high_ram_test)(void);
#ifdef ECHO_DEBUG_LOOP
    uint8_t (*power_levels)(void);
    HalProbe (*probe)(HalProbeKind kind, uint32_t first, uint32_t second);
    void (*overlay_draw)(Canvas *canvas, const Theme *theme, FrameBreakdown breakdown,
                         const HalAudioStats *stats);
#endif
} Extension2ModuleEntry;

StoreResult listening_log_publish(ListeningLog *log, const ListeningRoot *root);
uint32_t usb_live_begin(UsbLiveEq *live, uint32_t *image, uint32_t capacity);
bool usb_live_start(const uint32_t *image, uint32_t bytes, void (*service)(void));
void usb_live_curve(const UsbLiveEq *live, HalAudioEqualizer *result, void (*service)(void));

extern const Extension2ModuleEntry EXTENSION2_MODULE_ENTRY;
