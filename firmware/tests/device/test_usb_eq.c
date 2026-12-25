#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/equalizer.h"
#include "device/usb_eq_control.h"

enum {
    FRAMES = 24000,
    WORDS = 2 * FRAMES,
    FULL_SCALE = 8388607,
    RATES = 6,
    CURVES = 5,
    WIDEBAND = 192000,
    PRECISION = 24,
    PLAYER_DIFFERENCE = FULL_SCALE / 4096,
    LARGEST_KINK = FULL_SCALE / 2000,
    WORST_CASE_PRECISION = FULL_SCALE / 30000,
    RING_WORDS = 2 * USB_EQ_RING_FRAMES
};

static const uint32_t RATE[RATES] = {44100, 48000, 88200, 96000, 176400, 192000};
static const double PI = 3.14159265358979323846;

static UsbEqFilter filter;
static Equalizer reference;
static uint32_t input[WORDS];
static uint32_t output[WORDS];
static uint32_t expected[WORDS];
static double exact[WORDS];
static UsbEqControl control;
static UsbEqEngine engine;
static UsbEqLink link;
static uint32_t shared_ring[RING_WORDS];
static uint32_t output_ring[RING_WORDS];

static HalAudioEqualizer parametric(int count, int16_t gain, unsigned shelves)
{
    static const uint16_t HZ[] = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    HalAudioEqualizer curve = {.is_parametric = true, .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
    curve.parametric.count = (uint8_t)count;
    for (int index = 0; index < count; index++) {
        uint8_t type = (uint8_t)((shelves >> index & 1u) == 0 ? PARAMETRIC_PEAK
                                 : index % 2 == 0             ? PARAMETRIC_LOW_SHELF
                                                              : PARAMETRIC_HIGH_SHELF);
        int16_t signed_gain = index % 3 == 2 ? (int16_t)-gain : gain;
        curve.parametric.filters[index] = (ParametricFilter){
            .hz = HZ[index], .q = 71, .gain = signed_gain, .type = type, .enabled = true};
    }
    return curve;
}

static HalAudioEqualizer bands(void)
{
    HalAudioEqualizer curve = {.band_count = 10, .pre_gain = 12000};
    for (int band = 0; band < 10; band++) {
        curve.band_hz[band] = (uint16_t)(31 << band);
        curve.gain_half_db[band] = (int8_t)(band % 2 == 0 ? 12 : -9);
    }
    return curve;
}

static HalAudioEqualizer curve_of(int index)
{
    return index == 0   ? parametric(10, 60, 0)
           : index == 1 ? parametric(10, 120, 0x201)
           : index == 2 ? parametric(8, -90, 0x0F)
           : index == 3 ? parametric(1, 120, 1)
                        : bands();
}

static int32_t sample_of(const uint32_t *words, uint32_t index)
{
    return (int32_t)words[index] >> 8;
}

static void fill_noise(void)
{
    uint32_t seed = 1;
    for (uint32_t index = 0; index < WORDS; index++) {
        seed = seed * 1664525u + 1013904223u;
        input[index] = seed & ~0xFFu;
    }
}

static void fill_sine(double hz, uint32_t rate, double level)
{
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        int32_t sample = (int32_t)lround(level * sin(2.0 * PI * hz * frame / rate));
        input[2 * frame] = input[2 * frame + 1] = (uint32_t)sample << 8;
    }
}

static bool start_filter(const HalAudioEqualizer *curve, uint32_t rate)
{
    memset(&filter, 0, sizeof filter);
    bool active = usb_eq_design(usb_eq_spare_bank(&filter), curve, rate);
    usb_eq_use_bank(&filter);
    usb_eq_clear_states(&filter);
    return active;
}

static void run_filter(uint32_t from, uint32_t frames)
{
    memcpy(output + 2 * from, input + 2 * from, 2 * frames * sizeof output[0]);
    usb_eq_filter_block(&filter, output + 2 * from, frames);
}

static void run_reference(const HalAudioEqualizer *curve, uint32_t rate)
{
    memcpy(expected, input, sizeof expected);
    CHECK(equalizer_design(&reference, curve, rate));
    equalizer_run(&reference, expected, FRAMES);
}

