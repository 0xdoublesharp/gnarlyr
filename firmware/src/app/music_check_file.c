#include <stddef.h>
#include <stdint.h>

#include "core/seam.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "music_check.h"

CORE_COLD bool music_check_read_at(uint32_t offset, uint8_t *bytes, uint32_t length)
{
    HalFile file;
    if (!hal_file_open(&file, MUSIC_CHECK_PATH)) {
        return false;
    }
    bool read = file.size >= offset + length && hal_file_read(file, offset, bytes, length);
    hal_file_close(&file);
    return read;
}

CORE_COLD void music_check_put_version(uint8_t *bytes)
{
    const char *version = hal_system_version();
    for (size_t index = 0; index < MUSIC_CHECK_VERSION_BYTES; index++) {
        bytes[index] = 0;
    }
    for (size_t index = 0; index + 1 < MUSIC_CHECK_VERSION_BYTES && version[index] != '\0';
         index++) {
        bytes[index] = (uint8_t)version[index];
    }
}
