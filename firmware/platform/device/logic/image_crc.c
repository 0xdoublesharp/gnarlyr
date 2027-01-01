#include "device/image_crc.h"

static const uint32_t TABLE[16] = {
    0x00000000u, 0x04C10DB7u, 0x09821B6Eu, 0x0D4316D9u, 0x130436DCu, 0x17C53B6Bu,
    0x1A862DB2u, 0x1E472005u, 0x26086DB8u, 0x22C9600Fu, 0x2F8A76D6u, 0x2B4B7B61u,
    0x350C5B64u, 0x31CD56D3u, 0x3C8E400Au, 0x384F4DBDu,
};

uint32_t image_crc_update(uint32_t crc, const uint8_t *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        crc ^= (uint32_t)bytes[index] << 24;
        crc = (crc << 4) ^ TABLE[crc >> 28];
        crc = (crc << 4) ^ TABLE[crc >> 28];
    }
    return crc;
}

static void build_table(uint32_t *table)
{
    for (uint32_t index = 0; index < 256; index++) {
        uint8_t byte = (uint8_t)index;
        table[index] = image_crc_update(0, &byte, 1);
    }
    // Each later slice adds one zero byte to the previous slice's checksum.
    for (uint32_t index = 256; index < IMAGE_CRC_TABLE_WORDS; index++) {
        uint32_t previous = table[index - 256];
        table[index] = (previous << 8) ^ table[previous >> 24];
    }
}

// The largest decoder needs over 31,000 word checks between two high-rate tracks.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O2")))
#endif
uint32_t image_crc_words(const uint32_t *words, uint32_t bytes, uint32_t *table)
{
    uint32_t crc = 0;
    build_table(table);
    for (uint32_t count = bytes / 4; count > 0; count--) {
        crc ^= __builtin_bswap32(*words++);
        crc = table[768 + (crc >> 24)] ^ table[512 + ((crc >> 16) & 255u)] ^
              table[256 + ((crc >> 8) & 255u)] ^ table[crc & 255u];
    }
    return image_crc_update(crc, (const uint8_t *)words, bytes % 4);
}
