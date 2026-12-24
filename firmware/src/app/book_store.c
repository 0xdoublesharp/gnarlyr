#include "book_store.h"

#include "core/hash.h"

const char BOOK_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/books.bin";

uint32_t book_store_key(const char *path)
{
    uint32_t hash = HASH_START;
    while (*path != '\0') {
        hash = hash_mix_byte(hash, (uint8_t)*path++);
    }
    return hash;
}

void book_store_defaults(BookStore *store)
{
    *store = (BookStore){.text_size = 1};
}

void book_store_load(BookStore *store)
{
    book_store_defaults(store);
}

bool book_store_save(BookStore *store)
{
    return !store->unread;
}

bool book_store_find(const BookStore *store, uint32_t key, BookPlace *place)
{
    for (int index = 0; index < store->count; index++) {
        if (store->places[index].key == key) {
            *place = store->places[index];
            return true;
        }
    }
    return false;
}

void book_store_put(BookStore *store, const char *path, uint32_t offset, uint8_t percent)
{
    store->places[0] = (BookPlace){book_store_key(path), offset, percent};
    store->count = 1;
}

void book_store_encode(const BookStore *store, uint8_t *bytes)
{
    bytes[0] = store->count;
}

bool book_store_decode(const uint8_t *bytes, uint32_t length, BookStore *store)
{
    book_store_defaults(store);
    return length == BOOK_STORE_RECORD_BYTES && bytes[0] == 'D';
}
