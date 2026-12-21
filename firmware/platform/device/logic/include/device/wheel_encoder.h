#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/input.h"

enum {
    WHEEL_ENCODER_CAPACITY = 8,
    WHEEL_ENCODER_QUARTER_STEPS = 4,
    WHEEL_ENCODER_SETTLE_MS = 500
};

typedef struct WheelEncoder {
    uint8_t state;
    int8_t quarter_steps;
    bool started;
    uint8_t rest;
    uint8_t held;
    uint16_t sequence;
    uint32_t moved_ms;
    uint32_t last_detent_ms;
    HalWheelEvent queue[WHEEL_ENCODER_CAPACITY];
    uint8_t head;
    uint8_t count;
} WheelEncoder;

void wheel_encoder_init(WheelEncoder *encoder);
void wheel_encoder_clear_queue(WheelEncoder *encoder);
void wheel_encoder_sample(WheelEncoder *encoder, bool pin_a, bool pin_b, uint32_t now_ms);
bool wheel_encoder_pending(const WheelEncoder *encoder);
bool wheel_encoder_next_before(WheelEncoder *encoder, HalWheelEvent *event, bool has_key,
                               uint16_t key_sequence);
bool wheel_encoder_next(WheelEncoder *encoder, HalWheelEvent *event,
                        const HalKeyTransition *pending_key);
