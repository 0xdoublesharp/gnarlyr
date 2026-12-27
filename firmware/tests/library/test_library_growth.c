#include <stdio.h>
#include <string.h>

#include "check.h"
#include "device/fat.h"
#include "library/library_browse.h"
#include "library/library_scan.h"
#include "sparse_card.h"

enum {
    INITIAL_CAPACITY = 4 * 1024 * 1024,
    SCRATCH_CAPACITY = 24 * 1024 * 1024,
    SCAN_MEMORY = 384 * 1024,
    LISTING_MEMORY = 96 * 1024,
    ALBUMS = 110,
    SONGS_PER_ALBUM = 300,
    TRACKS = ALBUMS * SONGS_PER_ALBUM,
    MP3_FRAME_BYTES = 417,
    MP3_TAG_OFFSET = 3 * MP3_FRAME_BYTES,
    MP3_BYTES = MP3_TAG_OFFSET + 128
};

static const char INDEX_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/library.db";
static const char SCRATCH_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/build.tmp";
#define ALBUM_SUFFIX " - Live recordings from the historical sessions in the original collection"
#define SONG_SUFFIX " - A song from the collection.mp3"
static const char MUSIC_PATH[] = "/Album 001" ALBUM_SUFFIX "/00001" SONG_SUFFIX;
static uint8_t mp3[MP3_BYTES] = {
    [0] = 0xFF,
    [1] = 0xFB,
    [2] = 0x90,
    [3] = 0xC0,
    [MP3_FRAME_BYTES] = 0xFF,
    [MP3_FRAME_BYTES + 1] = 0xFB,
    [MP3_FRAME_BYTES + 2] = 0x90,
    [MP3_FRAME_BYTES + 3] = 0xC0,
    [2 * MP3_FRAME_BYTES] = 0xFF,
    [2 * MP3_FRAME_BYTES + 1] = 0xFB,
    [2 * MP3_FRAME_BYTES + 2] = 0x90,
    [2 * MP3_FRAME_BYTES + 3] = 0xC0,
};

typedef struct ScanCard {
    SparseCard card;
    FatVolume volume;
    FatFile index;
    FatFile scratch;
    FatExtents extents;
    uint32_t tracks;
    uint32_t album;
    uint32_t entry;
    uint32_t opened;
    uint32_t grown;
} ScanCard;

static bool open_album(void *context, const char *path, const ScanPlace *place)
{
    (void)place;
    ScanCard *scan = context;
    scan->entry = 0;
    if (strcmp(path, "/") == 0) {
        scan->album = 0;
        return true;
    }
    return sscanf(path, "/Album %u/", &scan->album) == 1 && scan->album <= ALBUMS;
}

static bool next_song(void *context, ScanEntry *entry)
{
    ScanCard *scan = context;
    uint32_t row = ++scan->entry;
    *entry = (ScanEntry){.directory = scan->album == 0, .size = MP3_BYTES};
    if (entry->directory) {
        snprintf(entry->name, sizeof entry->name, "Album %03u" ALBUM_SUFFIX, row);
        return row <= (scan->tracks + SONGS_PER_ALBUM - 1) / SONGS_PER_ALBUM;
    }
    uint32_t track = (scan->album - 1) * SONGS_PER_ALBUM + row;
    snprintf(entry->name, sizeof entry->name, "%05u" SONG_SUFFIX, track);
    return row <= SONGS_PER_ALBUM && track <= scan->tracks;
}

static bool read_song(void *context, uint32_t offset, void *bytes, uint32_t size)
{
    (void)context;
    if (offset > sizeof mp3 || size > sizeof mp3 - offset) {
        return false;
    }
    memcpy(bytes, mp3 + offset, size);
    return true;
}

static bool open_song(void *context, const char *path, ByteSource *source, uint32_t *size)
{
    if (strcmp(path, "/" FIRMWARE_DATA_DIRECTORY "/pinyin.bin") == 0) {
        return false;
    }
    ScanCard *scan = context;
    scan->opened++;
    *source = (ByteSource){read_song, NULL};
    *size = sizeof mp3;
    return true;
}

static void close_file(void *context)
{
    (void)context;
}

static bool read_scratch(void *context, uint32_t offset, void *bytes, uint32_t size)
{
    ScanCard *scan = context;
    return fat_read(&scan->volume, &scan->scratch, offset, bytes, size);
}

static bool write_scratch(void *context, uint32_t offset, const void *bytes, uint32_t size)
{
    ScanCard *scan = context;
    return fat_write(&scan->volume, &scan->scratch, offset, bytes, size);
}

static bool read_index(void *context, uint32_t offset, void *bytes, uint32_t size)
{
    ScanCard *scan = context;
    return fat_read(&scan->volume, &scan->index, offset, bytes, size);
}

static bool write_index(void *context, uint32_t offset, const void *bytes, uint32_t size)
{
    ScanCard *scan = context;
    return fat_write(&scan->volume, &scan->index, offset, bytes, size);
}

