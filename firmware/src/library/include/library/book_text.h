#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/byte_source.h"

enum {
    BOOK_PAGE_LINES = 24,
    BOOK_PAGE_BYTES = 2048,
    BOOK_LINE_BYTES = 256
};

typedef enum BookEncoding {
    BOOK_UTF8,
    BOOK_UTF16LE,
    BOOK_UTF16BE,
    BOOK_LATIN1
} BookEncoding;

typedef struct BookText {
    ByteSource source;
    uint32_t size;
    uint32_t start;
    uint8_t encoding;
} BookText;

/* Bytes of the NUL-terminated UTF-8 `text` that belong on one line; `text` is never empty. */
typedef struct BookFit {
    size_t (*line)(void *context, const char *text);
    void *context;
    uint8_t lines;
} BookFit;

/* `start` and `end` are byte offsets in the file. `lines` index NUL-terminated strings in `text`.
   A bit of `ends` tells that the line of that number is the last one of its paragraph. */
typedef struct BookPage {
    uint32_t start;
    uint32_t end;
    uint32_t ends;
    uint16_t lines[BOOK_PAGE_LINES];
    uint8_t count;
    char text[BOOK_PAGE_BYTES];
} BookPage;

/* Finds the encoding and the first byte of text. False when the file cannot be read. */
bool book_text_open(BookText *text, ByteSource source, uint32_t size);
/* Moves any offset back to the start of the character that holds it, within the text. */
uint32_t book_text_align(const BookText *text, uint32_t offset);
/* Lays out the page that starts at `start`. A short rest of the file that shows nothing belongs to
   it, so that no empty page follows. */
bool book_page_read(const BookText *text, BookFit fit, uint32_t start, BookPage *page);
/* Lays out the page before `end`: no text between the two pages is lost or shown twice. With no
   text before `end` it lays out the first page. While `page` still holds the page that starts at
   `end`, its length tells how far back to look first. */
bool book_page_before(const BookText *text, BookFit fit, uint32_t end, BookPage *page);
/* 0 at the first character and 100 only when `offset` reaches the end. */
uint8_t book_text_percent(const BookText *text, uint32_t offset);
