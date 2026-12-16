#include "device/wheel_encoder.h"

#include <stddef.h>

#include "core/seam.h"

enum {
    MAX_DT_MS = 0xFFFFu,
    MAX_COALESCED_DETENTS = 16,
    FAST_MS = 55,
    BRISK_MS = 95
};

static const int8_t TRANSITION[16] = {
    0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0,
};

static int acceleration_band(uint16_t dt)
{
    return dt == 0 || dt >= BRISK_MS ? 0 : dt < FAST_MS ? 2 : 1;
}

CORE_COLD __attribute__((noinline)) static void push_detent(WheelEncoder *encoder, int8_t direction,
                                                            uint32_t now_ms)
{
    uint32_t elapsed = encoder->last_detent_ms == 0 ? 0u : now_ms - encoder->last_detent_ms;
    uint16_t dt = elapsed > MAX_DT_MS ? (uint16_t)MAX_DT_MS : (uint16_t)elapsed;
    encoder->last_detent_ms = now_ms;
    if (encoder->count > 0) {
        uint8_t tail =
            (uint8_t)((encoder->head + encoder->count - 1u) & (WHEEL_ENCODER_CAPACITY - 1u));
        HalWheelEvent *last = &encoder->queue[tail];
        int sum = (int)last->detents + (int)direction;
        if (last->sequence == encoder->sequence && (last->detents > 0) == (direction > 0) &&
            acceleration_band(last->dt_ms) == acceleration_band(dt) &&
            sum >= -MAX_COALESCED_DETENTS && sum <= MAX_COALESCED_DETENTS) {
            last->detents = (int8_t)sum;
            last->dt_ms = dt;
            last->time_ms = now_ms;
            return;
        }
    }
    if (encoder->count < WHEEL_ENCODER_CAPACITY) {
        uint8_t slot = (uint8_t)((encoder->head + encoder->count) & (WHEEL_ENCODER_CAPACITY - 1u));
        encoder->queue[slot] = (HalWheelEvent){.detents = direction,
                                               .held = encoder->held,
                                               .dt_ms = dt,
                                               .time_ms = now_ms,
                                               .sequence = encoder->sequence};
        encoder->count++;
    }
}

CORE_COLD void wheel_encoder_init(WheelEncoder *encoder)
{
    *encoder = (WheelEncoder){0};
}

CORE_COLD void wheel_encoder_clear_queue(WheelEncoder *encoder)
{
    encoder->head = 0;
    encoder->count = 0;
}

void wheel_encoder_sample(WheelEncoder *encoder, bool pin_a, bool pin_b, uint32_t now_ms)
{
    uint8_t next = (uint8_t)((pin_a ? 2u : 0u) | (pin_b ? 1u : 0u));
    if (next == encoder->state && encoder->started) {
        return;
    }
    if (!encoder->started) {
        encoder->state = next;
        encoder->rest = next;
        encoder->started = true;
        return;
    }
    int8_t step = TRANSITION[(encoder->state << 2) | next];
    int quarter_steps = step == 0 ? 0 : encoder->quarter_steps + step;
    encoder->state = next;
    bool resting = next == encoder->rest;
    if (quarter_steps >= WHEEL_ENCODER_QUARTER_STEPS ||
        quarter_steps <= -WHEEL_ENCODER_QUARTER_STEPS ||
        (resting && (quarter_steps >= 2 || quarter_steps <= -2))) {
        push_detent(encoder, quarter_steps > 0 ? 1 : -1, now_ms);
        quarter_steps = 0;
    } else if (resting) {
        quarter_steps = 0;
    }
    encoder->quarter_steps = (int8_t)quarter_steps;
}

bool wheel_encoder_pending(const WheelEncoder *encoder)
{
    return encoder->count != 0;
}

CORE_COLD bool wheel_encoder_next_before(WheelEncoder *encoder, HalWheelEvent *event, bool has_key,
                                         uint16_t key_sequence)
{
    if (encoder->count == 0 ||
        !hal_input_wheel_precedes_sequence(&encoder->queue[encoder->head], has_key, key_sequence)) {
        return false;
    }
    if (event != NULL) {
        *event = encoder->queue[encoder->head];
    }
    encoder->head = (uint8_t)((encoder->head + 1u) & (WHEEL_ENCODER_CAPACITY - 1u));
    encoder->count--;
    return true;
}

CORE_COLD bool wheel_encoder_next(WheelEncoder *encoder, HalWheelEvent *event,
                                  const HalKeyTransition *pending_key)
{
    return wheel_encoder_next_before(encoder, event, pending_key != NULL,
                                     pending_key != NULL ? pending_key->sequence : 0);
}
