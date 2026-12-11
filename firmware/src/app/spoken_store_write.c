#include "hal/storage.h"
#include "spoken_store.h"

const char SPOKEN_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/bookmarks.bin";

void spoken_store_write(const Bookmarks *bookmarks)
{
    uint8_t bytes[BOOKMARKS_FILE_CAPACITY];
    uint32_t length = bookmarks_encode(bookmarks, bytes);
    (void)hal_file_write(SPOKEN_STORE_PATH, bytes, length);
}
