#include "library/cjk_tables.h"

#include "core/bytes.h"
#include "core/hash.h"
#include "core/utf8.h"
#include "library/sort_key.h"

enum {
    HEADER_BYTES = 48,
    HASHED_HEADER = 44,
    MAGIC = 0x544B4A43,
    GBK_TRAILS = 191,
    BIG5_TRAILS = 157,
    LEADS = 126,
    IDEOGRAPH_FIRST = 0x4E00,
    IDEOGRAPH_END = 0xA000,
    SYLLABLE_SLOT = 8,
    CHECK_CHUNK = 256,
    CHARSETS = 2
};

typedef struct CjkTable {
    ByteSource source;
    uint32_t offsets[4];
    uint32_t syllables;
    uint32_t checksum;
} CjkTable;

typedef struct CjkScore {
    uint32_t pairs;
    uint32_t ideographs;
    uint32_t punctuation;
    uint32_t common;
    uint32_t suspicious;
    uint8_t lead;
    bool failed;
    bool letter_before;
    bool watch;
} CjkScore;

typedef struct TextBytes {
    const uint8_t *text;
    uint32_t length;
} TextBytes;

static CjkTable table;

static const uint32_t COUNTS[4] = {LEADS * GBK_TRAILS, LEADS * BIG5_TRAILS,
                                   IDEOGRAPH_END - IDEOGRAPH_FIRST, 0};

static bool fits(uint32_t offset, uint32_t count, uint32_t width, uint32_t size)
{
    return offset >= HEADER_BYTES && offset <= size && count <= (size - offset) / width;
}

static bool header_valid(const uint8_t *header, uint32_t size)
{
    bool valid = bytes_le32(header) == MAGIC && bytes_le16(header + 4) == 1 &&
                 bytes_le32(header + 8) == size &&
                 fits(bytes_le32(header + 36), bytes_le16(header + 40), SYLLABLE_SLOT, size);
    for (uint32_t part = 0; part < 3; part++) {
        valid = valid && bytes_le32(header + 16 + part * 8) == COUNTS[part] &&
                fits(bytes_le32(header + 12 + part * 8), COUNTS[part], 2, size);
    }
    return valid;
}

static bool checksum_valid(ByteSource source, uint32_t size, const uint8_t *header)
{
    uint32_t hash = hash_update(HASH_START, header, HASHED_HEADER);
    uint8_t chunk[CHECK_CHUNK];
    for (uint32_t at = HEADER_BYTES; at < size; at += CHECK_CHUNK) {
        uint32_t length = size - at < CHECK_CHUNK ? size - at : CHECK_CHUNK;
        if (!source.read(source.context, at, chunk, length)) {
            return false;
        }
        hash = hash_update(hash, chunk, length);
    }
    return hash == bytes_le32(header + HASHED_HEADER);
}

bool cjk_table_attach(ByteSource source, uint32_t size)
{
    uint8_t header[HEADER_BYTES];
    table = (CjkTable){0};
    if (size < HEADER_BYTES || !source.read(source.context, 0, header, HEADER_BYTES) ||
        !header_valid(header, size) || !checksum_valid(source, size, header)) {
        return false;
    }
    for (uint32_t part = 0; part < 4; part++) {
        table.offsets[part] = bytes_le32(header + 12 + part * 8);
    }
    table.syllables = bytes_le16(header + 40);
    table.checksum = bytes_le32(header + HASHED_HEADER);
    table.source = source;
    return true;
}

void cjk_table_detach(void)
{
    table = (CjkTable){0};
}

bool cjk_table_ready(void)
{
    return table.source.read != NULL;
}

uint32_t cjk_table_checksum(void)
{
    return table.checksum;
}

static uint32_t entry(uint32_t part, uint32_t slot)
{
    uint8_t bytes[2];
    if (table.source.read == NULL ||
        !table.source.read(table.source.context, table.offsets[part] + slot * 2, bytes, 2)) {
        return 0;
    }
    return bytes_le16(bytes);
}

static int32_t slot_of(CjkCharset charset, uint8_t lead, uint8_t trail)
{
    int32_t row = (int32_t)lead - 0x81;
    if (lead < 0x81 || lead == 0xFF || trail < 0x40 || trail == 0xFF) {
        return -1;
    }
    if (charset == CJK_GBK) {
        return trail == 0x7F ? -1 : row * GBK_TRAILS + trail - 0x40;
    }
    if (trail <= 0x7E) {
        return row * BIG5_TRAILS + trail - 0x40;
    }
    return trail < 0xA1 ? -1 : row * BIG5_TRAILS + trail - 0xA1 + 0x3F;
}

uint32_t cjk_pair(CjkCharset charset, uint8_t lead, uint8_t trail)
{
    int32_t slot = slot_of(charset, lead, trail);
    return slot < 0 ? 0 : entry(charset == CJK_GBK ? 0 : 1, (uint32_t)slot);
}

static bool is_letter(uint8_t byte)
{
    return (uint8_t)((byte | 0x20) - 'a') < 26;
}

static bool is_punctuation(uint32_t code_point)
{
    return (code_point >= 0x3000 && code_point <= 0x303F) ||
           (code_point >= 0xFF00 && code_point <= 0xFFEF) ||
           (code_point >= 0x2010 && code_point <= 0x2027);
}

static bool common_zone(CjkCharset charset, uint8_t lead, uint8_t trail)
{
    if (charset == CJK_GBK) {
        return ((lead >= 0xA1 && lead <= 0xA3) || (lead >= 0xB0 && lead <= 0xD7)) && trail >= 0xA1;
    }
    return lead >= 0xA1 && lead <= 0xC6;
}

