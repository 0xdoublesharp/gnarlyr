#include "library/sort_key.h"

#include <stdbool.h>
#include <stdint.h>

#include "core/utf8.h"
#include "sort_fold_table.h"

enum {
    HANGUL_FIRST = 0xAC00,
    HANGUL_LAST = 0xD7A3,
    HANGUL_LEAD = 0x1100,
    HANGUL_VOWEL = 0x1161,
    HANGUL_TRAIL = 0x11A7,
    HANGUL_VOWELS_TIMES_TRAILS = 588,
    HANGUL_TRAILS = 28
};

typedef struct KeyBuilder {
    char *key;
    size_t capacity;
    size_t length;
    bool full;
} KeyBuilder;

static void append_bytes(KeyBuilder *builder, const char *bytes, size_t length)
{
    if (builder->full || builder->length + length >= builder->capacity) {
        builder->full = true;
        return;
    }
    for (size_t index = 0; index < length; index++) {
        builder->key[builder->length++] = bytes[index];
    }
}

static void append_code_point(KeyBuilder *builder, uint32_t code_point)
{
    char bytes[4];
    size_t length = 0;
    if (code_point < 0x80) {
        bytes[length++] = (char)code_point;
    } else if (code_point < 0x800) {
        bytes[length++] = (char)(0xC0 | code_point >> 6);
        bytes[length++] = (char)(0x80 | (code_point & 0x3F));
    } else if (code_point < 0x10000) {
        bytes[length++] = (char)(0xE0 | code_point >> 12);
        bytes[length++] = (char)(0x80 | (code_point >> 6 & 0x3F));
        bytes[length++] = (char)(0x80 | (code_point & 0x3F));
    } else {
        bytes[length++] = (char)(0xF0 | code_point >> 18);
        bytes[length++] = (char)(0x80 | (code_point >> 12 & 0x3F));
        bytes[length++] = (char)(0x80 | (code_point >> 6 & 0x3F));
        bytes[length++] = (char)(0x80 | (code_point & 0x3F));
    }
    append_bytes(builder, bytes, length);
}

typedef struct FoldTable {
    const FoldBlock *blocks;
    uint32_t block_count;
    const uint8_t *bytes;
} FoldTable;

typedef struct FoldRun {
    const uint8_t *data;
    uint32_t first;
    uint32_t last;
    uint8_t stride;
    uint8_t kind;
    uint8_t length;
} FoldRun;

static const FoldTable SORT_TABLE = {SORT_FOLD_BLOCKS, SORT_FOLD_BLOCK_COUNT, SORT_FOLD_BYTES};
static const FoldTable CASE_TABLE = {CASE_FOLD_BLOCKS, CASE_FOLD_BLOCK_COUNT, CASE_FOLD_BYTES};

static FoldRun next_run(const uint8_t *at, uint32_t end)
{
    uint32_t head = *at++;
    uint32_t gap = head >> 3 & 3u;
    uint32_t size = head >> 5;
    FoldRun run = {.stride = (uint8_t)((head & 1u) + 1u), .kind = head >> 1 & 3u};
    if (gap == FOLD_LONG_GAP) {
        gap = at[0] | (uint32_t)at[1] << 8;
        at += 2;
    }
    if (size == FOLD_LONG_COUNT) {
        size = *at++;
    }
    run.data = at;
    run.first = end + gap;
    run.last = run.first + (run.kind == FOLD_RUN_TEXT ? 0 : size * run.stride);
    run.length = (uint8_t)(run.kind == FOLD_RUN_TEXT     ? size + 1
                           : run.kind == FOLD_RUN_DELETE ? 0
                                                         : 2);
    return run;
}

static bool find_run(const FoldTable *table, uint32_t code_point, FoldRun *run)
{
    uint32_t block = table->block_count;
    while (block > 0 && table->blocks[block - 1].first > code_point) {
        block--;
    }
    if (block == 0 || code_point > 0xFFFF) {
        return false;
    }
    const uint8_t *at = table->bytes + table->blocks[block - 1].offset;
    uint32_t end = table->blocks[block - 1].first;
    for (int index = 0; index < FOLD_BLOCK_RUNS; index++) {
        *run = next_run(at, end);
        if (code_point <= run->last) {
            return code_point >= run->first && (code_point - run->first) % run->stride == 0;
        }
        at = run->data + run->length;
        end = run->last + 1;
    }
    return false;
}

static bool append_from_table(KeyBuilder *builder, const FoldTable *table, uint32_t code_point)
{
    FoldRun run;
    if (!find_run(table, code_point, &run)) {
        return false;
    }
    if (run.kind == FOLD_RUN_TEXT) {
        append_bytes(builder, (const char *)run.data, run.length);
    } else if (run.kind != FOLD_RUN_DELETE) {
        uint32_t value = run.data[0] | (uint32_t)run.data[1] << 8;
        append_code_point(builder,
                          run.kind == FOLD_RUN_SAME ? value : (code_point + value) & 0xFFFFu);
    }
    return true;
}

