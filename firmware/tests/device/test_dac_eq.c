#include <math.h>
#include <stddef.h>

#include "check.h"
#include "device/dac_eq.h"

enum {
    SAMPLE_RATE = 48000,
    COEFFICIENT_SCALE = 32768,
    SOFTWARE_SCALE = 1 << EQUALIZER_COEFFICIENT_BITS,
    SOFTWARE_UNITS_PER_DAC_STEP = SOFTWARE_SCALE / COEFFICIENT_SCALE,
    COEFFICIENT_WRITES = 54,
    CONTROL_WRITES = 2,
    WRITE_COUNT = BOARD_DAC_CHIPS * (COEFFICIENT_WRITES + CONTROL_WRITES)
};

static const double PI = 3.14159265358979323846;

static Equalizer design_curve(int bands, uint32_t rate)
{
    Equalizer eq = {0};
    HalAudioEqualizer curve = {.band_hz = {1000, 2000, 4000, 8000},
                               .gain_half_db = {8, -6, -4, 4},
                               .band_count = (uint8_t)bands,
                               .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN * 3 / 4};
    CHECK_EQUAL(bands != 0, equalizer_design(&eq, &curve, rate));
    CHECK_EQUAL(bands, eq.section_count);
    return eq;
}

static void bypass_and_more_than_three_sections_fall_back(void)
{
    DacEqProgram out = {.enabled = true};
    Equalizer eq = design_curve(0, SAMPLE_RATE);
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);

    out.enabled = true;
    CHECK(!dac_eq_from_equalizer(NULL, SAMPLE_RATE, &out));
    CHECK(!out.enabled);

    eq = design_curve(4, SAMPLE_RATE);
    out.enabled = true;
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
}

