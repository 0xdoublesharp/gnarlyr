#include "check.h"
#include "core/key_chord.h"
#include "device/key_ladder.h"
#include "device/key_scanner.h"

static const uint8_t PLAY = 1u << KEY_PLAY;
static const uint8_t POWER = 1u << KEY_POWER;

static void settle(KeyScanner *scanner, uint8_t mask, uint32_t time_ms)
{
    for (uint32_t index = 0; index < KEY_SCANNER_PRESS_SAMPLES; index++) {
        key_scanner_sample(scanner, mask, time_ms + index * 5);
    }
}

static void check_next(KeyScanner *scanner, Key key, bool pressed, uint32_t time_ms)
{
    HalKeyTransition transition = {0};
    CHECK(key_scanner_next(scanner, &transition));
    CHECK_EQUAL(key, transition.key);
    CHECK_EQUAL(pressed, transition.pressed);
    CHECK_EQUAL(time_ms, transition.time_ms);
}

static void check_empty(KeyScanner *scanner)
{
    HalKeyTransition transition = {0};
    CHECK(!key_scanner_next(scanner, &transition));
}

static KeyScanner armed_scanner(void)
{
    KeyScanner scanner;
    key_scanner_init(&scanner);
    settle(&scanner, 0, 0);
    return scanner;
}

typedef struct ChordStep {
    Key key;
    bool pressed;
    uint32_t time_ms;
    KeyChordAction action;
} ChordStep;

static void check_chord(KeyScanner *scanner, const ChordStep *steps, size_t count)
{
    KeyChord chord = {.allowed = true};
    for (size_t index = 0; index < count; index++) {
        const ChordStep *step = &steps[index];
        check_next(scanner, step->key, step->pressed, step->time_ms);
        CHECK_EQUAL(step->action, key_chord_take(&chord, step->key, step->pressed, step->time_ms));
    }
    check_empty(scanner);
}

static void a_side_volume_key_replaces_a_held_wheel_center_so_the_pair_is_a_chord(void)
{
    for (uint16_t reading = 0; reading <= 150; reading += 150) {
        Key side = reading == 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN;
        CHECK_EQUAL(1u << side, wheel_pressed_keys(true, reading));
        KeyScanner scanner = armed_scanner();
        settle(&scanner, wheel_pressed_keys(true, 1023), 100);
        settle(&scanner, wheel_pressed_keys(true, reading), 200);
        settle(&scanner, wheel_pressed_keys(true, 1023), 300);
        settle(&scanner, wheel_pressed_keys(false, 1023), 400);
        const ChordStep steps[] = {
            {KEY_PLAY, true, 115, KEY_CHORD_PASS}, {KEY_PLAY, false, 215, KEY_CHORD_PASS},
            {side, true, 215, KEY_CHORD_START},    {side, false, 315, KEY_CHORD_PASS},
            {KEY_PLAY, true, 315, KEY_CHORD_DROP}, {KEY_PLAY, false, 405, KEY_CHORD_PASS},
        };
        check_chord(&scanner, steps, sizeof steps / sizeof steps[0]);
    }
}

static void a_single_sample_is_not_a_press(void)
{
    KeyScanner scanner = armed_scanner();
    key_scanner_sample(&scanner, PLAY, 100);
    check_empty(&scanner);
}

static void matching_samples_are_a_press_at_the_last_needed_sample(void)
{
    KeyScanner scanner = armed_scanner();
    settle(&scanner, PLAY, 100);
    check_next(&scanner, KEY_PLAY, true, 115);
    check_empty(&scanner);
}

static void a_bounce_between_samples_is_ignored(void)
{
    KeyScanner scanner = armed_scanner();
    key_scanner_sample(&scanner, PLAY, 100);
    key_scanner_sample(&scanner, 0, 105);
    key_scanner_sample(&scanner, PLAY, 110);
    check_empty(&scanner);
}

static void a_release_follows_a_press(void)
{
    KeyScanner scanner = armed_scanner();
    settle(&scanner, PLAY, 100);
    settle(&scanner, 0, 200);
    check_next(&scanner, KEY_PLAY, true, 115);
    check_next(&scanner, KEY_PLAY, false, 205);
}

static void a_held_key_reports_one_press(void)
{
    KeyScanner scanner = armed_scanner();
    settle(&scanner, PLAY, 100);
    settle(&scanner, PLAY, 200);
    check_next(&scanner, KEY_PLAY, true, 115);
    check_empty(&scanner);
}

