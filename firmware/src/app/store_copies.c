#include "store_copies.h"

#include "hal/storage.h"

bool store_copies_write(const char *path, uint32_t place, const uint8_t *bytes, uint32_t length)
{
    bool first_damaged = place >> 31 != 0;
    if (first_damaged && !hal_file_write_at(path, 0, bytes, length)) {
        return false;
    }
    (void)hal_file_write_at(path, place & (UINT32_MAX >> 1), bytes, length);
    return first_damaged || hal_file_write_at(path, 0, bytes, length);
}
