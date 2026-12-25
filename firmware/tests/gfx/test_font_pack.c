#include <stddef.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "core/i18n.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "test_glyph_face.h"
#include "test_pack.h"
#include "tiny_font.h"

enum {
    GLYPHS = 100,
    FIRST_CODEPOINT = 0x2500,
    HAN_CODEPOINT = 0x4E00,
    LARGE_GLYPHS = FONT_PACK_DIRECTORY_ENTRIES * FONT_PACK_ENTRIES_PER_SECTOR + 200,
    PACK_CAPACITY = 200000,
    MEMORY_BYTES = 16384
};

static const TestGlyphFace SMALL_FACE = {GLYPHS, FIRST_CODEPOINT, 2, 0, 0};
static const TestGlyphFace LARGE_FACE = {LARGE_GLYPHS, 0x1000, 1, 0, 0};

typedef struct FakePack {
    uint8_t bytes[PACK_CAPACITY];
    uint32_t size;
    uint32_t reads;
    bool failing;
    bool failing_bitmaps;
} FakePack;

static FakePack pack;
static uint32_t memory[MEMORY_BYTES / 4];

static uint32_t codepoint_of(uint32_t glyph)
{
    return test_glyph_face_codepoint(SMALL_FACE, glyph);
}

static void build_face(TestGlyphFace face)
{
    pack.reads = 0;
    pack.failing = false;
    pack.failing_bitmaps = false;
    pack.size = test_glyph_face_build(pack.bytes, face);
}

static void build_pack(void)
{
    build_face(SMALL_FACE);
}

static bool read_pack(void *context, uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    pack.reads++;
    bool bitmap = offset != 0 && length != FONT_PACK_SECTOR_BYTES;
    if (pack.failing || (pack.failing_bitmaps && bitmap) || face != 0 || offset > pack.size ||
        length > pack.size - offset) {
        memset(buffer, 0xFF, length);
        return false;
    }
    memcpy(buffer, pack.bytes + offset, length);
    return true;
}

static const FontPackReader READER = {read_pack, NULL};
static Font PACKED_FONT;

static void attach(void)
{
    font_pack_detach_extra();
    build_pack();
    font_pack_attach(READER, memory, sizeof memory);
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
}

static void a_packed_glyph_has_its_metrics(void)
{
    attach();
    const Glyph *glyph = font_pack_find(0, codepoint_of(5));
    CHECK(glyph != NULL);
    if (glyph == NULL) {
        return;
    }
    CHECK_EQUAL(codepoint_of(5), glyph->codepoint);
    CHECK_EQUAL(TEST_GLYPH_WIDTH, glyph->width);
    CHECK_EQUAL(TEST_GLYPH_HEIGHT, glyph->height);
    CHECK_EQUAL(TEST_GLYPH_LEFT, glyph->left);
    CHECK_EQUAL(TEST_GLYPH_TOP, glyph->top);
    CHECK_EQUAL(TEST_GLYPH_ADVANCE, glyph->advance);
}

static void a_packed_glyph_brings_its_bitmap(void)
{
    attach();
    const Glyph *glyph = font_pack_find(0, codepoint_of(7));
    const uint8_t *bitmap = glyph != NULL ? font_pack_bitmap(glyph) : NULL;
    CHECK(bitmap != NULL);
    if (bitmap == NULL) {
        return;
    }
    CHECK_EQUAL(7, font_bitmap_level(bitmap, glyph, 0, 0));
    CHECK_EQUAL(15, font_bitmap_level(bitmap, glyph, 1, 0));
    CHECK_EQUAL(0, font_bitmap_level(bitmap, glyph, 2, 1));
}

static void glyphs_in_later_index_sectors_are_found(void)
{
    attach();
    for (uint32_t glyph = 0; glyph < GLYPHS; glyph++) {
        const Glyph *found = font_pack_find(0, codepoint_of(glyph));
        CHECK(found != NULL && found->codepoint == codepoint_of(glyph));
    }
}

static void codepoints_outside_the_pack_are_missing(void)
{
    attach();
    CHECK(font_pack_find(0, codepoint_of(3) + 1) == NULL);
    CHECK(font_pack_find(0, FIRST_CODEPOINT - 1) == NULL);
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1) + 2) == NULL);
    CHECK(font_pack_find(1, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(FONT_PACK_FACES, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(0, 0x1F600) == NULL);
}

static void a_second_lookup_reads_nothing(void)
{
    attach();
    font_pack_find(0, codepoint_of(10));
    font_pack_find(0, codepoint_of(10) + 1);
    uint32_t reads = pack.reads;
    CHECK(font_pack_find(0, codepoint_of(10)) != NULL);
    CHECK(font_pack_find(0, codepoint_of(10) + 1) == NULL);
    CHECK_EQUAL(reads, pack.reads);
}

static void a_repeated_row_can_use_every_cache_slot(void)
{
    build_pack();
    uint32_t count = font_pack_attach(READER, memory, sizeof memory);
    for (uint32_t index = 0; index < count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    uint32_t reads = pack.reads;
    for (uint32_t index = 0; index < count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    CHECK_EQUAL(reads, pack.reads);
}

static void a_recent_glyph_survives_a_full_cache(void)
{
    build_pack();
    uint32_t count = font_pack_attach(READER, memory, sizeof memory);
    for (uint32_t index = 0; index < count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
    CHECK(font_pack_find(0, codepoint_of(count)) != NULL);
    uint32_t reads = pack.reads;
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
    for (uint32_t index = 2; index <= count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    CHECK_EQUAL(reads, pack.reads);
}

static void the_header_is_read_once(void)
{
    attach();
    font_pack_find(0, codepoint_of(1));
    uint32_t reads = pack.reads;
    font_pack_find(0, codepoint_of(FONT_PACK_ENTRIES_PER_SECTOR));
    CHECK_EQUAL(reads + 3, pack.reads);
}

static void letters_from_one_index_sector_read_only_their_bitmaps(void)
{
    attach();
    font_pack_find(0, codepoint_of(1));
    uint32_t reads = pack.reads;
    for (uint32_t index = 2; index < FONT_PACK_ENTRIES_PER_SECTOR; index++) {
        const Glyph *glyph = font_pack_find(0, codepoint_of(index));
        CHECK(glyph != NULL && glyph->codepoint == codepoint_of(index));
        CHECK_EQUAL(++reads, pack.reads);
    }
    CHECK(font_pack_find(0, codepoint_of(5) + 1) == NULL);
    CHECK_EQUAL(reads, pack.reads);
}

static bool read_any_face(void *context, uint32_t face, uint32_t offset, void *buffer,
                          uint32_t length)
{
    (void)face;
    return read_pack(context, 0, offset, buffer, length);
}

static void an_index_sector_serves_only_its_own_face(void)
{
    build_pack();
    font_pack_attach((FontPackReader){read_any_face, NULL}, memory, sizeof memory);
    CHECK(font_pack_find(0, codepoint_of(1)) != NULL);
    uint32_t reads = pack.reads;
    CHECK(font_pack_find(1, codepoint_of(1)) != NULL);
    CHECK_EQUAL(reads + 4, pack.reads);
    CHECK(font_pack_find(0, codepoint_of(2)) != NULL);
    CHECK_EQUAL(reads + 7, pack.reads);
}

static void a_failed_index_read_forgets_the_sector_it_replaced(void)
{
    attach();
    CHECK(font_pack_find(0, codepoint_of(1)) != NULL);
    pack.failing = true;
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1)) == NULL);
    pack.failing = false;
    const Glyph *glyph = font_pack_find(0, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == codepoint_of(2));
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1)) != NULL);
}