static void switching_ladder_keys_releases_the_old_key_first(void)
{
    KeyScanner scanner = armed_scanner();
    settle(&scanner, PLAY, 100);
    settle(&scanner, 1u << KEY_MENU, 200);
    check_next(&scanner, KEY_PLAY, true, 115);
    check_next(&scanner, KEY_PLAY, false, 215);
    check_next(&scanner, KEY_MENU, true, 215);
}

static void power_held_from_switch_on_is_ignored_until_released(void)
{
    KeyScanner scanner;
    key_scanner_init(&scanner);
    settle(&scanner, POWER, 0);
    settle(&scanner, POWER, 900);
    check_empty(&scanner);
    settle(&scanner, 0, 1000);
    check_empty(&scanner);
    settle(&scanner, POWER, 2000);
    check_next(&scanner, KEY_POWER, true, 2015);
}

static void ladder_keys_work_while_the_switch_on_power_press_is_held(void)
{
    KeyScanner scanner;
    key_scanner_init(&scanner);
    settle(&scanner, POWER | PLAY, 0);
    check_next(&scanner, KEY_PLAY, true, 15);
    check_empty(&scanner);
}

static void a_full_queue_drops_new_transitions(void)
{
    KeyScanner scanner = armed_scanner();
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 10);
    }
    settle(&scanner, 1u << KEY_MENU, 1000);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
        CHECK_EQUAL(KEY_PLAY, transition.key);
    }
    check_empty(&scanner);
}

static void a_dropped_release_when_the_queue_is_full_is_replayed_when_the_queue_drains(void)
{
    KeyScanner scanner = armed_scanner();
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY - 1; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, PLAY | POWER, 500);
    settle(&scanner, 0, 1000);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    check_next(&scanner, KEY_PLAY, false, 1005);
    check_next(&scanner, KEY_POWER, false, 1005);
    check_empty(&scanner);
}

static void a_dropped_press_when_the_queue_is_full_does_not_emit_a_spurious_release(void)
{
    KeyScanner scanner = armed_scanner();
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, 1u << KEY_MENU, 1000);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    settle(&scanner, 0, 1100);
    check_empty(&scanner);
}

static void a_reading_passing_through_another_key_on_release_is_not_a_press(void)
{
    KeyScanner scanner = armed_scanner();
    const uint8_t volume = 1u << KEY_VOLUME_UP;
    settle(&scanner, volume, 100);
    key_scanner_sample(&scanner, PLAY, 400);
    key_scanner_sample(&scanner, 0, 405);
    key_scanner_sample(&scanner, 0, 410);
    check_next(&scanner, KEY_VOLUME_UP, true, 115);
    check_next(&scanner, KEY_VOLUME_UP, false, 410);
    check_empty(&scanner);
}

static void feed_reading(KeyScanner *scanner, uint16_t reading, uint32_t time_ms)
{
    key_scanner_sample(scanner, key_ladder_held_mask(reading, scanner->stable), time_ms);
}

static void releasing_volume_down_through_the_other_bands_is_not_a_volume_up(void)
{
    KeyScanner scanner;
    key_scanner_init(&scanner);
    for (uint32_t index = 0; index < KEY_SCANNER_PRESS_SAMPLES; index++) {
        feed_reading(&scanner, 30, 100 + index * 5);
    }
    check_next(&scanner, KEY_VOLUME_DOWN, true, 115);
    feed_reading(&scanner, 120, 120);
    feed_reading(&scanner, 190, 125);
    feed_reading(&scanner, 1023, 130);
    feed_reading(&scanner, 1023, 135);
    check_next(&scanner, KEY_VOLUME_DOWN, false, 135);
    check_empty(&scanner);
}

static void a_held_key_survives_a_reading_between_bands(void)
{
    KeyScanner scanner;
    key_scanner_init(&scanner);
    for (uint32_t index = 0; index < KEY_SCANNER_PRESS_SAMPLES; index++) {
        feed_reading(&scanner, 205, 100 + index * 5);
    }
    check_next(&scanner, KEY_PLAY, true, 115);
    feed_reading(&scanner, 195, 120);
    feed_reading(&scanner, 195, 125);
    feed_reading(&scanner, 205, 130);
    check_empty(&scanner);
}

static void a_short_pass_through_another_key_is_not_a_press(void)
{
    KeyScanner scanner = armed_scanner();
    key_scanner_sample(&scanner, PLAY, 100);
    key_scanner_sample(&scanner, PLAY, 105);
    key_scanner_sample(&scanner, PLAY, 110);
    key_scanner_sample(&scanner, 0, 115);
    key_scanner_sample(&scanner, 0, 120);
    check_empty(&scanner);
}

