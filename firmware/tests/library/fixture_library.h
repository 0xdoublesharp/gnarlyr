#pragma once

#include <stdint.h>

#include <stdbool.h>

#include "library/library.h"
#include "memory_source.h"

enum {
    FIXTURE_TRACKS = 8,
    FIXTURE_ALBUMS = 5,
    FIXTURE_GROUPS = 4,
    FIXTURE_FOLDERS = 10,
    FIXTURE_LOOSE_SONGS = 4,
    FIXTURE_LOOSE_FOLDER = 1,
    FIXTURE_CAPACITY = 8192,
    FIXTURE_COVERS_CAPACITY = 262144
};

typedef struct FixtureLibrary {
    uint8_t bytes[FIXTURE_CAPACITY];
    uint32_t size;
    MemorySource memory;
    Library library;
} FixtureLibrary;

const uint8_t *fixture_bytes(uint32_t *size);
const uint8_t *fixture_covers_bytes(uint32_t *size);
Library *fixture_library_open(FixtureLibrary *fixture);
Library *fixture_cue_library_open(FixtureLibrary *fixture);
Library *fixture_loose_library_open(FixtureLibrary *fixture);
bool fixture_library_identify(Library *library);
