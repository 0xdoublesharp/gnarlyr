#include "device/key_scanner.h"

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
    scanner->stable = mask;
    scanner->last_time_ms = time_ms;
    for (int pass = 0; pass < 2; pass++) {
        bool pressed = pass == 1;
        for (int key = 0; key < KEY_COUNT; key++) {
            uint8_t bit = (uint8_t)(1u << key);
            if ((changed & bit) != 0 && ((mask & bit) != 0) == pressed &&
                push(scanner, (HalKeyTransition){(Key)key, pressed, time_ms})) {
                scanner->reported ^= bit;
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

static bool release_stale(KeyScanner *scanner, HalKeyTransition *transition)
{
    uint8_t stale = (uint8_t)(scanner->reported & ~scanner->stable);
    for (int key = 0; key < KEY_COUNT; key++) {
        uint8_t bit = (uint8_t)(1u << key);
        if ((stale & bit) != 0) {
            scanner->reported &= (uint8_t)~bit;
            *transition = (HalKeyTransition){(Key)key, false, scanner->last_time_ms};
            return true;
        }
    }
    return false;
}

bool key_scanner_next(KeyScanner *scanner, HalKeyTransition *transition)
{
    if (scanner->count == 0) {
        return release_stale(scanner, transition);
    }
    *transition = scanner->queue[scanner->head];
    scanner->head = (uint8_t)((scanner->head + 1) % KEY_SCANNER_QUEUE_CAPACITY);
    scanner->count--;
    return true;
}
