#include <stdio.h>
#include <string.h>

#include "builder_internal.h"
#include "check.h"

enum {
    RECORD = 128,
    KEYS = 127,
    MAX_ROWS = 20000
};

static uint8_t scratch[4 * RECORD * MAX_ROWS];
static uint64_t working[100 * 1024 / sizeof(uint64_t)];
static uint32_t comparisons;

static bool read_at(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    (void)context;
    if (offset > sizeof scratch || length > sizeof scratch - offset) {
        return false;
    }
    memcpy(bytes, scratch + offset, length);
    return true;
}

static bool write_at(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    (void)context;
    if (offset > sizeof scratch || length > sizeof scratch - offset) {
        return false;
    }
    memcpy(scratch + offset, bytes, length);
    return true;
}

static int by_key(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    comparisons++;
    return left[2] - right[2];
}

static void check_order(Region result, uint32_t count)
{
    CHECK_EQUAL(count * RECORD, result.size);
    uint32_t position = 0;
    for (uint32_t key = 0; key < KEYS; key++) {
        for (uint32_t original = key; original < count; original += KEYS) {
            const uint8_t *record = scratch + result.offset + RECORD * position++;
            CHECK_EQUAL(key, record[2]);
            CHECK_EQUAL(original, builder_get32(record + 4));
        }
    }
}

static void check_merge(uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        uint8_t *record = scratch + RECORD * index;
        builder_put16(record, RECORD);
        record[2] = (uint8_t)(index % KEYS);
        builder_put32(record + 4, index);
    }
    BuilderScratch io = {read_at, write_at, NULL, sizeof scratch};
    Store store;
    store_init(&store, &io, count * RECORD);
    Arena arena;
    arena_init(&arena, working, sizeof working);
    SortJob job = {&store, &arena, {0, count * RECORD}, by_key, NULL};
    Region result;
    comparisons = 0;
    bool ok = sort_records(&job, &result);
    CHECK(ok);
    if (ok) {
        check_order(result, count);
        CHECK_EQUAL(0, arena.used);
        printf("%u rows, %u comparisons\n", count, comparisons);
        CHECK(comparisons <= 16 * count);
    }
}

static void large_merges_preserve_input_order_for_ties_with_logarithmic_work(void)
{
    /* 100 KiB yields 616 rows per run. Cover odd fan-in, full fan-in, and a second pass. */
    check_merge(16500);
    check_merge(19200);
    check_merge(MAX_ROWS);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(large_merges_preserve_input_order_for_ties_with_logarithmic_work),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
