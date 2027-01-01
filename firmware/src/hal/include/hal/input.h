#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/key.h"

typedef struct HalKeyTransition {
    Key key;
    bool pressed;
    uint16_t sequence;
    uint32_t time_ms;
} HalKeyTransition;

typedef enum HalHeadsetButton {
    HAL_HEADSET_BUTTON_NONE,
    HAL_HEADSET_BUTTON_PLAY,
    HAL_HEADSET_BUTTON_VOLUME_UP,
    HAL_HEADSET_BUTTON_VOLUME_DOWN
} HalHeadsetButton;

typedef enum HalHeadsetCommand {
    HAL_HEADSET_TOGGLE_PAUSE,
    HAL_HEADSET_NEXT,
    HAL_HEADSET_PREVIOUS,
    HAL_HEADSET_VOLUME_UP,
    HAL_HEADSET_VOLUME_DOWN
} HalHeadsetCommand;

typedef struct HalHeadsetReading {
    bool known;
    uint16_t level;
    HalHeadsetButton button;
    bool no_mic;
    bool dipped;
    uint16_t lowest;
    uint16_t dip_ms;
    uint8_t dips;
} HalHeadsetReading;

enum {
    HAL_WHEEL_NAV = 1u << KEY_VOLUME_DOWN,
    HAL_WHEEL_MODIFIERS = HAL_WHEEL_NAV | (1u << KEY_PLAY) | (1u << KEY_POWER),
    HAL_WHEEL_HOLD_MS = 600
};

typedef struct HalWheelEvent {
    int8_t detents;
    uint8_t held;
    uint16_t dt_ms;
    uint32_t time_ms;
    uint16_t sequence;
} HalWheelEvent;

typedef enum HalInputKind {
    HAL_INPUT_NONE,
    HAL_INPUT_KEY,
    HAL_INPUT_WHEEL
} HalInputKind;

typedef struct HalInputEvent {
    HalInputKind kind;
    union {
        HalKeyTransition key;
        HalWheelEvent wheel;
    };
} HalInputEvent;

static inline bool hal_input_wheel_precedes_sequence(const HalWheelEvent *wheel, bool has_key,
                                                     uint16_t key_sequence)
{
    return !has_key || (int16_t)(uint16_t)(wheel->sequence - key_sequence) <= 0;
}

static inline bool hal_input_wheel_precedes(const HalWheelEvent *wheel, const HalKeyTransition *key)
{
    return hal_input_wheel_precedes_sequence(wheel, key != NULL, key != NULL ? key->sequence : 0);
}

HalInputKind hal_input_next_event(HalInputEvent *event);
bool hal_input_next_transition(HalKeyTransition *transition);
#if BOARD_INPUT_HAS_WHEEL
bool hal_input_next_wheel(HalWheelEvent *event);
void hal_input_drop_wheel(void);
#else
static inline bool hal_input_next_wheel(HalWheelEvent *event)
{
    (void)event;
    return false;
}
static inline void hal_input_drop_wheel(void)
{
}
#endif
bool hal_input_waiting(void);
bool hal_input_loader_keys_held(void);
bool hal_input_next_headset_command(HalHeadsetCommand *command);
HalHeadsetReading hal_input_headset_reading(void);
void hal_input_set_headset_hold_volume(bool repeat_volume);

uint16_t hal_input_key_adc(void);
bool hal_input_decode_key(uint16_t reading, Key *key);
