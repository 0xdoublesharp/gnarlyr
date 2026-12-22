#include "check.h"
#include "core/wheel_turn.h"

enum {
    SLOW_MS = 150,
    BRISK_MS = 80,
    QUICK_MS = 30,
    LONG_SPIN = 60,
    MENU_ROWS = 16
};

static void separate_clicks_move_one_row_each(void)
{
    WheelTurn turn = {0};
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, 0));
    for (int click = 0; click < LONG_SPIN; click++) {
        CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, SLOW_MS));
    }
    CHECK_EQUAL(1, wheel_turn_rows(&turn, -1, WHEEL_BRISK_MS));
    CHECK_EQUAL(3, wheel_turn_rows(&turn, 3, SLOW_MS));
}

static void a_quick_flick_moves_one_row_per_click(void)
{
    WheelTurn turn = {0};
    for (int click = 0; click < MENU_ROWS; click++) {
        CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, QUICK_MS));
    }
    CHECK_EQUAL(2, wheel_turn_rows(&turn, 1, QUICK_MS));
}

static void a_sustained_fast_spin_ramps_up_one_step_at_a_time(void)
{
    WheelTurn turn = {0};
    int previous = 1;
    int most = 0;
    for (int click = 0; click < LONG_SPIN; click++) {
        int rows = wheel_turn_rows(&turn, 1, QUICK_MS);
        CHECK(rows == previous || rows == previous + 1);
        previous = rows;
        most = rows > most ? rows : most;
    }
    CHECK_EQUAL(WHEEL_FAST_GAIN, most);
}

static void a_brisk_spin_stays_below_a_fast_one(void)
{
    WheelTurn turn = {0};
    int rows = 0;
    for (int click = 0; click < LONG_SPIN; click++) {
        rows = wheel_turn_rows(&turn, 1, BRISK_MS);
    }
    CHECK_EQUAL(WHEEL_BRISK_GAIN, rows);
    CHECK_EQUAL(WHEEL_FAST_GAIN, wheel_turn_rows(&turn, 1, QUICK_MS));
}

static void a_pause_or_a_reversal_drops_back_to_one_row(void)
{
    WheelTurn turn = {0};
    wheel_turn_rows(&turn, LONG_SPIN, QUICK_MS);
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, WHEEL_REGRIP_MS));
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, QUICK_MS));
    wheel_turn_rows(&turn, LONG_SPIN, QUICK_MS);
    CHECK_EQUAL(1, wheel_turn_rows(&turn, -1, QUICK_MS));
}

static void letting_go_to_turn_again_keeps_half_the_speed(void)
{
    WheelTurn turn = {0};
    wheel_turn_rows(&turn, LONG_SPIN, QUICK_MS);
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, SLOW_MS));
    CHECK_EQUAL(2, wheel_turn_rows(&turn, 1, QUICK_MS));
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, SLOW_MS));
    CHECK_EQUAL(1, wheel_turn_rows(&turn, 1, QUICK_MS));
}

static void merged_clicks_ramp_like_separate_ones(void)
{
    WheelTurn merged = {0};
    WheelTurn separate = {0};
    int rows = 0;
    for (int click = 0; click < LONG_SPIN; click++) {
        rows += wheel_turn_rows(&separate, -1, QUICK_MS);
    }
    CHECK_EQUAL(rows, wheel_turn_rows(&merged, -LONG_SPIN, QUICK_MS));
    CHECK_EQUAL(separate.run, merged.run);
}

static void clicks_queued_through_a_stall_keep_the_speed_they_were_turned_at(void)
{
    WheelTurn turn = {0};
    CHECK_EQUAL(6, wheel_turn_rows(&turn, 6, SLOW_MS));
    CHECK_EQUAL(0, turn.run);
}

static void one_click_never_turns_a_page(void)
{
    WheelTurn turn = {0};
    CHECK(!wheel_turn_page(&turn, 1, 0));
    CHECK(!wheel_turn_page(&turn, 1, WHEEL_PAGE_WINDOW_MS));
    CHECK(!wheel_turn_page(&turn, 1, UINT16_MAX));
    CHECK(!wheel_turn_page(&turn, 2, WHEEL_PAGE_WINDOW_MS));
}

static void two_clicks_together_turn_one_page(void)
{
    WheelTurn turn = {0};
    CHECK(!wheel_turn_page(&turn, 1, 0));
    CHECK(wheel_turn_page(&turn, 1, SLOW_MS));
    CHECK(!wheel_turn_page(&turn, 1, SLOW_MS));
    CHECK(wheel_turn_page(&turn, 1, SLOW_MS));
    CHECK(wheel_turn_page(&turn, -5, QUICK_MS));
}

static void turning_back_or_pausing_forgets_half_a_page_turn(void)
{
    WheelTurn turn = {0};
    CHECK(!wheel_turn_page(&turn, 1, 0));
    CHECK(!wheel_turn_page(&turn, -1, SLOW_MS));
    CHECK(!wheel_turn_page(&turn, 1, SLOW_MS));
    CHECK(!wheel_turn_page(&turn, 1, WHEEL_PAGE_WINDOW_MS));
    CHECK(wheel_turn_page(&turn, 1, SLOW_MS));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(separate_clicks_move_one_row_each),
        TEST_CASE(a_quick_flick_moves_one_row_per_click),
        TEST_CASE(a_sustained_fast_spin_ramps_up_one_step_at_a_time),
        TEST_CASE(a_brisk_spin_stays_below_a_fast_one),
        TEST_CASE(a_pause_or_a_reversal_drops_back_to_one_row),
        TEST_CASE(letting_go_to_turn_again_keeps_half_the_speed),
        TEST_CASE(merged_clicks_ramp_like_separate_ones),
        TEST_CASE(clicks_queued_through_a_stall_keep_the_speed_they_were_turned_at),
        TEST_CASE(one_click_never_turns_a_page),
        TEST_CASE(two_clicks_together_turn_one_page),
        TEST_CASE(turning_back_or_pausing_forgets_half_a_page_turn),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