static void score_pair(CjkScore *score, CjkCharset charset, uint8_t trail, bool lookups)
{
    uint32_t code_point = lookups ? cjk_pair(charset, score->lead, trail)
                          : slot_of(charset, score->lead, trail) < 0 ? 0
                                                                     : IDEOGRAPH_FIRST;
    bool trail_letter = is_letter(trail);
    score->failed = code_point == 0;
    score->suspicious += trail_letter && score->letter_before;
    score->watch = trail_letter || score->letter_before;
    score->letter_before = false;
    bool ideograph = code_point >= IDEOGRAPH_FIRST && code_point < IDEOGRAPH_END;
    bool punctuation = !lookups || is_punctuation(code_point);
    score->ideographs += ideograph;
    score->punctuation += punctuation;
    score->common += (ideograph || punctuation) && common_zone(charset, score->lead, trail);
    score->pairs++;
    score->lead = 0;
}

static void score_byte(CjkScore *score, CjkCharset charset, uint8_t byte, bool lookups)
{
    if (score->failed) {
        return;
    }
    if (score->lead != 0) {
        score_pair(score, charset, byte, lookups);
    } else if (byte >= 0x80) {
        score->failed = byte == 0x80 || byte == 0xFF;
        score->lead = byte;
        score->watch = false;
    } else {
        score->suspicious += score->watch && is_letter(byte);
        score->letter_before = is_letter(byte);
        score->watch = false;
    }
}

static bool score_accepted(const CjkScore *score)
{
    bool enough = score->ideographs >= 2 || (score->ideographs >= 1 && score->punctuation >= 1);
    return !score->failed && score->lead == 0 && enough && score->common * 4 >= score->pairs * 3 &&
           score->suspicious * 4 <= score->pairs;
}

static CjkCharset guess_pass(CjkByteAt byte_at, void *context, bool lookups)
{
    CjkScore scores[CHARSETS] = {{0}, {0}};
    uint8_t byte = 0;
    for (uint32_t offset = 0; byte_at(context, offset, &byte); offset++) {
        score_byte(&scores[0], CJK_GBK, byte, lookups);
        score_byte(&scores[1], CJK_BIG5, byte, lookups);
    }
    bool gbk = score_accepted(&scores[0]);
    bool big5 = score_accepted(&scores[1]);
    if (gbk && (!big5 || scores[0].common >= scores[1].common)) {
        return CJK_GBK;
    }
    return big5 ? CJK_BIG5 : CJK_LATIN;
}

CjkCharset cjk_guess(CjkByteAt byte_at, void *context)
{
    if (table.source.read == NULL || guess_pass(byte_at, context, false) == CJK_LATIN) {
        return CJK_LATIN;
    }
    return guess_pass(byte_at, context, true);
}

static bool text_byte(void *context, uint32_t offset, uint8_t *byte)
{
    const TextBytes *bytes = context;
    if (offset >= bytes->length) {
        return false;
    }
    *byte = bytes->text[offset];
    return true;
}

CjkCharset cjk_detect(const uint8_t *text, uint32_t length)
{
    if (cjk_utf8_valid(text, length)) {
        return CJK_UTF8;
    }
    TextBytes bytes = {.text = text, .length = length};
    return cjk_guess(text_byte, &bytes);
}

static size_t syllable_of(uint32_t code_point, char *word)
{
    uint8_t slot[SYLLABLE_SLOT];
    if (code_point < IDEOGRAPH_FIRST || code_point >= IDEOGRAPH_END) {
        return 0;
    }
    uint32_t id = entry(2, code_point - IDEOGRAPH_FIRST);
    if (id == 0 || id > table.syllables ||
        !table.source.read(table.source.context, table.offsets[3] + (id - 1) * SYLLABLE_SLOT, slot,
                           SYLLABLE_SLOT) ||
        slot[0] == 0 || slot[0] >= SYLLABLE_SLOT) {
        return 0;
    }
    for (uint32_t index = 0; index < slot[0]; index++) {
        if ((uint8_t)(slot[index + 1] - 'a') >= 26) {
            return 0;
        }
        word[index] = (char)slot[index + 1];
    }
    return slot[0];
}

typedef struct Roman {
    char *out;
    size_t capacity;
    size_t length;
    bool full;
} Roman;

static void roman_put(Roman *roman, const char *bytes, size_t count)
{
    if (roman->full || roman->length + count >= roman->capacity) {
        roman->full = true;
        return;
    }
    for (size_t index = 0; index < count; index++) {
        roman->out[roman->length++] = bytes[index];
    }
}

static bool romanize(const char *text, Roman *roman)
{
    bool last_space = true;
    bool after = false;
    bool any = false;
    while (*text != '\0') {
        const char *start = text;
        uint32_t code_point = utf8_next(&text);
        char word[SYLLABLE_SLOT];
        size_t letters = syllable_of(code_point, word);
        if (letters != 0 ? !last_space : after && code_point != ' ') {
            roman_put(roman, " ", 1);
        }
        roman_put(roman, letters != 0 ? word : start,
                  letters != 0 ? letters : (size_t)(text - start));
        last_space = letters == 0 && code_point == ' ';
        after = letters != 0;
        any |= after;
    }
    roman->out[roman->length] = '\0';
    return any;
}

size_t cjk_reading_key(const char *text, char *key, size_t capacity, char *scratch)
{
    Roman roman = {.out = scratch, .capacity = capacity, .length = 0, .full = false};
    if (!romanize(text, &roman)) {
        return sort_key_make(text, key, capacity);
    }
    size_t reading = sort_key_make(scratch, key, capacity);
    if (reading + 2 >= capacity) {
        return reading;
    }
    return reading + 1 + sort_key_make(text, key + reading + 1, capacity - reading - 1);
}
