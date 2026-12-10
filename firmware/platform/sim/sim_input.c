#include "sim_input.h"

#include <stdbool.h>
#include <stddef.h>

#include "device/key_ladder.h"
#include "device/key_ladder_model.h"
#include "hal/input.h"

enum {
    TRANSITION_CAPACITY = 32
};

typedef struct KeyBinding {
    SDL_Keycode keycode;
    Key key;
} KeyBinding;

typedef struct TransitionQueue {
    HalKeyTransition items[TRANSITION_CAPACITY];
    int start;
    int length;
} TransitionQueue;

static const KeyBinding KEY_BINDINGS[] = {
    {SDLK_UP, KEY_VOLUME_DOWN}, {SDLK_DOWN, KEY_VOLUME_UP}, {SDLK_RETURN, KEY_PLAY},
    {SDLK_SPACE, KEY_PLAY},     {SDLK_m, KEY_MENU},         {SDLK_TAB, KEY_MENU},
    {SDLK_BACKSPACE, KEY_BACK}, {SDLK_ESCAPE, KEY_BACK},    {SDLK_p, KEY_POWER},
};

static TransitionQueue queue;
static uint16_t key_sequence;
#if BOARD_INPUT_HAS_WHEEL
static HalWheelEvent wheel_queue[TRANSITION_CAPACITY];
static int wheel_start;
static int wheel_length;
#endif
static KeyLadderModel ladder;
static bool ladder_ready;

static bool find_binding(SDL_Keycode keycode, Key *key)
{
    for (size_t index = 0; index < sizeof KEY_BINDINGS / sizeof KEY_BINDINGS[0]; index++) {
        if (KEY_BINDINGS[index].keycode == keycode) {
            *key = KEY_BINDINGS[index].key;
            return true;
        }
    }
    return false;
}

static void enqueue(HalKeyTransition transition)
{
    if (queue.length == TRANSITION_CAPACITY) {
        return;
    }
    transition.sequence = key_sequence++;
    queue.items[(queue.start + queue.length) % TRANSITION_CAPACITY] = transition;
    queue.length++;
}

void sim_input_handle_event(const SDL_Event *event)
{
#if BOARD_INPUT_HAS_WHEEL
    if (event->type == SDL_MOUSEWHEEL && event->wheel.y != 0 &&
        wheel_length < TRANSITION_CAPACITY) {
        int8_t step = event->wheel.y < 0 ? 1 : -1;
        wheel_queue[(wheel_start + wheel_length) % TRANSITION_CAPACITY] =
            (HalWheelEvent){.detents = step,
                            .held = (uint8_t)(ladder.held & (1u << KEY_PLAY | 1u << KEY_POWER)),
                            .dt_ms = 0,
                            .time_ms = event->wheel.timestamp,
                            .sequence = key_sequence};
        wheel_length++;
        return;
    }
#endif
    bool is_key_event = event->type == SDL_KEYDOWN || event->type == SDL_KEYUP;
    if (!is_key_event || event->key.repeat != 0) {
        return;
    }
    Key key;
    if (!find_binding(event->key.keysym.sym, &key)) {
        return;
    }
    sim_input_inject(key, event->type == SDL_KEYDOWN, event->key.timestamp);
}

void sim_input_inject(Key key, bool pressed, uint32_t time_ms)
{
    if (!ladder_ready) {
        key_ladder_model_init(&ladder);
        ladder_ready = true;
    }
    key_ladder_model_set(&ladder, key, pressed, time_ms);
    HalKeyTransition transition;
    while (key_ladder_model_next(&ladder, &transition)) {
        enqueue(transition);
    }
}

bool hal_input_next_transition(HalKeyTransition *transition)
{
    if (queue.length == 0) {
        return false;
    }
    *transition = queue.items[queue.start];
    queue.start = (queue.start + 1) % TRANSITION_CAPACITY;
    queue.length--;
    return true;
}

#if BOARD_INPUT_HAS_WHEEL
bool hal_input_next_wheel(HalWheelEvent *event)
{
    const HalKeyTransition *pending = queue.length != 0 ? &queue.items[queue.start] : NULL;
    if (wheel_length == 0 || !hal_input_wheel_precedes(&wheel_queue[wheel_start], pending)) {
        return false;
    }
    if (event != NULL) {
        *event = wheel_queue[wheel_start];
    }
    wheel_start = (wheel_start + 1) % TRANSITION_CAPACITY;
    wheel_length--;
    return true;
}

void hal_input_drop_wheel(void)
{
    wheel_start = 0;
    wheel_length = 0;
}
#endif

HalInputKind hal_input_next_event(HalInputEvent *event)
{
    HalInputKind kind = HAL_INPUT_NONE;
#if BOARD_INPUT_HAS_WHEEL
    if (hal_input_next_wheel(event != NULL ? &event->wheel : NULL)) {
        kind = HAL_INPUT_WHEEL;
    } else
#endif
    {
        HalKeyTransition transition;
        if (hal_input_next_transition(event != NULL ? &event->key : &transition)) {
            kind = HAL_INPUT_KEY;
        }
    }
    if (event != NULL) {
        event->kind = kind;
    }
    return kind;
}

bool hal_input_waiting(void)
{
#if BOARD_INPUT_HAS_WHEEL
    return queue.length != 0 || wheel_length != 0;
#else
    return queue.length != 0;
#endif
}

bool hal_input_loader_keys_held(void)
{
    return false;
}

bool hal_input_next_headset_command(HalHeadsetCommand *command)
{
    (void)command;
    return false;
}

HalHeadsetReading hal_input_headset_reading(void)
{
    return (HalHeadsetReading){.known = false};
}

void hal_input_set_headset_hold_volume(bool repeat_volume)
{
    (void)repeat_volume;
}

uint16_t hal_input_key_adc(void)
{
    return ladder_ready ? ladder.reading : KEY_LADDER_IDLE_READING;
}

bool hal_input_decode_key(uint16_t reading, Key *key)
{
    return key_ladder_decode(reading, key);
}