static void a_codepoint_outside_the_face_reads_nothing(void)
{
    attach();
    font_pack_find(0, codepoint_of(1));
    uint32_t reads = pack.reads;
    CHECK(font_pack_find(0, FIRST_CODEPOINT - 1) == NULL);
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1) + 1) == NULL);
    CHECK(font_pack_find(0, 'A') == NULL);
    CHECK_EQUAL(reads, pack.reads);
}

static void glyphs_on_both_sides_of_a_directory_sector_are_found(void)
{
    build_face(LARGE_FACE);
    font_pack_attach(READER, memory, sizeof memory);
    CHECK_EQUAL(2, test_glyph_face_roots(LARGE_FACE));
    uint32_t boundary = FONT_PACK_DIRECTORY_ENTRIES * FONT_PACK_ENTRIES_PER_SECTOR;
    uint32_t glyphs[] = {0,
                         1,
                         boundary - 43,
                         boundary - 1,
                         boundary,
                         boundary + 41,
                         boundary + 42,
                         LARGE_GLYPHS - 1};
    for (uint32_t index = 0; index < sizeof glyphs / sizeof glyphs[0]; index++) {
        uint32_t codepoint = test_glyph_face_codepoint(LARGE_FACE, glyphs[index]);
        const Glyph *glyph = font_pack_find(0, codepoint);
        CHECK(glyph != NULL && glyph->codepoint == codepoint);
        const uint8_t *bitmap = glyph != NULL ? font_pack_bitmap(glyph) : NULL;
        CHECK(bitmap != NULL && font_bitmap_level(bitmap, glyph, 0, 0) == glyphs[index] % 16);
    }
    CHECK(font_pack_find(0, test_glyph_face_codepoint(LARGE_FACE, LARGE_GLYPHS)) == NULL);
}

static void a_face_holds_more_than_sixteen_index_sectors(void)
{
    TestGlyphFace face = {FONT_PACK_ENTRIES_PER_SECTOR * 40, 0x3000, 1, 0, 0};
    build_face(face);
    font_pack_attach(READER, memory, sizeof memory);
    for (uint32_t glyph = 0; glyph < face.count; glyph += 37) {
        uint32_t codepoint = test_glyph_face_codepoint(face, glyph);
        const Glyph *found = font_pack_find(0, codepoint);
        CHECK(found != NULL && found->codepoint == codepoint);
    }
}

static void forgetting_reads_the_pack_again(void)
{
    attach();
    font_pack_find(0, codepoint_of(4));
    uint32_t reads = pack.reads;
    font_pack_forget();
    CHECK(font_pack_find(0, codepoint_of(4)) != NULL);
    CHECK(pack.reads > reads);
}

static void a_pack_without_its_magic_is_ignored(void)
{
    attach();
    pack.bytes[0] = 'X';
    test_glyph_face_seal_header(pack.bytes);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void a_pack_of_another_version_is_ignored(void)
{
    attach();
    pack.bytes[4] = FONT_PACK_VERSION + 1;
    test_glyph_face_seal_header(pack.bytes);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void a_damaged_header_is_refused(void)
{
    attach();
    pack.bytes[8] ^= 1;
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(50)) == NULL);
}

static void a_header_whose_glyph_count_disagrees_with_its_directory_is_refused(void)
{
    static const uint32_t counts[] = {0, 11000, FONT_PACK_MAX_GLYPHS + 1};
    for (uint32_t index = 0; index < sizeof counts / sizeof counts[0]; index++) {
        attach();
        bytes_put_le32(pack.bytes + 8, counts[index]);
        test_glyph_face_seal_header(pack.bytes);
        CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    }
}

static void a_header_that_puts_its_data_past_its_end_is_refused(void)
{
    attach();
    bytes_put_le32(pack.bytes + 12, test_glyph_face_data_offset(SMALL_FACE) - 1);
    test_glyph_face_seal_header(pack.bytes);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void a_damaged_directory_sector_finds_nothing_it_points_to(void)
{
    attach();
    pack.bytes[FONT_PACK_SECTOR_BYTES + 3] ^= 1;
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1)) == NULL);
}

static void a_damaged_index_sector_loses_only_its_own_glyphs(void)
{
    attach();
    uint32_t second = 1 + test_glyph_face_roots(SMALL_FACE) + 1;
    pack.bytes[second * FONT_PACK_SECTOR_BYTES + 5] ^= 1;
    CHECK(font_pack_find(0, codepoint_of(FONT_PACK_ENTRIES_PER_SECTOR)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(FONT_PACK_ENTRIES_PER_SECTOR + 1)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
    CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1)) != NULL);
}

static void a_sector_from_another_face_is_refused(void)
{
    static uint8_t other[PACK_CAPACITY];
    TestGlyphFace face = SMALL_FACE;
    face.first = FIRST_CODEPOINT + 1;
    test_glyph_face_build(other, face);
    attach();
    uint32_t index = (1 + test_glyph_face_roots(SMALL_FACE)) * FONT_PACK_SECTOR_BYTES;
    memcpy(pack.bytes + index, other + index, FONT_PACK_SECTOR_BYTES);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(0) + 1) == NULL);
}

static void a_bitmap_outside_the_data_is_refused(void)
{
    static const uint32_t offsets[] = {0, 2 * FONT_PACK_SECTOR_BYTES, 0xFFFFFFFFu};
    for (uint32_t index = 0; index < sizeof offsets / sizeof offsets[0]; index++) {
        attach();
        uint32_t sector = 1 + test_glyph_face_roots(SMALL_FACE);
        uint8_t *entry = pack.bytes + sector * FONT_PACK_SECTOR_BYTES;
        bytes_put_le32(entry + 8, offsets[index]);
        test_glyph_face_seal_sector(pack.bytes, sector);
        CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
        CHECK(font_pack_find(0, codepoint_of(1)) != NULL);
    }
}