static void run_exact_section(const UsbEqSection *section, int channel)
{
    double zero[2] = {ldexp(section->newest, -29), ldexp(section->oldest, -29)};
    double pole[2] = {ldexp(section->a1, -30), ldexp(section->a2, -30)};
    double middle = section->kind == USB_EQ_LOW_SHELF ? zero[0] + zero[1] : -(zero[0] + zero[1]);
    double past[4] = {0};
    if (section->kind == USB_EQ_PEAK) {
        zero[1] = -zero[0];
        middle = 0;
    }
    for (int index = channel; index < WORDS; index += 2) {
        double sample = exact[index];
        double change = zero[0] * sample + middle * past[0] + zero[1] * past[1] +
                        pole[0] * past[2] + pole[1] * past[3];
        past[1] = past[0];
        past[0] = sample;
        past[3] = past[2];
        past[2] = change;
        exact[index] = sample + change;
    }
}

static void run_exact(void)
{
    const UsbEqBank *bank = &filter.banks[filter.current];
    for (int index = 0; index < WORDS; index++) {
        exact[index] = sample_of(input, (uint32_t)index) * ldexp(bank->gain, -28);
    }
    for (int slot = 0; slot < USB_EQ_SLOTS; slot++) {
        if (bank->sections[slot].kind != USB_EQ_NONE) {
            run_exact_section(&bank->sections[slot], 0);
            run_exact_section(&bank->sections[slot], 1);
        }
    }
}

static double largest_error(uint32_t first)
{
    double largest = 0;
    for (uint32_t index = 2 * first; index < WORDS; index++) {
        largest = fmax(largest, fabs(sample_of(output, index) - exact[index]));
    }
    return largest;
}

static int32_t largest_difference(void)
{
    int32_t largest = 0;
    for (uint32_t index = 0; index < WORDS; index++) {
        int32_t difference = abs(sample_of(output, index) - sample_of(expected, index));
        largest = difference > largest ? difference : largest;
    }
    return largest;
}

static void every_curve_matches_the_player_equalizer_at_every_rate(void)
{
    fill_noise();
    for (int rate = 0; rate < RATES; rate++) {
        for (int index = 0; index < CURVES; index++) {
            HalAudioEqualizer curve = curve_of(index);
            CHECK(start_filter(&curve, RATE[rate]));
            run_filter(0, FRAMES);
            run_reference(&curve, RATE[rate]);
            CHECK(largest_difference() <= PLAYER_DIFFERENCE);
        }
    }
}

static void rounding_stays_within_a_few_steps_of_exact_arithmetic(void)
{
    fill_noise();
    for (int rate = 0; rate < RATES; rate++) {
        for (int index = 0; index < CURVES; index++) {
            HalAudioEqualizer curve = curve_of(index);
            CHECK(start_filter(&curve, RATE[rate]));
            run_filter(0, FRAMES);
            run_exact();
            CHECK(largest_error(0) <= PRECISION);
        }
    }
}

static double section_decibels(const UsbEqSection *section, double angle)
{
    double newest = ldexp(section->newest, -29);
    double oldest = section->kind == USB_EQ_PEAK ? -newest : ldexp(section->oldest, -29);
    double sign = section->kind == USB_EQ_LOW_SHELF ? 1 : -1;
    double middle = section->kind == USB_EQ_PEAK ? 0 : sign * (newest + oldest);
    double a1 = ldexp(section->a1, -30);
    double a2 = ldexp(section->a2, -30);
    double pole_re = 1 - a1 * cos(angle) - a2 * cos(2 * angle);
    double pole_im = a1 * sin(angle) + a2 * sin(2 * angle);
    double zero_re = pole_re + newest + middle * cos(angle) + oldest * cos(2 * angle);
    double zero_im = pole_im - middle * sin(angle) - oldest * sin(2 * angle);
    return 10 *
           log10((zero_re * zero_re + zero_im * zero_im) / (pole_re * pole_re + pole_im * pole_im));
}