static void append_hangul(KeyBuilder *builder, uint32_t code_point)
{
    uint32_t index = code_point - HANGUL_FIRST;
    append_code_point(builder, HANGUL_LEAD + index / HANGUL_VOWELS_TIMES_TRAILS);
    append_code_point(builder, HANGUL_VOWEL + index % HANGUL_VOWELS_TIMES_TRAILS / HANGUL_TRAILS);
    if (index % HANGUL_TRAILS != 0) {
        append_code_point(builder, HANGUL_TRAIL + index % HANGUL_TRAILS);
    }
}

static void append_folded(KeyBuilder *builder, uint32_t code_point)
{
    if (code_point >= 'A' && code_point <= 'Z') {
        append_code_point(builder, code_point - 'A' + 'a');
        return;
    }
    if (code_point >= HANGUL_FIRST && code_point <= HANGUL_LAST) {
        append_hangul(builder, code_point);
        return;
    }
    if (code_point < 0x80 || !append_from_table(builder, &SORT_TABLE, code_point)) {
        append_code_point(builder, code_point);
    }
}

static uint32_t code_point_at(const char *key, size_t *index)
{
    const char *cursor = key + *index;
    uint32_t code_point = utf8_next(&cursor);
    *index = (size_t)(cursor - key);
    return code_point;
}

static size_t skip_spaces(const char *key, size_t index, size_t end)
{
    while (index < end) {
        size_t next = index;
        if (!utf8_is_space(code_point_at(key, &next))) {
            return index;
        }
        index = next;
    }
    return end;
}

static size_t content_end(const char *key, size_t length)
{
    size_t end = 0;
    for (size_t index = 0; index < length;) {
        uint32_t code_point = code_point_at(key, &index);
        if (!utf8_is_space(code_point)) {
            end = index;
        }
    }
    return end;
}

static size_t without_article(const char *key, size_t start, size_t end)
{
    if (end - start < 4 || key[start] != 't' || key[start + 1] != 'h' || key[start + 2] != 'e') {
        return start;
    }
    size_t after = skip_spaces(key, start + 3, end);
    return after > start + 3 && after < end ? after : start;
}

size_t sort_key_make(const char *text, char *key, size_t capacity)
{
    KeyBuilder builder = {.key = key, .capacity = capacity, .length = 0, .full = false};
    const char *cursor = text;
    while (*cursor != '\0' && !builder.full) {
        append_folded(&builder, utf8_next(&cursor));
    }
    size_t end = content_end(key, builder.length);
    size_t start = without_article(key, skip_spaces(key, 0, end), end);
    for (size_t index = start; index < end; index++) {
        key[index - start] = key[index];
    }
    key[end - start] = '\0';
    return end - start;
}

int sort_key_compare(const char *left, const char *right)
{
    char left_key[SORT_KEY_CAPACITY];
    char right_key[SORT_KEY_CAPACITY];
    sort_key_make(left, left_key, sizeof left_key);
    sort_key_make(right, right_key, sizeof right_key);
    const unsigned char *a = (const unsigned char *)left_key;
    const unsigned char *b = (const unsigned char *)right_key;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

typedef struct DigitRun {
    size_t first;
    size_t end;
} DigitRun;

static bool is_digit(uint8_t byte)
{
    return byte >= '0' && byte <= '9';
}

static DigitRun digit_run(const uint8_t *text, size_t length, size_t start)
{
    while (start < length && text[start] == '0') {
        start++;
    }
    size_t end = start;
    while (end < length && is_digit(text[end])) {
        end++;
    }
    return (DigitRun){.first = start, .end = end};
}

static int compare_runs(const uint8_t *left, DigitRun a, const uint8_t *right, DigitRun b)
{
    size_t digits = a.end - a.first;
    if (digits != b.end - b.first) {
        return digits < b.end - b.first ? -1 : 1;
    }
    for (size_t i = 0; i < digits; i++) {
        if (left[a.first + i] != right[b.first + i]) {
            return (int)left[a.first + i] - (int)right[b.first + i];
        }
    }
    return (int)a.first - (int)b.first;
}

int sort_path_key_compare(const uint8_t *left, size_t left_length, const uint8_t *right,
                          size_t right_length)
{
    size_t i = 0;
    while (i < left_length && i < right_length) {
        if (is_digit(left[i]) && is_digit(right[i])) {
            DigitRun a = digit_run(left, left_length, i);
            DigitRun b = digit_run(right, right_length, i);
            int order = compare_runs(left, a, right, b);
            if (order != 0) {
                return order;
            }
            i = a.end;
        } else if (left[i] != right[i]) {
            return (int)left[i] - (int)right[i];
        } else {
            i++;
        }
    }
    return (int)left_length - (int)right_length;
}

static void append_case_folded(KeyBuilder *builder, uint32_t code_point)
{
    if (code_point >= 'A' && code_point <= 'Z') {
        append_code_point(builder, code_point - 'A' + 'a');
        return;
    }
    if (code_point < 0x80 || !append_from_table(builder, &CASE_TABLE, code_point)) {
        append_code_point(builder, code_point);
    }
}

size_t case_fold_make(const char *text, size_t length, char *folded, size_t capacity)
{
    KeyBuilder builder = {.key = folded, .capacity = capacity, .length = 0, .full = false};
    const char *cursor = text;
    while (cursor < text + length && !builder.full) {
        append_case_folded(&builder, utf8_next(&cursor));
    }
    folded[builder.length] = '\0';
    return builder.length;
}
