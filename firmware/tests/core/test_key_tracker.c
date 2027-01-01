#include "check.h"
#include "core/key_tracker.h"

enum {
    LONG_PRESS_MS = 600,
    REPEAT_DELAY_MS = 400,
    REPEAT_INTERVAL_MS = 100,
    NO_EVENT = -1
};

static KeyTracker make_tracker(void)
{
    KeyConfig config = {
        .long_press_ms = {[KEY_POWER] = 2000},
        .timing = {LONG_PRESS_MS, REPEAT_DELAY_MS, REPEAT_INTERVAL_MS},
        .behaviors =
            {
                [KEY_VOLUME_UP] = KEY_BEHAVIOR_REPEAT,
                [KEY_VOLUME_DOWN] = KEY_BEHAVIOR_REPEAT,
                [KEY_PLAY] = KEY_BEHAVIOR_TAP_OR_HOLD,
                [KEY_MENU] = KEY_BEHAVIOR_TAP_OR_HOLD,
                [KEY_BACK] = KEY_BEHAVIOR_TAP_OR_HOLD,
                [KEY_POWER] = KEY_BEHAVIOR_TAP_OR_HOLD,
            },
    };
    KeyTracker tracker;
    key_tracker_init(&tracker, &config);
    return tracker;
}

static int next_gesture(KeyTracker *tracker, Key expected_key)
{
    KeyEvent event;
    if (!key_tracker_next_event(tracker, &event)) {
        return NO_EVENT;
    }
    CHECK_EQUAL(expected_key, event.key);
    return (int)event.gesture;
}

static void tap_emits_press_on_release(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_update(&tracker, 1100);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
    key_tracker_key_up(&tracker, KEY_PLAY, 1150);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_PLAY));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void a_resumed_hold_gives_only_its_long_press(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_resume(&tracker, KEY_POWER, 1000);
    key_tracker_update(&tracker, 2999);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
    key_tracker_key_up(&tracker, KEY_POWER, 2500);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
    key_tracker_resume(&tracker, KEY_POWER, 4000);
    key_tracker_update(&tracker, 6000);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_POWER));
    key_tracker_key_up(&tracker, KEY_POWER, 6100);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
    key_tracker_key_down(&tracker, KEY_POWER, 7000);
    key_tracker_key_up(&tracker, KEY_POWER, 7100);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_POWER));
}

static void a_chorded_key_ignores_its_own_long_press_time(void)
{
    KeyTracker tracker = make_tracker();
    tracker.config.long_press_ms[KEY_VOLUME_UP] = 400;
    key_tracker_set_behavior(&tracker, KEY_VOLUME_UP, KEY_BEHAVIOR_TAP_HOLD_REPEAT);
    key_tracker_chord_down(&tracker, KEY_VOLUME_UP, 1000, KEY_CHORD_MENU);
    key_tracker_update(&tracker, 1599);
    KeyEvent event;
    while (key_tracker_next_event(&tracker, &event)) {
        CHECK(event.gesture != KEY_GESTURE_LONG_PRESS);
    }
    key_tracker_update(&tracker, 1600);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void holding_past_threshold_emits_one_long_press(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_MENU, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + 500);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_MENU));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_MENU));
}

static void release_after_long_press_emits_nothing(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_BACK, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    key_tracker_key_up(&tracker, KEY_BACK, 1000 + LONG_PRESS_MS + 50);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_BACK));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_BACK));
}

static void late_release_without_update_emits_long_press(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_key_up(&tracker, KEY_PLAY, 1000 + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_PLAY));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void repeat_key_emits_press_on_down(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1050);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void repeat_key_repeats_after_delay_then_every_interval(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_DOWN, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_DOWN));
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS - 1);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_DOWN));
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_DOWN));
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS + REPEAT_INTERVAL_MS - 1);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_DOWN));
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS + REPEAT_INTERVAL_MS);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_DOWN));
}

