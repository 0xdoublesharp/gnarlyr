#include "core/bytes.h"
#include "core/hash.h"
#include "gfx/font_pack.h"

enum {
    EXTRA_COUNT_FIELD = 5,
    EXTRA_LANGUAGES_FIELD = 6,
    EXTRA_SIZE_FIELD = 8
};

#define EXTRA_MAGIC 0x46584745u

static uint32_t pack_word(const uint8_t *bytes)
{
    return bytes_le32(bytes);
}

static bool row_fits(uint32_t start, uint32_t size, uint32_t file_size)
{
    return size == 0 || (start % FONT_PACK_SECTOR_BYTES == 0 && start >= FONT_PACK_SECTOR_BYTES &&
                         start <= file_size && size <= file_size - start);
}

bool font_pack_parse_extra(const uint8_t *header, uint32_t file_size, FontPackExtra *out)
{
    bool valid = pack_word(header) == EXTRA_MAGIC && header[4] == FONT_PACK_VERSION &&
                 header[EXTRA_COUNT_FIELD] == FONT_PACK_EXTRA_FACES &&
                 header[EXTRA_LANGUAGES_FIELD] <= FONT_PACK_EXTRA_LANGUAGES &&
                 pack_word(header + EXTRA_SIZE_FIELD) == file_size &&
                 hash_update(HASH_START, header, FONT_PACK_SECTOR_CHECK) ==
                     pack_word(header + FONT_PACK_SECTOR_CHECK);
    for (uint32_t face = 0; valid && face < FONT_PACK_EXTRA_FACES; face++) {
        const uint8_t *row = header + FONT_PACK_EXTRA_TABLE + 8 * face;
        valid = row_fits(pack_word(row), pack_word(row + 4), file_size);
    }
    if (!valid) {
        return false;
    }
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        out->start[face] = pack_word(header + FONT_PACK_EXTRA_TABLE + 8 * face);
        out->size[face] = pack_word(header + FONT_PACK_EXTRA_TABLE + 8 * face + 4);
    }
    out->language_count = header[EXTRA_LANGUAGES_FIELD];
    for (uint32_t byte = 0; byte < sizeof out->languages; byte++) {
        bool last = byte % FONT_PACK_LANGUAGE_BYTES == FONT_PACK_LANGUAGE_BYTES - 1;
        out->languages[byte] = last ? '\0' : (char)header[FONT_PACK_EXTRA_CODES + byte];
    }
    return true;
}
