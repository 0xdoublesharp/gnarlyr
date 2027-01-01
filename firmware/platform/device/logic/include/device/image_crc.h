#pragma once

#include <stdint.h>

enum {
    IMAGE_CRC_TABLE_WORDS = 1024
};

uint32_t image_crc_update(uint32_t crc, const uint8_t *bytes, uint32_t length);
/* The same checksum for a large image, through a table that it builds in the lent words. A read of
   core 1's memory costs core 0 about 35 cycles whatever its width, so it reads whole words. */
uint32_t image_crc_words(const uint32_t *words, uint32_t bytes, uint32_t *table);
