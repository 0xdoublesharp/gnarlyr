#include <string.h>

#include "check.h"
#include "screens/value_entry.h"

static const ValueField HERTZ = {20, 20000, 293, 0, 4, 2, 4};
static const ValueField GAIN = {-120, 120, 0, 1, 2, 5, 10};
static const ValueField QUALITY = {10, 1000, 0, 2, 3, 10, 50};
static const ValueField PREAMP = {-600, 0, 0, 1, 3, 10, 20};

static ValueEntry entry;

static int press(const ValueField *field, int value, int direction)
{
    return value_entry_change(&entry, field, value, (ValueStep){.direction = direction});
}

static int repeat(const ValueField *field, int value, int direction)
{
    return value_entry_change(&entry, field, value,
                              (ValueStep){.direction = direction, .repeated = true});
}

static void at_place(const ValueField *field, int place)
{
    value_entry_start(&entry);
    for (int moves = 0; moves < field->places - place; moves++) {
        value_entry_move(&entry, field, 1);
    }
    CHECK_EQUAL(place, entry.place);
}

static void check_text(const ValueField *field, int value, const char *expected, int active)
{
    char text[VALUE_ENTRY_CAPACITY];
    CHECK_EQUAL(active, value_entry_text(&entry, field, value, text));
    CHECK(strcmp(text, expected) == 0);
}

static void digits_run_from_the_first_to_the_last_and_back_to_the_whole_value(void)
{
    value_entry_start(&entry);
    CHECK_EQUAL(VALUE_ENTRY_WHOLE, entry.place);
    for (int place = 3; place >= 0; place--) {
        CHECK(value_entry_move(&entry, &HERTZ, 1));
        CHECK_EQUAL(place, entry.place);
    }
    CHECK(!value_entry_move(&entry, &HERTZ, 1));
    CHECK_EQUAL(VALUE_ENTRY_WHOLE, entry.place);
    CHECK(value_entry_move(&entry, &HERTZ, -1));
    CHECK_EQUAL(0, entry.place);
}

static void every_digit_steps_its_own_place_in_each_unit(void)
{
    const struct {
        const ValueField *field;
        int value;
    } cases[] = {{&HERTZ, 1000}, {&GAIN, 0}, {&QUALITY, 200}, {&PREAMP, -300}};
    for (int index = 0; index < 4; index++) {
        int size = 1;
        for (int place = 0; place < cases[index].field->places; place++, size *= 10) {
            at_place(cases[index].field, place);
            int value = cases[index].value;
            CHECK_EQUAL(value + size, press(cases[index].field, value, 1));
            int lower = value - size;
            int least = cases[index].field->minimum;
            CHECK_EQUAL(lower < least ? least : lower, press(cases[index].field, value, -1));
        }
    }
}

static void a_digit_carries_into_the_next_and_crosses_zero(void)
{
    at_place(&HERTZ, 0);
    CHECK_EQUAL(1000, press(&HERTZ, 999, 1));
    CHECK_EQUAL(999, press(&HERTZ, 1000, -1));
    at_place(&HERTZ, 2);
    CHECK_EQUAL(1050, press(&HERTZ, 950, 1));
    at_place(&GAIN, 1);
    CHECK_EQUAL(5, press(&GAIN, -5, 1));
    at_place(&QUALITY, 1);
    CHECK_EQUAL(101, press(&QUALITY, 91, 1));
}

static void values_stop_at_their_limits_and_never_wrap(void)
{
    const ValueField *const fields[] = {&HERTZ, &GAIN, &QUALITY, &PREAMP};
    for (int index = 0; index < 4; index++) {
        for (int place = VALUE_ENTRY_WHOLE; place < fields[index]->places; place++) {
            value_entry_start(&entry);
            entry.place = (int8_t)place;
            CHECK_EQUAL(fields[index]->maximum, press(fields[index], fields[index]->maximum, 1));
            CHECK_EQUAL(fields[index]->minimum, press(fields[index], fields[index]->minimum, -1));
        }
    }
    at_place(&HERTZ, 3);
    CHECK_EQUAL(20000, press(&HERTZ, 19500, 1));
    CHECK_EQUAL(20, press(&HERTZ, 900, -1));
}

