#pragma once

#include <stdint.h>

#include "device/usb_live_eq.h"
#include "device/volume_space.h"
#include "hal/audio.h"
#include "hal/system.h"
#include "listening_store.h"
#include "spoken_store.h"

#define LEDGER_MODULE_NUMBER 24u
#define LEDGER_MODULE_MAGIC (0x004D5344u | (LEDGER_MODULE_NUMBER << 24))

typedef struct LedgerModuleEntry {
    uint32_t magic;
    StoreLoad (*log_reload)(ListeningLog *log);
    void (*spoken_begin)(SpokenStore *store, uint16_t track);
    uint32_t (*free_sectors)(BlockDevice device, VolumeSpaceBuffer buffer);
    uint32_t (*live_begin)(UsbLiveEq *live, uint32_t *image, uint32_t capacity);
    bool (*live_start)(const uint32_t *image, uint32_t bytes, void (*service)(void));
    bool (*live_receive)(UsbLiveEq *live, const uint8_t *report);
    void (*live_curve)(const UsbLiveEq *live, HalAudioEqualizer *result, void (*service)(void));
    HalRtcRead (*clock_transfer)(uint32_t utc_s, int16_t offset_minutes);
    void (*clock_start)(int16_t offset_minutes);
} LedgerModuleEntry;

uint32_t usb_live_begin(UsbLiveEq *live, uint32_t *image, uint32_t capacity);
bool usb_live_start(const uint32_t *image, uint32_t bytes, void (*service)(void));
void usb_live_curve(const UsbLiveEq *live, HalAudioEqualizer *result, void (*service)(void));

HalRtcRead board_shared_clock(uint32_t utc_s, int16_t offset);

extern const LedgerModuleEntry LEDGER_MODULE_ENTRY;
