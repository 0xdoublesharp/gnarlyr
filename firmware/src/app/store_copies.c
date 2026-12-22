#include "store_copies.h"

#include "hal/storage.h"

bool store_copies_write(StoreCopies copies, const uint8_t *bytes, uint32_t length)
{
    if (copies.first_damaged && !hal_file_write_at(copies.path, 0, bytes, length)) {
        return false;
    }
    (void)hal_file_write_at(copies.path, copies.second, bytes, length);
    return copies.first_damaged || hal_file_write_at(copies.path, 0, bytes, length);
}
