#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/byte_source.h"
#include "library/library_builder.h"

enum {
    SCAN_NAME_CAPACITY = 768,
    SCAN_PATH_CAPACITY = 1024,
    SCAN_MAX_DEPTH = 32
};

typedef struct ScanPlace {
    uint32_t start;
    uint32_t size;
    uint32_t flags;
} ScanPlace;

typedef struct ScanEntry {
    bool directory;
    uint32_t modified;
    ScanPlace place;
    char name[SCAN_NAME_CAPACITY];
    uint32_t size;
    uint32_t cluster;
} ScanEntry;

typedef struct ScanFileSystem {
    bool (*open_dir)(void *context, const char *path, const ScanPlace *place);
    bool (*next_entry)(void *context, ScanEntry *entry);
    void (*close_dir)(void *context);
    bool (*open_file)(void *context, const char *path, ByteSource *source, uint32_t *size);
    void (*close_file)(void *context);
    void *context;
    bool (*dir_failed)(void *context);
    bool (*file_skipped)(void *context);
    bool (*file_pre_skipped)(void *context);
} ScanFileSystem;

typedef struct ScanProgress {
    void (*report)(void *context, uint32_t files, uint32_t tracks);
    void *context;
    void (*phase)(void *context, uint32_t phase, uint32_t percent);
} ScanProgress;

typedef enum ScanResult {
    SCAN_OK,
    SCAN_NO_MUSIC_ROOT,
    SCAN_OUT_OF_MEMORY,
    SCAN_TOO_MANY,
    SCAN_FOLDER_TOO_BIG,
    SCAN_PATH_TOO_LONG,
    SCAN_READ_FAILED,
    SCAN_WRITE_FAILED,
    SCAN_NO_ROOM,
    SCAN_NO_CODE,
    SCAN_RESTART_NEEDED,
    SCAN_NO_SCRATCH,
    SCAN_SCRATCH_NO_ROOM,
    SCAN_STOPPED
} ScanResult;

typedef struct ScanStats {
    uint32_t files;
    uint32_t tracks;
    uint32_t skipped;
    uint32_t length;
} ScanStats;

typedef struct ScanTrackFilter {
    bool (*hidden)(void *context, const BuilderTrack *track);
    void *context;
    bool (*shadowed)(void *context, const char *card_path);
} ScanTrackFilter;

typedef struct ScanJob {
    ScanFileSystem files;
    void *memory;
    uint32_t size;
    void *listing;
    uint32_t listing_size;
    BuilderScratch scratch;
    ByteSink sink;
    uint32_t capacity;
    BuilderEnsureCapacity ensure_capacity;
    ScanProgress progress;
    ScanTrackFilter filter;
    BuilderScratch tag_cache;
    bool full;
} ScanJob;

enum {
    SCAN_TAG_CACHE_BYTES = 8 * 1024 * 1024
};

#define SCAN_FULL_REQUEST UINT32_C(0x80000000)

extern const char SCAN_TAG_CACHE_PATH[];

ScanResult library_scan(const ScanJob *job, ScanStats *stats);
bool scan_is_cue_name(const char *name);
bool scan_is_chaptered_name(const char *name);
