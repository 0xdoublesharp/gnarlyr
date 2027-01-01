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
                           (COVER_MAX_SIZE * COVER_MAX_SIZE + COVER_HALF_PIXELS) * 2];
static uint8_t legacy_bytes[COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE +
                            (COVER_FULL_PIXELS + COVER_HALF_PIXELS) * 2];
static uint16_t row_pixels[COVER_MAX_SIZE * 2];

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

static void check_large_cover(uint32_t side)
{
    uint32_t key = key_of(RED_ALBUM);
    uint32_t record_at = COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE;
    memset(large_bytes, 0, sizeof large_bytes);
    memcpy(large_bytes, "DSCV", 4);
    bytes_put_le16(large_bytes + 4, COVERS_VERSION);
    bytes_put_le16(large_bytes + 6, 1);
    bytes_put_le16(large_bytes + 8, side);
    bytes_put_le16(large_bytes + 10, COVER_HALF_SIZE);
    bytes_put_le32(large_bytes + COVERS_HEADER_SIZE, key);
    bytes_put_le32(large_bytes + COVERS_HEADER_SIZE + 4, record_at);
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            uint16_t color = ((x + y) & 1u) == 0 ? RED : BLUE;
            uint32_t at = record_at + (y * side + x) * 2;
            bytes_put_le16(large_bytes + at, color);
        }
    }
    uint32_t half_at = record_at + side * side * 2;
    for (uint32_t i = 0; i < COVER_HALF_PIXELS; i++) {
        bytes_put_le16(large_bytes + half_at + i * 2, BLUE);
    }
    uint32_t size = half_at + COVER_HALF_PIXELS * 2;
    MemorySource source = {.bytes = large_bytes, .size = size};
    Covers covers;
    CHECK(!covers_open(&covers, memory_source(&source), size - 1));
    CHECK(covers_open(&covers, memory_source(&source), size));
    CHECK_EQUAL(side, covers.full_size);
    uint32_t record = 0;
    CHECK(covers_find(&covers, key, &record));
    CHECK(covers_read_rows(&covers, record, 100, 2, row_pixels));
    CHECK_EQUAL(RED, row_pixels[100]);
    CHECK_EQUAL(BLUE, row_pixels[101]);
    CHECK_EQUAL(BLUE, row_pixels[side + 100]);
    CHECK_EQUAL(RED, row_pixels[side + 101]);
    CHECK(covers_read(&covers, record, COVER_FULL, pixels));
    uint16_t mixed = (uint16_t)((16u << 11) | 16u);
    CHECK_EQUAL(side == COVER_MAX_SIZE ? mixed : RED, pixels[0]);
    CHECK_EQUAL(side == COVER_MAX_SIZE ? RED : mixed, pixels[COVER_FULL_PIXELS - 1]);
    CHECK_EQUAL(mixed, pixels[COVER_FULL_SIZE + 1]);
    CHECK(covers_read(&covers, record, COVER_HALF, pixels));
    CHECK(all_pixels_are(COVER_HALF_PIXELS, BLUE));
}

static void both_large_cover_sizes_read_rows_and_downsample_full(void)
{
    check_large_cover(222);
    check_large_cover(240);
}

static uint16_t expected_full(const uint16_t *source, uint32_t x, uint32_t y)
{
    uint32_t edges[2][2];
    uint32_t at[2] = {x, y};
    for (int axis = 0; axis < 2; axis++) {
        uint32_t value = at[axis];
        edges[axis][0] = value == 0 ? 0 : value <= COVER_HALF_SIZE ? 2 * value - 1 : 2 * value - 2;
        edges[axis][1] = edges[axis][0] + (value == 0 || value == COVER_HALF_SIZE ? 0u : 1u);
    }
    uint16_t rows[2];
    for (int row = 0; row < 2; row++) {
        const uint16_t *line = source + edges[1][row] * COVER_LARGE_SIZE;
        uint16_t a = line[edges[0][0]];
        uint16_t b = line[edges[0][1]];
        rows[row] = (uint16_t)((a | b) - (((a ^ b) & 0xF7DEu) >> 1));
    }
    return (uint16_t)((rows[0] | rows[1]) - (((rows[0] ^ rows[1]) & 0xF7DEu) >> 1));
}