static void only_active_sos_stages_are_enabled(void)
{
    const uint8_t control1[] = {0xC0, 0xF0, 0xF2};
    const uint8_t control2[] = {0x08, 0x0C, 0x0C};
    for (int bands = 1; bands <= 3; bands++) {
        Equalizer eq = design_curve(bands, SAMPLE_RATE);
        DacEqProgram out;
        CHECK(dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
        CHECK(out.enabled);
        CHECK_EQUAL(control1[bands - 1], out.control1);
        CHECK_EQUAL(control2[bands - 1], out.control2);
        for (size_t i = (size_t)bands * 15; i < sizeof out.coeffs; i++) {
            CHECK_EQUAL(0, out.coeffs[i]);
        }
    }
}

static void coefficients_follow_register_order_and_feedback_signs(void)
{
    Equalizer eq = {.section_count = 3,
                    .sections = {
                        {SOFTWARE_SCALE, -3 * SOFTWARE_SCALE / 2, SOFTWARE_SCALE / 2,
                         SOFTWARE_SCALE / 2, -SOFTWARE_SCALE / 4},
                        {SOFTWARE_SCALE / 4, -SOFTWARE_SCALE / 2, -SOFTWARE_SCALE,
                         -SOFTWARE_SCALE / 4, SOFTWARE_SCALE / 8},
                        {SOFTWARE_SCALE / 8, SOFTWARE_SCALE / 2, SOFTWARE_SCALE / 4,
                         SOFTWARE_SCALE / 4, -SOFTWARE_SCALE / 2},
                    }};
    const uint8_t expected[54] = {
        0x00, 0x80, 0, 0x00, 0x40, 1, 0x00, 0x40, 0, 0x00, 0xC0, 1, 0x00, 0x20, 0,
        0x00, 0x20, 0, 0x00, 0xC0, 1, 0x00, 0x80, 1, 0x00, 0x20, 0, 0x00, 0xF0, 1,
        0x00, 0x10, 0, 0x00, 0x40, 0, 0x00, 0x20, 0, 0x00, 0xE0, 1, 0x00, 0x40, 0,
    };
    DacEqProgram out;
    CHECK(dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    for (size_t i = 0; i < sizeof expected; i++) {
        CHECK_EQUAL(expected[i], out.coeffs[i]);
    }
}

static void coefficients_round_to_the_nearest_step_and_must_fit(void)
{
    const int32_t max = 2 * SOFTWARE_SCALE - SOFTWARE_UNITS_PER_DAC_STEP;
    const int32_t half_step = SOFTWARE_UNITS_PER_DAC_STEP / 2;
    Equalizer eq = {.section_count = 1,
                    .sections = {{max, -2 * SOFTWARE_SCALE, SOFTWARE_SCALE, 0, half_step}}};
    DacEqProgram out;
    CHECK(dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    const uint8_t expected[15] = {0xFF, 0xFF, 0, 0x00, 0x00, 1,    0x00, 0x80,
                                  0,    0x00, 0, 0,    0xFF, 0xFF, 1};
    for (size_t i = 0; i < sizeof expected; i++) {
        CHECK_EQUAL(expected[i], out.coeffs[i]);
    }

    eq.sections[0].b0 = max + 1;
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
    eq.sections[0].b0 = max;
    eq.sections[0].b1 = -2 * SOFTWARE_SCALE - 1;
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
    eq.sections[0].b1 = 0;
    eq.sections[0].b2 = -half_step;
    CHECK(dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK_EQUAL(0xFF, out.coeffs[6]);
    CHECK_EQUAL(0xFF, out.coeffs[7]);
    CHECK_EQUAL(1, out.coeffs[8]);
    eq.sections[0].a1 = INT32_MIN;
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
}

static void rounding_a_pole_onto_the_unit_circle_falls_back(void)
{
    Equalizer eq = {.section_count = 1,
                    .sections = {{.b0 = SOFTWARE_SCALE,
                                  .a1 = SOFTWARE_SCALE - SOFTWARE_UNITS_PER_DAC_STEP / 4}}};
    DacEqProgram out = {.enabled = true};
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
}

static void excessive_dc_gain_error_falls_back(void)
{
    Equalizer eq = {0};
    const HalAudioEqualizer curve = {.band_hz = {62},
                                     .gain_half_db = {-8},
                                     .band_count = 1,
                                     .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN * 3 / 4};
    DacEqProgram out = {.enabled = true};
    CHECK(equalizer_design(&eq, &curve, SAMPLE_RATE));
    CHECK(!dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
    CHECK(!out.enabled);
}

static void only_compatible_echo_rates_allow_hardware_eq(void)
{
    const uint32_t supported[] = {32000, 44100, 48000, 88200, 96000, 176400};
    Equalizer eq = {.section_count = 1, .sections = {{.b0 = SOFTWARE_SCALE}}};
    DacEqProgram out;
    for (size_t i = 0; i < sizeof supported / sizeof supported[0]; i++) {
        CHECK(dac_eq_from_equalizer(&eq, supported[i], &out));
    }
    const uint32_t unavailable[] = {0, 16000, 192000, 384000};
    for (size_t i = 0; i < sizeof unavailable / sizeof unavailable[0]; i++) {
        CHECK(!dac_eq_from_equalizer(&eq, unavailable[i], &out));
        CHECK(!out.enabled);
    }
}

static void high_rate_pcm_can_offload_three_designed_biquads(void)
{
    HalAudioEqualizer curve = {.band_hz = {4000, 8000, 12000},
                               .gain_half_db = {8, -6, -4},
                               .band_count = 3,
                               .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN * 3 / 4};
    const uint32_t rates[] = {96000, 176400};
    for (size_t index = 0; index < sizeof rates / sizeof rates[0]; index++) {
        Equalizer eq;
        DacEqProgram out;
        CHECK(equalizer_design(&eq, &curve, rates[index]));
        CHECK(dac_eq_from_equalizer(&eq, rates[index], &out));
        CHECK_EQUAL(0xF2, out.control1);
        CHECK_EQUAL(0x0C, out.control2);
    }
}

static void the_bass_preset_can_fall_back_at_the_dac_coefficient_resolution(void)
{
    HalAudioEqualizer curve = {
        .band_hz = {63, 125}, .gain_half_db = {10, 6}, .band_count = 2, .pre_gain = 14336};
    const uint32_t rates[] = {44100, 48000, 96000, 176400, 192000};
    for (size_t index = 0; index < sizeof rates / sizeof rates[0]; index++) {
        Equalizer eq;
        DacEqProgram out;
        CHECK(equalizer_design(&eq, &curve, rates[index]));
        CHECK_EQUAL(2, eq.section_count);
        CHECK(!dac_eq_from_equalizer(&eq, rates[index], &out));
        CHECK(!out.enabled);
    }
}

static int32_t decode_coefficient(const uint8_t *bytes)
{
    return bytes[0] + 256 * bytes[1] - 65536 * bytes[2];
}

static double polynomial_magnitude(double c0, double c1, double c2, double radians)
{
    return hypot(c0 + c1 * cos(radians) + c2 * cos(2 * radians),
                 c1 * sin(radians) + c2 * sin(2 * radians));
}

static double software_magnitude(const EqualizerSection *section, double radians)
{
    return polynomial_magnitude(section->b0, section->b1, section->b2, radians) /
           polynomial_magnitude(SOFTWARE_SCALE, -section->a1, -section->a2, radians);
}

static double hardware_magnitude(const uint8_t *bytes, double radians)
{
    return polynomial_magnitude(decode_coefficient(bytes), decode_coefficient(bytes + 3),
                                decode_coefficient(bytes + 6), radians) /
           polynomial_magnitude(COEFFICIENT_SCALE, decode_coefficient(bytes + 9),
                                decode_coefficient(bytes + 12), radians);
}

static void quantized_response_matches_the_software_cascade(void)
{
    const uint32_t frequencies[] = {0, 1000, 2000, 4000, SAMPLE_RATE / 8, SAMPLE_RATE / 4};
    for (int bands = 1; bands <= 3; bands++) {
        Equalizer eq = design_curve(bands, SAMPLE_RATE);
        DacEqProgram out = {0};
        CHECK(dac_eq_from_equalizer(&eq, SAMPLE_RATE, &out));
        for (size_t i = 0; i < sizeof frequencies / sizeof frequencies[0]; i++) {
            double radians = 2 * PI * frequencies[i] / SAMPLE_RATE;
            double software = 1;
            double hardware = 1;
            for (int band = 0; band < bands; band++) {
                software *= software_magnitude(&eq.sections[band], radians);
                hardware *= hardware_magnitude(out.coeffs + band * 15, radians);
            }
            CHECK(fabs(20 * log10(hardware / software)) < 0.1);
        }
    }
}

static double cascade_difference(const Equalizer *eq, const DacEqProgram *program, double radians)
{
    double ratio = 1;
    for (int index = 0; index < eq->section_count; index++) {
        ratio *= hardware_magnitude(program->coeffs + index * 15, radians) /
                 software_magnitude(&eq->sections[index], radians);
    }
    return fabs(20 * log10(ratio));
}

static double worst_difference(const Equalizer *eq, const DacEqProgram *program, uint32_t rate)
{
    double worst = 0;
    for (double hz = 20; hz < 20000; hz *= 1.04) {
        worst = fmax(worst, cascade_difference(eq, program, 2 * PI * hz / rate));
    }
    return worst;
}

static Equalizer design_filters(const ParametricFilter *filter, int count, uint32_t rate)
{
    Equalizer eq = {0};
    HalAudioEqualizer curve = {.is_parametric = true,
                               .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN,
                               .parametric = {.count = (uint8_t)count}};
    for (int index = 0; index < count; index++) {
        curve.parametric.filters[index] = *filter;
        curve.parametric.filters[index].hz = (uint16_t)(filter->hz << index);
    }
    CHECK(equalizer_design(&eq, &curve, rate));
    return eq;
}

static void filters_too_low_for_the_dac_coefficients_fall_back(void)
{
    static const struct {
        uint32_t rate;
        ParametricFilter filter;
    } filters[] = {
        {44100, {45, 50, -80, PARAMETRIC_PEAK, true}},
        {44100, {60, 200, 80, PARAMETRIC_LOW_SHELF, true}},
        {48000, {45, 100, 50, PARAMETRIC_PEAK, true}},
        {48000, {70, 200, -80, PARAMETRIC_HIGH_SHELF, true}},
        {88200, {32, 50, 80, PARAMETRIC_LOW_SHELF, true}},
        {96000, {90, 100, 50, PARAMETRIC_PEAK, true}},
        {176400, {45, 50, 40, PARAMETRIC_LOW_SHELF, true}},
    };
    for (size_t i = 0; i < sizeof filters / sizeof filters[0]; i++) {
        Equalizer eq = design_filters(&filters[i].filter, 1, filters[i].rate);
        DacEqProgram out;
        CHECK(!dac_eq_from_equalizer(&eq, filters[i].rate, &out));
        CHECK(!out.enabled);
    }
}

static int accepted_curves_match_the_software(uint8_t type, uint16_t hz, uint32_t rate)
{
    static const uint16_t qs[] = {30, 70, 141, 300, 1000};
    static const int16_t gains[] = {-120, -50, -10, 30, 90, 120};
    int accepted = 0;
    for (int index = 0; index < 3 * 5 * 6; index++) {
        const ParametricFilter filter = {hz, qs[index / 3 % 5], gains[index / 15], type, true};
        Equalizer eq = design_filters(&filter, 1 + index % 3, rate);
        DacEqProgram out;
        if (dac_eq_from_equalizer(&eq, rate, &out)) {
            CHECK(worst_difference(&eq, &out, rate) < 0.25);
            accepted++;
        }
    }
    return accepted;
}

static void every_curve_the_dac_accepts_sounds_like_the_software_one(void)
{
    static const uint32_t rates[] = {44100, 48000, 96000, 176400};
    static const uint16_t frequencies[] = {30, 45, 60, 125, 200, 315, 500, 1000, 3000};
    int accepted = 0;
    for (size_t r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        for (size_t f = 0; f < sizeof frequencies / sizeof frequencies[0]; f++) {
            for (uint8_t type = PARAMETRIC_PEAK; type <= PARAMETRIC_HIGH_SHELF; type++) {
                accepted += accepted_curves_match_the_software(type, frequencies[f], rates[r]);
            }
        }
    }
    CHECK(accepted > 1400);
}

static void graphic_bands_from_1_khz_run_on_the_dac_at_44_1_and_48_khz(void)
{
    static const uint16_t bands[] = {1000, 2000, 4000, 8000};
    for (int index = 0; index < 4 * 41; index++) {
        int gain = index % 41 - 20;
        double pre_gain = HAL_AUDIO_UNITY_PRE_GAIN * pow(10, -(gain > 0 ? gain : 0) / 40.0);
        const HalAudioEqualizer curve = {.band_hz = {bands[index / 41]},
                                         .gain_half_db = {(int8_t)gain},
                                         .band_count = 1,
                                         .pre_gain = (uint16_t)pre_gain};
        for (uint32_t rate = 44100; gain != 0 && rate <= 48000; rate += 3900) {
            Equalizer eq = {0};
            DacEqProgram out;
            CHECK(equalizer_design(&eq, &curve, rate));
            CHECK(dac_eq_from_equalizer(&eq, rate, &out));
        }
    }
}

typedef struct Write {
    uint8_t address;
    uint32_t map;
    uint8_t value;
} Write;

typedef struct RecordingBus {
    Write writes[WRITE_COUNT + CONTROL_WRITES * BOARD_DAC_CHIPS];
    int count;
    int fail_at;
} RecordingBus;

static bool record_write(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    RecordingBus *record = context;
    int index = record->count++;
    CHECK(index < WRITE_COUNT + CONTROL_WRITES * BOARD_DAC_CHIPS);
    if (index >= WRITE_COUNT + CONTROL_WRITES * BOARD_DAC_CHIPS) {
        return false;
    }
    record->writes[index] = (Write){address, map, value};
    return record->count != record->fail_at;
}

static void check_register(const RecordingBus *record, int index, uint32_t map, uint8_t value)
{
    for (int chip = 0; chip < BOARD_DAC_CHIPS; chip++) {
        CHECK_EQUAL(chip == BOARD_DAC_CHIPS - 1 ? 0x66 : 0x60,
                    record->writes[index + chip].address);
        CHECK_EQUAL(map, record->writes[index + chip].map);
        CHECK_EQUAL(value, record->writes[index + chip].value);
    }
}

static void program_writes_every_coefficient_before_enabling_the_chips(void)
{
    DacEqProgram program = {.enabled = true, .control1 = 0xF2, .control2 = 0x0C};
    for (size_t i = 0; i < sizeof program.coeffs; i++) {
        program.coeffs[i] = (uint8_t)i;
    }
    RecordingBus record = {0};
    DacBus bus = {.context = &record, .write = record_write};
    CHECK(dac_eq_write(&bus, &program));
    CHECK_EQUAL(WRITE_COUNT, record.count);
    for (int i = 0; i < COEFFICIENT_WRITES; i++) {
        check_register(&record, BOARD_DAC_CHIPS * i, 0x09000C + (uint32_t)i, program.coeffs[i]);
    }
    check_register(&record, COEFFICIENT_WRITES * BOARD_DAC_CHIPS, 0x09000B, 0x0C);
    check_register(&record, (COEFFICIENT_WRITES + 1) * BOARD_DAC_CHIPS, 0x09000A, 0xF2);
}

static void disable_clears_both_controls_on_each_chip(void)
{
    RecordingBus record = {0};
    DacBus bus = {.context = &record, .write = record_write};
    CHECK(dac_eq_disable(&bus));
    CHECK_EQUAL(CONTROL_WRITES * BOARD_DAC_CHIPS, record.count);
    check_register(&record, 0, 0x09000A, 0);
    check_register(&record, BOARD_DAC_CHIPS, 0x09000B, 0);

    const DacEqProgram disabled = {0};
    record.count = 0;
    CHECK(dac_eq_write(&bus, &disabled));
    CHECK_EQUAL(CONTROL_WRITES * BOARD_DAC_CHIPS, record.count);
    check_register(&record, 0, 0x09000A, 0);
    check_register(&record, BOARD_DAC_CHIPS, 0x09000B, 0);

    record.count = 0;
    record.fail_at = 1;
    CHECK(!dac_eq_disable(&bus));
    CHECK_EQUAL(CONTROL_WRITES * BOARD_DAC_CHIPS, record.count);
    check_register(&record, 0, 0x09000A, 0);
    check_register(&record, BOARD_DAC_CHIPS, 0x09000B, 0);
}

static void a_failed_program_attempt_disables_each_chip(void)
{
    const DacEqProgram program = {.enabled = true, .control1 = 0xC0, .control2 = 0x08};
    const int failed_registers[] = {0, COEFFICIENT_WRITES, COEFFICIENT_WRITES + 1};
    for (size_t i = 0; i < sizeof failed_registers / sizeof failed_registers[0]; i++) {
        int start = failed_registers[i] * BOARD_DAC_CHIPS;
        int end = start + BOARD_DAC_CHIPS;
        for (int transfer = start + 1; transfer <= end; transfer++) {
            RecordingBus record = {.fail_at = transfer};
            DacBus bus = {.context = &record, .write = record_write};
            CHECK(!dac_eq_write(&bus, &program));
            CHECK_EQUAL(end + CONTROL_WRITES * BOARD_DAC_CHIPS, record.count);
            check_register(&record, end, 0x09000A, 0);
            check_register(&record, end + BOARD_DAC_CHIPS, 0x09000B, 0);
        }
    }
}

static void filters_near_nyquist_that_distort_at_dac_resolution_fall_back(void)
{
    const ParametricFilter filter = {15994, 71, 60, PARAMETRIC_PEAK, true};
    Equalizer eq = design_filters(&filter, 1, 32000);
    DacEqProgram out = {.enabled = true};
    CHECK(!dac_eq_from_equalizer(&eq, 32000, &out));
    CHECK(!out.enabled);
}

static void wideband_requires_192_khz_an_oversampling_filter_and_hardware_eq_off(void)
{
    const uint32_t rates[] = {0, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 384000};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        for (uint8_t filter = 0; filter < DAC_ANALOG_FILTERS; filter++) {
            CHECK_EQUAL(rates[i] == 192000 && filter < 4,
                        dac_wideband_flatness_eligible(rates[i], filter, false));
            CHECK(!dac_wideband_flatness_eligible(rates[i], filter, true));
        }
    }
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(bypass_and_more_than_three_sections_fall_back),
        TEST_CASE(only_active_sos_stages_are_enabled),
        TEST_CASE(coefficients_follow_register_order_and_feedback_signs),
        TEST_CASE(coefficients_round_to_the_nearest_step_and_must_fit),
        TEST_CASE(rounding_a_pole_onto_the_unit_circle_falls_back),
        TEST_CASE(excessive_dc_gain_error_falls_back),
        TEST_CASE(only_compatible_echo_rates_allow_hardware_eq),
        TEST_CASE(high_rate_pcm_can_offload_three_designed_biquads),
        TEST_CASE(the_bass_preset_can_fall_back_at_the_dac_coefficient_resolution),
        TEST_CASE(quantized_response_matches_the_software_cascade),
        TEST_CASE(filters_too_low_for_the_dac_coefficients_fall_back),
        TEST_CASE(every_curve_the_dac_accepts_sounds_like_the_software_one),
        TEST_CASE(graphic_bands_from_1_khz_run_on_the_dac_at_44_1_and_48_khz),
        TEST_CASE(program_writes_every_coefficient_before_enabling_the_chips),
        TEST_CASE(disable_clears_both_controls_on_each_chip),
        TEST_CASE(a_failed_program_attempt_disables_each_chip),
        TEST_CASE(filters_near_nyquist_that_distort_at_dac_resolution_fall_back),
        TEST_CASE(wideband_requires_192_khz_an_oversampling_filter_and_hardware_eq_off),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
