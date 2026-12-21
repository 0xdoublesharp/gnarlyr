#include "check.h"
#include "device/wheel_encoder.h"

static void step_cw(WheelEncoder *encoder, uint32_t start_ms)
{
    wheel_encoder_sample(encoder, false, true, start_ms);
    wheel_encoder_sample(encoder, true, true, start_ms + 1);
    wheel_encoder_sample(encoder, true, false, start_ms + 2);
    wheel_encoder_sample(encoder, false, false, start_ms + 3);
    wheel_encoder_sample(encoder, false, true, start_ms + 4);
}

static void step_ccw(WheelEncoder *encoder, uint32_t start_ms)
{
    wheel_encoder_sample(encoder, false, true, start_ms);
    wheel_encoder_sample(encoder, false, false, start_ms + 1);
    wheel_encoder_sample(encoder, true, false, start_ms + 2);
    wheel_encoder_sample(encoder, true, true, start_ms + 3);
    wheel_encoder_sample(encoder, false, true, start_ms + 4);
}

static void four_clockwise_transitions_emit_one_positive_detent(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_cw(&encoder, 100);
    CHECK(wheel_encoder_pending(&encoder));
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK_EQUAL(104u, event.time_ms);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void four_counterclockwise_transitions_emit_one_negative_detent(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    step_ccw(&encoder, 200);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(-1, event.detents);
    CHECK_EQUAL(204u, event.time_ms);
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

static void contact_bounce_does_not_emit_spurious_detents(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, true, true, 11);
    wheel_encoder_sample(&encoder, false, true, 12);
    wheel_encoder_sample(&encoder, true, true, 13);
    wheel_encoder_sample(&encoder, false, true, 14);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void an_undersampled_reversal_through_a_diagonal_jump_emits_nothing(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, true, true, 11);
    wheel_encoder_sample(&encoder, false, false, 12);
    CHECK_EQUAL(0, encoder.quarter_steps);
    wheel_encoder_sample(&encoder, false, true, 13);
    CHECK(!wheel_encoder_pending(&encoder));
    CHECK_EQUAL(0, encoder.quarter_steps);
    step_ccw(&encoder, 20);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(-1, event.detents);
    step_cw(&encoder, 30);
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void a_diagonal_jump_while_turning_back_emits_nothing(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, false, false, 11);
    wheel_encoder_sample(&encoder, true, true, 12);
    wheel_encoder_sample(&encoder, false, true, 13);
    CHECK(!wheel_encoder_pending(&encoder));
    step_cw(&encoder, 20);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void a_missed_edge_resynchronises_and_keeps_the_detent_phase(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, true, true, 11);
    wheel_encoder_sample(&encoder, true, false, 12);
    wheel_encoder_sample(&encoder, false, false, 13);
    wheel_encoder_sample(&encoder, true, true, 14);
    CHECK_EQUAL(0, encoder.quarter_steps);
    wheel_encoder_sample(&encoder, true, false, 15);
    wheel_encoder_sample(&encoder, false, false, 16);
    wheel_encoder_sample(&encoder, false, true, 17);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK_EQUAL(17u, event.time_ms);
    CHECK_EQUAL(0, encoder.quarter_steps);
    CHECK(!wheel_encoder_pending(&encoder));
    step_ccw(&encoder, 30);
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(-1, event.detents);
    step_cw(&encoder, 40);
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
    CHECK(!wheel_encoder_pending(&encoder));
}

static void a_partial_turn_that_returns_to_the_detent_emits_nothing(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, true, true, 11);
    wheel_encoder_sample(&encoder, true, false, 12);
    wheel_encoder_sample(&encoder, true, true, 13);
    wheel_encoder_sample(&encoder, false, true, 14);
    CHECK(!wheel_encoder_pending(&encoder));
    CHECK_EQUAL(0, encoder.quarter_steps);
    step_cw(&encoder, 20);
    HalWheelEvent event = {0};
    CHECK(wheel_encoder_next(&encoder, &event, NULL));
    CHECK_EQUAL(1, event.detents);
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

static void half_a_click_and_back_emits_nothing_from_any_starting_point(void)
{
    static const bool pins[4][2] = {{false, true}, {true, true}, {true, false}, {false, false}};
    for (int first = 0; first < 4; first++) {
        WheelEncoder encoder;
        wheel_encoder_init(&encoder);
        wheel_encoder_sample(&encoder, pins[first][0], pins[first][1], 10);
        for (uint32_t now_ms = 1000; now_ms < 5000; now_ms += 1000) {
            for (int step = 0; step < 3; step++) {
                const bool *pin = pins[(first + (step & 1)) & 3];
                wheel_encoder_sample(&encoder, pin[0], pin[1], now_ms + (uint32_t)step * 20);
            }
        }
        CHECK(!wheel_encoder_pending(&encoder));
    }
}

static void a_wheel_first_read_between_clicks_soon_finds_where_it_rests(void)
{
    static const bool wrong[][2] = {{true, true}, {true, false}, {false, false}};
    for (int start = 0; start < 3; start++) {
        WheelEncoder encoder;
        wheel_encoder_init(&encoder);
        wheel_encoder_sample(&encoder, wrong[start][0], wrong[start][1], 10);
        wheel_encoder_sample(&encoder, false, true, 12);
        step_cw(&encoder, 1000);
        CHECK(wheel_encoder_next(&encoder, NULL, NULL));
        wheel_encoder_sample(&encoder, true, true, 2000);
        wheel_encoder_sample(&encoder, false, true, 2020);
        CHECK(!wheel_encoder_pending(&encoder));
        step_ccw(&encoder, 3000);
        HalWheelEvent event = {0};
        CHECK(wheel_encoder_next(&encoder, &event, NULL));
        CHECK_EQUAL(-1, event.detents);
        CHECK(!wheel_encoder_pending(&encoder));
    }
}

static void two_quarter_steps_after_a_missed_edge_are_not_a_click(void)
{
    WheelEncoder encoder;
    wheel_encoder_init(&encoder);
    wheel_encoder_sample(&encoder, false, true, 10);
    wheel_encoder_sample(&encoder, true, false, 11);
    wheel_encoder_sample(&encoder, false, false, 12);
    wheel_encoder_sample(&encoder, false, true, 13);
    CHECK(!wheel_encoder_pending(&encoder));
    CHECK_EQUAL(0, encoder.quarter_steps);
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
        TEST_CASE(four_clockwise_transitions_emit_one_positive_detent),
        TEST_CASE(four_counterclockwise_transitions_emit_one_negative_detent),
        TEST_CASE(consecutive_same_direction_detents_coalesce_and_record_dt),
        TEST_CASE(reversing_direction_starts_a_separate_event),
        TEST_CASE(contact_bounce_does_not_emit_spurious_detents),
        TEST_CASE(an_undersampled_reversal_through_a_diagonal_jump_emits_nothing),
        TEST_CASE(a_diagonal_jump_while_turning_back_emits_nothing),
        TEST_CASE(a_missed_edge_resynchronises_and_keeps_the_detent_phase),
        TEST_CASE(a_partial_turn_that_returns_to_the_detent_emits_nothing),
        TEST_CASE(a_button_change_starts_a_new_event_stamped_with_the_held_buttons),
        TEST_CASE(two_separate_power_holds_stay_two_one_detent_events),
        TEST_CASE(one_power_hold_coalesces_two_detents),
        TEST_CASE(changes_in_speed_keep_detent_acceleration_separate),
        TEST_CASE(a_detent_waits_behind_an_earlier_key_transition),
        TEST_CASE(ordering_survives_the_sequence_wrapping),
        TEST_CASE(half_a_click_and_back_emits_nothing_from_any_starting_point),
        TEST_CASE(a_wheel_first_read_between_clicks_soon_finds_where_it_rests),
        TEST_CASE(two_quarter_steps_after_a_missed_edge_are_not_a_click),
        TEST_CASE(clicks_read_late_keep_the_times_they_were_sampled_at),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