static void settle_reading(KeyScanner *scanner, uint16_t reading, uint32_t time_ms)
{
    settle(scanner, key_ladder_mask(reading), time_ms);
}

static void the_owners_play_then_vol_down_is_a_play_release_and_vol_down_press_at_once(void)
{
    KeyScanner scanner = armed_scanner();
    settle_reading(&scanner, 242, 36500);
    check_next(&scanner, KEY_PLAY, true, 36515);
    settle_reading(&scanner, 1, 36568);
    check_next(&scanner, KEY_PLAY, false, 36583);
    check_next(&scanner, KEY_VOLUME_DOWN, true, 36583);
    check_empty(&scanner);
    settle_reading(&scanner, 242, 36700);
    check_next(&scanner, KEY_VOLUME_DOWN, false, 36715);
    check_next(&scanner, KEY_PLAY, true, 36715);
    check_empty(&scanner);
}

static void an_idle_reading_between_play_and_volume_releases_play_first(void)
{
    KeyScanner scanner = armed_scanner();
    settle_reading(&scanner, 242, 100);
    check_next(&scanner, KEY_PLAY, true, 115);
    settle_reading(&scanner, 1023, 200);
    check_next(&scanner, KEY_PLAY, false, 205);
    settle_reading(&scanner, 1, 300);
    check_next(&scanner, KEY_VOLUME_DOWN, true, 315);
    check_empty(&scanner);
}

static void a_play_press_under_a_held_volume_key_is_invisible(void)
{
    KeyScanner scanner = armed_scanner();
    settle_reading(&scanner, 1, 100);
    check_next(&scanner, KEY_VOLUME_DOWN, true, 115);
    settle_reading(&scanner, 1, 200);
    check_empty(&scanner);
    settle_reading(&scanner, 242, 300);
    check_next(&scanner, KEY_VOLUME_DOWN, false, 315);
    check_next(&scanner, KEY_PLAY, true, 315);
    check_empty(&scanner);
}

static void stable_keys_stay_raw_so_the_recovery_escape_sees_vol_up_alone(void)
{
    KeyScanner scanner = armed_scanner();
    settle_reading(&scanner, 242, 100);
    settle_reading(&scanner, 122, 200);
    settle_reading(&scanner, 122, 300);
    CHECK_EQUAL(1u << KEY_VOLUME_UP, scanner.stable);
    settle(&scanner, key_ladder_mask(122) | POWER, 400);
    CHECK_EQUAL(1u << KEY_VOLUME_UP, scanner.stable & ~POWER);
}

static void each_key_change_takes_the_next_sequence_number(void)
{
    KeyScanner scanner = armed_scanner();
    uint16_t start = scanner.sequence;
    settle(&scanner, PLAY | POWER, 100);
    CHECK_EQUAL(start + 1, scanner.sequence);
    CHECK_EQUAL(start, key_scanner_head(&scanner)->sequence);
    HalKeyTransition first = {0};
    HalKeyTransition second = {0};
    CHECK(key_scanner_next(&scanner, &first));
    CHECK(key_scanner_next(&scanner, &second));
    CHECK_EQUAL(start, first.sequence);
    CHECK_EQUAL(start, second.sequence);
    CHECK(key_scanner_head(&scanner) == NULL);
    settle(&scanner, PLAY, 200);
    HalKeyTransition release = {0};
    CHECK(key_scanner_next(&scanner, &release));
    CHECK_EQUAL(KEY_POWER, release.key);
    CHECK(!release.pressed);
    CHECK_EQUAL(start + 1, release.sequence);
    CHECK_EQUAL(start + 2, scanner.sequence);
}

static void a_recovered_release_keeps_its_sequence_and_time_for_wheel_ordering(void)
{
    KeyScanner scanner = armed_scanner();
    scanner.sequence = (uint16_t)(UINT16_MAX - KEY_SCANNER_QUEUE_CAPACITY + 1u);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY - 1; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, PLAY | POWER, 500);
    uint16_t power_seq = scanner.sequence;
    CHECK_EQUAL(0u, power_seq);
    settle(&scanner, PLAY, 1000);
    uint16_t play_seq = scanner.sequence;
    CHECK_EQUAL(1u, play_seq);
    settle(&scanner, 0, 1100);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    uint16_t peeked = 99u;
    CHECK(key_scanner_peek_sequence(&scanner, &peeked));
    CHECK_EQUAL(power_seq, peeked);
    HalWheelEvent later_wheel = {.detents = 1, .sequence = play_seq};
    CHECK(!hal_input_wheel_precedes_sequence(&later_wheel, true, peeked));
    HalKeyTransition recovered = {0};
    CHECK(key_scanner_next(&scanner, &recovered));
    CHECK_EQUAL(KEY_POWER, recovered.key);
    CHECK(!recovered.pressed);
    CHECK_EQUAL(power_seq, recovered.sequence);
    CHECK_EQUAL(1005u, recovered.time_ms);
    CHECK(key_scanner_peek_sequence(&scanner, &peeked));
    CHECK_EQUAL(play_seq, peeked);
    CHECK(key_scanner_next(&scanner, &recovered));
    CHECK_EQUAL(KEY_PLAY, recovered.key);
    CHECK(!recovered.pressed);
    CHECK_EQUAL(play_seq, recovered.sequence);
    CHECK_EQUAL(1105u, recovered.time_ms);
    CHECK(!key_scanner_peek_sequence(&scanner, &peeked));
    check_empty(&scanner);
}

