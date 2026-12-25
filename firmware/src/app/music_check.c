#include "music_check.h"

#include <stdint.h>

#include "core/bytes.h"
#include "core/seam.h"
#include "hal/storage.h"

const char MUSIC_CHECK_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/scan.bin";
const char MUSIC_GENERATION_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/music_gen.bin";

CORE_COLD uint32_t music_check_generation(void)
{
    uint8_t bytes[4];
    return hal_internal_file_read(MUSIC_GENERATION_PATH, bytes, sizeof bytes) ? bytes_le32(bytes)
                                                                              : 0;
}

CORE_COLD void music_check_bump_generation(void)
{
    uint32_t next = music_check_generation() + 1u;
    uint8_t bytes[4] = {(uint8_t)next, (uint8_t)(next >> 8), (uint8_t)(next >> 16),
                        (uint8_t)(next >> 24)};
    (void)hal_internal_file_write_at(MUSIC_GENERATION_PATH, 0, bytes, sizeof bytes);
}
