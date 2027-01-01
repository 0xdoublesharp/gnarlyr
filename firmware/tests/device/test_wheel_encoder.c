#include "check.h"
#include "device/wheel_encoder.h"

static void sample_state(WheelEncoder *encoder, int state, uint32_t now_ms)
{
    wheel_encoder_sample(encoder, (state & 2) != 0, (state & 1) != 0, now_ms);
}

static void start_at(WheelEncoder *encoder, int state)
{
    wheel_encoder_init(encoder);
    sample_state(encoder, state, 1);
}

static void turn(WheelEncoder *encoder, const int *after, uint32_t start_ms)
{
    if (!encoder->started) {
        sample_state(encoder, 1, start_ms);
    }
    sample_state(encoder, after[encoder->state], start_ms + 2);
    sample_state(encoder, after[encoder->state], start_ms + 4);
}

static void step_cw(WheelEncoder *encoder, uint32_t start_ms)
{
    static const int AFTER[4] = {1, 3, 0, 2};
    turn(encoder, AFTER, start_ms);
}

static void step_ccw(WheelEncoder *encoder, uint32_t start_ms)
{
    static const int AFTER[4] = {2, 0, 3, 1};
    turn(encoder, AFTER, start_ms);
}

static int turned(WheelEncoder *encoder)
{
    int sum = 0;
    HalWheelEvent event;
    while (wheel_encoder_next(encoder, &event, NULL)) {
        sum += event.detents;
    }
    return sum;
}

static void one_click_is_two_steps_in_either_direction_from_either_rest(void)
{
    for (int rest = 1; rest <= 2; rest++) {
        WheelEncoder encoder;
        start_at(&encoder, rest);
        step_cw(&encoder, 100);
        HalWheelEvent event = {0};
        CHECK(wheel_encoder_next(&encoder, &event, NULL));
        CHECK_EQUAL(1, event.detents);
        CHECK_EQUAL(104u, event.time_ms);
        step_ccw(&encoder, 200);
        CHECK(wheel_encoder_next(&encoder, &event, NULL));
        CHECK_EQUAL(-1, event.detents);
        CHECK_EQUAL(204u, event.time_ms);
        CHECK(!wheel_encoder_pending(&encoder));
    }
}

static void every_slow_click_counts_however_long_it_takes(void)
{
    static const int STATES[] = {3, 2, 0, 1, 3, 2, 0, 1};
    WheelEncoder encoder;
    start_at(&encoder, 1);
    for (int index = 0; index < 8; index++) {
        sample_state(&encoder, STATES[index], 1000 + 3000u * (uint32_t)index);
        CHECK_EQUAL(index % 2, turned(&encoder));
    }
}

typedef struct Edge {
    uint32_t time_ms;
    int state;
} Edge;

static void the_clicks_recorded_on_a_player_all_count(void)
{
    static const Edge EDGES[] = {
        {1147153, 3}, {1148088, 2}, {1148290, 0}, {1149092, 1}, {1149237, 3}, {1150023, 2},
        {1150182, 0}, {1150281, 1}, {1152830, 3}, {1153906, 2}, {1153976, 0}, {1154043, 1},
        {1154102, 3}, {1154162, 2}, {1154205, 0}, {1154224, 3}, {1154225, 0}, {1154243, 1},
        {1154332, 3}, {1154431, 2}, {1154458, 0}, {1154551, 1}, {1154578, 3}, {1154648, 2}};
    enum {
        SLOW_EDGES = 8,
        EDGES_COUNT = sizeof EDGES / sizeof EDGES[0]
    };
    WheelEncoder encoder;
    start_at(&encoder, 1);
    int clicks = 0;
    for (int index = 0; index < EDGES_COUNT; index++) {
        sample_state(&encoder, EDGES[index].state, EDGES[index].time_ms);
        clicks += turned(&encoder);
        if (index == SLOW_EDGES - 1) {
            CHECK_EQUAL(4, clicks);
        }
    }
    CHECK_EQUAL(11, clicks);
}

static void consecutive_same_direction_detents_coalesce_and_record_dt(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 260);
    CHECK(wheel_encoder_next(&encoder, NULL, NULL));
    step_cw(&encoder, 300);
    step_cw(&encoder, 340);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(2, event.detents);
    CHECK_EQUAL(40u, event.dt_ms);
    CHECK_EQUAL(344u, event.time_ms);
}

