#pragma once

#include <stdint.h>

enum {
    SORT_FOLD_BLOCK_COUNT = 37,
    CASE_FOLD_BLOCK_COUNT = 10,
    FOLD_BLOCK_RUNS = 32,
    FOLD_LONG_GAP = 3,
    FOLD_LONG_COUNT = 7,
    FOLD_RUN_DELTA = 0,
    FOLD_RUN_SAME = 1,
    FOLD_RUN_DELETE = 2,
    FOLD_RUN_TEXT = 3
};

typedef struct FoldBlock {
    uint16_t first;
    uint16_t offset;
} FoldBlock;

extern const FoldBlock SORT_FOLD_BLOCKS[SORT_FOLD_BLOCK_COUNT];
extern const uint8_t SORT_FOLD_BYTES[];
extern const FoldBlock CASE_FOLD_BLOCKS[CASE_FOLD_BLOCK_COUNT];
extern const uint8_t CASE_FOLD_BYTES[];
