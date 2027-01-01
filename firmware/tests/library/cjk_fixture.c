#include "cjk_fixture.h"

#include <stdlib.h>
#include <string.h>

#include "core/bytes.h"
#include "core/hash.h"
#include "library/cjk_tables.h"
#include "memory_source.h"

enum {
    GBK_OFFSET = 48,
    BIG5_OFFSET = 48180,
    INDEX_OFFSET = 87744,
    STRINGS_OFFSET = 129728,
    GBK_COUNT = 126 * 191,
    BIG5_COUNT = 126 * 157,
    INDEX_COUNT = 0xA000 - 0x4E00
};

typedef struct Pair {
    uint8_t lead;
    uint8_t trail;
    uint16_t code_point;
} Pair;

typedef struct Reading {
    uint16_t code_point;
    uint16_t id;
} Reading;

static const Pair GBK[] = {
    {0xA1, 0xA3, 0x3002}, {0xA3, 0xA8, 0xFF08}, {0xA3, 0xA9, 0xFF09}, {0xB0, 0xB2, 0x5B89},
    {0xB5, 0xBE, 0x7A3B}, {0xBD, 0xDC, 0x6770}, {0xBE, 0xB2, 0x9759}, {0xC0, 0xEF, 0x91CC},
    {0xC2, 0xD7, 0x4F26}, {0xC5, 0x6C, 0x8215}, {0xC5, 0x72, 0x821D}, {0xC6, 0xDF, 0x4E03},
    {0xC7, 0xFA, 0x66F2}, {0xCF, 0xE3, 0x9999}, {0xD2, 0xB9, 0x591C}, {0xD6, 0xDC, 0x5468},
    {0xE7, 0xE3, 0x73A2}, {0xF6, 0x72, 0x9C0E}, {0xF6, 0x74, 0x9C10}, {0xFC, 0x65, 0x9EE3},
};

static const Pair BIG5[] = {
    {0xA4, 0x43, 0x4E03}, {0xA6, 0xB1, 0x66F2}, {0xA8, 0xBD, 0x91CC}, {0xA9, 0x50, 0x5468},
    {0xA9, 0x5D, 0x591C}, {0xAA, 0x4E, 0x6770}, {0xAA, 0xBA, 0x7684}, {0xAD, 0xBB, 0x9999},
    {0xAD, 0xDB, 0x502B}, {0xB4, 0xD2, 0x68CD}, {0xB6, 0xFD, 0x5ABD}, {0xB8, 0xDC, 0x8A71},
    {0xBA, 0x49, 0x622A}, {0xC2, 0xF9, 0x96D9}, {0xC5, 0x6C, 0x513B}, {0xC5, 0x72, 0x5DD2},
    {0xC5, 0xA5, 0x807D}, {0xE7, 0xE3, 0x8ABD}, {0xF6, 0x72, 0x9864}, {0xF6, 0x74, 0x98C6},
};

static const char *const SYLLABLES[] = {"an", "dao",   "jie", "jing", "li",  "lun",
                                        "qi", "xiang", "ye",  "qu",   "zhou"};

static const Reading READINGS[] = {
    {0x5B89, 1}, {0x7A3B, 2}, {0x6770, 3}, {0x9759, 4},  {0x91CC, 5},  {0x4F26, 6},  {0x502B, 6},
    {0x4E03, 7}, {0x9999, 8}, {0x591C, 9}, {0x66F2, 10}, {0x5468, 11}, {0x5DDE, 11},
};

enum {
    SYLLABLE_COUNT = sizeof SYLLABLES / sizeof SYLLABLES[0],
    TABLE_SIZE = STRINGS_OFFSET + SYLLABLE_COUNT * 8
};

static void put_pairs(uint8_t *table, const Pair *pairs, size_t count, bool gbk)
{
    for (size_t index = 0; index < count; index++) {
        uint32_t row = pairs[index].lead - 0x81u;
        uint32_t trail = pairs[index].trail;
        uint32_t slot = gbk ? row * 191 + trail - 0x40
                            : row * 157 + (trail <= 0x7E ? trail - 0x40 : trail - 0xA1 + 0x3F);
        bytes_put_le16(table + (gbk ? GBK_OFFSET : BIG5_OFFSET) + slot * 2,
                       pairs[index].code_point);
    }
}

static void put_header(uint8_t *table)
{
    static const uint32_t FIELDS[] = {TABLE_SIZE, GBK_OFFSET,   GBK_COUNT,   BIG5_OFFSET,
                                      BIG5_COUNT, INDEX_OFFSET, INDEX_COUNT, STRINGS_OFFSET};
    memcpy(table, "CJKT", 4);
    bytes_put_le16(table + 4, 1);
    for (size_t index = 0; index < sizeof FIELDS / sizeof FIELDS[0]; index++) {
        bytes_put_le32(table + 8 + index * 4, FIELDS[index]);
    }
    bytes_put_le16(table + 40, SYLLABLE_COUNT);
}

uint8_t *cjk_fixture_table(uint32_t *size)
{
    uint8_t *table = calloc(TABLE_SIZE, 1);
    put_header(table);
    put_pairs(table, GBK, sizeof GBK / sizeof GBK[0], true);
    put_pairs(table, BIG5, sizeof BIG5 / sizeof BIG5[0], false);
    for (size_t index = 0; index < sizeof READINGS / sizeof READINGS[0]; index++) {
        bytes_put_le16(table + INDEX_OFFSET + (READINGS[index].code_point - 0x4E00u) * 2,
                       READINGS[index].id);
    }
    for (size_t index = 0; index < SYLLABLE_COUNT; index++) {
        table[STRINGS_OFFSET + index * 8] = (uint8_t)strlen(SYLLABLES[index]);
        memcpy(table + STRINGS_OFFSET + index * 8 + 1, SYLLABLES[index], strlen(SYLLABLES[index]));
    }
    uint32_t hash = hash_update(HASH_START, table, 44);
    bytes_put_le32(table + 44, hash_update(hash, table + 48, TABLE_SIZE - 48));
    *size = TABLE_SIZE;
    return table;
}

bool cjk_fixture_attach(void)
{
    static MemorySource memory;
    if (memory.bytes == NULL) {
        memory.bytes = cjk_fixture_table(&memory.size);
    }
    return cjk_table_attach(memory_source(&memory), memory.size);
}