static void single_presses_reach_every_step_of_a_whole_value(void)
{
    value_entry_start(&entry);
    CHECK_EQUAL(1, press(&GAIN, 0, 1));
    CHECK_EQUAL(72, press(&QUALITY, 71, 1));
    CHECK_EQUAL(-1, press(&PREAMP, 0, -1));
    CHECK_EQUAL(1029, press(&HERTZ, 1000, 1));
    CHECK_EQUAL(21, press(&HERTZ, 20, 1));
    CHECK_EQUAL(970, press(&HERTZ, 999, -1));
}

static void holding_a_key_goes_faster_and_lands_on_round_values(void)
{
    value_entry_start(&entry);
    int value = press(&GAIN, -119, 1);
    for (int step = 0; step < 5; step++) {
        value = repeat(&GAIN, value, 1);
    }
    CHECK_EQUAL(-113, value);
    value = repeat(&GAIN, value, 1);
    CHECK_EQUAL(-110, value);
    for (int step = 0; step < 9; step++) {
        value = repeat(&GAIN, value, 1);
    }
    CHECK_EQUAL(-65, value);
    value = repeat(&GAIN, value, 1);
    CHECK_EQUAL(-60, value);
    CHECK_EQUAL(-50, repeat(&GAIN, value, 1));
    CHECK_EQUAL(-51, press(&GAIN, -50, -1));
}

static void turning_back_or_pausing_returns_to_single_steps(void)
{
    value_entry_start(&entry);
    ValueStep turn = {.direction = 1, .wheel = true, .now_ms = 1000};
    int value = 0;
    for (int step = 0; step < 8; step++, turn.now_ms += 30) {
        value = value_entry_change(&entry, &GAIN, value, turn);
    }
    CHECK_EQUAL(15, value);
    turn.direction = -1;
    CHECK_EQUAL(14, value_entry_change(&entry, &GAIN, 15, turn));
    turn.direction = 1;
    value = 0;
    for (int step = 0; step < 20; step++, turn.now_ms += 100) {
        value = value_entry_change(&entry, &GAIN, value, turn);
    }
    CHECK_EQUAL(20, value);
}

static void a_held_key_moves_a_digit_one_step_at_a_time(void)
{
    at_place(&HERTZ, 1);
    int value = press(&HERTZ, 1000, 1);
    for (int step = 0; step < 30; step++) {
        value = repeat(&HERTZ, value, 1);
    }
    CHECK_EQUAL(1310, value);
}

static void texts_show_every_digit_and_point_at_the_active_one(void)
{
    at_place(&HERTZ, 3);
    check_text(&HERTZ, 85, "0085", 0);
    check_text(&HERTZ, 12500, "12500", 1);
    at_place(&GAIN, 0);
    check_text(&GAIN, -35, "-3.5", 3);
    check_text(&GAIN, 120, "+12.0", 4);
    check_text(&GAIN, 0, "0.0", 2);
    at_place(&GAIN, 1);
    check_text(&GAIN, 120, "+12.0", 2);
    at_place(&QUALITY, 2);
    check_text(&QUALITY, 71, "0.71", 0);
    check_text(&QUALITY, 1000, "10.00", 1);
    at_place(&PREAMP, 2);
    check_text(&PREAMP, -62, "-06.2", 1);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(digits_run_from_the_first_to_the_last_and_back_to_the_whole_value),
        TEST_CASE(every_digit_steps_its_own_place_in_each_unit),
        TEST_CASE(a_digit_carries_into_the_next_and_crosses_zero),
        TEST_CASE(values_stop_at_their_limits_and_never_wrap),
        TEST_CASE(single_presses_reach_every_step_of_a_whole_value),
        TEST_CASE(holding_a_key_goes_faster_and_lands_on_round_values),
        TEST_CASE(turning_back_or_pausing_returns_to_single_steps),
        TEST_CASE(a_held_key_moves_a_digit_one_step_at_a_time),
        TEST_CASE(texts_show_every_digit_and_point_at_the_active_one),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
