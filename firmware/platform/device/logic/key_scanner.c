#include "device/key_scanner.h"

#include "core/seam.h"

static const uint8_t POWER_MASK = 1u << KEY_POWER;

void key_scanner_init(KeyScanner *scanner)
{
    *scanner = (KeyScanner){.power_armed = false};
}

static bool push(KeyScanner *scanner, HalKeyTransition transition)
{
    if (scanner->count == KEY_SCANNER_QUEUE_CAPACITY) {
        return false;
    }
    uint32_t tail = (uint32_t)(scanner->head + scanner->count) % KEY_SCANNER_QUEUE_CAPACITY;
    scanner->queue[tail] = transition;
    scanner->count++;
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
                if (push(scanner, (HalKeyTransition){.key = (Key)key,
                                                     .pressed = pressed,
                                                     .sequence = sequence,
                                                     .time_ms = time_ms})) {
                    scanner->reported ^= bit;
                } else if (!pressed && (scanner->stale_releases & bit) == 0) {
                    scanner->stale_releases |= bit;
                    scanner->stale_sequence[key] = sequence;
                    scanner->stale_time_ms[key] = time_ms;
                    scanner->reported &= (uint8_t)~bit;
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

CORE_COLD static int next_stale_key(const KeyScanner *scanner)
{
    uint8_t stale = scanner->stale_releases;
    if (stale == 0) {
        if (scanner->count != 0) {
            return -1;
        }
        stale = (uint8_t)(scanner->reported & ~scanner->stable);
        if (stale == 0) {
            return -1;
        }
    }
    int best = -1;
    for (int key = 0; key < KEY_COUNT; key++) {
        if ((stale & (uint8_t)(1u << key)) == 0) {
            continue;
        }
        if (best < 0 ||
            (int16_t)(uint16_t)(scanner->stale_sequence[key] - scanner->stale_sequence[best]) < 0) {
            best = key;
        }
    }
    if (best >= 0 && scanner->count != 0) {
        uint16_t head = scanner->queue[scanner->head].sequence;
        if ((int16_t)(uint16_t)(scanner->stale_sequence[best] - head) >= 0) {
            return -1;
        }
    }
    return best;
}

CORE_COLD bool key_scanner_peek_sequence(const KeyScanner *scanner, uint16_t *sequence)
{
    int key = next_stale_key(scanner);
    if (key >= 0) {
        *sequence = scanner->stale_sequence[key];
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
    int key = next_stale_key(scanner);
    if (key >= 0) {
        uint8_t bit = (uint8_t)(1u << key);
        if ((scanner->stale_releases & bit) != 0) {
            scanner->stale_releases &= (uint8_t)~bit;
        } else {
            scanner->reported &= (uint8_t)~bit;
        }
        *transition = (HalKeyTransition){.key = (Key)key,
                                         .pressed = false,
                                         .sequence = scanner->stale_sequence[key],
                                         .time_ms = scanner->stale_time_ms[key]};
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
