#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/key.h"

enum {
    KEY_TRACKER_QUEUE_CAPACITY = 8
};

typedef enum KeyGesture {
    KEY_GESTURE_PRESS,
    KEY_GESTURE_LONG_PRESS,
    KEY_GESTURE_REPEAT
} KeyGesture;

typedef enum KeyBehavior {
    KEY_BEHAVIOR_TAP_OR_HOLD,
    KEY_BEHAVIOR_REPEAT,
    KEY_BEHAVIOR_TAP_HOLD_REPEAT,
    KEY_BEHAVIOR_HOLD_AT_RELEASE
} KeyBehavior;

typedef struct KeyEvent {
    Key key;
    KeyGesture gesture;
    uint8_t repeats;
    uint8_t chord;
    bool wheel;
} KeyEvent;

typedef struct KeyTiming {
    uint32_t long_press_ms;
    uint32_t repeat_delay_ms;
    uint32_t repeat_interval_ms;
} KeyTiming;

typedef struct KeyConfig {
    KeyTiming timing;
    KeyBehavior behaviors[KEY_COUNT];
    uint32_t long_press_ms[KEY_COUNT];
} KeyConfig;

typedef struct KeyState {
    bool held;
    uint8_t chord;
    uint8_t behavior;
    bool long_press_sent;
    bool release_queued;
    bool hold_only;
    uint32_t pressed_at_ms;
    uint32_t next_repeat_at_ms;
    uint8_t repeats;
} KeyState;

typedef struct KeyTracker {
    KeyConfig config;
    KeyState states[KEY_COUNT];
    KeyEvent queue[KEY_TRACKER_QUEUE_CAPACITY];
    uint32_t queue_start;
    uint32_t queue_length;
} KeyTracker;

void key_tracker_init(KeyTracker *tracker, const KeyConfig *config);
void key_tracker_set_behavior(KeyTracker *tracker, Key key, KeyBehavior behavior);
void key_tracker_key_down(KeyTracker *tracker, Key key, uint32_t now_ms);
void key_tracker_chord_down(KeyTracker *tracker, Key key, uint32_t now_ms, uint8_t chord);
void key_tracker_key_up(KeyTracker *tracker, Key key, uint32_t now_ms);
void key_tracker_resume(KeyTracker *tracker, Key key, uint32_t now_ms);
void key_tracker_cancel(KeyTracker *tracker, Key key);
void key_tracker_forget(KeyTracker *tracker, Key key);
void key_tracker_follow_behavior(KeyTracker *tracker, Key key);
void key_tracker_release_all(KeyTracker *tracker);
void key_tracker_update(KeyTracker *tracker, uint32_t now_ms);
bool key_tracker_next_event(KeyTracker *tracker, KeyEvent *event);
bool key_tracker_push_wheel(KeyTracker *tracker, KeyEvent event);
void key_tracker_drop_wheel(KeyTracker *tracker);

static inline bool key_tracker_has_space(const KeyTracker *tracker, uint32_t slots)
{
    return KEY_TRACKER_QUEUE_CAPACITY - tracker->queue_length >= slots;
}
