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

bool missing_fonts_undrawable(const Font *font, uint32_t codepoint);
uint32_t missing_fonts_record_stoppable(void *memory, uint32_t size, const Font *font,
                                        const ScanFileSystem *files, MissingFontsStop stop,
                                        void *stop_context, bool *stopped);
uint32_t missing_fonts_record(void *memory, uint32_t size, const Font *font,
                              const ScanFileSystem *files);
uint32_t missing_fonts_names(const Font *font);
