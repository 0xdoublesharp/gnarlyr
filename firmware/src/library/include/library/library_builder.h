#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/replay_gain.h"
#include "library/byte_source.h"

enum {
    BUILDER_MAX_PLAYLISTS = 1024,
    PINYIN_FIRST = 0x4E00,
    PINYIN_END = 0xA000,
    PINYIN_BYTES = 6,
    PINYIN_FILE_SIZE = 4 + (PINYIN_END - PINYIN_FIRST) * PINYIN_BYTES
};

typedef struct BuilderTrack {
    const char *path;
    const char *title;
    const char *artist;
    const char *album_artist;
    const char *album;
    const char *genre;
    uint16_t year;
    uint8_t disc;
    uint8_t number;
    uint32_t duration_ms;
    bool album_artist_guessed;
    bool album_guessed;
    uint32_t start_ms;
    uint32_t end_ms;
    const char *sheet;
    bool chapters;
    ReplayGain replay_gain;
} BuilderTrack;

typedef struct ByteSink {
    bool (*write)(void *context, uint32_t offset, const void *bytes, uint32_t length);
    void *context;
} ByteSink;

typedef struct BuilderScratch {
    bool (*read)(void *context, uint32_t offset, void *bytes, uint32_t length);
    bool (*write)(void *context, uint32_t offset, const void *bytes, uint32_t length);
    void *context;
    uint32_t size;
} BuilderScratch;

typedef enum BuilderResult {
    BUILDER_OK,
    BUILDER_OUT_OF_MEMORY,
    BUILDER_TOO_MANY,
    BUILDER_WRITE_FAILED,
    BUILDER_NO_SCRATCH,
    BUILDER_NO_ROOM
} BuilderResult;

typedef BuilderResult (*BuilderEnsureCapacity)(void *context, uint32_t size);

#define BUILDER_ANY_START UINT32_MAX

typedef enum BuilderPhase {
    BUILDER_PHASE_SORTING,
    BUILDER_PHASE_PLAYLISTS,
    BUILDER_PHASE_SAVING
} BuilderPhase;

typedef struct BuilderProgress {
    void (*report)(void *context, uint32_t phase, uint32_t percent);
    void *context;
} BuilderProgress;

typedef struct LibraryBuilder {
    void *state;
    ByteSource pinyin;
} LibraryBuilder;

void library_builder_init(LibraryBuilder *builder, void *memory, uint32_t size,
                          BuilderScratch scratch);
void library_builder_watch(LibraryBuilder *builder, BuilderProgress progress);
void library_builder_allow_growth(LibraryBuilder *builder, BuilderEnsureCapacity ensure);
void library_builder_expect_playlists(LibraryBuilder *builder, uint32_t count);
BuilderResult library_builder_add_track(LibraryBuilder *builder, const BuilderTrack *track);
BuilderResult library_builder_prepare(LibraryBuilder *builder);
BuilderResult library_builder_begin_playlist(LibraryBuilder *builder, const char *name,
                                             const char *folder);
BuilderResult library_builder_continue_playlist(LibraryBuilder *builder, const char *folder);
BuilderResult library_builder_playlist_entry(LibraryBuilder *builder, const char *entry,
                                             uint32_t start_ms);
BuilderResult library_builder_finish(LibraryBuilder *builder, ByteSink sink, uint32_t capacity,
                                     uint32_t *length);
