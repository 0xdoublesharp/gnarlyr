#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/byte_source.h"
#include "library/sort_key.h"

#define CJK_TABLE_PATH "/\"/" FIRMWARE_DATA_DIRECTORY "/fonts/cjk.tbl"

enum {
    CJK_TABLE_CARD_PATH_SKIP = 2
};

typedef enum CjkCharset {
    CJK_LATIN,
    CJK_UTF8,
    CJK_GBK,
    CJK_BIG5
} CjkCharset;

typedef bool (*CjkByteAt)(void *context, uint32_t offset, uint8_t *byte);

bool cjk_utf8_valid(const uint8_t *text, uint32_t length);

#ifdef ECHO_CJK_LEGACY
bool cjk_table_attach(ByteSource source, uint32_t size);
void cjk_table_detach(void);
bool cjk_table_ready(void);
uint32_t cjk_table_checksum(void);
CjkCharset cjk_guess(CjkByteAt byte_at, void *context);
CjkCharset cjk_detect(const uint8_t *text, uint32_t length);
uint32_t cjk_pair(CjkCharset charset, uint8_t lead, uint8_t trail);
size_t cjk_reading_key(const char *text, char *key, size_t capacity, char *scratch);
#else
static inline bool cjk_table_ready(void)
{
    return false;
}

static inline uint32_t cjk_table_checksum(void)
{
    return 0;
}

static inline CjkCharset cjk_guess(CjkByteAt byte_at, void *context)
{
    (void)byte_at;
    (void)context;
    return CJK_LATIN;
}

static inline CjkCharset cjk_detect(const uint8_t *text, uint32_t length)
{
    return cjk_utf8_valid(text, length) ? CJK_UTF8 : CJK_LATIN;
}

static inline uint32_t cjk_pair(CjkCharset charset, uint8_t lead, uint8_t trail)
{
    (void)charset;
    (void)lead;
    (void)trail;
    return 0;
}

static inline size_t cjk_reading_key(const char *text, char *key, size_t capacity, char *scratch)
{
    (void)scratch;
    return sort_key_make(text, key, capacity);
}
#endif