static void releasing_a_repeat_key_stops_repeats(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1100);
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS * 3);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_second_down_while_held_is_ignored(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1010);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_release_without_press_is_ignored(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_up(&tracker, KEY_PLAY, 1000);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void keys_are_tracked_independently(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_key_down(&tracker, KEY_BACK, 1100);
    key_tracker_key_up(&tracker, KEY_BACK, 1200);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_BACK));
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_PLAY));
}

static void a_full_queue_keeps_the_oldest_events(void)
{
    KeyTracker tracker = make_tracker();
    for (uint32_t index = 0; index < KEY_TRACKER_QUEUE_CAPACITY + 3; index++) {
        uint32_t now_ms = 1000 + index * 10;
        Key key = index < KEY_TRACKER_QUEUE_CAPACITY ? KEY_PLAY : KEY_MENU;
        key_tracker_key_down(&tracker, key, now_ms);
        key_tracker_key_up(&tracker, key, now_ms + 1);
    }
    for (uint32_t index = 0; index < KEY_TRACKER_QUEUE_CAPACITY; index++) {
        CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_PLAY));
    }
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void repeat_timing_survives_clock_wraparound(void)
{
    KeyTracker tracker = make_tracker();
    uint32_t pressed_at_ms = UINT32_MAX - 100;
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, pressed_at_ms);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, pressed_at_ms + 50);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, pressed_at_ms + REPEAT_DELAY_MS - 1);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, pressed_at_ms + REPEAT_DELAY_MS);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void long_press_timing_survives_clock_wraparound(void)
{
    KeyTracker tracker = make_tracker();
    uint32_t pressed_at_ms = UINT32_MAX - 100;
    key_tracker_key_down(&tracker, KEY_MENU, pressed_at_ms);
    key_tracker_update(&tracker, pressed_at_ms + 50);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_MENU));
    key_tracker_update(&tracker, pressed_at_ms + LONG_PRESS_MS - 1);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_MENU));
    key_tracker_update(&tracker, pressed_at_ms + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_MENU));
}

static void a_press_stamped_after_the_update_time_is_not_a_long_press(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_POWER, 1005);
    key_tracker_update(&tracker, 1000);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
    key_tracker_key_up(&tracker, KEY_POWER, 1100);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_POWER));
}

static KeyTracker hold_repeat_tracker(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_set_behavior(&tracker, KEY_VOLUME_UP, KEY_BEHAVIOR_TAP_HOLD_REPEAT);
    return tracker;
}

static void a_hold_repeat_key_taps_on_release(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_update(&tracker, 1000 + REPEAT_DELAY_MS);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1000 + REPEAT_DELAY_MS + 10);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_held_hold_repeat_key_long_presses_then_repeats(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + REPEAT_INTERVAL_MS - 1);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + REPEAT_INTERVAL_MS);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1000 + LONG_PRESS_MS + REPEAT_INTERVAL_MS + 10);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_hold_repeat_release_stamped_before_its_long_press_is_a_tap(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + 40);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1000 + LONG_PRESS_MS - 50);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void hold_repeats_count_up_from_the_long_press(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    KeyEvent event;
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, event.gesture);
    CHECK_EQUAL(0, event.repeats);
    for (int count = 1; count <= 3; count++) {
        key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + (uint32_t)count * REPEAT_INTERVAL_MS);
        CHECK(key_tracker_next_event(&tracker, &event));
        CHECK_EQUAL(KEY_GESTURE_REPEAT, event.gesture);
        CHECK_EQUAL(count, event.repeats);
    }
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 2000);
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 3000);
    key_tracker_update(&tracker, 3000 + LONG_PRESS_MS);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(0, event.repeats);
}

