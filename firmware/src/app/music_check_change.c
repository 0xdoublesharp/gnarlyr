#include "music_check.h"

#include "core/drive_path.h"
#include "core/seam.h"
#include "hal/storage.h"

CORE_COLD void music_check_note_change(const char *path)
{
    if ((path[0] == DRIVE_PATH_INTERNAL && path[1] == '/') ||
        hal_file_volume() == HAL_VOLUME_INTERNAL) {
        music_check_bump_generation();
    }
}
