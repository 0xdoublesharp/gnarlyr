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
    HALF_BYTES = COVER_HALF_PIXELS * BYTES_PER_PIXEL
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

static bool read_entry(const Covers *covers, uint32_t position, uint32_t *key, uint32_t *record)
{
    uint8_t entry[COVERS_ENTRY_SIZE];
    uint32_t offset = COVERS_HEADER_SIZE + position * COVERS_ENTRY_SIZE;
    if (!covers->source.read(covers->source.context, offset, entry, sizeof entry)) {
        return false;
    }
    *key = bytes_le32(entry);
    *record = bytes_le32(entry + 4);
    return true;
}

bool covers_find(const Covers *covers, uint32_t key, uint32_t *record)
{
    uint32_t low = 0;
    uint32_t high = covers->count;
    uint32_t needed = record_bytes_of(covers->full_size);
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        uint32_t found = 0;
        if (!read_entry(covers, middle, &found, record)) {
            return false;
        }
        if (found == key) {
            return *record <= covers->size && covers->size - *record >= needed;
        }
        if (found < key) {
            low = middle + 1;
        } else {
            high = middle;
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

CORE_COLD static bool downsample_full(const Covers *covers, uint32_t record, uint16_t *pixels)
{
    uint16_t rows[2 * COVER_LARGE_SIZE];
    uint32_t y0 = 0;
    for (uint32_t y = 0; y < COVER_FULL_SIZE; y++) {
        uint32_t height = y == 0 || y == COVER_HALF_SIZE ? 1 : 2;
        if (!covers_read_rows(covers, record, y0, height, rows)) {
            return false;
        }
        y0 += height;
        const uint16_t *bot = height > 1 ? rows + COVER_LARGE_SIZE : rows;
        uint32_t x0 = 0;
        for (uint32_t x = 0; x < COVER_FULL_SIZE; x++) {
            uint32_t width = x == 0 || x == COVER_HALF_SIZE ? 1 : 2;
            uint32_t x1 = x0 + width - 1;
            *pixels++ = blend_pixel(blend_pixel(rows[x0], rows[x1]), blend_pixel(bot[x0], bot[x1]));
            x0 += width;
        }
    }
    return true;
}

CORE_SEAM bool covers_read(const Covers *covers, uint32_t record, CoverSize size, uint16_t *pixels)
{
    if (size == COVER_FULL) {
        if (covers->full_size == COVER_FULL_SIZE) {
            return covers_read_rows(covers, record, 0, COVER_FULL_SIZE, pixels);
        }
        return covers->full_size == COVER_LARGE_SIZE && downsample_full(covers, record, pixels);
    }
    uint32_t offset = record + full_bytes_of(covers->full_size);
    if (!covers->source.read(covers->source.context, offset, pixels, HALF_BYTES)) {
        return false;
    }
    unpack_pixels(pixels, COVER_HALF_PIXELS);
    return true;
}
