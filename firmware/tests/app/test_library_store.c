#include <string.h>

#include "check.h"
#include "favorite_playlist.h"
#include "fixture_library.h"
#include "library_store.h"

enum {
    FILE_SLOTS = 2
};

static bool handles[FILE_SLOTS];
static const uint8_t *contents;
static uint32_t length;
static uint32_t file_reads;

bool hal_file_open(HalFile *file, const char *path)
{
    *file = (HalFile){.handle = -1};
    if (strcmp(path, LIBRARY_STORE_PATH) != 0 || contents == NULL) {
        return false;
    }
    for (int slot = 0; slot < FILE_SLOTS; slot++) {
        if (!handles[slot]) {
            handles[slot] = true;
            *file = (HalFile){.handle = slot, .size = length};
            return true;
        }
    }
    return false;
}

bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t count)
{
    if (file.handle < 0 || file.handle >= FILE_SLOTS || !handles[file.handle] || offset > length ||
        count > length - offset) {
        return false;
    }
    file_reads++;
    memcpy(buffer, contents + offset, count);
    return true;
}

void hal_file_close(HalFile *file)
{
    handles[file->handle] = false;
    file->handle = -1;
}

void favorite_playlist_attach(Library *library)
{
    (void)library;
}

static void repeated_open_reuses_one_file_slot(void)
{
    LibraryStore store = {0};
    contents = fixture_bytes(&length);
    HalFile other;
    CHECK(hal_file_open(&other, LIBRARY_STORE_PATH));
    for (int repeat = 0; repeat < 20; repeat++) {
        file_reads = 0;
        CHECK(library_store_open(&store));
        /* One header read, then a single batch for all contiguous sections. */
        CHECK_EQUAL(2, file_reads);
        CHECK_EQUAL(FIXTURE_TRACKS, library_music_count(&store.library, LIBRARY_TRACKS));
        CHECK(handles[other.handle]);
        LibraryTrack track;
        CHECK(library_read_track(&store.library, 0, &track));
        CHECK(store.cache.blocks[0].valid);
        uint32_t hash = library_fingerprint(&store.library);
        CHECK(fixture_library_identify(&store.library));
        CHECK_EQUAL(hash, library_fingerprint(&store.library));
    }
    contents = NULL;
    CHECK(!library_store_open(&store));
    CHECK(handles[other.handle]);
    CHECK(!handles[1]);
    hal_file_close(&other);
}

static void every_open_keeps_the_folder_order(void)
{
    static FixtureLibrary fixture;
    fixture_loose_library_open(&fixture);
    LibraryStore store = {.folder_files = true};
    contents = fixture.bytes;
    length = fixture.size;
    LibraryFolder folder;
    for (int repeat = 0; repeat < 2; repeat++) {
        CHECK(library_store_open(&store));
        CHECK(library_read_folder(&store.library, FIXTURE_LOOSE_FOLDER, &folder));
        uint32_t files = folder.first_link;
        store.library.folder_files = false;
        CHECK(library_read_folder(&store.library, FIXTURE_LOOSE_FOLDER, &folder));
        CHECK_EQUAL(files + FIXTURE_LOOSE_SONGS, folder.first_link);
    }
    hal_file_close(&store.file);
}

int main(void)
{
    static const TestCase cases[] = {TEST_CASE(repeated_open_reuses_one_file_slot),
                                     TEST_CASE(every_open_keeps_the_folder_order)};
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
