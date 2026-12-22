#include "library/covers.h"

#include "core/bytes.h"
#include "core/seam.h"

enum {
    MAGIC_SIZE = 4,
    VERSION_FIELD = 4,
    COUNT_FIELD = 6,
    FULL_FIELD = 8,
    HALF_FIELD = 10,
    BYTES_PER_PIXEL = 2,
    HALF_BYTES = COVER_HALF_PIXELS * BYTES_PER_PIXEL,
    INDEX_BLOCK = 32,
    GUESSES = 4,
    FULL_PART_ROWS = 28
};

static const uint8_t MAGIC[MAGIC_SIZE] = {'D', 'S', 'C', 'V'};

static uint32_t full_bytes_of(uint16_t full_size)
{
    return (uint32_t)full_size * full_size * BYTES_PER_PIXEL;
}

static uint32_t record_bytes_of(uint16_t full_size)
{
    return full_bytes_of(full_size) + HALF_BYTES;
}

static bool header_valid(const uint8_t *header, uint16_t *full_size)
{
    for (int index = 0; index < MAGIC_SIZE; index++) {
        if (header[index] != MAGIC[index]) {
            return false;
        }
    }
    uint16_t full = (uint16_t)bytes_le16(header + FULL_FIELD);
    *full_size = full;
    return bytes_le16(header + VERSION_FIELD) == COVERS_VERSION &&
           (full == COVER_FULL_SIZE || full == COVER_LARGE_SIZE) &&
           bytes_le16(header + HALF_FIELD) == COVER_HALF_SIZE;
}

bool covers_open(Covers *covers, ByteSource source, uint32_t size)
{
    uint8_t header[COVERS_HEADER_SIZE];
    uint16_t full_size = 0;
    *covers = (Covers){.source = source, .size = size, .count = 0, .full_size = 0};
    if (size < COVERS_HEADER_SIZE || !source.read(source.context, 0, header, sizeof header) ||
        !header_valid(header, &full_size)) {
        return false;
    }
    uint32_t count = bytes_le16(header + COUNT_FIELD);
    uint32_t stride = COVERS_ENTRY_SIZE + record_bytes_of(full_size);
    if (count > (size - COVERS_HEADER_SIZE) / stride) {
        return false;
    }
    covers->count = count;
    covers->full_size = full_size;
    return true;
}

typedef struct IndexRange {
    uint32_t low;
    uint32_t high;
    uint32_t low_key;
    uint32_t high_key;
} IndexRange;

static uint32_t block_start(IndexRange range, uint32_t key, int round)
{
    uint32_t span = range.high - range.low;
    uint32_t room = span - INDEX_BLOCK;
    uint32_t keys = range.high_key - range.low_key;
    uint32_t guess = (uint32_t)((uint64_t)span * (key - range.low_key) / ((uint64_t)keys + 1));
    guess = round < GUESSES ? guess : span / 2;
    guess = guess < INDEX_BLOCK / 2 ? 0 : guess - INDEX_BLOCK / 2;
    return range.low + (guess < room ? guess : room);
}

static bool find_in_block(const uint8_t *block, uint32_t count, uint32_t key, uint32_t *record)
{
    for (uint32_t index = 0; index < count; index++) {
        if (bytes_le32(block + index * COVERS_ENTRY_SIZE) == key) {
            *record = bytes_le32(block + index * COVERS_ENTRY_SIZE + 4);
            return true;
        }
    }
    return false;
}

static bool narrow(IndexRange *range, const uint8_t *block, IndexRange read, uint32_t key)
{
    read.low_key = bytes_le32(block);
    read.high_key = bytes_le32(block + (read.high - read.low - 1) * COVERS_ENTRY_SIZE);
    if (key < read.low_key) {
        range->high = read.low;
        range->high_key = read.low_key;
        return true;
    }
    range->low = read.high;
    range->low_key = read.high_key;
    return key > read.high_key;
}

bool covers_find(const Covers *covers, uint32_t key, uint32_t *record)
{
    uint8_t block[INDEX_BLOCK * COVERS_ENTRY_SIZE];
    IndexRange range = {0, covers->count, 0, UINT32_MAX};
    for (int round = 0; range.low < range.high; round++) {
        bool whole = range.high - range.low <= INDEX_BLOCK;
        uint32_t start = whole ? range.low : block_start(range, key, round);
        uint32_t count = whole ? range.high - range.low : (uint32_t)INDEX_BLOCK;
        if (!covers->source.read(covers->source.context,
                                 COVERS_HEADER_SIZE + start * COVERS_ENTRY_SIZE, block,
                                 count * COVERS_ENTRY_SIZE)) {
            return false;
        }
        if (find_in_block(block, count, key, record)) {
            return *record <= covers->size &&
                   covers->size - *record >= record_bytes_of(covers->full_size);
        }
        if (!narrow(&range, block, (IndexRange){.low = start, .high = start + count}, key)) {
            return false;
        }
    }
    return false;
}