static void a_refill_after_overflow_keeps_pending_releases_ahead_of_newer_events(void)
{
    KeyScanner scanner = armed_scanner();
    scanner.sequence = (uint16_t)(UINT16_MAX - KEY_SCANNER_QUEUE_CAPACITY + 1u);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY - 1; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, PLAY | POWER, 500);
    uint16_t power_seq = scanner.sequence;
    CHECK_EQUAL(0u, power_seq);
    settle(&scanner, PLAY, 1000);
    uint16_t play_seq = scanner.sequence;
    CHECK_EQUAL(1u, play_seq);
    settle(&scanner, 0, 1100);
    for (int index = 0; index < 3; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    uint16_t vol_seq = scanner.sequence;
    CHECK_EQUAL(2u, vol_seq);
    settle(&scanner, 1u << KEY_VOLUME_UP, 1200);
    for (uint32_t index = 3; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    uint16_t peeked = 99u;
    CHECK(key_scanner_peek_sequence(&scanner, &peeked));
    CHECK_EQUAL(power_seq, peeked);
    HalWheelEvent mid_wheel = {.detents = 1, .sequence = play_seq};
    CHECK(!hal_input_wheel_precedes_sequence(&mid_wheel, true, peeked));
    HalKeyTransition recovered = {0};
    CHECK(key_scanner_next(&scanner, &recovered));
    CHECK_EQUAL(KEY_POWER, recovered.key);
    CHECK(!recovered.pressed);
    CHECK_EQUAL(power_seq, recovered.sequence);
    CHECK_EQUAL(1005u, recovered.time_ms);
    CHECK(key_scanner_peek_sequence(&scanner, &peeked));
    CHECK_EQUAL(play_seq, peeked);
    CHECK(key_scanner_next(&scanner, &recovered));
    CHECK_EQUAL(KEY_PLAY, recovered.key);
    CHECK(!recovered.pressed);
    CHECK_EQUAL(play_seq, recovered.sequence);
    CHECK_EQUAL(1105u, recovered.time_ms);
    CHECK(key_scanner_peek_sequence(&scanner, &peeked));
    CHECK_EQUAL(vol_seq, peeked);
    CHECK(key_scanner_next(&scanner, &recovered));
    CHECK_EQUAL(KEY_VOLUME_UP, recovered.key);
    CHECK(recovered.pressed);
    CHECK_EQUAL(vol_seq, recovered.sequence);
    check_empty(&scanner);
}

static void a_repress_after_overflow_does_not_erase_the_pending_release(void)
{
    KeyScanner scanner = armed_scanner();
    scanner.sequence = (uint16_t)(UINT16_MAX - KEY_SCANNER_QUEUE_CAPACITY + 1u);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY - 1; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, PLAY | POWER, 500);
    uint16_t release_seq = scanner.sequence;
    CHECK_EQUAL(0u, release_seq);
    settle(&scanner, PLAY, 1000);
    for (int index = 0; index < 3; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    uint16_t repress_seq = scanner.sequence;
    CHECK_EQUAL(1u, repress_seq);
    settle(&scanner, PLAY | POWER, 1200);
    for (uint32_t index = 3; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        HalKeyTransition transition = {0};
        CHECK(key_scanner_next(&scanner, &transition));
    }
    HalKeyTransition first = {0};
    CHECK(key_scanner_next(&scanner, &first));
    CHECK_EQUAL(KEY_POWER, first.key);
    CHECK(!first.pressed);
    CHECK_EQUAL(release_seq, first.sequence);
    CHECK_EQUAL(1005u, first.time_ms);
    HalKeyTransition second = {0};
    CHECK(key_scanner_next(&scanner, &second));
    CHECK_EQUAL(KEY_POWER, second.key);
    CHECK(second.pressed);
    CHECK_EQUAL(repress_seq, second.sequence);
    check_empty(&scanner);
}

static void a_second_overflow_release_keeps_its_own_sequence_and_time_even_if_repressed(void)
{
    KeyScanner scanner = armed_scanner();
    scanner.sequence = (uint16_t)(UINT16_MAX - KEY_SCANNER_QUEUE_CAPACITY + 1u);
    for (uint32_t index = 0; index < KEY_SCANNER_QUEUE_CAPACITY - 1; index++) {
        settle(&scanner, (index % 2 == 0) ? PLAY : 0, 100 + index * 20);
    }
    settle(&scanner, PLAY | POWER, 500);
    CHECK_EQUAL(0u, scanner.sequence);
    settle(&scanner, PLAY, 1000);
    HalKeyTransition popped = {0};
    CHECK(key_scanner_next(&scanner, &popped));
    CHECK_EQUAL(1u, scanner.sequence);
    settle(&scanner, PLAY | POWER, 1200);
    CHECK_EQUAL(2u, scanner.sequence);
    settle(&scanner, PLAY, 1900);
    settle(&scanner, PLAY | POWER, 2100);
    for (uint32_t index = 1; index < KEY_SCANNER_QUEUE_CAPACITY; index++) {
        CHECK(key_scanner_next(&scanner, &popped));
    }
    HalKeyTransition first = {0};
    CHECK(key_scanner_next(&scanner, &first));
    CHECK_EQUAL(KEY_POWER, first.key);
    CHECK(!first.pressed);
    CHECK_EQUAL(0u, first.sequence);
    CHECK_EQUAL(1005u, first.time_ms);
    HalKeyTransition press = {0};
    CHECK(key_scanner_next(&scanner, &press));
    CHECK_EQUAL(KEY_POWER, press.key);
    CHECK(press.pressed);
    CHECK_EQUAL(1u, press.sequence);
    CHECK_EQUAL(1215u, press.time_ms);
    HalKeyTransition second = {0};
    CHECK(key_scanner_next(&scanner, &second));
    CHECK_EQUAL(KEY_POWER, second.key);
    CHECK(!second.pressed);
    CHECK_EQUAL(2u, second.sequence);
    CHECK_EQUAL(1905u, second.time_ms);
    check_empty(&scanner);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_short_pass_through_another_key_is_not_a_press),
        TEST_CASE(releasing_volume_down_through_the_other_bands_is_not_a_volume_up),
        TEST_CASE(a_held_key_survives_a_reading_between_bands),
        TEST_CASE(a_side_volume_key_replaces_a_held_wheel_center_so_the_pair_is_a_chord),
        TEST_CASE(a_single_sample_is_not_a_press),
        TEST_CASE(matching_samples_are_a_press_at_the_last_needed_sample),
        TEST_CASE(a_bounce_between_samples_is_ignored),
        TEST_CASE(a_reading_passing_through_another_key_on_release_is_not_a_press),
        TEST_CASE(a_release_follows_a_press),
        TEST_CASE(a_held_key_reports_one_press),
        TEST_CASE(switching_ladder_keys_releases_the_old_key_first),
        TEST_CASE(power_held_from_switch_on_is_ignored_until_released),
        TEST_CASE(ladder_keys_work_while_the_switch_on_power_press_is_held),
        TEST_CASE(a_full_queue_drops_new_transitions),
        TEST_CASE(a_dropped_release_when_the_queue_is_full_is_replayed_when_the_queue_drains),
        TEST_CASE(a_dropped_press_when_the_queue_is_full_does_not_emit_a_spurious_release),
        TEST_CASE(the_owners_play_then_vol_down_is_a_play_release_and_vol_down_press_at_once),
        TEST_CASE(an_idle_reading_between_play_and_volume_releases_play_first),
        TEST_CASE(a_play_press_under_a_held_volume_key_is_invisible),
        TEST_CASE(stable_keys_stay_raw_so_the_recovery_escape_sees_vol_up_alone),
        TEST_CASE(each_key_change_takes_the_next_sequence_number),
        TEST_CASE(a_recovered_release_keeps_its_sequence_and_time_for_wheel_ordering),
        TEST_CASE(a_refill_after_overflow_keeps_pending_releases_ahead_of_newer_events),
        TEST_CASE(a_repress_after_overflow_does_not_erase_the_pending_release),
        TEST_CASE(a_second_overflow_release_keeps_its_own_sequence_and_time_even_if_repressed),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
