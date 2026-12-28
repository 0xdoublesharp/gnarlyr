#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/cover_sizes.h"
#include "library/byte_source.h"
#include "library/library_builder.h"
#include "library/library_scan.h"

enum {
    COVER_BUILD_RECORD_BYTES =
            (COVER_BUILD_SIZE * COVER_BUILD_SIZE + COVER_HALF_SIZE * COVER_HALF_SIZE) *
        2,
    COVER_BUILD_MAX_COVERS = 0xFFFF
};

typedef struct CoverProgress {
    void (*report)(void *context, uint32_t done, uint32_t total);
    void *context;
} CoverProgress;

typedef struct CoverStop {
    bool (*requested)(void *context);
    void *context;
} CoverStop;

typedef struct CoverJob {
    ScanFileSystem files;
    ByteSource library;
    uint32_t library_size;
    ByteSink sink;
    ByteSource previous;
    uint32_t capacity;
    void *memory;
    uint32_t size;
    CoverProgress progress;
    CoverStop stop;
    uint32_t first_album;
    uint32_t *shortage;
} CoverJob;

typedef struct CoverStats {
    uint32_t albums;
    uint32_t covers;
    uint32_t reused;
    uint32_t missing;
    uint32_t next_album;
} CoverStats;

ScanResult cover_build(const CoverJob *job, CoverStats *stats);
