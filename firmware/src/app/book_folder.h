#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/string_builder.h"

enum {
    BOOK_FOLDER_ENTRIES = 128,
    BOOK_FOLDER_NAME_BYTES = 2560,
    BOOK_RANK_BYTES = 95
};

extern const char BOOKS_FOLDER[];

/* `mark` belongs to the screen; a read clears it. */
typedef struct BookEntry {
    uint16_t name;
    bool directory;
    uint8_t mark;
} BookEntry;

/* Sorts folders before books, then by the start of the name. */
typedef struct BookRank {
    char key[BOOK_RANK_BYTES];
    uint8_t length;
} BookRank;

/* `names` holds the names in list order. A book's dot is a NUL there, with its extension behind it.
   `limit` ranks the first entry that did not fit: only names before it are listed, so a full list
   does not depend on the order of the directory. */
typedef struct BookFolder {
    BookEntry entries[BOOK_FOLDER_ENTRIES];
    uint8_t count;
    bool full;
    uint16_t used;
    char names[BOOK_FOLDER_NAME_BYTES];
    BookRank limit;
} BookFolder;

/* Lists folders, then .txt files, each sorted by name. False when `path` cannot be opened. */
bool book_folder_read(BookFolder *folder, const char *path);
bool book_folder_exists(const char *path);
/* The name to show: without .txt for a book. */
const char *book_folder_name(const BookFolder *folder, int index);
/* Adds the whole name to `path`: with .txt for a book, with a last slash for a folder. */
void book_folder_append(const BookFolder *folder, int index, StringBuilder *path);
/* The index of the entry with this whole `name`, or -1. */
int book_folder_find(const BookFolder *folder, const char *name);