static void a_bitmap_running_past_the_end_is_refused(void)
{
    attach();
    uint32_t sector = 1 + test_glyph_face_roots(SMALL_FACE);
    uint8_t *entry = pack.bytes + sector * FONT_PACK_SECTOR_BYTES;
    bytes_put_le32(entry + 8, test_glyph_face_size(SMALL_FACE) - 1);
    test_glyph_face_seal_sector(pack.bytes, sector);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void a_truncated_face_finds_only_what_it_still_holds(void)
{
    uint32_t data = test_glyph_face_data_offset(SMALL_FACE);
    uint32_t ends[] = {FONT_PACK_HEADER_BYTES - 1, FONT_PACK_SECTOR_BYTES,
                       2 * FONT_PACK_SECTOR_BYTES + 100, data, data + 10 * TEST_GLYPH_BYTES};
    for (uint32_t index = 0; index < sizeof ends / sizeof ends[0]; index++) {
        attach();
        pack.size = ends[index];
        CHECK(font_pack_find(0, codepoint_of(GLYPHS - 1)) == NULL);
        CHECK((font_pack_find(0, codepoint_of(9)) != NULL) == (index == 4));
    }
}

static void a_failed_read_finds_nothing(void)
{
    attach();
    pack.failing = true;
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void a_glyph_whose_bitmap_could_not_be_read_comes_back_later(void)
{
    attach();
    CHECK(font_pack_find(0, codepoint_of(1)) != NULL);
    pack.failing_bitmaps = true;
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    pack.failing_bitmaps = false;
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
    CHECK(font_pack_find(0, codepoint_of(1)) != NULL);
}

static void failed_bitmaps_in_a_full_cache_leave_the_other_glyphs(void)
{
    build_pack();
    uint32_t count = font_pack_attach(READER, memory, sizeof memory / 2);
    for (uint32_t index = 0; index < count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    pack.failing_bitmaps = true;
    for (uint32_t round = 0; round < 3 * count; round++) {
        CHECK(font_pack_find(0, codepoint_of(count + round % 5)) == NULL);
    }
    uint32_t reads = pack.reads;
    for (uint32_t index = 1; index < count; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    CHECK_EQUAL(reads, pack.reads);
    pack.failing_bitmaps = false;
    for (uint32_t index = 0; index < 2 * count; index++) {
        const Glyph *found = font_pack_find(0, codepoint_of(index));
        CHECK(found != NULL && found->codepoint == codepoint_of(index));
    }
}

static void a_face_whose_header_could_not_be_read_opens_later(void)
{
    attach();
    pack.failing = true;
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
    pack.failing = false;
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
}

static void a_face_that_is_never_readable_stops_being_read(void)
{
    attach();
    pack.failing = true;
    for (uint32_t lookup = 0; lookup < 100; lookup++) {
        CHECK(font_pack_find(0, codepoint_of(lookup)) == NULL);
    }
    CHECK(pack.reads <= 16);
    font_pack_forget();
    pack.failing = false;
    CHECK(font_pack_find(0, codepoint_of(0)) != NULL);
}

static void too_little_memory_keeps_packs_off(void)
{
    build_pack();
    CHECK_EQUAL(0, font_pack_attach(READER, memory, 64));
    CHECK(font_pack_find(0, codepoint_of(0)) == NULL);
}

static void the_debug_glyph_arena_keeps_a_whole_screen_warm(void)
{
    enum {
        SCREEN_GLYPHS = 45,
        DEBUG_ARENA_BYTES = 0x6800 - 5564 - 512 - FONT_PACK_IMAGE_FACES * 8
    };
    static uint32_t board_memory[DEBUG_ARENA_BYTES / 4];
    build_pack();
    CHECK_EQUAL(100, font_pack_attach(READER, board_memory, sizeof board_memory));
    for (uint32_t index = 0; index < SCREEN_GLYPHS; index++) {
        CHECK(font_pack_find(0, codepoint_of(index)) != NULL);
    }
    uint32_t reads = pack.reads;
    for (uint32_t lookup = 0; lookup < 4 * SCREEN_GLYPHS; lookup++) {
        uint32_t codepoint = codepoint_of(lookup % SCREEN_GLYPHS);
        const Glyph *glyph = font_pack_find(0, codepoint);
        CHECK(glyph != NULL && glyph->codepoint == codepoint);
    }
    CHECK_EQUAL(reads, pack.reads);
}

static FakePack large_pack;

static bool read_small_or_large(void *context, uint32_t face, uint32_t offset, void *buffer,
                                uint32_t length)
{
    if (face == 0) {
        return read_pack(context, face, offset, buffer, length);
    }
    pack.reads++;
    if (face != 1 || offset > large_pack.size || length > large_pack.size - offset ||
        (pack.failing_bitmaps && length != FONT_PACK_SECTOR_BYTES)) {
        memset(buffer, 0xFF, length);
        return false;
    }
    memcpy(buffer, large_pack.bytes + offset, length);
    return true;
}

static void fill_bitmaps(FakePack *filled, TestGlyphFace face)
{
    uint32_t bytes = test_glyph_face_glyph_bytes(face);
    for (uint32_t glyph = 0; glyph < face.count; glyph++) {
        memset(filled->bytes + test_glyph_face_data_offset(face) + glyph * bytes,
               (int)(glyph % 16 * 17), bytes);
    }
}

static uint32_t attach_small_and_large(void *room, size_t bytes)
{
    TestGlyphFace large = {GLYPHS, FIRST_CODEPOINT, 2, 32, 22};
    build_pack();
    large_pack.size = test_glyph_face_build(large_pack.bytes, large);
    fill_bitmaps(&pack, SMALL_FACE);
    fill_bitmaps(&large_pack, large);
    return font_pack_attach((FontPackReader){read_small_or_large, NULL}, room, bytes);
}

static bool glyph_is_whole(uint32_t face, uint32_t index)
{
    const Glyph *glyph = font_pack_find(face, codepoint_of(index));
    if (glyph == NULL || glyph->codepoint != codepoint_of(index) ||
        glyph->width != (face == 0 ? TEST_GLYPH_WIDTH : 32)) {
        return false;
    }
    const uint8_t *bitmap = font_pack_bitmap(glyph);
    for (int y = 0; y < glyph->height; y++) {
        for (int x = 0; x < glyph->width; x++) {
            if (font_bitmap_level(bitmap, glyph, x, y) != index % 16) {
                return false;
            }
        }
    }
    return true;
}

static void half_as_many_of_the_largest_letters_stay_warm(void)
{
    uint32_t count = attach_small_and_large(memory, sizeof memory);
    for (uint32_t index = 0; index < count / 2; index++) {
        CHECK(glyph_is_whole(1, index));
    }
    uint32_t reads = pack.reads;
    for (uint32_t index = 0; index < count / 2; index++) {
        CHECK(glyph_is_whole(1, index));
    }
    CHECK_EQUAL(reads, pack.reads);
}

static void small_and_large_letters_share_the_cache_without_damage(void)
{
    attach_small_and_large(memory, sizeof memory / 2);
    uint32_t random = 1;
    for (uint32_t round = 0; round < 20000; round++) {
        random = random * 1664525u + 1013904223u;
        uint32_t index = (random >> 16) % GLYPHS;
        uint32_t face = random >> 31;
        pack.failing_bitmaps = (random >> 24 & 7) == 0;
        CHECK(glyph_is_whole(face, index) || pack.failing_bitmaps);
        pack.failing_bitmaps = false;
        CHECK(glyph_is_whole(face, index));
    }
}

/* One small letter among large ones shifts where the free slots run out. */
static void a_slot_taken_by_a_large_letter_never_counts_as_free(void)
{
    uint32_t pairs = attach_small_and_large(memory, sizeof memory / 2) / 2;
    for (uint32_t before = 0; before <= pairs; before++) {
        font_pack_forget();
        for (uint32_t large = 0; large < before; large++) {
            CHECK(glyph_is_whole(1, large));
        }
        CHECK(glyph_is_whole(0, 0));
        for (uint32_t large = before; large < before + pairs; large++) {
            CHECK(glyph_is_whole(1, large));
        }
        CHECK(glyph_is_whole(0, 1));
        CHECK(glyph_is_whole(1, before + pairs - 1));
    }
}

static void the_release_glyph_arena_keeps_room_beside_the_built_in_table(void)
{
    static uint32_t board_memory[(0x6800 - 1080 - 512 - FONT_PACK_IMAGE_FACES * 8) / 4];
    build_pack();
    CHECK_EQUAL(122, font_pack_attach(READER, board_memory, sizeof board_memory));
}

static void the_compact_glyph_arena_caches_all_but_two_of_the_slots(void)
{
    static uint32_t board_memory[(0x9000 - 1024) / 4];
    build_pack();
    CHECK_EQUAL(128, font_pack_attach(READER, board_memory, sizeof board_memory));
    CHECK_EQUAL(126, font_pack_attach(READER, board_memory, 0x6800 - 1024));
}

static void a_font_falls_back_to_its_pack(void)
{
    attach();
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == codepoint_of(2));
    if (glyph != NULL) {
        CHECK_EQUAL(2, font_glyph_level(&PACKED_FONT, glyph, 0, 0));
    }
    const Glyph *letter = font_find_glyph(&PACKED_FONT, 'A');
    CHECK(letter != NULL && letter->codepoint == 'A');
    if (letter != NULL) {
        CHECK_EQUAL(15, font_glyph_level(&PACKED_FONT, letter, 0, 0));
    }
}

static void a_character_in_neither_falls_back_to_the_question_mark(void)
{
    attach();
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2) + 1);
    CHECK(glyph != NULL && glyph->codepoint == FONT_FALLBACK_CODEPOINT);
}

static void without_packs_a_font_uses_the_question_mark(void)
{
    attach();
    font_pack_detach();
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == FONT_FALLBACK_CODEPOINT);
}

