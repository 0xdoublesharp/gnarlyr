#include "device/wheel_encoder.h"

#include <stddef.h>

#include "core/seam.h"
#include "core/wheel_turn.h"

enum {
    MAX_DT_MS = 0xFFFFu,
    MAX_COALESCED_DETENTS = 16,
    UNKNOWN = 0xFF
};

static const int8_t TRANSITION[16] = {
    0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0,
};

static bool rests_at(uint8_t state)
{
    return state == 1 || state == 2;
}

static int acceleration_band(uint16_t dt)
{
    return dt == 0 || dt >= WHEEL_BRISK_MS ? 0 : dt < WHEEL_FAST_MS ? 2 : 1;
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

static int8_t direction_of(const WheelEncoder *encoder, uint8_t next, uint32_t now_ms)
{
    int8_t step = TRANSITION[(encoder->state << 2) | next];
    bool spinning = now_ms - encoder->last_detent_ms < WHEEL_REGRIP_MS;
    return step == 0 && spinning ? encoder->direction : step;
}

static void arrive(WheelEncoder *encoder, uint8_t next, uint32_t now_ms)
{
    int8_t direction = direction_of(encoder, next, now_ms);
    bool clicked = encoder->rest != UNKNOWN && encoder->rest != next && direction != 0;
    encoder->rest = next;
    if (clicked) {
        encoder->direction = direction;
        push_detent(encoder, direction, now_ms);
    }
}

void wheel_encoder_sample(WheelEncoder *encoder, bool pin_a, bool pin_b, uint32_t now_ms)
{
    uint8_t next = (uint8_t)((pin_a ? 2u : 0u) | (pin_b ? 1u : 0u));
    if (!encoder->started) {
        encoder->started = true;
        encoder->rest = rests_at(next) ? next : UNKNOWN;
    } else if (next != encoder->state && rests_at(next)) {
        arrive(encoder, next, now_ms);
    }
    encoder->state = next;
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