static void each_filter_type_has_the_response_the_player_draws(void)
{
    static const uint16_t HZ[] = {20, 60, 300, 1000, 5000, 15000};
    HalAudioEqualizer curve = {.is_parametric = true};
    curve.parametric.count = 1;
    for (int test = 0; test < 6 * 3; test++) {
        ParametricFilter wanted = {.hz = HZ[test / 3],
                                   .q = 71,
                                   .gain = test % 2 ? 120 : -120,
                                   .type = (uint8_t)(test % 3),
                                   .enabled = true};
        curve.parametric.filters[0] = wanted;
        UsbEqBank *bank = usb_eq_spare_bank(&filter);
        CHECK(usb_eq_design(bank, &curve, WIDEBAND));
        for (int point = 0; point < 6; point++) {
            double drawn = parametric_response(&curve.parametric, HZ[point], WIDEBAND) / 10.0;
            double played = section_decibels(&bank->sections[0], 2 * PI * HZ[point] / WIDEBAND);
            CHECK(fabs(drawn - played) < 0.2);
        }
    }
}

static void a_flat_curve_passes_every_sample_unchanged(void)
{
    HalAudioEqualizer flat = parametric(10, 0, 0);
    fill_noise();
    CHECK(!start_filter(&flat, WIDEBAND));
    run_filter(0, FRAMES);
    CHECK_EQUAL(0, memcmp(input, output, sizeof input));
}

static void fill_worst_case(const HalAudioEqualizer *curve, uint32_t rate)
{
    static int32_t response[FRAMES];
    memset(input, 0, sizeof input);
    input[0] = input[1] = (uint32_t)(FULL_SCALE / 4) << 8;
    CHECK(start_filter(curve, rate));
    run_filter(0, FRAMES);
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        response[frame] = sample_of(output, 2 * frame);
    }
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        int32_t sample = response[FRAMES - 1 - frame] < 0 ? -FULL_SCALE - 1 : FULL_SCALE;
        input[2 * frame] = input[2 * frame + 1] = (uint32_t)sample << 8;
    }
}

static void the_loudest_possible_input_never_clips_or_wraps(void)
{
    for (int index = 0; index < CURVES; index++) {
        HalAudioEqualizer curve = curve_of(index);
        fill_worst_case(&curve, WIDEBAND);
        CHECK(start_filter(&curve, WIDEBAND));
        run_filter(0, FRAMES);
        run_exact();
        if (curve.is_parametric) {
            CHECK(largest_error(0) <= WORST_CASE_PRECISION);
            CHECK(sample_of(output, WORDS - 2) < FULL_SCALE);
        }
        CHECK(sample_of(output, WORDS - 2) > FULL_SCALE / 8);
    }
}

static int32_t largest_bend(uint32_t from, uint32_t to)
{
    int32_t largest = 0;
    for (uint32_t frame = from + 1; frame + 1 < to; frame++) {
        int32_t bend = abs(sample_of(output, 2 * frame - 2) - 2 * sample_of(output, 2 * frame) +
                           sample_of(output, 2 * frame + 2));
        largest = bend > largest ? bend : largest;
    }
    return largest;
}

static void change_during_a_tone(HalAudioEqualizer before, HalAudioEqualizer after, uint32_t rate)
{
    enum {
        CHANGE_AT = FRAMES / 2
    };
    fill_sine(400, rate, FULL_SCALE / 2.0);
    (void)start_filter(&before, rate);
    run_filter(0, CHANGE_AT);
    (void)usb_eq_design(usb_eq_spare_bank(&filter), &after, rate);
    usb_eq_change_bank(&filter);
    CHECK(filter.changing);
    run_filter(CHANGE_AT, FRAMES - CHANGE_AT);
    CHECK(!filter.changing);
    int32_t before_bend = largest_bend(CHANGE_AT / 2, CHANGE_AT);
    int32_t after_bend = largest_bend(FRAMES - 2000, FRAMES);
    int32_t steady = before_bend > after_bend ? before_bend : after_bend;
    int32_t swap_bend = largest_bend(CHANGE_AT - 8, FRAMES);
    CHECK(swap_bend <= steady + LARGEST_KINK);
}

static void a_curve_change_ramps_without_a_step(void)
{
    HalAudioEqualizer flat = parametric(0, 0, 0);
    for (int rate = 0; rate < RATES; rate++) {
        change_during_a_tone(curve_of(0), curve_of(1), RATE[rate]);
        change_during_a_tone(curve_of(1), curve_of(2), RATE[rate]);
        change_during_a_tone(flat, curve_of(3), RATE[rate]);
        change_during_a_tone(curve_of(1), flat, RATE[rate]);
    }
}

