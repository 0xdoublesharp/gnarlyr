#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "fixture_library.h"
#include "library/covers.h"

enum {
    RED_ALBUM = 0,
    BARE_ALBUM = 1,
    BLUE_ALBUM = 2,
    RED = 0xF800,
    BLUE = 0x001F
};

static FixtureLibrary fixture;
static uint8_t bytes[FIXTURE_COVERS_CAPACITY];
static MemorySource memory;
static uint16_t pixels[COVER_FULL_PIXELS];

static uint32_t load_covers(void)
{
    uint32_t size = 0;
    const uint8_t *source = fixture_covers_bytes(&size);
    memcpy(bytes, source, size);
    memory = (MemorySource){.bytes = bytes, .size = size};
    return size;
}

static Covers open_covers(void)
{
    uint32_t size = load_covers();
    Covers covers;
    CHECK(covers_open(&covers, memory_source(&memory), size));
    return covers;
}

static bool all_pixels_are(int count, uint16_t color)
{
    for (int index = 0; index < count; index++) {
        if (pixels[index] != color) {
            return false;
        }
    }
    return true;
}

static uint32_t key_of(uint32_t album)
{
    return library_album_key(fixture_library_open(&fixture), album);
}

static void the_fixture_holds_two_covers(void)
{
    Covers covers = open_covers();
    CHECK_EQUAL(2, covers.count);
}

static void a_cover_is_found_by_album_key_in_both_sizes(void)
{
    Covers covers = open_covers();
    uint32_t record = 0;
    CHECK(covers_find(&covers, key_of(RED_ALBUM), &record));
    CHECK(covers_read(&covers, record, COVER_FULL, pixels));
    CHECK(all_pixels_are(COVER_FULL_PIXELS, RED));
    CHECK(covers_read(&covers, record, COVER_HALF, pixels));
    CHECK(all_pixels_are(COVER_HALF_PIXELS, RED));
    CHECK(covers_find(&covers, key_of(BLUE_ALBUM), &record));
    CHECK(covers_read(&covers, record, COVER_HALF, pixels));
    CHECK(all_pixels_are(COVER_HALF_PIXELS, BLUE));
}

static void an_album_without_art_is_not_found(void)
{
    Covers covers = open_covers();
    uint32_t record = 0;
    CHECK(!covers_find(&covers, key_of(BARE_ALBUM), &record));
}

static void a_file_with_the_wrong_magic_is_rejected(void)
{
    uint32_t size = load_covers();
    bytes[0] = 'X';
    Covers covers;
    CHECK(!covers_open(&covers, memory_source(&memory), size));
}

static void a_file_with_other_cover_sizes_is_rejected(void)
{
    uint32_t size = load_covers();
    bytes[8] = 100;
    Covers covers;
    CHECK(!covers_open(&covers, memory_source(&memory), size));
}

static void a_truncated_file_is_rejected(void)
{
    uint32_t size = load_covers();
    Covers covers;
    CHECK(!covers_open(&covers, memory_source(&memory), size - 1));
    CHECK(!covers_open(&covers, memory_source(&memory), 4));
}

static void a_failing_read_is_reported(void)
{
    Covers covers = open_covers();
    uint32_t record = 0;
    CHECK(covers_find(&covers, key_of(RED_ALBUM), &record));
    memory.failing = true;
    CHECK(!covers_read(&covers, record, COVER_FULL, pixels));
}

static uint8_t large_bytes[COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE +
                           (COVER_LARGE_PIXELS + COVER_HALF_PIXELS) * 2];
static uint8_t legacy_bytes[COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE +
                            (COVER_FULL_PIXELS + COVER_HALF_PIXELS) * 2];
static uint16_t row_pixels[COVER_LARGE_SIZE * 2];

