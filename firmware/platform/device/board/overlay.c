#include "overlay.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/app.h"
#include "audio_process.h"
#include "board.h"
#include "core/bytes.h"
#include "core/seam.h"
#include "device/audio_dsp.h"
#include "device/audio_effects_module.h"
#include "device/audio_process.h"
#include "device/image_crc.h"
#include "device/module_retry.h"
#include "emmc.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"

#define CODE_BASE 0x03050000u

enum {
    SECTOR_BYTES = 512,
    PLAYING_SECTORS = 8,
    IDLE_SECTORS = 32
};

typedef struct LoadedAudio {
    uint8_t dsp;
    uint8_t process;
    uint8_t effects;
} LoadedAudio;

_Static_assert(OVERLAY_WINDOW_BYTES % SECTOR_BYTES == 0, "whole sectors fit the window");
_Static_assert(MODULE_SLOT_BYTES % SECTOR_BYTES == 0, "whole sectors fit the module slot");
_Static_assert(MODULE_SLOT_BASE + MODULE_SLOT_BYTES == AUDIO_PROCESS_BASE,
               "the UI slot ends where audio processing starts");
_Static_assert(AUDIO_PROCESS_BASE + AUDIO_PROCESS_BYTES == AUDIO_EFFECTS_BASE,
               "the processing banks are adjacent");
_Static_assert(AUDIO_EFFECTS_BASE + AUDIO_EFFECTS_BYTES == GLYPH_WINDOW_BASE,
               "audio effects end where the glyph cache starts");

static const BoardImageTable MODULE_TABLE = {MODULE_TABLE_OFFSET, MODULE_TABLE_MAGIC,
                                             MODULE_TABLE_ROWS};
#ifdef ECHO_DEBUG_LOOP
uint8_t loaded_module;
#else
static uint8_t loaded_module;
#endif
static LoadedAudio loaded_audio;

extern const uint8_t device_code_end[];

static uint32_t running_code_crc(void)
{
    static uint32_t crc;
    static bool known;
    if (!known) {
        const uint8_t *code = (const uint8_t *)(uintptr_t)CODE_BASE;
        crc = image_crc_update(0, code, (uint32_t)((uintptr_t)device_code_end - CODE_BASE));
        known = true;
    }
    return crc;
}

static bool read_rest(const BoardOverlay *overlay, uint32_t first_sector, uint32_t sectors)
{
    uint8_t *target = overlay->base + SECTOR_BYTES;
    uint32_t batch = board_audio_output_idle() ? IDLE_SECTORS : PLAYING_SECTORS;
    for (uint32_t done = 0; done < sectors; done += batch) {
        uint32_t count = sectors - done < batch ? sectors - done : batch;
        if (overlay->module != 0 && (uintptr_t)overlay->base == MODULE_SLOT_BASE) {
            hal_audio_service();
        }
        if (!emmc_read(NULL, first_sector + done, count, target + done * SECTOR_BYTES)) {
            return false;
        }
    }
    return true;
}

static uint32_t header_size(const BoardOverlay *overlay)
{
    const uint8_t *base = overlay->base;
    uint32_t size = bytes_le32(base + 4);
    if (bytes_le32(base) != overlay->magic || size < OVERLAY_HEADER_BYTES ||
        size > overlay->capacity || bytes_le32(base + 12) != running_code_crc()) {
        return 0;
    }
    return size;
}

static bool body_intact(const BoardOverlay *overlay, uint32_t size)
{
    const uint8_t *base = overlay->base;
    return image_crc_update(0, base + OVERLAY_HEADER_BYTES, size - OVERLAY_HEADER_BYTES) ==
           bytes_le32(base + 8);
}

static uint32_t already_loaded(const BoardOverlay *overlay)
{
    uint32_t size = header_size(overlay);
    return size != 0 && body_intact(overlay, size) ? size : 0;
}

static uint32_t image_offset(uint32_t slot, const BoardOverlay *overlay)
{
    uint32_t row[2];
    if (overlay->module == 0) {
        return overlay->image_offset;
    }
    bool listed = board_slot_table_row(slot, &MODULE_TABLE, overlay->module - 1, row);
    return listed && row[0] % SECTOR_BYTES == 0 ? row[0] : 0;
}

static uint32_t load_from(uint32_t slot, const BoardOverlay *overlay)
{
    if (BOARD_EMMC_SLOT_2_HALF_AREA && slot == 0) {
        return 0;
    }
    uint32_t offset = image_offset(slot, overlay);
    uint32_t first_sector = slot + offset / SECTOR_BYTES;
    if (offset == 0 || !emmc_read(NULL, first_sector, 1, overlay->base)) {
        return 0;
    }
    uint32_t size = header_size(overlay);
    uint32_t sectors = (size + SECTOR_BYTES - 1) / SECTOR_BYTES;
    if (size == 0 || !read_rest(overlay, first_sector + 1, sectors - 1) ||
        !body_intact(overlay, size)) {
        return 0;
    }
    return size;
}