static void forgetting_a_key_withdraws_only_its_latest_release(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_key_up(&tracker, KEY_PLAY, 1050);
    key_tracker_key_down(&tracker, KEY_PLAY, 1100);
    key_tracker_key_up(&tracker, KEY_PLAY, 1150);
    key_tracker_forget(&tracker, KEY_PLAY);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_PLAY));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void forgetting_a_key_leaves_other_keys_newer_events(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_key_up(&tracker, KEY_PLAY, 1050);
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1060);
    key_tracker_key_down(&tracker, KEY_PLAY, 1100);
    key_tracker_forget(&tracker, KEY_PLAY);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_PLAY));
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1110);
    key_tracker_update(&tracker, 1100 + LONG_PRESS_MS);
    key_tracker_key_up(&tracker, KEY_PLAY, 1100 + LONG_PRESS_MS + 10);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void releasing_every_key_forgets_holds_and_queued_events(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_release_all(&tracker);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    key_tracker_key_up(&tracker, KEY_PLAY, 1000 + LONG_PRESS_MS + 10);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void changing_a_behavior_while_a_key_is_held_leaves_that_press_alone(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    key_tracker_set_behavior(&tracker, KEY_VOLUME_UP, KEY_BEHAVIOR_REPEAT);
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1050);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 2000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_chord_press_marks_its_own_events_only(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_chord_down(&tracker, KEY_VOLUME_UP, 1000, KEY_CHORD_MENU);
    KeyEvent event;
    CHECK(!key_tracker_next_event(&tracker, &event));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1050);
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1100);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_PRESS, event.gesture);
    CHECK_EQUAL(KEY_CHORD_MENU, event.chord);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_PRESS, event.gesture);
    CHECK_EQUAL(KEY_CHORD_NONE, event.chord);
}

static void a_hold_decided_at_release_waits_for_the_key_to_let_go(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_set_behavior(&tracker, KEY_MENU, KEY_BEHAVIOR_HOLD_AT_RELEASE);
    key_tracker_key_down(&tracker, KEY_MENU, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS * 3);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_MENU));
    key_tracker_key_up(&tracker, KEY_MENU, 1000 + LONG_PRESS_MS * 3);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_MENU));
    key_tracker_key_down(&tracker, KEY_MENU, 5000);
    key_tracker_update(&tracker, 5050);
    key_tracker_key_up(&tracker, KEY_MENU, 5100);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_MENU));
}

static void forgetting_a_hold_decided_at_release_drops_it(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_set_behavior(&tracker, KEY_PLAY, KEY_BEHAVIOR_HOLD_AT_RELEASE);
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS * 2);
    key_tracker_key_up(&tracker, KEY_PLAY, 1000 + LONG_PRESS_MS * 2);
    key_tracker_forget(&tracker, KEY_PLAY);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void a_held_key_follows_a_new_behavior_until_its_hold_is_sent(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_set_behavior(&tracker, KEY_PLAY, KEY_BEHAVIOR_TAP_OR_HOLD);
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_set_behavior(&tracker, KEY_PLAY, KEY_BEHAVIOR_HOLD_AT_RELEASE);
    key_tracker_follow_behavior(&tracker, KEY_PLAY);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS * 2);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
    key_tracker_key_up(&tracker, KEY_PLAY, 1000 + LONG_PRESS_MS * 2);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_PLAY));
    key_tracker_set_behavior(&tracker, KEY_PLAY, KEY_BEHAVIOR_TAP_OR_HOLD);
    key_tracker_key_down(&tracker, KEY_PLAY, 5000);
    key_tracker_update(&tracker, 5000 + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_PLAY));
    key_tracker_set_behavior(&tracker, KEY_PLAY, KEY_BEHAVIOR_HOLD_AT_RELEASE);
    key_tracker_follow_behavior(&tracker, KEY_PLAY);
    key_tracker_key_up(&tracker, KEY_PLAY, 5000 + LONG_PRESS_MS * 2);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_PLAY));
}

static void changing_a_behavior_leaves_other_keys_alone(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_DOWN, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_DOWN));
}

static void a_key_with_its_own_long_press_time_waits_for_it(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_POWER, 1000);
    key_tracker_update(&tracker, 2500);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
    key_tracker_update(&tracker, 3000);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_POWER));
}

static void a_release_before_its_own_long_press_time_is_a_tap(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_POWER, 1000);
    key_tracker_update(&tracker, 2000);
    key_tracker_key_up(&tracker, KEY_POWER, 2500);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_POWER));
}

