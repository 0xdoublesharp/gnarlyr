#include "device/wheel_encoder.h"

#include <stddef.h>

#include "core/seam.h"
#include "core/wheel_turn.h"

enum {
    MAX_DT_MS = 0xFFFFu,
    MAX_COALESCED_DETENTS = 16,
    UNSYNCED = 0,
    REST_A,
    REST_B,
    A_VIA_LOW,
    A_VIA_HIGH,
    B_VIA_LOW,
    B_VIA_HIGH
};

// Half-step quadrature with detents at 01 and 10. A diagonal between intermediate
// samples invalidates the path until the original intermediate level returns.
static const uint8_t PHASE[][4] = {
    [UNSYNCED] = {UNSYNCED, REST_A, REST_B, UNSYNCED},
    [REST_A] = {A_VIA_LOW, REST_A, REST_B, A_VIA_HIGH},
    [REST_B] = {B_VIA_LOW, REST_A, REST_B, B_VIA_HIGH},
    [A_VIA_LOW] = {A_VIA_LOW, REST_A, REST_B, A_VIA_LOW},
    [A_VIA_HIGH] = {A_VIA_HIGH, REST_A, REST_B, A_VIA_HIGH},
    [B_VIA_LOW] = {B_VIA_LOW, REST_A, REST_B, B_VIA_LOW},
    [B_VIA_HIGH] = {B_VIA_HIGH, REST_A, REST_B, B_VIA_HIGH},
};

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

static int8_t arrival(const WheelEncoder *encoder, uint8_t rest, uint32_t now_ms)
{
    uint8_t phase = encoder->phase;
    if (phase == UNSYNCED || (phase <= REST_B && phase == rest)) {
        return 0;
    }
    // Preserve missed-edge recovery only for direct rest-to-rest jumps in a spin.
    if (phase <= REST_B) {
        return now_ms - encoder->last_detent_ms < WHEEL_REGRIP_MS ? encoder->direction : 0;
    }
    bool high = phase == A_VIA_HIGH || phase == B_VIA_HIGH;
    if ((phase <= A_VIA_HIGH) == (rest == REST_A) || high != (encoder->state == 3)) {
        return 0;
    }
    return high == (rest == REST_B) ? 1 : -1;
}

void wheel_encoder_sample(WheelEncoder *encoder, bool pin_a, bool pin_b, uint32_t now_ms)
{
    uint8_t next = (uint8_t)((pin_a ? 2u : 0u) | (pin_b ? 1u : 0u));
    uint8_t phase = PHASE[encoder->phase][next];
    if (phase == REST_A || phase == REST_B) {
        int8_t direction = arrival(encoder, phase, now_ms);
        if (direction != 0) {
            encoder->direction = direction;
            push_detent(encoder, direction, now_ms);
        }
    }
    encoder->started = true;
    encoder->phase = phase;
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
