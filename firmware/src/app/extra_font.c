#include "extra_font.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/drive_path.h"
#include "gfx/font_pack.h"
#include "hal/system.h"

static const char ROOT_FONT[] = DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_ID ".FNT";
static const char EXTRA_FONT[] =
    DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_DATA_DIRECTORY "/fonts/extra.font";
static bool on_card;

bool extra_font_on_card(void)
{
    return on_card && font_pack_extra_attached();
}

static bool read_extra_font(void *context, uint32_t face, uint32_t offset, void *buffer,
                            uint32_t length)
{
    (void)face;
    const HalFile *file = context;
    return !hal_system_restart_pending() && hal_file_read(*file, offset, buffer, length);
}

void extra_font_open(HalFile *file)
{
    static const char *const paths[] = {ROOT_FONT, EXTRA_FONT,
                                        ROOT_FONT + sizeof DRIVE_PATH_INTERNAL_ROOT - 1,
                                        EXTRA_FONT + sizeof DRIVE_PATH_INTERNAL_ROOT - 1};
    if (font_pack_extra_attached()) {
        return;
    }
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        if (hal_file_open(file, paths[i])) {
            if (font_pack_attach_extra((FontPackReader){read_extra_font, file}, file->size)) {
                on_card = i >= 2 && hal_file_volume() == HAL_VOLUME_CARD;
                return;
            }
            hal_file_close(file);
        }
    }
}

void extra_font_close(HalFile *file)
{
    if (font_pack_extra_attached()) {
        if (extra_font_on_card() || !hal_system_restart_pending()) {
            font_pack_forget();
        }
        font_pack_detach_extra();
        hal_file_close(file);
    }
}