static void a_font_reads_the_face_it_names(void)
{
    attach();
    PACKED_FONT.pack_face = 2;
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == FONT_FALLBACK_CODEPOINT);
}

static void a_font_without_a_pack_face_ignores_packs(void)
{
    attach();
    const Glyph *glyph = font_find_glyph(&TINY_FONT, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == FONT_FALLBACK_CODEPOINT);
}

static bool read_cjk_fallback(void *context, uint32_t face, uint32_t offset, void *buffer,
                              uint32_t length)
{
    return face == 7 && read_pack(context, 0, offset, buffer, length);
}

static void a_missing_glyph_is_read_from_the_cjk_fallback_face(void)
{
    build_pack();
    font_pack_attach((FontPackReader){read_cjk_fallback, NULL}, memory, sizeof memory);
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2));
    CHECK(glyph != NULL && glyph->codepoint == codepoint_of(2));
}

static uint32_t text_face_reads;

static bool read_wide_text_face(void *context, uint32_t face, uint32_t offset, void *buffer,
                                uint32_t length)
{
    text_face_reads += face == 0;
    return (face == 0 || face == 7) && read_pack(context, 0, offset, buffer, length);
}

static void a_fallback_only_character_never_searches_the_text_face(void)
{
    build_face((TestGlyphFace){GLYPHS, HAN_CODEPOINT, 2, 0, 0});
    font_pack_detach_extra();
    font_pack_attach((FontPackReader){read_wide_text_face, NULL}, memory, sizeof memory);
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    text_face_reads = 0;
    const Glyph *glyph = font_find_glyph(&PACKED_FONT, HAN_CODEPOINT + 4);
    CHECK(glyph != NULL && glyph == font_pack_find(7, HAN_CODEPOINT + 4));
    CHECK_EQUAL(0, text_face_reads);
}

static uint32_t shared_face_reads;

static bool read_text_and_shared_faces(void *context, uint32_t face, uint32_t offset, void *buffer,
                                       uint32_t length)
{
    shared_face_reads += face >= 7;
    return read_pack(context, 0, offset, buffer, length);
}

/* The Chinese, Japanese and symbol faces are shared by all text faces. */
static bool searches_the_shared_faces(uint32_t codepoint)
{
    font_pack_detach_extra();
    build_pack();
    font_pack_attach((FontPackReader){read_text_and_shared_faces, NULL}, memory, sizeof memory);
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    shared_face_reads = 0;
    (void)font_find_glyph(&PACKED_FONT, codepoint);
    return shared_face_reads > 0;
}

static void letters_only_the_music_fonts_have_never_search_the_shared_faces(void)
{
    static const uint32_t absent[] = {0x0530, 0x05D0, 0x0E01, 0x1EBF, 0x1FFF, 0xA000, 0xAC00,
                                      0xDFFF, 0xF000, 0xFB50, 0xFDFF, 0xFE10, 0xFE8F, 0xFEFE};
    static const uint32_t possible[] = {0x052F, 0x2000, 0x3000, 0x4E00, 0x9FFF, 0xE000,
                                        0xEFFF, 0xFE00, 0xFE0F, 0xFEFF, 0xFF01};
    for (uint32_t index = 0; index < sizeof absent / sizeof absent[0]; index++) {
        CHECK(!searches_the_shared_faces(absent[index]));
    }
    for (uint32_t index = 0; index < sizeof possible / sizeof possible[0]; index++) {
        CHECK(searches_the_shared_faces(possible[index]));
    }
}

static uint32_t first_fallback_face;

static bool read_either_cjk_fallback(void *context, uint32_t face, uint32_t offset, void *buffer,
                                     uint32_t length)
{
    if (face >= 7 && first_fallback_face == UINT32_MAX) {
        first_fallback_face = face;
    }
    return (face == 7 || face == 14) && read_pack(context, 0, offset, buffer, length);
}

static void japanese_language_codes_try_the_japanese_face_before_chinese(void)
{
    static const struct {
        const char *code;
        uint32_t face;
    } cases[] = {{"en", 7}, {"jx", 7}, {"jax", 7}, {"ja", 14}, {"ja-JP", 14}};
    static uint8_t language[TEST_PACK_CAPACITY];
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        uint32_t size =
            test_pack_build(language, (TestPackLanguage){cases[index].code, "Test language", NULL});
        CHECK(i18n_attach(language, size));
        build_pack();
        font_pack_attach((FontPackReader){read_either_cjk_fallback, NULL}, memory, sizeof memory);
        PACKED_FONT = TINY_FONT;
        PACKED_FONT.pack_face = 1;
        first_fallback_face = UINT32_MAX;
        const Glyph *glyph = font_find_glyph(&PACKED_FONT, codepoint_of(2));
        CHECK(glyph != NULL && glyph->codepoint == codepoint_of(2));
        CHECK_EQUAL(cases[index].face, first_fallback_face);
    }
    i18n_detach();
}

