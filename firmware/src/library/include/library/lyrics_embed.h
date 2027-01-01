#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/lyrics.h"

typedef enum LyricsSourceKind {
    LYRICS_SOURCE_SIDECAR,
    LYRICS_SOURCE_SLICE,
    LYRICS_SOURCE_UNSYNC,
    LYRICS_SOURCE_OGG
} LyricsSourceKind;

typedef struct LyricsEmbedSource {
    uint8_t kind;
    uint32_t base;
    uint32_t length;
    uint32_t aux;
    uint32_t stream_offset;
    uint32_t serial;
} LyricsEmbedSource;

typedef struct LyricsEmbedReader {
    ByteSource file;
    uint32_t file_size;
    LyricsEmbedSource desc;
    uint32_t raw;
    uint32_t decoded;
    uint32_t page_offset;
    uint32_t page_header;
    uint32_t page_body;
    uint32_t page_start;
    uint8_t page_flags;
    bool after_ff;
    bool page_loaded;
} LyricsEmbedReader;

bool lyrics_embed_parse(LyricsIndex *index, LyricsEmbedSource *embed, ByteSource file,
                        uint32_t size);
ByteSource lyrics_embed_open(LyricsEmbedReader *reader, const LyricsEmbedSource *embed,
                             ByteSource file, uint32_t size);
