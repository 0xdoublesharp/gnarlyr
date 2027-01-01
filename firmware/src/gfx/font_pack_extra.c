#include "gfx/font_pack_extra.h"

#include "core/bytes.h"
#include "core/hash.h"

enum {
    EXTRA_COUNT_FIELD = 5,
    EXTRA_LANGUAGES_FIELD = 6,
    EXTRA_SIZE_FIELD = 8
};

#define EXTRA_MAGIC 0x46584745u

static bool row_fits(uint32_t start, uint32_t size, uint32_t file_size)
{
    return size == 0 || (start % FONT_PACK_SECTOR_BYTES == 0 && start >= FONT_PACK_SECTOR_BYTES &&
                         start <= file_size && size <= file_size - start);
}

static bool extra_header_valid(const uint8_t *header, uint32_t file_size)
{
    bool valid = bytes_le32(header) == EXTRA_MAGIC && header[4] == FONT_PACK_VERSION &&
                 header[EXTRA_COUNT_FIELD] == FONT_PACK_EXTRA_FACES &&
                 header[EXTRA_LANGUAGES_FIELD] <= FONT_PACK_EXTRA_LANGUAGES &&
                 bytes_le32(header + EXTRA_SIZE_FIELD) == file_size &&
                 hash_update(HASH_START, header, FONT_PACK_SECTOR_CHECK) ==
                     bytes_le32(header + FONT_PACK_SECTOR_CHECK);
    for (uint32_t face = 0; valid && face < FONT_PACK_EXTRA_FACES; face++) {
        const uint8_t *row = header + FONT_PACK_EXTRA_TABLE + 8 * face;
        valid = row_fits(bytes_le32(row), bytes_le32(row + 4), file_size);
    }
    return valid;
}

bool font_pack_decode_extra(FontPackExtra *extra, const uint8_t *header, uint32_t size)
{
    if (!extra_header_valid(header, size)) {
        return false;
    }
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        extra->start[face] = bytes_le32(header + FONT_PACK_EXTRA_TABLE + 8 * face);
        extra->size[face] = bytes_le32(header + FONT_PACK_EXTRA_TABLE + 8 * face + 4);
    }
    extra->language_count = header[EXTRA_LANGUAGES_FIELD];
    for (uint32_t byte = 0; byte < sizeof extra->languages; byte++) {
        bool last = byte % FONT_PACK_LANGUAGE_BYTES == FONT_PACK_LANGUAGE_BYTES - 1;
        extra->languages[byte] = last ? '\0' : (char)header[FONT_PACK_EXTRA_CODES + byte];
    }
    return true;
}
