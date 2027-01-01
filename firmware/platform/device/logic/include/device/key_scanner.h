#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/input.h"

enum {
    KEY_SCANNER_QUEUE_CAPACITY = 16,
    KEY_SCANNER_STALE_CAPACITY = 16,
    KEY_SCANNER_PRESS_SAMPLES = 4,
    KEY_SCANNER_RELEASE_SAMPLES = 2
};

typedef struct KeyScanner {
    uint8_t last_sample;
    uint8_t run;
    uint8_t stable;
    uint8_t reported;
    bool power_armed;
    uint8_t head;
    uint8_t count;
    uint8_t stale_head;
    uint8_t stale_count;
    uint16_t sequence;
    HalKeyTransition stale[KEY_SCANNER_STALE_CAPACITY];
    HalKeyTransition queue[KEY_SCANNER_QUEUE_CAPACITY];
} KeyScanner;

static inline bool wheel_side_key(uint16_t reading, Key *key)
{
    if (reading < 50u) {
        *key = KEY_VOLUME_UP;
        return true;
    }
    if (reading >= 100u && reading < 200u) {
        *key = KEY_VOLUME_DOWN;
        return true;
    }
    return false;
}

// A side key replaces a held Center instead of joining it. key_chord_take() starts a chord only
// when Play is released in the same sample that presses Volume, and drops the Play press that
// returns with the Volume release, so OR-ing the two keys here would break Center + Volume.
static inline uint8_t wheel_pressed_keys(bool center, uint16_t reading)
{
    uint8_t mask = center ? (uint8_t)(1u << KEY_PLAY) : 0;
    Key key;
    if (wheel_side_key(reading, &key)) {
        mask = (uint8_t)(1u << key);
    }
    return mask;
}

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
    return scanner->count != 0 || scanner->stale_count != 0;
}
