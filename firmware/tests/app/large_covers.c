#include "large_covers.h"

#include <string.h>

#include "core/bytes.h"
#include "cover_cache.h"
#include "fake_hal.h"
#include "library/covers.h"

enum {
    ALBUM_LIMIT = 16,
    RECORD_SIZE = (COVER_BUILD_SIZE * COVER_BUILD_SIZE + COVER_HALF_PIXELS) * 2
};

static uint8_t bytes[COVERS_HEADER_SIZE + ALBUM_LIMIT * (COVERS_ENTRY_SIZE + RECORD_SIZE)];

Color large_cover_pixel(uint32_t x, uint32_t y)
{
    bool stripe = (x + y) / 24 % 2 == 0;
    return stripe ? COLOR_RGB(40 + y / 2, 60, 160) : COLOR_RGB(230, 120 + x / 2, 40);
}

static uint32_t channel_sum(uint32_t x, uint32_t y, uint32_t step, int channel)
{
    static const int SHIFTS[] = {11, 5, 0};
    static const int MASKS[] = {31, 63, 31};
    uint32_t sum = 0;
    for (uint32_t index = 0; index < step * step; index++) {
        Color color = large_cover_pixel(x + index % step, y + index / step);
        sum += color >> SHIFTS[channel] & MASKS[channel];
    }
    return sum / (step * step);
}

static uint32_t put_picture(uint32_t at, uint32_t side)
{
    uint32_t step = side == COVER_BUILD_SIZE ? 1 : side == COVER_FULL_SIZE ? 2 : 4;
    uint32_t span = COVER_BUILD_SIZE == 240 ? COVER_BUILD_SIZE : step * side;
    for (uint32_t index = 0; index < side * side; index++) {
        uint32_t x = (index % side) * span / side;
        uint32_t y = (index / side) * span / side;
        uint32_t color = channel_sum(x, y, step, 0) << 11 | channel_sum(x, y, step, 1) << 5 |
                         channel_sum(x, y, step, 2);
        bytes_put_le16(bytes + at + index * 2, (uint16_t)color);
    }
    return at + side * side * 2;
}

static uint32_t next_key(const Library *library, uint32_t albums, uint32_t above)
{
    uint32_t found = UINT32_MAX;
    for (uint32_t album = 0; album < albums; album++) {
        uint32_t key = library_album_key(library, album);
        found = key > above && key < found ? key : found;
    }
    return found;
}

static void covers_add(const Library *library, uint32_t albums, uint32_t side)
{
    albums = albums < ALBUM_LIMIT ? albums : ALBUM_LIMIT;
    memset(bytes, 0, sizeof bytes);
    memcpy(bytes, "DSCV", 4);
    bytes_put_le16(bytes + 4, COVERS_VERSION);
    bytes_put_le16(bytes + 6, (uint16_t)albums);
    bytes_put_le16(bytes + 8, (uint16_t)side);
    bytes_put_le16(bytes + 10, COVER_HALF_SIZE);
    uint32_t key = 0;
    uint32_t record = COVERS_HEADER_SIZE + albums * COVERS_ENTRY_SIZE;
    for (uint32_t index = 0; index < albums; index++) {
        key = next_key(library, albums, key);
        bytes_put_le32(bytes + COVERS_HEADER_SIZE + index * COVERS_ENTRY_SIZE, key);
        bytes_put_le32(bytes + COVERS_HEADER_SIZE + index * COVERS_ENTRY_SIZE + 4, record);
        record = put_picture(put_picture(record, side), COVER_HALF_SIZE);
    }
    fake_hal_add_file(COVER_CACHE_PATH, bytes, record);
}

void large_covers_add(const Library *library, uint32_t albums)
{
    covers_add(library, albums, COVER_BUILD_SIZE);
}

void older_covers_add(const Library *library, uint32_t albums)
{
    covers_add(library, albums, COVER_FULL_SIZE);
}