static void reversing_direction_starts_a_separate_event(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 100);
    step_ccw(&encoder, 120);
    HalWheelEvent first = {0};
    HalWheelEvent second = {0};
    CHECK(wheel_encoder_next(&encoder, &first, NULL));
    CHECK(wheel_encoder_next(&encoder, &second, NULL));
    CHECK_EQUAL(1, first.detents);
    CHECK_EQUAL(-1, second.detents);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void bouncing_at_either_end_of_a_click_counts_once(void)
{
    static const int STATES[] = {3, 1, 3, 1, 3, 2, 3, 2, 0, 2, 3, 2};
    WheelEncoder encoder;
    start_at(&encoder, 1);
    for (int index = 0; index < 12; index++) {
        sample_state(&encoder, STATES[index], 10 + (uint32_t)index);
    }
    CHECK_EQUAL(1, turned(&encoder));
}

static void half_a_click_and_back_emits_nothing(void)
{
    static const int BETWEEN[] = {0, 3};
    for (int rest = 1; rest <= 2; rest++) {
        WheelEncoder encoder;
        start_at(&encoder, rest);
        for (uint32_t index = 0; index < 8; index++) {
            sample_state(&encoder, BETWEEN[index & 1], 1000 * index + 1000);
            sample_state(&encoder, rest, 1000 * index + 1020);
        }
        CHECK(!wheel_encoder_pending(&encoder));
    }
}

static void diagonal_noise_between_edges_cannot_reverse_a_click(void)
{
    WheelEncoder encoder;
    start_at(&encoder, 1);
    step_cw(&encoder, 100);
    CHECK_EQUAL(1, turned(&encoder));
    sample_state(&encoder, 0, 110);
    sample_state(&encoder, 3, 111);
    sample_state(&encoder, 1, 112);
    CHECK_EQUAL(0, turned(&encoder));
    step_ccw(&encoder, 120);
    CHECK_EQUAL(-1, turned(&encoder));
}

static void a_missed_step_in_a_spin_keeps_going_the_same_way(void)
{
    WheelEncoder encoder;
    start_at(&encoder, 1);
    step_ccw(&encoder, 100);
    CHECK_EQUAL(-1, turned(&encoder));
    sample_state(&encoder, 1, 130);
    CHECK_EQUAL(-1, turned(&encoder));
    sample_state(&encoder, 2, 160);
    CHECK_EQUAL(-1, turned(&encoder));
}

static void a_missed_step_after_a_rest_has_no_direction_to_guess(void)
{
    WheelEncoder encoder;
    start_at(&encoder, 1);
    step_cw(&encoder, 100);
    CHECK_EQUAL(1, turned(&encoder));
    sample_state(&encoder, 1, 1000);
    CHECK_EQUAL(0, turned(&encoder));
    step_cw(&encoder, 2000);
    CHECK_EQUAL(1, turned(&encoder));
}

static void a_wheel_first_read_between_clicks_waits_for_a_rest(void)
{
    static const int BETWEEN[] = {0, 3};
    for (int index = 0; index < 2; index++) {
        WheelEncoder encoder;
        start_at(&encoder, BETWEEN[index]);
        sample_state(&encoder, 1, 12);
        CHECK(!wheel_encoder_pending(&encoder));
        step_cw(&encoder, 1000);
        CHECK_EQUAL(1, turned(&encoder));
        step_ccw(&encoder, 2000);
        CHECK_EQUAL(-1, turned(&encoder));
    }
}