static uint32_t load_from_storage(const BoardOverlay *overlay)
{
    EmmcInfo info;
    if (!emmc_start(&info)) {
        return 0;
    }
    uint32_t size = load_from(emmc_readable_slot(&info.layout, false), overlay);
    return size != 0 ? size : load_from(emmc_readable_slot(&info.layout, true), overlay);
}

static void clear(const BoardOverlay *overlay, uint32_t from)
{
    memset(overlay->base + from, 0, overlay->capacity - from);
}

static uint8_t *audio_slot(const BoardOverlay *overlay)
{
    switch ((uintptr_t)overlay->base) {
    case AUDIO_DSP_BASE:
        return &loaded_audio.dsp;
    case AUDIO_PROCESS_BASE:
        return &loaded_audio.process;
    case AUDIO_EFFECTS_BASE:
        return &loaded_audio.effects;
    default:
        return NULL;
    }
}

static bool cache_matches(const BoardOverlay *overlay, const uint8_t *loaded)
{
    return loaded != NULL && *loaded != 0 && *loaded == overlay->module;
}

bool board_overlay_is_cached(const BoardOverlay *overlay)
{
    return cache_matches(overlay, audio_slot(overlay)) && header_size(overlay) != 0;
}

uint8_t board_overlay_dsp_module(void)
{
    return loaded_audio.dsp;
}

DEBUG_SEAM bool board_overlay_is_loaded(const BoardOverlay *overlay)
{
    bool intact = already_loaded(overlay) != 0;
    uint8_t *loaded = audio_slot(overlay);
    if (!intact && loaded != NULL) {
        *loaded = 0;
    }
    return intact;
}

PROOF_SEAM bool board_overlay_load(const BoardOverlay *overlay)
{
    uint8_t *loaded = audio_slot(overlay);
    uint32_t size = header_size(overlay);
    if (size == 0 || (!cache_matches(overlay, loaded) && !body_intact(overlay, size))) {
        size = load_from_storage(overlay);
    }
    clear(overlay, size);
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    if (loaded != NULL) {
        *loaded = size != 0 ? (uint8_t)overlay->module : 0;
    }
    return size != 0;
}

static const void *load_window(uint32_t offset, uint32_t magic)
{
    uint8_t *base = (uint8_t *)(uintptr_t)OVERLAY_WINDOW_BASE;
    BoardOverlay overlay = {offset, magic, base, OVERLAY_WINDOW_BYTES, 0};
    if (board_audio_workspace_lent()) {
        return NULL;
    }
    board_audio_shut_down();
    board_module_forget();
    return board_overlay_load(&overlay) ? base + OVERLAY_HEADER_BYTES : NULL;
}

const void *hal_system_load_rescan_code(void)
{
    return load_window(RESCAN_OVERLAY_IMAGE_OFFSET, RESCAN_OVERLAY_MAGIC);
}

const void *board_usb_overlay_load(void)
{
    return load_window(USB_OVERLAY_IMAGE_OFFSET, USB_OVERLAY_MAGIC);
}

void board_overlay_forget_process(void)
{
    loaded_audio.process = 0;
}

void board_module_forget(void)
{
    app_set_usb_renderer(NULL);
    loaded_module = 0;
    loaded_audio = (LoadedAudio){0};
    board_audio_process_forget();
}

static bool load_module(uint32_t module, uint8_t *base)
{
    BoardOverlay overlay = {0, MODULE_MAGIC | module << MODULE_MAGIC_SHIFT, base, MODULE_SLOT_BYTES,
                            module};
    loaded_module = 0;
    hal_system_coast(false);
    return board_overlay_load(&overlay);
}

const void *hal_system_loaded_module(void)
{
    return loaded_module != 0 ? (const uint8_t *)(uintptr_t)MODULE_SLOT_BASE + OVERLAY_HEADER_BYTES
                              : NULL;
}

CORE_SEAM const void *hal_system_load_module(uint32_t module)
{
    uint8_t *base = (uint8_t *)(uintptr_t)MODULE_SLOT_BASE;
    if (module == 0 || module > MODULE_TABLE_ROWS) {
        return NULL;
    }
    if (module != loaded_module) {
        static ModuleRetry retry;
        uint32_t now_ms = hal_clock_milliseconds();
        if (module_retry_waits(&retry, module, now_ms)) {
            return NULL;
        }
        bool loaded = load_module(module, base);
        module_retry_note(&retry, module, loaded, now_ms);
        if (!loaded) {
            return NULL;
        }
        loaded_module = (uint8_t)module;
    }
    return base + OVERLAY_HEADER_BYTES;
}