static void a_changed_curve_settles_on_the_new_response(void)
{
    enum {
        CHANGE_AT = 2000
    };
    HalAudioEqualizer before = curve_of(0);
    HalAudioEqualizer after = curve_of(2);
    fill_noise();
    CHECK(start_filter(&before, 48000));
    run_filter(0, CHANGE_AT);
    CHECK(usb_eq_design(usb_eq_spare_bank(&filter), &after, 48000));
    usb_eq_change_bank(&filter);
    run_filter(CHANGE_AT, FRAMES - CHANGE_AT);
    run_exact();
    CHECK(largest_error(FRAMES - 1000) <= PRECISION);
}

static int sections_in(const UsbEqBank *bank)
{
    int count = 0;
    for (int slot = 0; slot < USB_EQ_SLOTS; slot++) {
        count += bank->sections[slot].kind != USB_EQ_NONE;
    }
    return count;
}

static int sections_kept(unsigned shelves, uint32_t rate)
{
    HalAudioEqualizer curve = parametric(10, 60, shelves);
    UsbEqBank *bank = usb_eq_spare_bank(&filter);
    CHECK(usb_eq_design(bank, &curve, rate));
    CHECK(usb_eq_frame_cycles(bank) <= USB_EQ_CYCLES_PER_SECOND / rate);
    return sections_in(bank);
}

static void ten_filters_fit_at_every_rate_within_the_shelf_limits(void)
{
    for (int rate = 0; rate < RATES; rate++) {
        CHECK_EQUAL(10, sections_kept(0, RATE[rate]));
        CHECK_EQUAL(10, sections_kept(0x00F, RATE[rate]));
    }
    CHECK_EQUAL(10, sections_kept(0x3FF, 96000));
    CHECK_EQUAL(10, sections_kept(0x07F, 176400));
    CHECK_EQUAL(9, sections_kept(0x3FF, 176400));
    CHECK_EQUAL(8, sections_kept(0x3FF, WIDEBAND));
}

static void start_engine(const HalAudioEqualizer *curve, uint32_t rate)
{
    memset(&control, 0, sizeof control);
    memset(&engine, 0, sizeof engine);
    memset(shared_ring, 0x55, sizeof shared_ring);
    memset(output_ring, 0, sizeof output_ring);
    engine.control = &control;
    engine.ring = shared_ring;
    link = (UsbEqLink){.control = &control, .ring = shared_ring, .output = output_ring};
    control.rate = rate;
    CHECK(!usb_eq_engine_plan(&engine));
    usb_eq_engine_tick(&engine);
    usb_eq_link_set_curve(&control, curve);
    CHECK(usb_eq_engine_plan(&engine));
    CHECK_EQUAL(1, control.planned);
}

static void send_frames(uint32_t from, uint32_t to)
{
    for (uint32_t index = 2 * from; index < 2 * to; index++) {
        shared_ring[index % RING_WORDS] = input[index];
    }
}

static void stream_through_the_ring(uint32_t first, uint32_t total, uint32_t packet)
{
    uint32_t copied = first;
    for (uint32_t written = first; written < total;) {
        uint32_t next = written + packet < total ? written + packet : total;
        send_frames(written, next);
        written = next;
        usb_eq_link_publish(&link, (UsbEqStream){1, first, written});
        usb_eq_engine_tick(&engine);
        usb_eq_link_copy(&link, USB_EQ_BLOCK_FRAMES);
        CHECK(written - link.copied < USB_EQ_UNROLL || written - link.copied <= packet);
        for (; copied != link.copied; copied++) {
            output[2 * copied] = output_ring[2 * copied % RING_WORDS];
            output[2 * copied + 1] = output_ring[2 * copied % RING_WORDS + 1];
        }
    }
    CHECK(total - copied < USB_EQ_UNROLL);
}

static void check_ring_output(const HalAudioEqualizer *curve, uint32_t rate)
{
    memcpy(expected, output, sizeof expected);
    CHECK(start_filter(curve, rate));
    run_filter(0, FRAMES);
    CHECK_EQUAL(0, memcmp(expected, output, sizeof expected));
}

static void the_ring_carries_a_filtered_stream_across_its_end(void)
{
    HalAudioEqualizer curve = curve_of(1);
    fill_noise();
    start_engine(&curve, 176400);
    CHECK_EQUAL(USB_EQ_RUNNING, control.reply);
    stream_through_the_ring(0, FRAMES, 23);
    check_ring_output(&curve, 176400);
}