static void a_button_change_starts_a_new_event_stamped_with_the_held_buttons(void)
{
    enum {
        CENTER = 1u << KEY_PLAY
    };
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 100);
    encoder.held = CENTER;
    encoder.sequence = 1;
    step_cw(&encoder, 110);
    step_cw(&encoder, 120);
    encoder.held = 0;
    encoder.sequence = 2;
    step_cw(&encoder, 130);
    HalWheelEvent first = {0};
    HalWheelEvent second = {0};
    HalWheelEvent third = {0};
    CHECK(wheel_encoder_next(&encoder, &first, NULL));
    CHECK(wheel_encoder_next(&encoder, &second, NULL));
    CHECK(wheel_encoder_next(&encoder, &third, NULL));
    CHECK_EQUAL(1, first.detents);
    CHECK_EQUAL(0, first.held);
    CHECK_EQUAL(2, second.detents);
    CHECK_EQUAL(CENTER, second.held);
    CHECK_EQUAL(1, second.sequence);
    CHECK_EQUAL(124u, second.time_ms);
    CHECK_EQUAL(1, third.detents);
    CHECK_EQUAL(0, third.held);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void two_separate_power_holds_stay_two_one_detent_events(void)
{
    enum {
        POWER = 1u << KEY_POWER
    };
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    encoder.held = POWER;
    encoder.sequence = 1;
    step_cw(&encoder, 100);
    encoder.held = POWER;
    encoder.sequence = 3;
    step_cw(&encoder, 200);
    HalWheelEvent first = {0};
    HalWheelEvent second = {0};
    CHECK(wheel_encoder_next(&encoder, &first, NULL));
    CHECK(wheel_encoder_next(&encoder, &second, NULL));
    CHECK_EQUAL(1, first.detents);
    CHECK_EQUAL(POWER, first.held);
    CHECK_EQUAL(104u, first.time_ms);
    CHECK_EQUAL(1, second.detents);
    CHECK_EQUAL(POWER, second.held);
    CHECK_EQUAL(204u, second.time_ms);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void changes_in_speed_keep_detent_acceleration_separate(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 100);
    step_cw(&encoder, 125);
    step_cw(&encoder, 150);
    step_cw(&encoder, 225);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK_EQUAL(0, event.dt_ms);
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(2, event.detents);
    CHECK_EQUAL(25, event.dt_ms);
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK_EQUAL(75, event.dt_ms);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void one_power_hold_coalesces_two_detents(void)
{
    enum {
        POWER = 1u << KEY_POWER
    };
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    encoder.held = POWER;
    encoder.sequence = 1;
    step_cw(&encoder, 100);
    step_cw(&encoder, 200);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(2, event.detents);
    CHECK_EQUAL(POWER, event.held);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void a_detent_waits_behind_an_earlier_key_transition(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    encoder.sequence = 6;
    step_cw(&encoder, 100);
    HalKeyTransition earlier = {.key = KEY_PLAY, .pressed = true, .sequence = 5, .time_ms = 104};
    HalKeyTransition later = {.key = KEY_PLAY, .pressed = true, .sequence = 6, .time_ms = 103};
    HalWheelEvent event = {0};
    CHECK(!wheel_encoder_next(&encoder, &event, &earlier));
    CHECK(wheel_encoder_pending(&encoder));
    CHECK(wheel_encoder_next(&encoder, &event, &later));
    CHECK_EQUAL(1, event.detents);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void ordering_survives_the_sequence_wrapping(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    encoder.sequence = 0xFFFFu;
    step_cw(&encoder, 0xFFFFFFFEu);
    encoder.sequence = 1;
    step_cw(&encoder, 10);
    HalKeyTransition wrapped = {.key = KEY_POWER, .sequence = 0, .time_ms = 2};
    HalKeyTransition after = {.key = KEY_POWER, .sequence = 1, .time_ms = 20};
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, &wrapped));
    CHECK_EQUAL(0xFFFFu, event.sequence);
    CHECK(!wheel_encoder_next(&encoder, &event, &wrapped));
    CHECK(wheel_encoder_next(&encoder, &event, &after));
    CHECK_EQUAL(1, event.sequence);
    CHECK_EQUAL(14u, event.time_ms);
}

static void clicks_read_late_keep_the_times_they_were_sampled_at(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 1000);
    step_cw(&encoder, 1400);
    step_cw(&encoder, 1800);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(3, event.detents);
    CHECK_EQUAL(400u, event.dt_ms);
    CHECK_EQUAL(1804u, event.time_ms);
    CHECK(!wheel_encoder_pending(&encoder));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(one_click_is_two_steps_in_either_direction_from_either_rest),
        TEST_CASE(every_slow_click_counts_however_long_it_takes),
        TEST_CASE(the_clicks_recorded_on_a_player_all_count),
        TEST_CASE(bouncing_at_either_end_of_a_click_counts_once),
        TEST_CASE(half_a_click_and_back_emits_nothing),
        TEST_CASE(diagonal_noise_between_edges_cannot_reverse_a_click),
        TEST_CASE(a_missed_step_in_a_spin_keeps_going_the_same_way),
        TEST_CASE(a_missed_step_after_a_rest_has_no_direction_to_guess),
        TEST_CASE(a_wheel_first_read_between_clicks_waits_for_a_rest),
        TEST_CASE(consecutive_same_direction_detents_coalesce_and_record_dt),
        TEST_CASE(reversing_direction_starts_a_separate_event),
        TEST_CASE(a_button_change_starts_a_new_event_stamped_with_the_held_buttons),
        TEST_CASE(two_separate_power_holds_stay_two_one_detent_events),
        TEST_CASE(one_power_hold_coalesces_two_detents),
        TEST_CASE(changes_in_speed_keep_detent_acceleration_separate),
        TEST_CASE(a_detent_waits_behind_an_earlier_key_transition),
        TEST_CASE(ordering_survives_the_sequence_wrapping),
        TEST_CASE(clicks_read_late_keep_the_times_they_were_sampled_at),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
