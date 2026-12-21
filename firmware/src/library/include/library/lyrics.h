#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/byte_source.h"

enum {
    LYRICS_LINE_CAPACITY = 192,
    LYRICS_FILE_BYTES = 65536
};

typedef enum LyricsEncoding {
    LYRICS_UTF8,
    LYRICS_UTF16LE,
    LYRICS_UTF16BE,
    LYRICS_LATIN1
} LyricsEncoding;

typedef struct LyricsLine {
    uint32_t time_ms;
    uint32_t offset;
    uint16_t bytes;
    uint8_t encoding;
} LyricsLine;

typedef struct LyricsIndex {
    LyricsLine lines[LYRICS_LINE_CAPACITY];
    uint16_t count;
    bool truncated;
} LyricsIndex;

void lyrics_add_line(LyricsIndex *index, LyricsLine line);
bool lyrics_parse(LyricsIndex *index, ByteSource source, uint32_t bytes);
bool lyrics_parse_encoded(LyricsIndex *index, ByteSource source, uint32_t bytes, uint8_t encoding);
int lyrics_current(const LyricsIndex *index, uint32_t position_ms);
bool lyrics_text(ByteSource source, const LyricsLine *line, char *text, size_t capacity);
