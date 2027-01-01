#include "check.h"
#include "cover_sharpen.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "large_covers.h"
#include "screens/playing_work.h"

enum {
    ALBUM = 0,
    ALBUMS = 4,
    COVER_SLOT_SIDE = COVER_BUILD_SIZE == 240 ? 112 : 111,
    CLOSE = 24
};

static FixtureLibrary fixture;
static CoverCache cache;

static CoverSlot *slot_with_a_large_cover(void)
{
    fake_hal_reset();
    Library *library = fixture_library_open(&fixture);
    large_covers_add(library, ALBUMS);
    cover_cache_open(&cache, library);
    CHECK_EQUAL(COVER_BUILD_SIZE, cache.covers.full_size);
    CHECK_EQUAL(COVER_SLOT_SIDE, cover_slot_side(&cache));
    CHECK(cover_cache_load_half(&cache, 0, ALBUM));
    return &cache.halves[0];
}

static const Color *slot_row(const CoverSlot *slot, int row)
{
    StoredRows *stored = playing_work_stored(&cache, slot->blocks);
    stored->first = COVER_MAX_SIZE;
    stored->side = COVER_SLOT_SIDE;
    stored->last = COVER_SLOT_SIDE;
    stored->packed = slot->packed;
    return cover_sharp_rows(stored, row);
}

static bool close(Color first, Color second)
{
    int red = (first >> 11) - (second >> 11);
    int green = (first >> 5 & 63) - (second >> 5 & 63);
    int blue = (first & 31) - (second & 31);
    return red * red + green * green / 4 + blue * blue <= CLOSE;
}

static int far_pixels(const CoverSlot *slot, int row)
{
    const Color *pixels = slot_row(slot, row);
    int far = 0;
    for (int x = 0; x < COVER_SLOT_SIDE; x++) {
        uint32_t sx = (uint32_t)x * COVER_BUILD_SIZE / COVER_SLOT_SIDE;
        uint32_t sy = (uint32_t)row * COVER_BUILD_SIZE / COVER_SLOT_SIDE;
        bool edge = (sx + sy) % 24 >= 22;
        far += !edge && !close(pixels[x], large_cover_pixel(sx, sy));
    }
    return far;
}

static void a_slot_is_sharpened_a_few_rows_at_a_time_in_place(void)
{
    CoverSlot *slot = slot_with_a_large_cover();
    CHECK_EQUAL(0, slot->packed);
    for (int part = 1; part <= COVER_SLOT_BLOCKS; part++) {
        CHECK(cover_sharpen_slot(&cache, slot));
        CHECK_EQUAL(part, slot->packed);
        CHECK_EQUAL(COVER_LOADED, slot->state);
    }
    CHECK(!cover_sharpen_slot(&cache, slot));
    int far = 0;
    for (int row = 0; row < COVER_SLOT_SIDE; row++) {
        far += far_pixels(slot, row);
    }
    CHECK(far < COVER_SLOT_SIDE * COVER_SLOT_SIDE / 50);
}

static void a_half_sharpened_slot_shows_both_parts_of_its_cover(void)
{
    CoverSlot *slot = slot_with_a_large_cover();
    static Color before[COVER_HALF_PIXELS];
    for (int index = 0; index < COVER_HALF_PIXELS; index++) {
        before[index] = slot->pixels[index];
    }
    for (int part = 0; part < COVER_SLOT_BLOCKS / 2; part++) {
        cover_sharpen_slot(&cache, slot);
    }
    int split = COVER_SLOT_BLOCKS / 2 * IMAGE_BLOCK_SIDE;
    CHECK(far_pixels(slot, split - 1) < COVER_SLOT_SIDE / 10);
    for (int row = split; row < COVER_SLOT_SIDE; row++) {
        const Color *pixels = slot_row(slot, row);
        for (int x = 0; x < COVER_SLOT_SIDE; x++) {
            CHECK_EQUAL(before[row / 2 * COVER_HALF_SIZE + x / 2], pixels[x]);
        }
    }
}

static void a_sharpened_slot_gives_the_same_room_colors(void)
{
    CoverSlot *slot = slot_with_a_large_cover();
    static Color before[PLAYING_STORED_PIXELS];
    Image sample = cover_slot_sample(&cache, slot);
    int count = sample.width * sample.height;
    for (int index = 0; index < count; index++) {
        before[index] = sample.pixels[index];
    }
    while (cover_sharpen_slot(&cache, slot)) {
    }
    sample = cover_slot_sample(&cache, slot);
    int far = 0;
    for (int index = 0; index < count; index++) {
        far += !close(before[index], sample.pixels[index]);
    }
    CHECK(far < count / 10);
}

static void a_slot_that_cannot_be_read_becomes_a_placeholder(void)
{
    CoverSlot *slot = slot_with_a_large_cover();
    CHECK(cover_sharpen_slot(&cache, slot));
    fake_hal_fail_file_reads(COVER_CACHE_PATH);
    CHECK(cover_sharpen_slot(&cache, slot));
    CHECK(slot->state != COVER_LOADED);
    CHECK(!cover_sharpen_slot(&cache, slot));
}

static void covers_from_an_older_file_keep_their_small_picture(void)
{
    fake_hal_reset();
    Library *library = fixture_library_open(&fixture);
    older_covers_add(library, ALBUMS);
    cover_cache_open(&cache, library);
    CHECK_EQUAL(COVER_FULL_SIZE, cache.covers.full_size);
    CHECK(cover_cache_load_half(&cache, 0, ALBUM));
    CHECK(!cover_sharpen_slot(&cache, &cache.halves[0]));
    CHECK(cover_sharpen_target(&cache, ALBUM));
    Image image;
    CHECK_EQUAL(COVER_LOADED, cover_cache_full(&cache, ALBUM, &image));
    CHECK(!cover_target_stored(&cache, ALBUM));
}

static void the_target_is_found_once_and_read_straight_from_the_card(void)
{
    slot_with_a_large_cover();
    CHECK(!cover_target_stored(&cache, ALBUM));
    CHECK(cover_sharpen_target(&cache, ALBUM));
    CHECK(cover_target_stored(&cache, ALBUM));
    CHECK(!cover_sharpen_target(&cache, ALBUM));
    StoredRows *stored = playing_work_stored(&cache, NULL);
    stored->side = COVER_BUILD_SIZE;
    stored->last = COVER_BUILD_SIZE;
    for (uint32_t row = 0; row < COVER_BUILD_SIZE; row += 17) {
        const Color *pixels = cover_sharp_rows(stored, (int)row);
        for (uint32_t x = 0; x < COVER_BUILD_SIZE; x++) {
            CHECK_EQUAL(large_cover_pixel(x, row), pixels[x]);
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_slot_is_sharpened_a_few_rows_at_a_time_in_place),
        TEST_CASE(a_half_sharpened_slot_shows_both_parts_of_its_cover),
        TEST_CASE(a_sharpened_slot_gives_the_same_room_colors),
        TEST_CASE(a_slot_that_cannot_be_read_becomes_a_placeholder),
        TEST_CASE(covers_from_an_older_file_keep_their_small_picture),
        TEST_CASE(the_target_is_found_once_and_read_straight_from_the_card),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
