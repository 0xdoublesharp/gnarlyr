#include "book_store.h"

#include "core/bytes.h"
#include "core/hash.h"
#include "core/record.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "store_copies.h"

enum {
    VERSION = 1,
    VERSION_FIELD = 4,
    TEXT_SIZE_FIELD = 5,
    COLORS_FIELD = 6,
    COUNT_FIELD = 7,
    LAST_FIELD = 12,
    PLACES_FIELD = LAST_FIELD + PLAYER_PATH_CAPACITY,
    PLACE_BYTES = 12,
    OFFSET_FIELD = 4,
    PERCENT_FIELD = 8,
    CHECKSUM_FIELD = PLACES_FIELD + BOOK_STORE_PLACES * PLACE_BYTES,
    TEXT_SIZE_MEDIUM = 1,
    TEXT_SIZE_LAST = 2,
    PERCENT_LAST = 100
};

/* DSBP */
#define MAGIC UINT32_C(0x50425344)

_Static_assert(CHECKSUM_FIELD + RECORD_SEAL_BYTES == BOOK_STORE_RECORD_BYTES, "encoded size");
_Static_assert(BOOK_STORE_RECORD_BYTES <= BOOK_STORE_SECOND_COPY, "the copies do not overlap");

const char BOOK_STORE_PATH[] = BOOK_STORE_FILE;

static uint8_t record_bytes[BOOK_STORE_RECORD_BYTES];

static uint8_t at_most(uint8_t value, uint8_t last)
{
    return value < last ? value : last;
}

/* `target` is empty when `source` does not fit. They may be the same. */
static bool copy_path(char *target, const char *source)
{
    bool ended = false;
    for (int index = 0; index < PLAYER_PATH_CAPACITY; index++) {
        ended = ended || source[index] == '\0';
        target[index] = ended ? '\0' : source[index];
    }
    if (!ended) {
        target[0] = '\0';
    }
    return ended;
}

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
    *store = (BookStore){.text_size = TEXT_SIZE_MEDIUM, .colors = BOOK_COLORS_THEME};
}

static int find_index(const BookStore *store, uint32_t key)
{
    int index = 0;
    while (index < store->count && store->places[index].key != key) {
        index++;
    }
    return index;
}

bool book_store_find(const BookStore *store, uint32_t key, BookPlace *place)
{
    int index = find_index(store, key);
    if (index == store->count) {
        return false;
    }
    *place = store->places[index];
    return true;
}

void book_store_put(BookStore *store, const char *path, uint32_t offset, uint8_t percent)
{
    BookPlace place = {book_store_key(path), offset, at_most(percent, PERCENT_LAST)};
    int index = find_index(store, place.key);
    if (index == BOOK_STORE_PLACES) {
        index--;
    } else if (index == store->count) {
        store->count++;
    }
    for (; index > 0; index--) {
        store->places[index] = store->places[index - 1];
    }
    store->places[0] = place;
    (void)copy_path(store->last, path);
}

void book_store_encode(const BookStore *store, uint8_t *bytes)
{
    for (int index = 0; index < BOOK_STORE_RECORD_BYTES; index++) {
        bytes[index] = 0;
    }
    bytes_put_le32(bytes, MAGIC);
    bytes[VERSION_FIELD] = VERSION;
    bytes[TEXT_SIZE_FIELD] = store->text_size;
    bytes[COLORS_FIELD] = store->colors;
    bytes[COUNT_FIELD] = store->count;
    (void)copy_path((char *)bytes + LAST_FIELD, store->last);
    uint8_t *record = bytes + PLACES_FIELD;
    for (int index = 0; index < store->count; index++, record += PLACE_BYTES) {
        bytes_put_le32(record, store->places[index].key);
        bytes_put_le32(record + OFFSET_FIELD, store->places[index].offset);
        record[PERCENT_FIELD] = store->places[index].percent;
    }
    record_seal(bytes, CHECKSUM_FIELD);
}

static bool is_kind(const uint8_t *bytes)
{
    return bytes_le32(bytes) == MAGIC;
}

/* Leaves the places and the flags of `store` alone when it refuses `bytes`. */
static bool decode(const uint8_t *bytes, BookStore *store)
{
    if (!is_kind(bytes) || bytes[VERSION_FIELD] != VERSION ||
        bytes[COUNT_FIELD] > BOOK_STORE_PLACES || !record_sealed(bytes, CHECKSUM_FIELD) ||
        !copy_path(store->last, (const char *)bytes + LAST_FIELD)) {
        return false;
    }
    store->text_size = at_most(bytes[TEXT_SIZE_FIELD], TEXT_SIZE_LAST);
    store->colors = at_most(bytes[COLORS_FIELD], BOOK_COLORS_COUNT - 1);
    store->count = bytes[COUNT_FIELD];
    const uint8_t *record = bytes + PLACES_FIELD;
    for (int index = 0; index < store->count; index++, record += PLACE_BYTES) {
        store->places[index] = (BookPlace){.key = bytes_le32(record),
                                           .offset = bytes_le32(record + OFFSET_FIELD),
                                           .percent = at_most(record[PERCENT_FIELD], PERCENT_LAST)};
    }
    return true;
}

bool book_store_decode(const uint8_t *bytes, uint32_t length, BookStore *store)
{
    book_store_defaults(store);
    return length == BOOK_STORE_RECORD_BYTES && decode(bytes, store);
}

/* Sets `unread` for a copy that a save must not replace. */
static bool read_copy(const HalFile *file, uint32_t offset, BookStore *store)
{
    if (file->size < offset + sizeof record_bytes) {
        return false;
    }
    bool read = hal_file_read(*file, offset, record_bytes, sizeof record_bytes);
    hal_audio_service();
    hal_system_keep_alive();
    if (!read || (is_kind(record_bytes) && record_bytes[VERSION_FIELD] > VERSION)) {
        store->unread = true;
        return false;
    }
    return decode(record_bytes, store);
}

void book_store_load(BookStore *store)
{
    HalFile file;
    book_store_defaults(store);
    if (!hal_file_open(&file, BOOK_STORE_PATH)) {
        store->missing = true;
        return;
    }
    bool small = file.size < BOOK_STORE_FILE_BYTES;
    store->first_damaged =
        !read_copy(&file, 0, store) && read_copy(&file, BOOK_STORE_SECOND_COPY, store);
    hal_file_close(&file);
    if (small && !store->unread) {
        (void)hal_file_grow(BOOK_STORE_PATH, BOOK_STORE_FILE_BYTES);
    }
}

static bool empty_books(void *context, void *bytes, uint32_t length)
{
    (void)context;
    __builtin_memset(bytes, 0, length);
    return true;
}

/* A file that is there after all could not be opened by the load, so its places stay. */
static bool reserve(BookStore *store)
{
    HalReserveResult result = hal_file_publish(BOOK_STORE_PATH, BOOK_STORE_FILE_BYTES,
                                               &(FileSource){.read = empty_books});
    store->unread = result == HAL_RESERVE_EXISTS;
    return result == HAL_RESERVE_CREATED;
}

bool book_store_save(BookStore *store)
{
    if (store->unread || (store->missing && !reserve(store))) {
        return false;
    }
    store->missing = false;
    book_store_encode(store, record_bytes);
    uint32_t place = store_copies_place(BOOK_STORE_SECOND_COPY, store->first_damaged);
    bool saved = store_copies_write(BOOK_STORE_PATH, place, record_bytes, sizeof record_bytes);
    if (saved) {
        store->first_damaged = false;
    }
    return saved;
}