static void a_large_cover_shrinks_the_same_in_parts(void)
{
    static uint16_t source_pixels[COVER_LARGE_PIXELS];
    uint32_t record_at = COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE;
    uint32_t seed = 1;
    for (uint32_t index = 0; index < COVER_LARGE_PIXELS; index++) {
        seed = seed * 1103515245u + 12345u;
        source_pixels[index] = (uint16_t)(seed >> 16);
        bytes_put_le16(large_bytes + record_at + index * 2, source_pixels[index]);
    }
    MemorySource source = {.bytes = large_bytes, .size = sizeof large_bytes};
    Covers covers = {.source = memory_source(&source),
                     .size = sizeof large_bytes,
                     .count = 1,
                     .full_size = COVER_LARGE_SIZE};
    uint32_t row = 0;
    int parts = 0;
    do {
        uint32_t next = covers_read_full_part(&covers, record_at, row, pixels);
        CHECK(next > row && next <= COVER_FULL_SIZE);
        row = next > row ? next : COVER_FULL_SIZE;
        parts++;
    } while (row < COVER_FULL_SIZE);
    CHECK(parts > 2 && parts <= 20);
    int wrong = 0;
    for (uint32_t y = 0; y < COVER_FULL_SIZE; y++) {
        for (uint32_t x = 0; x < COVER_FULL_SIZE; x++) {
            wrong += pixels[y * COVER_FULL_SIZE + x] != expected_full(source_pixels, x, y);
        }
    }
    CHECK_EQUAL(0, wrong);
}

enum {
    INDEX_KEYS = 3000,
    INDEX_READS_MOST = 4
};

static uint8_t index_bytes[COVERS_HEADER_SIZE + INDEX_KEYS * COVERS_ENTRY_SIZE];
static int index_reads;

static bool read_index_bytes(void *context, uint32_t offset, void *target, uint32_t length)
{
    (void)context;
    index_reads++;
    memcpy(target, index_bytes + offset, length);
    return true;
}

static void check_index(uint32_t (*key_at)(uint32_t), int most)
{
    for (uint32_t index = 0; index < INDEX_KEYS; index++) {
        uint8_t *entry = index_bytes + COVERS_HEADER_SIZE + index * COVERS_ENTRY_SIZE;
        bytes_put_le32(entry, key_at(index));
        bytes_put_le32(entry + 4, index);
    }
    Covers covers = {.source = {.read = read_index_bytes},
                     .size = 1u << 24,
                     .count = INDEX_KEYS,
                     .full_size = COVER_FULL_SIZE};
    for (uint32_t index = 0; index < INDEX_KEYS; index++) {
        uint32_t record = UINT32_MAX;
        index_reads = 0;
        CHECK(covers_find(&covers, key_at(index), &record));
        CHECK_EQUAL(index, record);
        CHECK(index_reads <= most);
        CHECK(!covers_find(&covers, key_at(index) + 1, &record));
    }
}

static uint32_t spread_key(uint32_t index)
{
    return index * (UINT32_MAX / INDEX_KEYS) + (index * 2654435761u >> 12) % 100000 + 5;
}

static uint32_t crowded_key(uint32_t index)
{
    return index < INDEX_KEYS / 2 ? 3 * index : UINT32_MAX - 3 * (INDEX_KEYS - index);
}

static void any_cover_is_found_in_a_few_reads(void)
{
    check_index(spread_key, INDEX_READS_MOST);
    check_index(crowded_key, 12);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_fixture_holds_two_covers),
        TEST_CASE(a_cover_is_found_by_album_key_in_both_sizes),
        TEST_CASE(an_album_without_art_is_not_found),
        TEST_CASE(a_large_cover_shrinks_the_same_in_parts),
        TEST_CASE(any_cover_is_found_in_a_few_reads),
        TEST_CASE(a_file_with_the_wrong_magic_is_rejected),
        TEST_CASE(a_file_with_other_cover_sizes_is_rejected),
        TEST_CASE(a_truncated_file_is_rejected),
        TEST_CASE(a_failing_read_is_reported),
        TEST_CASE(a_legacy_112_covers_file_stays_readable),
        TEST_CASE(both_large_cover_sizes_read_rows_and_downsample_full),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