enum {
    EXTRA_CAPACITY = 64 * 1024,
    EXTRA_FACE = FONT_PACK_IMAGE_FACES,
    HANGUL = 0xAC00,
    BASE_FIRST = 0x100,
    HELD_ENTRY_BYTES = 20,
    PINNED = 30
};

typedef struct FakeFile {
    uint8_t bytes[EXTRA_CAPACITY];
    uint32_t size;
    uint32_t reads;
    bool failing;
} FakeFile;

static FakeFile extra_file;
static FakeFile base_file;
static const char *const LANGUAGES[] = {"ko", "zh-TW"};
static const TestGlyphFace BASE_FACE = {20, BASE_FIRST, 1, 0, 0};

static bool read_file(FakeFile *file, uint32_t offset, void *buffer, uint32_t length)
{
    file->reads++;
    if (file->failing || offset > file->size || length > file->size - offset) {
        return false;
    }
    memcpy(buffer, file->bytes + offset, length);
    return true;
}

static bool read_extra_file(void *context, uint32_t face, uint32_t offset, void *buffer,
                            uint32_t length)
{
    (void)context;
    (void)face;
    return read_file(&extra_file, offset, buffer, length);
}

static bool read_image_faces(void *context, uint32_t face, uint32_t offset, void *buffer,
                             uint32_t length)
{
    if (face == 0) {
        return read_file(&base_file, offset, buffer, length);
    }
    return face >= 7 && read_pack(context, 0, offset, buffer, length);
}

static const FontPackReader EXTRA_READER = {read_extra_file, NULL};

static TestExtraFont extra_font(void)
{
    TestExtraFont font = {.languages = LANGUAGES, .language_count = 2};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){300, HANGUL, 1, 0, 0};
    }
    font.faces[1] = (TestGlyphFace){0, 0, 0, 0, 0};
    font.faces[2] = (TestGlyphFace){50, FIRST_CODEPOINT, 2, 0, 0};
    return font;
}

static void build_extra(const TestExtraFont *font)
{
    extra_file.reads = 0;
    extra_file.failing = false;
    extra_file.size = test_extra_font_build(extra_file.bytes, EXTRA_CAPACITY, font);
}

static bool attach_both(void)
{
    build_pack();
    base_file.reads = 0;
    base_file.failing = false;
    base_file.size = test_glyph_face_build(base_file.bytes, BASE_FACE);
    font_pack_attach((FontPackReader){read_image_faces, NULL}, memory, sizeof memory);
    TestExtraFont font = extra_font();
    build_extra(&font);
    return font_pack_attach_extra(EXTRA_READER, extra_file.size);
}

enum {
    MARQUEE_GLYPHS = 40,
    MARQUEE_WIDTH = 80,
    MARQUEE_STRIP = 6
};

static void cjk_marquee_text(char *text)
{
    for (uint32_t index = 0; index < MARQUEE_GLYPHS; index++) {
        uint32_t codepoint = codepoint_of(index + 1);
        *text++ = (char)(0xE0 | codepoint >> 12);
        *text++ = (char)(0x80 | (codepoint >> 6 & 0x3F));
        *text++ = (char)(0x80 | (codepoint & 0x3F));
    }
    *text = '\0';
}

static void draw_cjk_marquee_frame(const char *text, int offset)
{
    Color pixels[MARQUEE_WIDTH * MARQUEE_STRIP] = {0};
    TextStyle style = {&PACKED_FONT, 0xFFFF, false};
    for (int y = 0; y < 2 * MARQUEE_STRIP; y += MARQUEE_STRIP) {
        Canvas strip = canvas_make(pixels, (Rect){0, y, MARQUEE_WIDTH, MARQUEE_STRIP});
        int width = text_width(style.font, text);
        CHECK_EQUAL(MARQUEE_GLYPHS * TEST_GLYPH_ADVANCE, width);
        CHECK_EQUAL(width - offset, text_draw(&strip, style, (Point){-offset, 3}, text));
        text_draw(&strip, style, (Point){width + 8 - offset, 3}, text);
    }
}

static void attach_sparse_extra_face(void)
{
    static uint32_t board_memory[(0x6800 - 512 - FONT_PACK_IMAGE_FACES * 8) / 4];
    CHECK(attach_both());
    CHECK_EQUAL(128, font_pack_attach((FontPackReader){read_image_faces, NULL}, board_memory,
                                      sizeof board_memory));
    TestExtraFont font = extra_font();
    font.faces[0] = (TestGlyphFace){GLYPHS, FIRST_CODEPOINT + 1, 2, 0, 0};
    build_extra(&font);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
}

static void a_cjk_marquee_keeps_glyphs_and_failed_face_lookups_warm(void)
{
    attach_sparse_extra_face();
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    char text[3 * MARQUEE_GLYPHS + 1];
    cjk_marquee_text(text);
    draw_cjk_marquee_frame(text, 0);
    uint32_t image_reads = pack.reads;
    uint32_t extra_reads = extra_file.reads;
    CHECK_EQUAL(1 + 3 * MARQUEE_GLYPHS, image_reads);
    CHECK_EQUAL(2 + 2 * MARQUEE_GLYPHS, extra_reads);
    for (int offset = 6; offset <= 24; offset += 6) {
        draw_cjk_marquee_frame(text, offset);
    }
    CHECK_EQUAL(image_reads, pack.reads);
    CHECK_EQUAL(extra_reads, extra_file.reads);
}

static void extra_faces_come_from_the_container(void)
{
    CHECK(attach_both());
    CHECK(font_pack_extra_attached());
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        const Glyph *glyph = font_pack_find(EXTRA_FACE + face, HANGUL + 5);
        CHECK((glyph != NULL && glyph->codepoint == HANGUL + 5) == (face != 1 && face != 2));
    }
    const Glyph *glyph = font_pack_find(EXTRA_FACE, HANGUL + 7);
    const uint8_t *bitmap = glyph != NULL ? font_pack_bitmap(glyph) : NULL;
    CHECK(bitmap != NULL && font_bitmap_level(bitmap, glyph, 0, 0) == 7);
    CHECK(glyph != NULL && glyph->advance == TEST_GLYPH_ADVANCE);
}

static void the_container_lists_its_languages(void)
{
    CHECK(attach_both());
    const char *first = font_pack_extra_language(0);
    const char *second = font_pack_extra_language(1);
    CHECK(first != NULL && strcmp(first, "ko") == 0);
    CHECK(second != NULL && strcmp(second, "zh-TW") == 0);
    CHECK(font_pack_extra_language(2) == NULL);
    font_pack_detach_extra();
    CHECK(!font_pack_extra_attached());
    CHECK(font_pack_extra_language(0) == NULL);
}

static bool attach_damaged(uint32_t offset, uint8_t value, bool seal)
{
    attach_both();
    font_pack_detach_extra();
    extra_file.bytes[offset] = value;
    if (seal) {
        test_extra_font_seal(extra_file.bytes);
    }
    return font_pack_attach_extra(EXTRA_READER, extra_file.size);
}