static void unpack_pixels(uint16_t *pixels, uint32_t count)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    (void)pixels;
    (void)count;
#else
    const uint8_t *bytes = (const uint8_t *)pixels;
    for (uint32_t index = 0; index < count; index++) {
        uint16_t value = (uint16_t)bytes_le16(bytes + index * BYTES_PER_PIXEL);
        pixels[index] = value;
    }
#endif
}

bool covers_read_rows(const Covers *covers, uint32_t record, uint32_t first_row, uint32_t row_count,
                      uint16_t *pixels)
{
    uint32_t side = covers->full_size;
    if (side == 0 || first_row > side || row_count > side - first_row || record > covers->size ||
        covers->size - record < record_bytes_of(covers->full_size)) {
        return false;
    }
    uint32_t row_bytes = side * BYTES_PER_PIXEL;
    if (!covers->source.read(covers->source.context, record + first_row * row_bytes, pixels,
                             row_count * row_bytes)) {
        return false;
    }
    unpack_pixels(pixels, row_count * side);
    return true;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static uint16_t blend_pixel(uint16_t a, uint16_t b)
{
    return (uint16_t)((a | b) - (((a ^ b) & 0xF7DEu) >> 1));
}

static uint32_t source_row(uint32_t row)
{
    return row == 0 ? 0 : 2 * row - (row <= COVER_HALF_SIZE ? 1 : 2);
}

static void shrink_row(const uint16_t *top, const uint16_t *bottom, uint16_t *pixels)
{
    for (uint32_t x = 0; x < COVER_FULL_SIZE; x++) {
        uint32_t first = source_row(x);
        uint32_t last = source_row(x + 1) - 1;
        pixels[x] = blend_pixel(blend_pixel(top[first], top[last]),
                                blend_pixel(bottom[first], bottom[last]));
    }
}

static uint32_t rows_that_fit(uint32_t row)
{
    uint32_t room = (COVER_FULL_SIZE - row) * COVER_FULL_SIZE / COVER_LARGE_SIZE;
    uint32_t end = row;
    while (end < COVER_FULL_SIZE && source_row(end + 1) - source_row(row) <= room) {
        end++;
    }
    return end;
}

static uint32_t shrink_part(const Covers *covers, uint32_t record, uint32_t row, uint16_t *pixels)
{
    uint16_t spare[2 * COVER_LARGE_SIZE];
    uint32_t end = rows_that_fit(row);
    uint32_t first = source_row(row);
    bool fits = end > row;
    end = fits ? end : row + 1;
    uint32_t count = source_row(end) - first;
    uint16_t *rows = fits ? pixels + COVER_FULL_PIXELS - count * COVER_LARGE_SIZE : spare;
    if (!covers_read_rows(covers, record, first, count, rows)) {
        return 0;
    }
    for (; row < end; row++) {
        const uint16_t *top = rows + (source_row(row) - first) * COVER_LARGE_SIZE;
        const uint16_t *bottom = rows + (source_row(row + 1) - 1 - first) * COVER_LARGE_SIZE;
        shrink_row(top, bottom, pixels + row * COVER_FULL_SIZE);
    }
    return end;
}

uint32_t covers_read_full_part(const Covers *covers, uint32_t record, uint32_t row,
                               uint16_t *pixels)
{
    if (covers->full_size == COVER_LARGE_SIZE) {
        return shrink_part(covers, record, row, pixels);
    }
    uint32_t count =
        COVER_FULL_SIZE - row < FULL_PART_ROWS ? COVER_FULL_SIZE - row : (uint32_t)FULL_PART_ROWS;
    return covers_read_rows(covers, record, row, count, pixels + row * COVER_FULL_SIZE)
               ? row + count
               : 0;
}

CORE_SEAM bool covers_read(const Covers *covers, uint32_t record, CoverSize size, uint16_t *pixels)
{
    if (size == COVER_FULL) {
        uint32_t row = 0;
        do {
            row = covers_read_full_part(covers, record, row, pixels);
        } while (row > 0 && row < COVER_FULL_SIZE);
        return row > 0;
    }
    uint32_t offset = record + full_bytes_of(covers->full_size);
    if (!covers->source.read(covers->source.context, offset, pixels, HALF_BYTES)) {
        return false;
    }
    unpack_pixels(pixels, COVER_HALF_PIXELS);
    return true;
}