static void keys_without_their_own_time_use_the_shared_one(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_PLAY, 1000);
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_PLAY));
}

static KeyTracker tracker_with_timing(KeyTiming timing)
{
    KeyTracker original = make_tracker();
    KeyConfig config = original.config;
    config.timing = timing;
    KeyTracker tracker;
    key_tracker_init(&tracker, &config);
    return tracker;
}

static void maximum_shared_long_press_delay_is_not_immediate(void)
{
    KeyTracker tracker =
        tracker_with_timing((KeyTiming){UINT32_MAX, REPEAT_DELAY_MS, REPEAT_INTERVAL_MS});
    key_tracker_key_down(&tracker, KEY_MENU, 1000);
    key_tracker_update(&tracker, 1000);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_MENU));
    key_tracker_update(&tracker, 1000 + UINT32_C(0x7fffffff));
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_MENU));
}

static void maximum_per_key_long_press_delay_is_not_immediate(void)
{
    KeyTracker original = make_tracker();
    KeyConfig config = original.config;
    config.long_press_ms[KEY_POWER] = UINT32_MAX;
    KeyTracker tracker;
    key_tracker_init(&tracker, &config);
    key_tracker_key_down(&tracker, KEY_POWER, 1000);
    key_tracker_update(&tracker, 1000);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_POWER));
}