static void a_damaged_container_is_refused(void)
{
    CHECK(!attach_damaged(0, 'X', true));
    CHECK(!attach_damaged(4, FONT_PACK_VERSION + 1, true));
    CHECK(!attach_damaged(5, FONT_PACK_EXTRA_FACES + 1, true));
    CHECK(!attach_damaged(6, FONT_PACK_EXTRA_LANGUAGES + 1, true));
    CHECK(!attach_damaged(9, 0x7F, true));
    CHECK(!attach_damaged(100, 1, false));
    CHECK(!attach_damaged(FONT_PACK_EXTRA_TABLE, 1, true));
    CHECK(!attach_damaged(FONT_PACK_EXTRA_TABLE + 7, 1, true));
    CHECK(!attach_damaged(FONT_PACK_EXTRA_TABLE + 3, 0x7F, true));
    CHECK(!font_pack_extra_attached());
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) == NULL);
    CHECK(attach_damaged(FONT_PACK_EXTRA_CODES + 2, 'x', true));
}

static void a_truncated_or_grown_container_is_refused(void)
{
    attach_both();
    font_pack_detach_extra();
    CHECK(!font_pack_attach_extra(EXTRA_READER, extra_file.size - 1));
    CHECK(!font_pack_attach_extra(EXTRA_READER, extra_file.size + FONT_PACK_SECTOR_BYTES));
    uint32_t size = extra_file.size;
    extra_file.size = 100;
    CHECK(!font_pack_attach_extra(EXTRA_READER, size));
    CHECK(!font_pack_extra_attached());
}

static void an_extra_face_reads_nothing_past_its_row(void)
{
    attach_both();
    font_pack_detach_extra();
    TestGlyphFace face = {300, HANGUL, 1, 0, 0};
    bytes_put_le32(extra_file.bytes + FONT_PACK_EXTRA_TABLE + 4,
                   test_glyph_face_data_offset(face) + 10 * TEST_GLYPH_BYTES);
    test_extra_font_seal(extra_file.bytes);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 9) != NULL);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 10) == NULL);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 299) == NULL);
}

static void the_base_face_comes_before_extra_and_extra_before_the_language_faces(void)
{
    attach_both();
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    const Glyph *base = font_find_glyph(&PACKED_FONT, BASE_FIRST + 3);
    CHECK(base != NULL && base == font_pack_find(0, BASE_FIRST + 3));
    const Glyph *hangul = font_find_glyph(&PACKED_FONT, HANGUL + 3);
    CHECK(hangul != NULL && hangul == font_pack_find(EXTRA_FACE, HANGUL + 3));
    const Glyph *han = font_find_glyph(&PACKED_FONT, codepoint_of(60));
    CHECK(han != NULL && han == font_pack_find(7, codepoint_of(60)));
    PACKED_FONT.pack_face = 3;
    han = font_find_glyph(&PACKED_FONT, codepoint_of(10));
    CHECK(han != NULL && han == font_pack_find(EXTRA_FACE + 2, codepoint_of(10)));
}

static void a_damaged_extra_sector_falls_back_to_the_language_face(void)
{
    attach_both();
    uint32_t face = test_extra_font_face_offset(extra_file.bytes, 2);
    extra_file.bytes[face + 2 * FONT_PACK_SECTOR_BYTES + 4] ^= 1;
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 3;
    const Glyph *han = font_find_glyph(&PACKED_FONT, codepoint_of(10));
    CHECK(han != NULL && han->codepoint == codepoint_of(10));
    CHECK(han != NULL && han == font_pack_find(9, codepoint_of(10)));
}

static void detaching_extra_keeps_the_image_faces(void)
{
    attach_both();
    font_pack_detach_extra();
    CHECK(font_pack_find(0, BASE_FIRST + 1) != NULL);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 1) == NULL);
}

static void a_replaced_file_is_read_afresh(void)
{
    attach_both();
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 1) != NULL);
    TestExtraFont font = extra_font();
    font.faces[0] = (TestGlyphFace){300, HANGUL + 1, 1, 0, 0};
    build_extra(&font);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
    const Glyph *glyph = font_pack_find(EXTRA_FACE, HANGUL + 1);
    const uint8_t *bitmap = glyph != NULL ? font_pack_bitmap(glyph) : NULL;
    CHECK(bitmap != NULL && font_bitmap_level(bitmap, glyph, 0, 0) == 0);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) == NULL);
}

static void attaching_image_memory_again_keeps_the_extra_source(void)
{
    attach_both();
    font_pack_attach((FontPackReader){read_image_faces, NULL}, memory, sizeof memory);
    CHECK(font_pack_extra_attached());
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 2) != NULL);
}

static void a_failed_extra_read_finds_nothing(void)
{
    attach_both();
    extra_file.failing = true;
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) == NULL);
    CHECK(font_pack_find(0, BASE_FIRST) != NULL);
}

static void pin_hangul(uint32_t count)
{
    font_pack_hold(FONT_PACK_HOLD_PIN);
    for (uint32_t glyph = 0; glyph < count; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + glyph) != NULL);
    }
}

