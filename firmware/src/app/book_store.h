#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "player.h"

/* BOOK_STORE_PATH is linked into the module of Books, so code in other modules uses this. */
#define BOOK_STORE_FILE "/" FIRMWARE_DATA_DIRECTORY "/books.bin"

enum {
    BOOK_STORE_PLACES = 48,
    BOOK_STORE_SECOND_COPY = 4096,
    BOOK_STORE_FILE_BYTES = 2 * BOOK_STORE_SECOND_COPY,
    BOOK_STORE_RECORD_BYTES = 12 + PLAYER_PATH_CAPACITY + BOOK_STORE_PLACES * 12 + 4
};

typedef enum BookColors {
    BOOK_COLORS_THEME,
    BOOK_COLORS_LIGHT,
    BOOK_COLORS_DARK,
    BOOK_COLORS_COUNT
} BookColors;

/* `offset` is the first byte of the page shown last, and `percent` the progress shown with it. */
typedef struct BookPlace {
    uint32_t key;
    uint32_t offset;
    uint8_t percent;
} BookPlace;

/* `places` runs from the most recently read book to the oldest. An `unread` file could not be read
   or is of a later version, and is never written. A `missing` one is created by the first save. */
typedef struct BookStore {
    BookPlace places[BOOK_STORE_PLACES];
    char last[PLAYER_PATH_CAPACITY];
    uint8_t count;
    uint8_t text_size;
    uint8_t colors;
    bool unread;
    bool first_damaged;
    bool missing;
} BookStore;

extern const char BOOK_STORE_PATH[];

uint32_t book_store_key(const char *path);
void book_store_defaults(BookStore *store);
void book_store_load(BookStore *store);
bool book_store_save(BookStore *store);
bool book_store_find(const BookStore *store, uint32_t key, BookPlace *place);
/* Puts `path` first, replacing its older place or dropping the oldest book when full. */
void book_store_put(BookStore *store, const char *path, uint32_t offset, uint8_t percent);
void book_store_encode(const BookStore *store, uint8_t *bytes);
bool book_store_decode(const uint8_t *bytes, uint32_t length, BookStore *store);
