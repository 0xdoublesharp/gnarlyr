#include "device/key_scanner.h"

#include "core/seam.h"

static const uint8_t POWER_MASK = 1u << KEY_POWER;

void key_scanner_init(KeyScanner *scanner)
{
    *scanner = (KeyScanner){.power_armed = false};
}

static bool push(KeyScanner *scanner, HalKeyTransition transition)
{
    if (scanner->count == KEY_SCANNER_QUEUE_CAPACITY ||
        (transition.pressed && scanner->stale_count > KEY_SCANNER_STALE_CAPACITY - KEY_COUNT)) {
        return false;
    }
    uint32_t tail = (uint32_t)(scanner->head + scanner->count) % KEY_SCANNER_QUEUE_CAPACITY;
    scanner->queue[tail] = transition;
    scanner->count++;
    return true;
}

static bool push_stale(KeyScanner *scanner, HalKeyTransition transition)
{
    if (scanner->stale_count == KEY_SCANNER_STALE_CAPACITY) {
        return false;
    }
    uint32_t tail =
        (uint32_t)(scanner->stale_head + scanner->stale_count) % KEY_SCANNER_STALE_CAPACITY;
    scanner->stale[tail] = transition;
    scanner->stale_count++;
    return true;
}

static uint8_t gate_power(KeyScanner *scanner, uint8_t mask)
{
    if (!scanner->power_armed && (mask & POWER_MASK) == 0) {
        scanner->power_armed = true;
    }
    return scanner->power_armed ? mask : (uint8_t)(mask & ~POWER_MASK);
}

static void emit_changes(KeyScanner *scanner, uint8_t mask, uint32_t time_ms)
{
    uint8_t changed = (uint8_t)(scanner->reported ^ mask);
    uint16_t sequence = scanner->sequence++;
    scanner->stable = mask;
    for (int pass = 0; pass < 2; pass++) {
        bool pressed = pass == 1;
        for (int key = 0; key < KEY_COUNT; key++) {
            uint8_t bit = (uint8_t)(1u << key);
            if ((changed & bit) != 0 && ((mask & bit) != 0) == pressed) {
                HalKeyTransition transition = {
                    .key = (Key)key, .pressed = pressed, .sequence = sequence, .time_ms = time_ms};
                if (push(scanner, transition) || (!pressed && push_stale(scanner, transition))) {
                    scanner->reported ^= bit;
                }
            }
        }
    }
}

void key_scanner_sample(KeyScanner *scanner, uint8_t pressed_mask, uint32_t time_ms)
{
    uint8_t mask = gate_power(scanner, pressed_mask);
    scanner->run = mask == scanner->last_sample && scanner->run < UINT8_MAX ? scanner->run + 1 : 1;
    scanner->last_sample = mask;
    bool pressing = (mask & ~scanner->stable) != 0;
    uint8_t needed = pressing ? KEY_SCANNER_PRESS_SAMPLES : KEY_SCANNER_RELEASE_SAMPLES;
    if (mask != scanner->stable && scanner->run >= needed) {
        emit_changes(scanner, mask, time_ms);
    }
}

static bool stale_precedes_head(const KeyScanner *scanner)
{
    if (scanner->stale_count == 0) {
        return false;
    }
    if (scanner->count == 0) {
        return true;
    }
    uint16_t stale_seq = scanner->stale[scanner->stale_head].sequence;
    uint16_t head_seq = scanner->queue[scanner->head].sequence;
    return (int16_t)(uint16_t)(stale_seq - head_seq) < 0;
}

CORE_COLD bool key_scanner_peek_sequence(const KeyScanner *scanner, uint16_t *sequence)
{
    if (stale_precedes_head(scanner)) {
        *sequence = scanner->stale[scanner->stale_head].sequence;
        return true;
    }
    if (scanner->count == 0) {
        return false;
    }
    *sequence = scanner->queue[scanner->head].sequence;
    return true;
}

bool key_scanner_next(KeyScanner *scanner, HalKeyTransition *transition)
{
    if (stale_precedes_head(scanner)) {
        *transition = scanner->stale[scanner->stale_head];
        scanner->stale_head = (uint8_t)((scanner->stale_head + 1) % KEY_SCANNER_STALE_CAPACITY);
        scanner->stale_count--;
        return true;
    }
    if (scanner->count == 0) {
        return false;
    }
    *transition = scanner->queue[scanner->head];
    scanner->head = (uint8_t)((scanner->head + 1) % KEY_SCANNER_QUEUE_CAPACITY);
    scanner->count--;
    return true;
}