static void a_legacy_112_covers_file_stays_readable(void)
{
    uint32_t key = key_of(RED_ALBUM);
    uint32_t record_at = COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE;
    memset(legacy_bytes, 0, sizeof legacy_bytes);
    memcpy(legacy_bytes, "DSCV", 4);
    bytes_put_le16(legacy_bytes + 4, COVERS_VERSION);
    bytes_put_le16(legacy_bytes + 6, 1);
    bytes_put_le16(legacy_bytes + 8, COVER_FULL_SIZE);
    bytes_put_le16(legacy_bytes + 10, COVER_HALF_SIZE);
    bytes_put_le32(legacy_bytes + COVERS_HEADER_SIZE, key);
    bytes_put_le32(legacy_bytes + COVERS_HEADER_SIZE + 4, record_at);
    for (uint32_t i = 0; i < COVER_FULL_PIXELS; i++) {
        bytes_put_le16(legacy_bytes + record_at + i * 2, RED);
    }
    uint32_t half_at = record_at + COVER_FULL_PIXELS * 2;
    for (uint32_t i = 0; i < COVER_HALF_PIXELS; i++) {
        bytes_put_le16(legacy_bytes + half_at + i * 2, BLUE);
    }
    MemorySource source = {.bytes = legacy_bytes, .size = sizeof legacy_bytes};
    Covers covers;
    CHECK(covers_open(&covers, memory_source(&source), sizeof legacy_bytes));
    CHECK_EQUAL(COVER_FULL_SIZE, covers.full_size);
    uint32_t record = 0;
    CHECK(covers_find(&covers, key, &record));
    CHECK(covers_read(&covers, record, COVER_FULL, pixels));
    CHECK(all_pixels_are(COVER_FULL_PIXELS, RED));
    CHECK(covers_read(&covers, record, COVER_HALF, pixels));
    CHECK(all_pixels_are(COVER_HALF_PIXELS, BLUE));
    CHECK(covers_read_rows(&covers, record, 10, 2, row_pixels));
    CHECK_EQUAL(RED, row_pixels[0]);
}

static void a_native_222_covers_file_reads_rows_and_downsamples_full(void)
{
    uint32_t key = key_of(RED_ALBUM);
    uint32_t record_at = COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE;
    memset(large_bytes, 0, sizeof large_bytes);
    memcpy(large_bytes, "DSCV", 4);
    bytes_put_le16(large_bytes + 4, COVERS_VERSION);
    bytes_put_le16(large_bytes + 6, 1);
    bytes_put_le16(large_bytes + 8, COVER_LARGE_SIZE);
    bytes_put_le16(large_bytes + 10, COVER_HALF_SIZE);
    bytes_put_le32(large_bytes + COVERS_HEADER_SIZE, key);
    bytes_put_le32(large_bytes + COVERS_HEADER_SIZE + 4, record_at);
    for (uint32_t y = 0; y < COVER_LARGE_SIZE; y++) {
        for (uint32_t x = 0; x < COVER_LARGE_SIZE; x++) {
            uint16_t color = ((x + y) & 1u) == 0 ? RED : BLUE;
            uint32_t at = record_at + (y * COVER_LARGE_SIZE + x) * 2;
            bytes_put_le16(large_bytes + at, color);
        }
    }
    uint32_t half_at = record_at + COVER_LARGE_PIXELS * 2;
    for (uint32_t i = 0; i < COVER_HALF_PIXELS; i++) {
        bytes_put_le16(large_bytes + half_at + i * 2, BLUE);
    }
    MemorySource source = {.bytes = large_bytes, .size = sizeof large_bytes};
    Covers covers;
    CHECK(covers_open(&covers, memory_source(&source), sizeof large_bytes));
    CHECK_EQUAL(COVER_LARGE_SIZE, covers.full_size);
    uint32_t record = 0;
    CHECK(covers_find(&covers, key, &record));
    CHECK(covers_read_rows(&covers, record, 100, 2, row_pixels));
    CHECK_EQUAL(RED, row_pixels[100]);
    CHECK_EQUAL(BLUE, row_pixels[101]);
    CHECK_EQUAL(BLUE, row_pixels[COVER_LARGE_SIZE + 100]);
    CHECK_EQUAL(RED, row_pixels[COVER_LARGE_SIZE + 101]);
    CHECK(covers_read(&covers, record, COVER_FULL, pixels));
    CHECK_EQUAL(RED, pixels[0]);
    CHECK_EQUAL((uint16_t)((16u << 11) | 16u), pixels[COVER_FULL_SIZE + 1]);
    CHECK(covers_read(&covers, record, COVER_HALF, pixels));
    CHECK(all_pixels_are(COVER_HALF_PIXELS, BLUE));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_fixture_holds_two_covers),
        TEST_CASE(a_cover_is_found_by_album_key_in_both_sizes),
        TEST_CASE(an_album_without_art_is_not_found),
        TEST_CASE(a_file_with_the_wrong_magic_is_rejected),
        TEST_CASE(a_file_with_other_cover_sizes_is_rejected),
        TEST_CASE(a_truncated_file_is_rejected),
        TEST_CASE(a_failing_read_is_reported),
        TEST_CASE(a_legacy_112_covers_file_stays_readable),
        TEST_CASE(a_native_222_covers_file_reads_rows_and_downsamples_full),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
