#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    BOOK_FOLDER_ENTRIES = 128,
    BOOK_FOLDER_NAME_BYTES = 2048
};

extern const char BOOKS_FOLDER[];

typedef struct BookEntry {
    uint32_t size;
    uint16_t name;
    bool directory;
} BookEntry;

typedef struct BookFolder {
    BookEntry entries[BOOK_FOLDER_ENTRIES];
    uint8_t count;
    bool full;
    uint16_t used;
    char names[BOOK_FOLDER_NAME_BYTES];
} BookFolder;

/* Lists folders, then .txt files, each sorted by name. False when `path` cannot be opened. */
bool book_folder_read(BookFolder *folder, const char *path);
const char *book_folder_name(const BookFolder *folder, int index);
/* The index of `name`, or -1. */
int book_folder_find(const BookFolder *folder, const char *name);
