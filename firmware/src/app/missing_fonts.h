#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/font.h"
#include "library/library_scan.h"

enum {
    MISSING_FONTS_FILE_BYTES = 49152,
    MISSING_FONTS_COUNT_BYTES = 4
};

extern const char MISSING_FONTS_PATH[];
extern const char MISSING_FONTS_COUNT_PATH[];

typedef bool (*MissingFontsStop)(void *context);
typedef void (*MissingFontsProgress)(void *context, uint32_t done, uint32_t total);

typedef struct MissingFontsOptions {
    MissingFontsStop stop;
    void *stop_context;
    MissingFontsProgress progress;
    void *progress_context;
    bool include_embedded;
} MissingFontsOptions;

bool missing_fonts_undrawable(const Font *font, uint32_t codepoint);
uint32_t missing_fonts_record_with(void *memory, uint32_t size, const Font *font,
                                   const ScanFileSystem *files, const MissingFontsOptions *options,
                                   bool *stopped);
uint32_t missing_fonts_record(void *memory, uint32_t size, const Font *font,
                              const ScanFileSystem *files);
uint32_t missing_fonts_names(const Font *font);
