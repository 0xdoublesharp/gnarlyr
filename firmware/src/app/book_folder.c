#include "book_folder.h"

#include <stddef.h>

#include "core/bytes.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/sort_key.h"

enum {
    KEY_FOLDER = 1,
    KEY_BOOK = 2,
    EXTENSION_BYTES = 4
};

/* .txt as one little-endian word; the dot has the lower-case bit too. */
#define EXTENSION UINT32_C(0x7478742E)
#define LOWER_CASE UINT32_C(0x20202020)

const char BOOKS_FOLDER[] = "/Books";

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static int compare_text(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

static void rank(BookRank *result, const char *name, bool directory)
{
    result->key[0] = directory ? KEY_FOLDER : KEY_BOOK;
    result->length = (uint8_t)(1 + sort_key_make(name, result->key + 1, sizeof result->key - 1));
}

static int compare_ranks(const BookRank *left, const BookRank *right)
{
    return sort_path_key_compare((const uint8_t *)left->key, left->length,
                                 (const uint8_t *)right->key, right->length);
}

static bool cut_extension(char *name, size_t length)
{
    if (length <= EXTENSION_BYTES) {
        return false;
    }
    char *end = name + length - EXTENSION_BYTES;
    if ((bytes_le32((const uint8_t *)end) | LOWER_CASE) != EXTENSION) {
        return false;
    }
    *end = '\0';
    return true;
}

static uint32_t place_of(const BookFolder *folder, const BookRank *added, const char *name)
{
    uint32_t low = 0;
    uint32_t high = folder->count;
    while (low < high) {
        uint32_t middle = (low + high) / 2;
        const BookEntry *entry = &folder->entries[middle];
        const char *listed = folder->names + entry->name;
        BookRank other;
        rank(&other, listed, entry->directory);
        int order = compare_ranks(&other, added);
        if (order == 0) {
            order = compare_text(listed, name);
        }
        if (order < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low;
}

static void drop_last(BookFolder *folder)
{
    const BookEntry *last = &folder->entries[--folder->count];
    rank(&folder->limit, folder->names + last->name, last->directory);
    folder->used = last->name;
}

static void insert(BookFolder *folder, uint32_t place, const HalDirEntry *entry, uint16_t bytes)
{
    BookEntry *added = &folder->entries[place];
    BookEntry *moved = &folder->entries[folder->count++];
    uint16_t name = folder->used;
    folder->used = (uint16_t)(name + bytes);
    for (; moved > added; moved--) {
        name = moved[-1].name;
        moved[0] = moved[-1];
        moved[0].name = (uint16_t)(name + bytes);
    }
    char *start = folder->names + name;
    for (char *from = folder->names + folder->used - bytes; from > start;) {
        from--;
        from[bytes] = *from;
    }
    __builtin_memcpy(start, entry->name, bytes);
    *added = (BookEntry){.name = name, .directory = entry->directory};
}

/* Cuts the extension of a book. */
static bool belongs(HalDirEntry *entry, size_t length)
{
    return !entry->hidden && entry->name[0] != '.' &&
           (entry->directory || cut_extension(entry->name, length));
}

static void add(BookFolder *folder, HalDirEntry *entry)
{
    size_t length = text_length(entry->name);
    if (!belongs(entry, length)) {
        return;
    }
    BookRank added;
    rank(&added, entry->name, entry->directory);
    if (folder->full && compare_ranks(&added, &folder->limit) >= 0) {
        return;
    }
    uint32_t place = place_of(folder, &added, entry->name);
    while (folder->count == BOOK_FOLDER_ENTRIES ||
           folder->used + length >= BOOK_FOLDER_NAME_BYTES) {
        folder->full = true;
        if (place == folder->count) {
            folder->limit = added;
            return;
        }
        drop_last(folder);
    }
    insert(folder, place, entry, (uint16_t)(length + 1));
}

bool book_folder_read(BookFolder *folder, const char *path)
{
    HalDir dir;
    HalDirEntry entry;
    *folder = (BookFolder){0};
    if (!hal_dir_open(&dir, path)) {
        return false;
    }
    while (hal_dir_next(&dir, &entry)) {
        add(folder, &entry);
        hal_audio_service();
        hal_system_keep_alive();
    }
    hal_dir_close(&dir);
    return true;
}

bool book_folder_exists(const char *path)
{
    HalDir dir;
    bool exists = hal_dir_open(&dir, path);
    hal_dir_close(&dir);
    return exists;
}

const char *book_folder_name(const BookFolder *folder, int index)
{
    return folder->names + folder->entries[index].name;
}

void book_folder_append(const BookFolder *folder, int index, StringBuilder *path)
{
    const char *name = book_folder_name(folder, index);
    bool directory = folder->entries[index].directory;
    string_builder_append(path, name);
    string_builder_append_char(path, directory ? '/' : '.');
    if (!directory) {
        string_builder_append(path, name + text_length(name) + 1);
    }
}

static bool is_named(const char *listed, bool book, const char *name)
{
    for (;; listed++, name++) {
        char letter = *listed;
        if (book && letter == '\0') {
            letter = '.';
            book = false;
        }
        if (letter != *name) {
            return false;
        }
        if (letter == '\0') {
            return true;
        }
    }
}

int book_folder_find(const BookFolder *folder, const char *name)
{
    for (int index = 0; index < folder->count; index++) {
        if (is_named(book_folder_name(folder, index), !folder->entries[index].directory, name)) {
            return index;
        }
    }
    return -1;
}