static void pinned_glyphs_stay_while_frozen_and_read_nothing(void)
{
    attach_both();
    pin_hangul(PINNED);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    uint32_t reads = extra_file.reads;
    for (uint32_t glyph = PINNED; glyph < 300; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + glyph) == NULL);
        CHECK(font_pack_find(EXTRA_FACE + 3, HANGUL + glyph) == NULL);
    }
    for (uint32_t glyph = 0; glyph < PINNED; glyph++) {
        const Glyph *found = font_pack_find(EXTRA_FACE, HANGUL + glyph);
        const uint8_t *bitmap = found != NULL ? font_pack_bitmap(found) : NULL;
        CHECK(bitmap != NULL && font_bitmap_level(bitmap, found, 0, 0) == glyph % 16);
    }
    CHECK_EQUAL(reads, extra_file.reads);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void frozen_extra_misses_take_no_room(void)
{
    attach_both();
    pin_hangul(PINNED);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    uint32_t held = font_pack_held_bytes();
    CHECK_EQUAL(PINNED * HELD_ENTRY_BYTES, held);
    for (uint32_t glyph = PINNED; glyph < 300; glyph++) {
        font_pack_find(EXTRA_FACE, HANGUL + glyph);
    }
    CHECK_EQUAL(held, font_pack_held_bytes());
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void image_faces_still_load_while_frozen(void)
{
    attach_both();
    pin_hangul(PINNED);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    uint32_t reads = base_file.reads;
    CHECK(font_pack_find(0, BASE_FIRST + 4) != NULL);
    CHECK(base_file.reads > reads);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) != NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void service_text(void)
{
}

static void frozen_serviced_text_reads_no_image_glyphs(void)
{
    attach_both();
    font_pack_hold(FONT_PACK_HOLD_PIN);
    CHECK(font_pack_find(0, BASE_FIRST + 4) != NULL);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    text_set_service(service_text);
    uint32_t reads = base_file.reads;
    CHECK(font_pack_find(0, BASE_FIRST + 4) != NULL);
    CHECK(font_pack_find(0, BASE_FIRST + 5) == NULL);
    CHECK(font_pack_find(1, BASE_FIRST + 5) == NULL);
    CHECK_EQUAL(reads, base_file.reads);
    text_set_service(NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void pinned_misses_leave_all_payload_for_glyphs(void)
{
    attach_both();
    TestExtraFont font = extra_font();
    font.faces[0] = (TestGlyphFace){300, HANGUL, 2, 0, 0};
    build_extra(&font);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
    font_pack_hold(FONT_PACK_HOLD_PIN);
    for (uint32_t glyph = 0; glyph < 299; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + 2 * glyph + 1) == NULL);
    }
    CHECK_EQUAL(0, font_pack_held_bytes());
    for (uint32_t glyph = 0; glyph < 300; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + 2 * glyph) != NULL);
    }
    CHECK_EQUAL(300 * HELD_ENTRY_BYTES, font_pack_held_bytes());
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    uint32_t reads = extra_file.reads;
    for (uint32_t glyph = 0; glyph < 300; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + 2 * glyph) != NULL);
    }
    CHECK_EQUAL(reads, extra_file.reads);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void the_held_region_fills_to_a_known_count(void)
{
    attach_both();
    font_pack_hold(FONT_PACK_HOLD_PIN);
    uint32_t count = 0;
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        for (uint32_t glyph = 0; glyph < 300; glyph++) {
            count += font_pack_find(EXTRA_FACE + face, HANGUL + glyph) != NULL ? 1u : 0u;
        }
    }
    CHECK_EQUAL(count * HELD_ENTRY_BYTES, font_pack_held_bytes());
    CHECK(font_pack_held_bytes() > 32 * 368);
    CHECK(count > 500);
    CHECK(count < 5 * 300);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) != NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void a_small_held_arena_keeps_mixed_bitmap_sizes(void)
{
    attach_both();
    TestExtraFont font = extra_font();
    font.faces[0] = (TestGlyphFace){8, 0x00E0, 1, 8, 10};
    font.faces[1] = (TestGlyphFace){4, 0x0410, 1, 10, 14};
    font.faces[2] = (TestGlyphFace){4, 0x4E00, 1, 18, 18};
    build_extra(&font);
    CHECK(font_pack_attach((FontPackReader){read_image_faces, NULL}, memory, 4096) != 0);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
    font_pack_hold(FONT_PACK_HOLD_PIN);
    for (uint32_t face = 3; face > 0; face--) {
        TestGlyphFace spec = font.faces[face - 1];
        for (uint32_t glyph = 0; glyph < spec.count; glyph++) {
            uint32_t codepoint = test_glyph_face_codepoint(spec, glyph);
            CHECK(font_pack_find(EXTRA_FACE + face - 1, codepoint) != NULL);
        }
    }
    CHECK_EQUAL(4 * 180 + 4 * 88 + 8 * 56, font_pack_held_bytes());
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void releasing_the_hold_reads_again(void)
{
    attach_both();
    pin_hangul(PINNED);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 200) == NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);
    CHECK_EQUAL(0, font_pack_held_bytes());
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 200) != NULL);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 1) != NULL);
}

static void any_extra_face_holds_bitmaps_up_to_the_slot_size(void)
{
    attach_both();
    font_pack_detach_extra();
    TestExtraFont font = extra_font();
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){20, HANGUL, 1, 32, 22};
    }
    font.faces[3] = (TestGlyphFace){20, HANGUL, 1, 27, 27};
    build_extra(&font);
    CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        const Glyph *glyph = font_pack_find(EXTRA_FACE + face, HANGUL + 4);
        CHECK((glyph != NULL) == (face != 3));
        CHECK(glyph == NULL || (glyph->width * glyph->height + 1) / 2 == FONT_PACK_MAX_BITMAP);
        CHECK(glyph == NULL || font_bitmap_level(font_pack_bitmap(glyph), glyph, 0, 0) == 4);
    }
    PACKED_FONT = TINY_FONT;
    PACKED_FONT.pack_face = 1;
    const Glyph *small = font_find_glyph(&PACKED_FONT, HANGUL + 5);
    CHECK(small != NULL && small->codepoint == HANGUL + 5 && small->width == 32);
    font_pack_hold(FONT_PACK_HOLD_PIN);
    const Glyph *held = font_pack_find(EXTRA_FACE, HANGUL + 6);
    CHECK(held != NULL && font_bitmap_level(font_pack_bitmap(held), held, 0, 0) == 6);
    CHECK_EQUAL(16 + FONT_PACK_MAX_BITMAP, font_pack_held_bytes());
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

static void empty_the_last_glyph(uint8_t *bytes, TestGlyphFace face)
{
    uint32_t last = face.count - 1;
    uint32_t roots = test_glyph_face_roots(face);
    uint32_t sector = 1 + roots + last / FONT_PACK_ENTRIES_PER_SECTOR;
    uint8_t *entry = bytes + sector * FONT_PACK_SECTOR_BYTES +
                     (last % FONT_PACK_ENTRIES_PER_SECTOR) * FONT_PACK_ENTRY_BYTES;
    entry[2] = 0;
    entry[3] = 0;
    entry[6] = 13;
    uint32_t size = test_glyph_face_data_offset(face) + last * test_glyph_face_glyph_bytes(face);
    bytes_put_le32(bytes + 12, size);
    test_glyph_face_seal_header(bytes);
    for (uint32_t number = 1; number < 1 + roots + test_glyph_face_index_sectors(face); number++) {
        test_glyph_face_seal_sector(bytes, number);
    }
}

static void check_empty_glyph(uint32_t face, uint32_t codepoint)
{
    const Glyph *glyph = font_pack_find(face, codepoint);
    CHECK(glyph != NULL && glyph->codepoint == codepoint);
    CHECK(glyph != NULL && glyph->width == 0 && glyph->height == 0 && glyph->advance == 13);
    CHECK(glyph == NULL || font_pack_bitmap(glyph) != NULL);
}

static void an_empty_last_or_only_glyph_loads_in_image_and_extra_faces(void)
{
    static const uint32_t counts[] = {1, 2, FONT_PACK_ENTRIES_PER_SECTOR + 1};
    for (uint32_t index = 0; index < sizeof counts / sizeof counts[0]; index++) {
        TestGlyphFace face = {counts[index], 0x3000, 1, 0, 0};
        attach();
        pack.size = test_glyph_face_build(pack.bytes, face);
        empty_the_last_glyph(pack.bytes, face);
        pack.size = bytes_le32(pack.bytes + 12);
        uint32_t last = test_glyph_face_codepoint(face, face.count - 1);
        check_empty_glyph(0, last);
        CHECK(counts[index] == 1 || font_pack_find(0, 0x3000) != NULL);
        attach_both();
        font_pack_detach_extra();
        uint32_t start = test_extra_font_face_offset(extra_file.bytes, 0);
        test_glyph_face_build(extra_file.bytes + start, face);
        empty_the_last_glyph(extra_file.bytes + start, face);
        CHECK(font_pack_attach_extra(EXTRA_READER, extra_file.size));
        check_empty_glyph(EXTRA_FACE, last);
        font_pack_hold(FONT_PACK_HOLD_PIN);
        check_empty_glyph(EXTRA_FACE, last);
        font_pack_hold(FONT_PACK_HOLD_FREEZE);
        check_empty_glyph(EXTRA_FACE, last);
        font_pack_hold(FONT_PACK_HOLD_NONE);
    }
}

