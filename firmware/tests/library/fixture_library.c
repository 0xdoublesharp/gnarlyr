#include "fixture_library.h"

#include "library/library_builder.h"
#include "library/library_content.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t fixture_data[FIXTURE_CAPACITY];
static uint32_t fixture_size;
static uint8_t covers_data[FIXTURE_COVERS_CAPACITY];
static uint32_t covers_size;

static uint32_t load_fixture(const char *path, uint8_t *buffer, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        fprintf(stderr, "missing fixture %s\n", path);
        exit(1);
    }
    uint32_t size = (uint32_t)fread(buffer, 1, capacity, file);
    fclose(file);
    return size;
}

const uint8_t *fixture_bytes(uint32_t *size)
{
    if (fixture_size == 0) {
        fixture_size =
            load_fixture(ECHO_FIXTURE_DIR "/small_library.db", fixture_data, sizeof fixture_data);
    }
    *size = fixture_size;
    return fixture_data;
}

const uint8_t *fixture_covers_bytes(uint32_t *size)
{
    if (covers_size == 0) {
        covers_size =
            load_fixture(ECHO_FIXTURE_DIR "/small_covers.bin", covers_data, sizeof covers_data);
    }
    *size = covers_size;
    return covers_data;
}

static Library *open_bytes(FixtureLibrary *fixture, const uint8_t *bytes, uint32_t size)
{
    memcpy(fixture->bytes, bytes, size);
    fixture->size = size;
    fixture->memory = (MemorySource){.bytes = fixture->bytes, .size = size};
    library_open(&fixture->library, memory_source(&fixture->memory), size);
    return &fixture->library;
}

Library *fixture_library_open(FixtureLibrary *fixture)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    return open_bytes(fixture, bytes, size);
}

Library *fixture_cue_library_open(FixtureLibrary *fixture)
{
    static uint8_t cue_data[FIXTURE_CAPACITY];
    uint32_t size = load_fixture(ECHO_FIXTURE_DIR "/cue_music.db", cue_data, sizeof cue_data);
    return open_bytes(fixture, cue_data, size);
}

typedef struct Room {
    uint8_t *bytes;
    uint32_t size;
} Room;

static bool room_read(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const Room *room = context;
    if (offset > room->size || length > room->size - offset) {
        return false;
    }
    memcpy(bytes, room->bytes + offset, length);
    return true;
}

static bool room_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    const Room *room = context;
    if (offset > room->size || length > room->size - offset) {
        return false;
    }
    memcpy(room->bytes + offset, bytes, length);
    return true;
}

Library *fixture_loose_library_open(FixtureLibrary *fixture)
{
    static uint8_t memory[360 * 1024];
    static uint8_t scratch[24 * 1024 * 1024];
    static uint8_t output[FIXTURE_CAPACITY];
    static const char *const songs[FIXTURE_LOOSE_SONGS][3] = {
        {"Mix/Abba - Waterloo.mp3", "Waterloo", "Waterloo"},
        {"Mix/Blur - Song 2.mp3", "Song 2", "Blur"},
        {"Mix/Cher - Believe.mp3", "Believe", "Believe"},
        {"Mix/Dido - Hunter.mp3", "Hunter", "No Angel"},
    };
    Room work = {scratch, sizeof scratch};
    Room made = {output, sizeof output};
    LibraryBuilder builder;
    library_builder_init(&builder, memory, sizeof memory,
                         (BuilderScratch){room_read, room_write, &work, sizeof scratch});
    for (uint32_t index = 0; index < FIXTURE_LOOSE_SONGS; index++) {
        const char *const *song = songs[index];
        library_builder_add_track(&builder, &(BuilderTrack){.path = song[0],
                                                            .title = song[1],
                                                            .artist = "Artist",
                                                            .album_artist = "Artist",
                                                            .album = song[2],
                                                            .genre = "Pop",
                                                            .disc = 1,
                                                            .number = (uint8_t)(1 + index % 2),
                                                            .duration_ms = 60000});
    }
    uint32_t size = 0;
    BuilderResult result =
        library_builder_finish(&builder, (ByteSink){room_write, &made}, 0, &size);
    if (result != BUILDER_OK) {
        fprintf(stderr, "the loose library does not build: %d\n", (int)result);
        exit(1);
    }
    return open_bytes(fixture, output, size);
}

bool fixture_library_identify(Library *library)
{
    LibraryContent job;
    library_content_begin(&job, library);
    while (library_content_step(&job) == LIBRARY_CONTENT_WORKING) {
    }
    return job.state == LIBRARY_CONTENT_READY;
}
