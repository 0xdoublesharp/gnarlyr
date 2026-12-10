#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/input.h"

enum {
    KEY_SCANNER_QUEUE_CAPACITY = 16,
    KEY_SCANNER_PRESS_SAMPLES = 4,
    KEY_SCANNER_RELEASE_SAMPLES = 2
};

typedef struct KeyScanner {
    uint8_t last_sample;
    uint8_t run;
    uint8_t stable;
    uint8_t reported;
    uint8_t stale_releases;
    bool power_armed;
    uint8_t head;
    uint8_t count;
    uint16_t sequence;
    uint16_t stale_sequence[KEY_COUNT];
    uint32_t stale_time_ms[KEY_COUNT];
    HalKeyTransition queue[KEY_SCANNER_QUEUE_CAPACITY];
} KeyScanner;

void key_scanner_init(KeyScanner *scanner);
void key_scanner_sample(KeyScanner *scanner, uint8_t pressed_mask, uint32_t time_ms);
bool key_scanner_next(KeyScanner *scanner, HalKeyTransition *transition);
bool key_scanner_peek_sequence(const KeyScanner *scanner, uint16_t *sequence);

static inline const HalKeyTransition *key_scanner_head(const KeyScanner *scanner)
{
    return scanner->count != 0 ? &scanner->queue[scanner->head] : NULL;
}

static inline bool key_scanner_pending(const KeyScanner *scanner)
{
    return scanner->count != 0 || scanner->stale_releases != 0 ||
           (scanner->reported & ~scanner->stable) != 0;
}