static void maximum_repeat_delay_is_not_immediate(void)
{
    KeyTracker tracker =
        tracker_with_timing((KeyTiming){LONG_PRESS_MS, UINT32_MAX, REPEAT_INTERVAL_MS});
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1000);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void maximum_repeat_interval_is_not_immediate(void)
{
    KeyTracker tracker = tracker_with_timing((KeyTiming){LONG_PRESS_MS, 1, UINT32_MAX});
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1001);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1001);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void slow_consumers_receive_only_the_newest_volume_repeat(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    for (int step = 0; step < 20; step++) {
        key_tracker_update(&tracker, 1400 + (uint32_t)step * REPEAT_INTERVAL_MS);
    }
    CHECK_EQUAL(1, tracker.queue_length);
    CHECK_EQUAL(KEY_GESTURE_REPEAT, next_gesture(&tracker, KEY_VOLUME_UP));
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void released_volume_keys_do_not_deliver_stale_repeats(void)
{
    KeyTracker tracker = make_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(KEY_GESTURE_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
    key_tracker_update(&tracker, 1400);
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1401);
    CHECK_EQUAL(NO_EVENT, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_due_long_press_waits_for_a_full_wheel_queue_instead_of_dropping(void)
{
    KeyTracker tracker = hold_repeat_tracker();
    key_tracker_key_down(&tracker, KEY_VOLUME_UP, 1000);
    for (int index = 0; index < KEY_TRACKER_QUEUE_CAPACITY; index++) {
        CHECK(key_tracker_push_wheel(
            &tracker, (KeyEvent){.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS}));
    }
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS);
    for (int index = 0; index < KEY_TRACKER_QUEUE_CAPACITY; index++) {
        KeyEvent event = {0};
        CHECK(key_tracker_next_event(&tracker, &event));
        CHECK(event.wheel);
    }
    key_tracker_update(&tracker, 1000 + LONG_PRESS_MS + 10);
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, next_gesture(&tracker, KEY_VOLUME_UP));
}

static void a_tap_hold_chord_uses_its_long_press_time_and_repeats(void)
{
    KeyTracker tracker = make_tracker();
    KeyEvent event;
    key_tracker_chord_down(&tracker, KEY_VOLUME_UP, 1000, KEY_CHORD_TAP_HOLD);
    CHECK(!key_tracker_next_event(&tracker, &event));
    key_tracker_update(&tracker, 1699);
    CHECK(!key_tracker_next_event(&tracker, &event));
    key_tracker_update(&tracker, 1700);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_LONG_PRESS, event.gesture);
    CHECK_EQUAL(KEY_CHORD_TAP_HOLD, event.chord);
    key_tracker_update(&tracker, 1700 + REPEAT_INTERVAL_MS);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_REPEAT, event.gesture);
    CHECK_EQUAL(KEY_CHORD_TAP_HOLD, event.chord);
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 1700 + REPEAT_INTERVAL_MS + 20);
    CHECK(!key_tracker_next_event(&tracker, &event));

    key_tracker_chord_down(&tracker, KEY_VOLUME_UP, 3000, KEY_CHORD_TAP_HOLD);
    key_tracker_update(&tracker, 3400);
    CHECK(!key_tracker_next_event(&tracker, &event));
    key_tracker_key_up(&tracker, KEY_VOLUME_UP, 3400);
    CHECK(key_tracker_next_event(&tracker, &event));
    CHECK_EQUAL(KEY_GESTURE_PRESS, event.gesture);
    CHECK_EQUAL(KEY_CHORD_TAP_HOLD, event.chord);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_key_with_its_own_long_press_time_waits_for_it),
        TEST_CASE(a_chorded_key_ignores_its_own_long_press_time),
        TEST_CASE(a_resumed_hold_gives_only_its_long_press),
        TEST_CASE(a_release_before_its_own_long_press_time_is_a_tap),
        TEST_CASE(keys_without_their_own_time_use_the_shared_one),
        TEST_CASE(tap_emits_press_on_release),
        TEST_CASE(slow_consumers_receive_only_the_newest_volume_repeat),
        TEST_CASE(released_volume_keys_do_not_deliver_stale_repeats),
        TEST_CASE(hold_repeats_count_up_from_the_long_press),
        TEST_CASE(a_hold_repeat_release_stamped_before_its_long_press_is_a_tap),
        TEST_CASE(forgetting_a_key_withdraws_only_its_latest_release),
        TEST_CASE(forgetting_a_key_leaves_other_keys_newer_events),
        TEST_CASE(releasing_every_key_forgets_holds_and_queued_events),
        TEST_CASE(changing_a_behavior_while_a_key_is_held_leaves_that_press_alone),
        TEST_CASE(a_chord_press_marks_its_own_events_only),
        TEST_CASE(a_hold_decided_at_release_waits_for_the_key_to_let_go),
        TEST_CASE(forgetting_a_hold_decided_at_release_drops_it),
        TEST_CASE(a_held_key_follows_a_new_behavior_until_its_hold_is_sent),
        TEST_CASE(holding_past_threshold_emits_one_long_press),
        TEST_CASE(release_after_long_press_emits_nothing),
        TEST_CASE(late_release_without_update_emits_long_press),
        TEST_CASE(repeat_key_emits_press_on_down),
        TEST_CASE(repeat_key_repeats_after_delay_then_every_interval),
        TEST_CASE(releasing_a_repeat_key_stops_repeats),
        TEST_CASE(a_second_down_while_held_is_ignored),
        TEST_CASE(a_release_without_press_is_ignored),
        TEST_CASE(keys_are_tracked_independently),
        TEST_CASE(a_full_queue_keeps_the_oldest_events),
        TEST_CASE(repeat_timing_survives_clock_wraparound),
        TEST_CASE(long_press_timing_survives_clock_wraparound),
        TEST_CASE(a_press_stamped_after_the_update_time_is_not_a_long_press),
        TEST_CASE(a_hold_repeat_key_taps_on_release),
        TEST_CASE(a_held_hold_repeat_key_long_presses_then_repeats),
        TEST_CASE(changing_a_behavior_leaves_other_keys_alone),
        TEST_CASE(maximum_shared_long_press_delay_is_not_immediate),
        TEST_CASE(maximum_per_key_long_press_delay_is_not_immediate),
        TEST_CASE(maximum_repeat_delay_is_not_immediate),
        TEST_CASE(maximum_repeat_interval_is_not_immediate),
        TEST_CASE(a_due_long_press_waits_for_a_full_wheel_queue_instead_of_dropping),
        TEST_CASE(a_tap_hold_chord_uses_its_long_press_time_and_repeats),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
