#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/extension.h"
#include "audio_effects.h"
#include "board.h"
#include "core/seam.h"
#include "hal/system.h"
#include "overlay.h"

static const ExtensionModuleHead *extension;
static const ExtensionModuleHead *extension2;

static const ExtensionModuleHead *load_extension(uint32_t number, uint32_t base, uint32_t capacity)
{
    const BoardOverlay overlay = {.image_offset = 0,
                                  .magic = MODULE_MAGIC | number << MODULE_MAGIC_SHIFT,
                                  .base = (uint8_t *)(uintptr_t)base,
                                  .capacity = capacity,
                                  .module = number};
    const ExtensionModuleHead *head =
        (const ExtensionModuleHead *)(uintptr_t)(base + OVERLAY_HEADER_BYTES);
    return board_overlay_load(&overlay) && head->magic == overlay.magic ? head : NULL;
}

CORE_SEAM void board_extension_start(void)
{
    if (extension == NULL) {
        extension =
            load_extension(EXTENSION_MODULE_NUMBER, EXTENSION_MODULE_BASE, EXTENSION_MODULE_BYTES);
    }
}

CORE_SEAM void board_extension2_start(void)
{
    if (extension2 == NULL) {
        extension2 = load_extension(EXTENSION2_MODULE_NUMBER, EXTENSION2_MODULE_BASE,
                                    EXTENSION2_MODULE_BYTES);
    }
}

const void *hal_system_extension_code(void)
{
    return extension;
}

const void *hal_system_extension2_code(void)
{
    return extension2;
}

#ifdef ECHO_DEBUG_LOOP
const void *hal_system_load_debug_code(void)
{
    return extension != NULL ? board_audio_effects_debug_code() : NULL;
}
#endif