static BuilderResult ensure_index(void *context, uint32_t size)
{
    ScanCard *scan = context;
    if (scan->index.size >= size) {
        return BUILDER_OK;
    }
    scan->grown++;
    FatReserveResult result = fat_grow(&scan->volume, INDEX_PATH, size);
    if (result == FAT_RESERVE_NO_SPACE) {
        return BUILDER_NO_ROOM;
    }
    return result == FAT_RESERVE_CREATED && fat_open(&scan->volume, INDEX_PATH, &scan->index) &&
                   scan->index.size >= size
               ? BUILDER_OK
               : BUILDER_WRITE_FAILED;
}

static ScanResult scan_tracks(ScanCard *scan, ScanStats *stats, uint32_t scratch_capacity)
{
    static uint32_t memory[SCAN_MEMORY / 4];
    static uint32_t listing[LISTING_MEMORY / 4];
    scan->opened = 0;
    ScanJob job = {
        .files = {open_album, next_song, close_file, open_song, close_file, scan, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .listing = listing,
        .listing_size = sizeof listing,
        .scratch = {read_scratch, write_scratch, scan, scratch_capacity},
        .sink = {write_index, scan},
        .capacity = scan->index.size,
        .ensure_capacity = ensure_index,
    };
    return library_scan(&job, stats);
}

static void remount(ScanCard *scan)
{
    CHECK(fat_mount(&scan->volume, sparse_card_device(&scan->card)));
    CHECK(fat_open(&scan->volume, INDEX_PATH, &scan->index));
    CHECK(fat_open(&scan->volume, SCRATCH_PATH, &scan->scratch));
    fat_attach_extents(&scan->scratch, &scan->extents);
}

static void check_index(ScanCard *scan, uint32_t tracks)
{
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){read_index, scan}, scan->index.size));
    BrowseQuery query = browse_root_query(BROWSE_ALL_SONGS);
    CHECK_EQUAL(tracks, browse_count(&library, query));
    BrowseItem item;
    LibraryTrack track;
    char path[160];
    CHECK(browse_item(&library, query, 0, &item));
    CHECK(library_read_track(&library, item.index, &track));
    CHECK(library_read_string(&library, track.path, path, sizeof path));
    CHECK(strcmp(path, MUSIC_PATH + 1) == 0);
    CHECK(browse_item(&library, query, tracks - 1, &item));
    CHECK(library_read_track(&library, item.index, &track));
    CHECK(library_read_string(&library, track.path, path, sizeof path));
    if (tracks == TRACKS) {
        CHECK(strcmp(path, "Album 110" ALBUM_SUFFIX "/33000" SONG_SUFFIX) == 0);
    }
}

static void check_growth(const char *fixture)
{
    memcpy(mp3 + MP3_TAG_OFFSET, "TAGShared Title", sizeof "TAGShared Title");
    memcpy(mp3 + MP3_TAG_OFFSET + 33, "Example Artist", sizeof "Example Artist");
    ScanCard scan = {.tracks = 1};
    CHECK(sparse_card_load(&scan.card, fixture));
    CHECK(fat_mount(&scan.volume, sparse_card_device(&scan.card)));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&scan.volume, INDEX_PATH, INITIAL_CAPACITY));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&scan.volume, SCRATCH_PATH, SCRATCH_CAPACITY));
    remount(&scan);
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tracks(&scan, &stats, SCRATCH_CAPACITY));
    check_index(&scan, 1);
    CHECK_EQUAL(SCAN_SCRATCH_NO_ROOM, scan_tracks(&scan, &stats, 64 * 1024));
    check_index(&scan, 1);
    CHECK_EQUAL(INITIAL_CAPACITY, scan.index.size);

    scan.tracks = TRACKS;
    CHECK_EQUAL(SCAN_OK, scan_tracks(&scan, &stats, SCRATCH_CAPACITY));
    CHECK_EQUAL(TRACKS, stats.tracks);
    CHECK_EQUAL(TRACKS, scan.opened);
    CHECK_EQUAL(1, scan.grown);
    CHECK(stats.length > INITIAL_CAPACITY);
    uint32_t capacity = scan.index.size;
    CHECK_EQUAL(stats.length, capacity);
    printf("%s: %u tracks, %u encoded bytes\n", fixture, stats.tracks, stats.length);

    remount(&scan);
    check_index(&scan, TRACKS);
    CHECK_EQUAL(SCAN_OK, scan_tracks(&scan, &stats, SCRATCH_CAPACITY));
    CHECK_EQUAL(1, scan.grown);
    CHECK_EQUAL(TRACKS, stats.tracks);
    CHECK_EQUAL(capacity, scan.index.size);
    remount(&scan);
    check_index(&scan, TRACKS);

    scan.tracks = 1;
    CHECK_EQUAL(SCAN_OK, scan_tracks(&scan, &stats, SCRATCH_CAPACITY));
    remount(&scan);
    CHECK_EQUAL(capacity, scan.index.size);
    CHECK_EQUAL(1, scan.grown);
    check_index(&scan, 1);
    sparse_card_free(&scan.card);
}

static void fat32_rescans_33000_tracks_past_the_initial_capacity(void)
{
    check_growth("fat32_mbr");
}

static void exfat_rescans_33000_tracks_past_the_initial_capacity(void)
{
    check_growth("exfat_mbr");
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(fat32_rescans_33000_tracks_past_the_initial_capacity),
        TEST_CASE(exfat_rescans_33000_tracks_past_the_initial_capacity),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