static void held_lookups_with_collisions_and_misses_read_nothing(void)
{
    attach_both();
    font_pack_hold(FONT_PACK_HOLD_PIN);
    for (uint32_t glyph = 0; glyph < 260; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + glyph) != NULL);
    }
    for (uint32_t glyph = 0; glyph < 40; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + 1000 + glyph) == NULL);
    }
    uint32_t reads = extra_file.reads;
    for (uint32_t glyph = 0; glyph < 260; glyph++) {
        const Glyph *found = font_pack_find(EXTRA_FACE, HANGUL + glyph);
        const uint8_t *bitmap = found != NULL ? font_pack_bitmap(found) : NULL;
        CHECK(bitmap != NULL && font_bitmap_level(bitmap, found, 0, 0) == glyph % 16);
    }
    for (uint32_t glyph = 0; glyph < 40; glyph++) {
        CHECK(font_pack_find(EXTRA_FACE, HANGUL + 1000 + glyph) == NULL);
    }
    CHECK_EQUAL(reads, extra_file.reads);
    font_pack_hold(FONT_PACK_HOLD_NONE);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_packed_glyph_has_its_metrics),
        TEST_CASE(a_packed_glyph_brings_its_bitmap),
        TEST_CASE(glyphs_in_later_index_sectors_are_found),
        TEST_CASE(codepoints_outside_the_pack_are_missing),
        TEST_CASE(a_second_lookup_reads_nothing),
        TEST_CASE(a_repeated_row_can_use_every_cache_slot),
        TEST_CASE(a_recent_glyph_survives_a_full_cache),
        TEST_CASE(the_header_is_read_once),
        TEST_CASE(letters_from_one_index_sector_read_only_their_bitmaps),
        TEST_CASE(an_index_sector_serves_only_its_own_face),
        TEST_CASE(a_failed_index_read_forgets_the_sector_it_replaced),
        TEST_CASE(a_codepoint_outside_the_face_reads_nothing),
        TEST_CASE(glyphs_on_both_sides_of_a_directory_sector_are_found),
        TEST_CASE(a_face_holds_more_than_sixteen_index_sectors),
        TEST_CASE(forgetting_reads_the_pack_again),
        TEST_CASE(a_pack_without_its_magic_is_ignored),
        TEST_CASE(a_pack_of_another_version_is_ignored),
        TEST_CASE(a_damaged_header_is_refused),
        TEST_CASE(a_header_whose_glyph_count_disagrees_with_its_directory_is_refused),
        TEST_CASE(a_header_that_puts_its_data_past_its_end_is_refused),
        TEST_CASE(a_damaged_directory_sector_finds_nothing_it_points_to),
        TEST_CASE(a_damaged_index_sector_loses_only_its_own_glyphs),
        TEST_CASE(a_sector_from_another_face_is_refused),
        TEST_CASE(a_bitmap_outside_the_data_is_refused),
        TEST_CASE(a_bitmap_running_past_the_end_is_refused),
        TEST_CASE(a_truncated_face_finds_only_what_it_still_holds),
        TEST_CASE(a_failed_read_finds_nothing),
        TEST_CASE(a_glyph_whose_bitmap_could_not_be_read_comes_back_later),
        TEST_CASE(failed_bitmaps_in_a_full_cache_leave_the_other_glyphs),
        TEST_CASE(a_face_whose_header_could_not_be_read_opens_later),
        TEST_CASE(a_face_that_is_never_readable_stops_being_read),
        TEST_CASE(too_little_memory_keeps_packs_off),
        TEST_CASE(the_debug_glyph_arena_keeps_a_whole_screen_warm),
        TEST_CASE(half_as_many_of_the_largest_letters_stay_warm),
        TEST_CASE(small_and_large_letters_share_the_cache_without_damage),
        TEST_CASE(a_slot_taken_by_a_large_letter_never_counts_as_free),
        TEST_CASE(the_release_glyph_arena_keeps_room_beside_the_built_in_table),
        TEST_CASE(the_compact_glyph_arena_caches_all_but_two_of_the_slots),
        TEST_CASE(a_font_falls_back_to_its_pack),
        TEST_CASE(a_character_in_neither_falls_back_to_the_question_mark),
        TEST_CASE(without_packs_a_font_uses_the_question_mark),
        TEST_CASE(a_font_reads_the_face_it_names),
        TEST_CASE(a_font_without_a_pack_face_ignores_packs),
        TEST_CASE(a_missing_glyph_is_read_from_the_cjk_fallback_face),
        TEST_CASE(a_fallback_only_character_never_searches_the_text_face),
        TEST_CASE(letters_only_the_music_fonts_have_never_search_the_shared_faces),
        TEST_CASE(japanese_language_codes_try_the_japanese_face_before_chinese),
        TEST_CASE(a_cjk_marquee_keeps_glyphs_and_failed_face_lookups_warm),
        TEST_CASE(extra_faces_come_from_the_container),
        TEST_CASE(the_container_lists_its_languages),
        TEST_CASE(a_damaged_container_is_refused),
        TEST_CASE(a_truncated_or_grown_container_is_refused),
        TEST_CASE(an_extra_face_reads_nothing_past_its_row),
        TEST_CASE(the_base_face_comes_before_extra_and_extra_before_the_language_faces),
        TEST_CASE(a_damaged_extra_sector_falls_back_to_the_language_face),
        TEST_CASE(detaching_extra_keeps_the_image_faces),
        TEST_CASE(a_replaced_file_is_read_afresh),
        TEST_CASE(attaching_image_memory_again_keeps_the_extra_source),
        TEST_CASE(a_failed_extra_read_finds_nothing),
        TEST_CASE(pinned_glyphs_stay_while_frozen_and_read_nothing),
        TEST_CASE(frozen_extra_misses_take_no_room),
        TEST_CASE(image_faces_still_load_while_frozen),
        TEST_CASE(frozen_serviced_text_reads_no_image_glyphs),
        TEST_CASE(pinned_misses_leave_all_payload_for_glyphs),
        TEST_CASE(the_held_region_fills_to_a_known_count),
        TEST_CASE(a_small_held_arena_keeps_mixed_bitmap_sizes),
        TEST_CASE(releasing_the_hold_reads_again),
        TEST_CASE(any_extra_face_holds_bitmaps_up_to_the_slot_size),
        TEST_CASE(an_empty_last_or_only_glyph_loads_in_image_and_extra_faces),
        TEST_CASE(held_lookups_with_collisions_and_misses_read_nothing),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