static void an_unaligned_start_filters_from_its_first_frame(void)
{
    HalAudioEqualizer curve = curve_of(0);
    fill_noise();
    memset(input, 0, 2 * 4093 * sizeof input[0]);
    memset(output, 0, sizeof output);
    start_engine(&curve, 48000);
    stream_through_the_ring(4093, FRAMES, 48);
    check_ring_output(&curve, 48000);
}

static void nothing_is_copied_until_a_restart_is_answered(void)
{
    HalAudioEqualizer curve = curve_of(0);
    start_engine(&curve, 48000);
    usb_eq_link_publish(&link, (UsbEqStream){1, 0, 96});
    usb_eq_link_copy(&link, 96);
    CHECK_EQUAL(0, link.copied);
    usb_eq_engine_tick(&engine);
    usb_eq_link_copy(&link, 64);
    CHECK_EQUAL(64, link.copied);
    usb_eq_link_publish(&link, (UsbEqStream){2, 1001, 1101});
    usb_eq_link_copy(&link, 64);
    CHECK_EQUAL(1001, link.copied);
    usb_eq_engine_tick(&engine);
    usb_eq_link_copy(&link, 1000);
    CHECK_EQUAL(1100, link.copied);
    CHECK_EQUAL(0, shared_ring[2 * 1000]);
}

static void a_flat_curve_asks_for_core_1_to_stop(void)
{
    HalAudioEqualizer flat = parametric(3, 0, 0);
    start_engine(&flat, 48000);
    CHECK_EQUAL(USB_EQ_FLAT, control.reply);
}

static void a_second_curve_waits_for_the_first_ramp(void)
{
    HalAudioEqualizer first = curve_of(0);
    HalAudioEqualizer second = curve_of(2);
    HalAudioEqualizer third = curve_of(1);
    start_engine(&first, 48000);
    usb_eq_link_publish(&link, (UsbEqStream){1, 0, 0});
    usb_eq_link_set_curve(&control, &second);
    CHECK(usb_eq_engine_plan(&engine));
    CHECK(engine.filter.changing);
    usb_eq_link_set_curve(&control, &third);
    CHECK(!usb_eq_engine_plan(&engine));
    usb_eq_link_publish(&link, (UsbEqStream){1, 0, 2100});
    usb_eq_engine_tick(&engine);
    CHECK(!engine.filter.changing);
    CHECK(usb_eq_engine_plan(&engine));
    CHECK_EQUAL(3, control.planned);
}

static void the_clock_follows_the_work(void)
{
    HalAudioEqualizer full = curve_of(0);
    HalAudioEqualizer one = curve_of(3);
    start_engine(&full, 44100);
    CHECK_EQUAL(4, usb_eq_engine_divider(&engine));
    start_engine(&full, 96000);
    CHECK_EQUAL(2, usb_eq_engine_divider(&engine));
    start_engine(&full, 192000);
    CHECK_EQUAL(1, usb_eq_engine_divider(&engine));
    start_engine(&one, 192000);
    CHECK_EQUAL(4, usb_eq_engine_divider(&engine));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_curve_matches_the_player_equalizer_at_every_rate),
        TEST_CASE(rounding_stays_within_a_few_steps_of_exact_arithmetic),
        TEST_CASE(each_filter_type_has_the_response_the_player_draws),
        TEST_CASE(a_flat_curve_passes_every_sample_unchanged),
        TEST_CASE(the_loudest_possible_input_never_clips_or_wraps),
        TEST_CASE(a_curve_change_ramps_without_a_step),
        TEST_CASE(a_changed_curve_settles_on_the_new_response),
        TEST_CASE(ten_filters_fit_at_every_rate_within_the_shelf_limits),
        TEST_CASE(the_ring_carries_a_filtered_stream_across_its_end),
        TEST_CASE(an_unaligned_start_filters_from_its_first_frame),
        TEST_CASE(nothing_is_copied_until_a_restart_is_answered),
        TEST_CASE(a_flat_curve_asks_for_core_1_to_stop),
        TEST_CASE(a_second_curve_waits_for_the_first_ramp),
        TEST_CASE(the_clock_follows_the_work),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
