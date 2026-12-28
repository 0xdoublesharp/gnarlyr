#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/equalizer.h"
#include "settings/settings.h"
#include "settings/sound_shaping.h"

enum {
    RATE_COUNT = 3,
    MAX_FRAMES = 96000,
    FULL_SCALE = 8388607,
    TEST_AMPLITUDE = 1 << 20,
    SWEEP_POINTS = 24
};

static const double MARGIN_DB = 2.0;
static const uint32_t RATES[RATE_COUNT] = {44100, 48000, 96000};
static const double PI = 3.14159265358979323846;

static Equalizer equalizer;
static uint32_t words[2 * MAX_FRAMES];

typedef struct Rbj {
    double b[3];
    double a[3];
} Rbj;

static HalAudioEqualizer one_band(uint16_t hz, int8_t gain_db)
{
    return (HalAudioEqualizer){.band_hz = {hz},
                               .gain_half_db = {(int8_t)(2 * gain_db)},
                               .band_count = 1,
                               .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
}

static Rbj rbj_peaking(double hz, double gain_db, double rate)
{
    double amplitude = pow(10.0, gain_db / 40.0);
    double angle = 2.0 * PI * hz / rate;
    double alpha = sin(angle) / (2.0 * sqrt(0.5));
    double a0 = 1.0 + alpha / amplitude;
    return (Rbj){.b = {(1.0 + alpha * amplitude) / a0, -2.0 * cos(angle) / a0,
                       (1.0 - alpha * amplitude) / a0},
                 .a = {1.0, -2.0 * cos(angle) / a0, (1.0 - alpha / amplitude) / a0}};
}

static double rbj_gain_db(Rbj filter, double hz, double rate)
{
    double angle = 2.0 * PI * hz / rate;
    double numerator_re = filter.b[0] + filter.b[1] * cos(angle) + filter.b[2] * cos(2 * angle);
    double numerator_im = -filter.b[1] * sin(angle) - filter.b[2] * sin(2 * angle);
    double denominator_re = 1.0 + filter.a[1] * cos(angle) + filter.a[2] * cos(2 * angle);
    double denominator_im = -filter.a[1] * sin(angle) - filter.a[2] * sin(2 * angle);
    double numerator = numerator_re * numerator_re + numerator_im * numerator_im;
    double denominator = denominator_re * denominator_re + denominator_im * denominator_im;
    return 10.0 * log10(numerator / denominator);
}

static uint32_t fill_sine(double hz, double amplitude, uint32_t rate, uint32_t frames)
{
    for (uint32_t frame = 0; frame < frames; frame++) {
        int32_t sample = (int32_t)lround(amplitude * sin(2.0 * PI * hz * frame / rate));
        words[2 * frame] = (uint32_t)sample << 8;
        words[2 * frame + 1] = (uint32_t)sample << 8;
    }
    return frames;
}

static int32_t sample_at(uint32_t frame, int channel)
{
    return (int32_t)words[2 * frame + (uint32_t)channel] >> 8;
}

static double measured_gain_db(double hz, uint32_t rate)
{
    uint32_t frames = fill_sine(hz, TEST_AMPLITUDE, rate, rate / 2);
    equalizer_run(&equalizer, words, frames);
    double in_phase = 0.0;
    double quadrature = 0.0;
    uint32_t settled = frames / 2;
    for (uint32_t frame = settled; frame < frames; frame++) {
        double angle = 2.0 * PI * hz * frame / rate;
        in_phase += sample_at(frame, 0) * sin(angle);
        quadrature += sample_at(frame, 0) * cos(angle);
    }
    double amplitude =
        2.0 * sqrt(in_phase * in_phase + quadrature * quadrature) / (frames - settled);
    return 20.0 * log10(amplitude / (double)TEST_AMPLITUDE);
}

static bool close_to(double expected, double actual, double tolerance)
{
    return fabs(expected - actual) <= tolerance;
}

static void a_flat_curve_leaves_the_equalizer_off(void)
{
    HalAudioEqualizer flat = one_band(1000, 0);
    CHECK(!equalizer_design(&equalizer, &flat, 44100));
    HalAudioEqualizer none = {.pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
    CHECK(!equalizer_design(&equalizer, &none, 48000));
}

static void rates_through_192_khz_have_coefficients(void)
{
    HalAudioEqualizer boost = one_band(1000, 6);
    CHECK(equalizer_design(&equalizer, &boost, 96000));
    CHECK(equalizer_design(&equalizer, &boost, 176400));
    CHECK(equalizer_design(&equalizer, &boost, 192000));
    CHECK(!equalizer_design(&equalizer, &boost, 384000));
}

static bool coefficients_match(uint16_t hz, int8_t gain_half_db, uint32_t rate)
{
    HalAudioEqualizer curve = one_band(hz, 0);
    curve.gain_half_db[0] = gain_half_db;
    CHECK(equalizer_design(&equalizer, &curve, rate));
    Rbj expected = rbj_peaking(hz, gain_half_db / 2.0, rate);
    const EqualizerSection *section = &equalizer.sections[0];
    double scale = (double)(1 << EQUALIZER_COEFFICIENT_BITS);
    double tolerance = 1e-7;
    return close_to(expected.b[0], section->b0 / scale, tolerance) &&
           close_to(expected.b[1], section->b1 / scale, tolerance) &&
           close_to(expected.b[2], section->b2 / scale, tolerance) &&
           close_to(-expected.a[1], section->a1 / scale, tolerance) &&
           close_to(-expected.a[2], section->a2 / scale, tolerance);
}

static void coefficients_follow_the_peaking_formula_at_every_rate(void)
{
    static const uint16_t bands[] = {31,   62,   63,   100,  125,  250,  500,
                                     1000, 2000, 3150, 4000, 8000, 16000};
    static const int8_t gains[] = {-20, -6, 2, 12, 20, -19, 1, 3, 13};
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        for (size_t band = 0; band < sizeof bands / sizeof bands[0]; band++) {
            for (size_t gain = 0; gain < sizeof gains / sizeof gains[0]; gain++) {
                CHECK(coefficients_match(bands[band], gains[gain], RATES[rate]));
            }
        }
    }
}

static void band_centres_get_their_gain_at_every_rate(void)
{
    static const uint16_t bands[] = {100, 1000, 10000, 16000};
    static const int8_t gains[] = {-10, 6};
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        for (size_t band = 0; band < sizeof bands / sizeof bands[0]; band++) {
            for (size_t gain = 0; gain < sizeof gains / sizeof gains[0]; gain++) {
                HalAudioEqualizer curve = one_band(bands[band], gains[gain]);
                CHECK(equalizer_design(&equalizer, &curve, RATES[rate]));
                CHECK(close_to(gains[gain], measured_gain_db(bands[band], RATES[rate]), 0.05));
            }
        }
    }
}

static void the_curve_around_a_band_matches_its_own_rate(void)
{
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        HalAudioEqualizer curve = one_band(1000, 10);
        CHECK(equalizer_design(&equalizer, &curve, RATES[rate]));
        Rbj own = rbj_peaking(1000, 10, RATES[rate]);
        Rbj stock = rbj_peaking(1000, 10, 44100);
        double measured = measured_gain_db(2000, RATES[rate]);
        CHECK(close_to(rbj_gain_db(own, 2000, RATES[rate]), measured, 0.02));
        if (RATES[rate] != 44100) {
            CHECK(
                !close_to(rbj_gain_db(stock, 2000 * 44100.0 / RATES[rate], 44100), measured, 0.1));
        }
    }
}

static bool stays_below_full_scale(const HalAudioEqualizer *curve, uint32_t rate, double hz)
{
    if (!equalizer_design(&equalizer, curve, rate)) {
        return true;
    }
    uint32_t frames = fill_sine(hz, FULL_SCALE, rate, rate / 5);
    equalizer_run(&equalizer, words, frames);
    int32_t peak = 0;
    for (uint32_t frame = frames / 2; frame < frames; frame++) {
        int32_t sample = sample_at(frame, 0);
        peak = sample > peak ? sample : -sample > peak ? -sample : peak;
    }
    return peak < FULL_SCALE;
}

static HalAudioEqualizer hal_curve(const Settings *settings)
{
    SettingsEqualizerCurve curve = settings_equalizer_curve(settings);
    HalAudioEqualizer result = {.band_count = curve.band_count, .pre_gain = curve.pre_gain};
    for (int band = 0; band < curve.band_count; band++) {
        result.band_hz[band] = curve.band_hz[band];
        result.gain_half_db[band] = curve.gain_half_db[band];
    }
    return result;
}

static void check_never_clips(const Settings *settings)
{
    HalAudioEqualizer curve = hal_curve(settings);
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        for (int point = 0; point < SWEEP_POINTS; point++) {
            double hz = 25.0 * pow(2.0, point * 9.5 / (SWEEP_POINTS - 1));
            CHECK(stays_below_full_scale(&curve, RATES[rate], hz));
        }
    }
}

static void presets_with_their_pre_attenuation_never_clip_a_full_scale_sine(void)
{
    Settings settings = settings_defaults();
    for (int preset = EQUALIZER_RETRO; preset < EQUALIZER_CUSTOM; preset++) {
        settings.equalizer = (EqualizerPreset)preset;
        check_never_clips(&settings);
    }
}

static void custom_curves_with_their_pre_attenuation_never_clip_a_full_scale_sine(void)
{
    static const int8_t curves[][SETTINGS_EQUALIZER_BANDS] = {
        {20, 20, 20, 20, 20, 20, 20, 20, 20, 20}, {20, -20, 20, -20, 20, -20, 20, -20, 20, -20},
        {0, 0, 0, 0, 0, 20, 0, 0, 0, 0},          {-20, 14, 14, 14, 14, 14, 14, 14, 14, -20},
        {20, 20, 20, 20, 20, 0, 0, 0, 0, 0},      {0, 0, 0, 0, 0, 3, 5, 1, -1, 19}};
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_CUSTOM;
    for (size_t curve = 0; curve < sizeof curves / sizeof curves[0]; curve++) {
        for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
            settings.equalizer_gains[band] = curves[curve][band];
        }
        check_never_clips(&settings);
    }
}

static void ten_bands_become_sections_for_every_band_below_two_fifths_of_the_rate(void)
{
    static const uint32_t rates[] = {32000, 44100, 48000, 96000};
    static const int sections[] = {9, 10, 10, 10};
    HalAudioEqualizer curve = {.band_count = SETTINGS_EQUALIZER_BANDS,
                               .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        curve.band_hz[band] = SETTINGS_EQUALIZER_BAND_HZ[band];
        curve.gain_half_db[band] = 1;
    }
    for (size_t rate = 0; rate < sizeof rates / sizeof rates[0]; rate++) {
        CHECK(equalizer_design(&equalizer, &curve, rates[rate]));
        CHECK_EQUAL(sections[rate], equalizer.section_count);
    }
}

static void half_decibel_boosts_measure_half_decibels_at_the_band_centres(void)
{
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        HalAudioEqualizer curve = one_band(1000, 0);
        curve.gain_half_db[0] = 3;
        CHECK(equalizer_design(&equalizer, &curve, RATES[rate]));
        CHECK(close_to(1.5, measured_gain_db(1000, RATES[rate]), 0.05));
        curve.gain_half_db[0] = -1;
        CHECK(equalizer_design(&equalizer, &curve, RATES[rate]));
        CHECK(close_to(-0.5, measured_gain_db(1000, RATES[rate]), 0.05));
    }
}

static void the_lowest_band_is_exact_at_96_khz(void)
{
    HalAudioEqualizer curve = one_band(31, 10);
    CHECK(equalizer_design(&equalizer, &curve, 96000));
    CHECK(close_to(10.0, measured_gain_db(31, 96000), 0.1));
}

static void channels_are_filtered_apart(void)
{
    HalAudioEqualizer curve = one_band(1000, 10);
    CHECK(equalizer_design(&equalizer, &curve, 48000));
    uint32_t frames = fill_sine(1000, TEST_AMPLITUDE, 48000, 4800);
    for (uint32_t frame = 0; frame < frames; frame++) {
        words[2 * frame + 1] = 0;
    }
    equalizer_run(&equalizer, words, frames);
    bool right_silent = true;
    for (uint32_t frame = 0; frame < frames; frame++) {
        right_silent = right_silent && sample_at(frame, 1) == 0;
    }
    CHECK(right_silent);
}

static void a_redesign_starts_from_silence(void)
{
    HalAudioEqualizer curve = one_band(100, 10);
    CHECK(equalizer_design(&equalizer, &curve, 44100));
    equalizer_run(&equalizer, words, fill_sine(100, TEST_AMPLITUDE, 44100, 4410));
    CHECK(equalizer_design(&equalizer, &curve, 44100));
    for (uint32_t frame = 0; frame < 64; frame++) {
        words[2 * frame] = 0;
        words[2 * frame + 1] = 0;
    }
    equalizer_run(&equalizer, words, 64);
    CHECK_EQUAL(0, sample_at(63, 0));
}

static HalAudioEqualizer custom_curve(const int8_t *gains)
{
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_CUSTOM;
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        settings.equalizer_gains[band] = gains[band];
    }
    return hal_curve(&settings);
}

static void a_single_boost_is_attenuated_by_its_peak_plus_the_margin(void)
{
    static const int8_t gains[SETTINGS_EQUALIZER_BANDS] = {0, 6, 0, 0, 0, 0, 0, 0, 0, 0};
    static const double boosts[] = {62, 1000, 10000};
    HalAudioEqualizer curve = custom_curve(gains);
    for (int rate = 0; rate < RATE_COUNT; rate++) {
        for (size_t tone = 0; tone < sizeof boosts / sizeof boosts[0]; tone++) {
            CHECK(equalizer_design(&equalizer, &curve, RATES[rate]));
            double expected = (tone == 0 ? 0.0 : -3.0) - MARGIN_DB;
            CHECK(close_to(expected, measured_gain_db(boosts[tone], RATES[rate]), 0.2));
        }
    }
}

static bool square_stays_below_full_scale(const HalAudioEqualizer *curve, uint32_t rate, double hz)
{
    uint32_t frames = rate / 2;
    uint32_t half_period = (uint32_t)lround(rate / hz / 2.0);
    for (uint32_t frame = 0; frame < frames; frame++) {
        int32_t sample = (frame / half_period) % 2 == 0 ? FULL_SCALE : -FULL_SCALE;
        words[2 * frame] = (uint32_t)sample << 8;
        words[2 * frame + 1] = words[2 * frame];
    }
    CHECK(equalizer_design(&equalizer, curve, rate));
    equalizer_run(&equalizer, words, frames);
    for (uint32_t frame = 0; frame < frames; frame++) {
        int32_t sample = sample_at(frame, 0);
        if (sample >= FULL_SCALE || sample <= -FULL_SCALE) {
            return false;
        }
    }
    return true;
}

static void cuts_leave_headroom_for_full_scale_square_waves(void)
{
    static const int8_t curves[][SETTINGS_EQUALIZER_BANDS] = {
        {-20, -20, 0, 0, 0, 0, 0, 0, 0, 0},
        {-10, -10, 0, 0, 0, 0, 0, 0, 0, 0},
        {-20, 0, 0, 0, 0, 0, 0, 0, 0, 0},
        {0, -20, 0, 0, 0, 0, 0, 0, 0, 0},
        {-20, -20, -20, -20, -20, -20, -20, -20, -20, -20},
        {-20, 0, -20, 0, -20, 0, -20, 0, -20, 0}};
    static const double tones[] = {31, 40, 62, 80, 100, 150, 200, 315, 500, 1000, 2000, 8000};
    for (size_t curve = 0; curve < sizeof curves / sizeof curves[0]; curve++) {
        HalAudioEqualizer hal = custom_curve(curves[curve]);
        for (int rate = 0; rate < RATE_COUNT; rate++) {
            for (size_t tone = 0; tone < sizeof tones / sizeof tones[0]; tone++) {
                CHECK(square_stays_below_full_scale(&hal, RATES[rate], tones[tone]));
            }
        }
    }
}

static void a_full_scale_kick_through_cuts_does_not_clip(void)
{
    static const int8_t gains[SETTINGS_EQUALIZER_BANDS] = {-20, -20};
    HalAudioEqualizer curve = custom_curve(gains);
    CHECK(equalizer_design(&equalizer, &curve, 44100));
    for (uint32_t frame = 0; frame < 22050; frame++) {
        double decay = exp(-(double)frame / 44100.0 / 0.08);
        int32_t sample =
            (int32_t)lround((double)FULL_SCALE * decay * cos(2.0 * PI * 60.0 * frame / 44100));
        words[2 * frame] = (uint32_t)sample << 8;
        words[2 * frame + 1] = words[2 * frame];
    }
    equalizer_run(&equalizer, words, 22050);
    for (uint32_t frame = 0; frame < 22050; frame++) {
        CHECK(abs(sample_at(frame, 0)) < FULL_SCALE);
    }
}

static int32_t largest_step_after(const HalAudioEqualizer *before, const HalAudioEqualizer *after,
                                  bool keep_history)
{
    enum {
        FRAMES = 4800,
        SPLIT = 1212
    };
    CHECK(equalizer_design(&equalizer, before, 48000));
    uint32_t frames = fill_sine(1000, TEST_AMPLITUDE, 48000, FRAMES);
    equalizer_run(&equalizer, words, SPLIT);
    EqualizerChange change = {.before = before, .after = after};
    CHECK(keep_history ? equalizer_retune(&equalizer, change, 48000)
                       : equalizer_design(&equalizer, after, 48000));
    equalizer_run(&equalizer, words + 2 * SPLIT, frames - SPLIT);
    int32_t largest = 0;
    for (uint32_t frame = SPLIT - 1; frame < frames - 1; frame++) {
        int32_t step = abs(sample_at(frame + 1, 0) - sample_at(frame, 0));
        largest = step > largest ? step : largest;
    }
    return largest;
}

static void a_gain_change_keeps_the_filter_history_and_does_not_click(void)
{
    static const int8_t first[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 6, 8};
    static const int8_t second[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 6, 10};
    static const int8_t added[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 6, 10, 0, 0, 2};
    static const int8_t added_first[SETTINGS_EQUALIZER_BANDS] = {2, 0, 0, 0, 6, 8};
    HalAudioEqualizer one = custom_curve(first);
    HalAudioEqualizer louder = custom_curve(second);
    HalAudioEqualizer more = custom_curve(added);
    HalAudioEqualizer low_added = custom_curve(added_first);
    int32_t natural = (int32_t)((double)TEST_AMPLITUDE * 2.0 * PI * 1000.0 / 48000.0 * 1.8);
    CHECK(largest_step_after(&one, &louder, true) < natural);
    CHECK(largest_step_after(&one, &more, true) < natural);
    CHECK(largest_step_after(&one, &low_added, true) < natural);
    CHECK(largest_step_after(&low_added, &one, true) < natural);
    CHECK(largest_step_after(&one, &louder, false) > natural);

    HalAudioEqualizer peq_a = {.is_parametric = true,
                               .parametric = {.count = 2,
                                              .filters = {{300, 70, 20, PARAMETRIC_PEAK, true},
                                                          {1000, 120, 40, PARAMETRIC_PEAK, true}}}};
    HalAudioEqualizer peq_b = {.is_parametric = true,
                               .parametric = {.count = 2,
                                              .filters = {{300, 70, 20, PARAMETRIC_PEAK, true},
                                                          {1000, 120, 50, PARAMETRIC_PEAK, true}}}};
    CHECK(largest_step_after(&peq_a, &peq_b, true) < natural);
    CHECK(largest_step_after(&peq_a, &peq_b, false) > natural);
}

static HalAudioEqualizer two_shelves_and_eight_peaks(void)
{
    return (HalAudioEqualizer){
        .is_parametric = true,
        .parametric = {.count = 10,
                       .filters = {{105, 70, 55, PARAMETRIC_LOW_SHELF, true},
                                   {60, 300, 60, PARAMETRIC_PEAK, true},
                                   {200, 141, -30, PARAMETRIC_PEAK, true},
                                   {500, 141, 90, PARAMETRIC_PEAK, false},
                                   {900, 200, 40, PARAMETRIC_PEAK, true},
                                   {1700, 100, -35, PARAMETRIC_PEAK, true},
                                   {2600, 500, 45, PARAMETRIC_PEAK, true},
                                   {3500, 141, 50, PARAMETRIC_PEAK, true},
                                   {6000, 400, -70, PARAMETRIC_PEAK, true},
                                   {10000, 70, -40, PARAMETRIC_HIGH_SHELF, true}}}};
}

static void check_kept(uint8_t budget, uint32_t dropped, int sections)
{
    HalAudioEqualizer curve = two_shelves_and_eight_peaks();
    equalizer.budget = budget;
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    Equalizer limited = equalizer;
    for (uint32_t filter = 0; filter < PARAMETRIC_FILTERS; filter++) {
        curve.parametric.filters[filter].enabled =
            curve.parametric.filters[filter].enabled && (dropped & (1u << filter)) == 0;
    }
    equalizer.budget = 0;
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    CHECK_EQUAL(sections, limited.section_count);
    CHECK_EQUAL(sections, equalizer.section_count);
    CHECK_EQUAL(equalizer.pre_gain, limited.pre_gain);
    CHECK_EQUAL(0, memcmp(equalizer.sections, limited.sections,
                          (size_t)sections * sizeof limited.sections[0]));
}

static void a_budget_keeps_the_filters_that_change_the_sound_most(void)
{
    uint32_t narrow = 1u << 4 | 1u << 6 | 1u << 8;
    uint32_t weak = narrow | 1u << 1 | 1u << 2;
    check_kept(0, 0, 9);
    check_kept(11, 0, 9);
    check_kept(8, narrow, 6);
    check_kept(6, weak, 4);
    check_kept(4, weak | 1u << 5 | 1u << 7, 2);
}

static void presets_sound_the_same_under_every_budget(void)
{
    Settings settings = settings_defaults();
    for (int preset = EQUALIZER_RETRO; preset < EQUALIZER_CUSTOM; preset++) {
        settings.equalizer = (EqualizerPreset)preset;
        HalAudioEqualizer curve = hal_curve(&settings);
        equalizer.budget = 0;
        CHECK(equalizer_design(&equalizer, &curve, 192000));
        Equalizer full = equalizer;
        for (uint8_t budget = 6; budget <= 8; budget += 2) {
            equalizer.budget = budget;
            CHECK(equalizer_design(&equalizer, &curve, 192000));
            CHECK_EQUAL(full.section_count, equalizer.section_count);
            CHECK_EQUAL(full.pre_gain, equalizer.pre_gain);
            CHECK_EQUAL(0, memcmp(full.sections, equalizer.sections,
                                  (size_t)full.section_count * sizeof full.sections[0]));
        }
    }
    equalizer.budget = 0;
}

static uint16_t shortened_level(const HalAudioEqualizer *curve, uint8_t budget)
{
    equalizer.budget = budget;
    CHECK(equalizer_design(&equalizer, curve, 192000));
    CHECK_EQUAL(budget - 1, equalizer.section_count);
    return equalizer.pre_gain;
}

static void a_curve_that_loses_a_cut_stays_below_the_clamp(void)
{
    static const int8_t CURVES[][SETTINGS_EQUALIZER_BANDS] = {
        {20, -20, 19, -18, 20, -20, 17, -16, 20, 20}, {0, 14, 15, -13, 20, -13, 16, 17, -18, 19}};
    for (int test = 0; test < 4; test++) {
        HalAudioEqualizer curve = custom_curve(CURVES[test / 2]);
        uint16_t level = shortened_level(&curve, test % 2 == 0 ? 6 : 8);
        CHECK(test < 2 ? level <= curve.pre_gain : level < curve.pre_gain);
        for (int point = 0; point < 2 * SWEEP_POINTS; point++) {
            double hz = 25.0 * pow(2.0, point * 9.5 / (2 * SWEEP_POINTS - 1));
            CHECK(stays_below_full_scale(&curve, 192000, hz));
        }
    }
    equalizer.budget = 0;
}

static void a_shorter_curve_that_peaks_no_higher_keeps_its_level(void)
{
    static const int8_t BOOSTS[] = {6, 2, 8, 1, 7, 3, 5, 4, 9, 2};
    static const int8_t WEAK_CUTS[] = {12, 9, 8, 7, 6, 5, 4, -1, -2, -3};
    HalAudioEqualizer boosts = custom_curve(BOOSTS);
    HalAudioEqualizer cuts = custom_curve(WEAK_CUTS);
    for (uint8_t budget = 6; budget <= 8; budget += 2) {
        CHECK_EQUAL(boosts.pre_gain, shortened_level(&boosts, budget));
        CHECK_EQUAL(cuts.pre_gain, shortened_level(&cuts, budget));
    }
    equalizer.budget = 0;
}

static void a_new_budget_keeps_the_history_of_the_bands_that_stay(void)
{
    static const int8_t GAINS[] = {6, 2, 8, 1, 7, 3, 5, 4, 9, 2};
    static const int FROM[] = {0, 2, 4, 5, 6, 7, 8};
    HalAudioEqualizer curve = custom_curve(GAINS);
    EqualizerChange same = {.before = &curve, .after = &curve};
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    equalizer_run(&equalizer, words, fill_sine(997, TEST_AMPLITUDE, 192000, 4801));
    Equalizer full = equalizer;
    equalizer.budget = 8;
    CHECK(equalizer_retune(&equalizer, same, 192000));
    CHECK_EQUAL(7, equalizer.section_count);
    for (int section = 0; section < 7; section++) {
        CHECK_EQUAL(full.history[0][FROM[section]].y1, equalizer.history[0][section].y1);
        CHECK_EQUAL(full.history[1][FROM[section]].y2, equalizer.history[1][section].y2);
    }
    equalizer.budget = 0;
}

static void a_new_budget_keeps_the_history_of_the_filters_that_stay(void)
{
    HalAudioEqualizer curve = two_shelves_and_eight_peaks();
    EqualizerChange same = {.before = &curve, .after = &curve};
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    equalizer_run(&equalizer, words, fill_sine(997, TEST_AMPLITUDE, 192000, 4801));
    Equalizer full = equalizer;
    equalizer.budget = 8;
    CHECK(equalizer_retune(&equalizer, same, 192000));
    static const int FROM[] = {0, 1, 2, 4, 6, 8};
    CHECK_EQUAL(6, equalizer.section_count);
    for (int section = 1; section < 6; section++) {
        CHECK_EQUAL(full.history[0][FROM[section]].y1, equalizer.history[0][section].y1);
        CHECK_EQUAL(full.history[1][FROM[section]].y2, equalizer.history[1][section].y2);
    }
    Equalizer limited = equalizer;
    equalizer.budget = 0;
    CHECK(equalizer_retune(&equalizer, same, 192000));
    CHECK_EQUAL(9, equalizer.section_count);
    for (int section = 1; section < 6; section++) {
        CHECK_EQUAL(limited.history[0][section].y1, equalizer.history[0][FROM[section]].y1);
    }
}

static void a_quick_design_only_estimates_the_level(void)
{
    HalAudioEqualizer curve = two_shelves_and_eight_peaks();
    equalizer.quick = false;
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    Equalizer exact = equalizer;
    equalizer.quick = true;
    CHECK(equalizer_design(&equalizer, &curve, 192000));
    equalizer.quick = false;
    CHECK_EQUAL(exact.section_count, equalizer.section_count);
    CHECK_EQUAL(0, memcmp(&exact.sections[1], &equalizer.sections[1],
                          (size_t)(exact.section_count - 1) * sizeof exact.sections[0]));
    CHECK(exact.pre_gain != equalizer.pre_gain);
    CHECK(16 * abs(equalizer.pre_gain - exact.pre_gain) < exact.pre_gain);
}

static void equalizer_off_leaves_the_samples_alone(void)
{
    HalAudioEqualizer off = custom_curve((const int8_t[SETTINGS_EQUALIZER_BANDS]){0});
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN, off.pre_gain);
    CHECK_EQUAL(0, off.band_count);
    CHECK(!equalizer_design(&equalizer, &off, 44100));
}

static void parametric_boosts_cuts_shelves_and_transients_stay_below_the_clamp(void)
{
    static const uint32_t rates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    static const ParametricEq curves[] = {
        {.count = 3,
         .filters = {{20, 1000, 120, PARAMETRIC_PEAK, true},
                     {105, 30, -120, PARAMETRIC_LOW_SHELF, true},
                     {8000, 1000, 120, PARAMETRIC_HIGH_SHELF, true}}},
        {.count = 3,
         .filters = {{105, 70, -120, PARAMETRIC_PEAK, true},
                     {105, 70, -120, PARAMETRIC_LOW_SHELF, true},
                     {1000, 70, -120, PARAMETRIC_HIGH_SHELF, true}}},
    };
    for (size_t rate = 0; rate < sizeof rates / sizeof rates[0]; rate++) {
        for (size_t curve = 0; curve < sizeof curves / sizeof curves[0]; curve++) {
            HalAudioEqualizer hal = {.is_parametric = true, .parametric = curves[curve]};
            CHECK(square_stays_below_full_scale(&hal, rates[rate], 105));
            CHECK(stays_below_full_scale(&hal, rates[rate], 20));
            CHECK(stays_below_full_scale(&hal, rates[rate], 8000));
            for (int prefix = 1; prefix <= 3; prefix++) {
                CHECK(equalizer_design(&equalizer, &hal, rates[rate]));
                equalizer.section_count = prefix;
                uint32_t random = 17;
                uint32_t frames = rates[rate] / 5;
                for (uint32_t frame = 0; frame < frames; frame++) {
                    random = random * 1664525u + 1013904223u;
                    int32_t sample = random >> 31 ? FULL_SCALE : -FULL_SCALE;
                    words[2 * frame] = (uint32_t)sample << 8;
                    words[2 * frame + 1] = words[2 * frame];
                }
                equalizer_run(&equalizer, words, frames);
                for (uint32_t frame = 0; frame < frames; frame++) {
                    CHECK(abs(sample_at(frame, 0)) < FULL_SCALE);
                }
            }
        }
    }
}

static void parametric_preamp_works_without_filters_and_nyquist_filters_are_inactive(void)
{
    HalAudioEqualizer hal = {.is_parametric = true, .parametric = {.preamp = -62}};
    CHECK(equalizer_design(&equalizer, &hal, 32000));
    CHECK(close_to(-6.2, measured_gain_db(1000, 32000), 0.01));
    hal.parametric =
        (ParametricEq){.count = 1, .filters = {{20000, 70, 120, PARAMETRIC_PEAK, true}}};
    CHECK(!equalizer_design(&equalizer, &hal, 32000));
    CHECK(equalizer_design(&equalizer, &hal, 96000));
    CHECK(equalizer_design(&equalizer, &hal, 192000));
}

static void sound_shaping_extremes_do_not_clip_full_scale_music_or_transients(void)
{
    static const uint32_t rates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    for (int mask = 0; mask < 128; mask += 127) {
        SoundShaping shape = {.active = true};
        for (int slider = 0; slider < SOUND_SHAPING_COUNT; slider++) {
            shape.positions[slider] = (int8_t)((mask >> slider & 1) != 0 ? 5 : -5);
        }
        ParametricEq base = {0};
        HalAudioEqualizer hal = {.is_parametric = true};
        CHECK(sound_shaping_build(&hal.parametric, &base, &shape));
        for (unsigned rate = 0; rate < sizeof rates / sizeof rates[0]; rate++) {
            CHECK(square_stays_below_full_scale(&hal, rates[rate], 90));
            CHECK(stays_below_full_scale(&hal, rates[rate], 300));
            CHECK(stays_below_full_scale(&hal, rates[rate], 12000));
            CHECK(equalizer_design(&equalizer, &hal, rates[rate]));
            for (uint32_t frame = 0; frame < 4096; frame++) {
                int32_t sample = frame == 0 || frame == 2048 ? FULL_SCALE : -FULL_SCALE;
                words[2 * frame] = (uint32_t)sample << 8;
                words[2 * frame + 1] = words[2 * frame];
            }
            equalizer_run(&equalizer, words, 4096);
            for (uint32_t frame = 0; frame < 4096; frame++) {
                CHECK(abs(sample_at(frame, 0)) < FULL_SCALE);
                CHECK(abs(sample_at(frame, 1)) < FULL_SCALE);
            }
        }
    }
}

static void tight_headroom_survives_the_worst_sign_pattern_of_each_cascade_prefix(void)
{
    static double impulse[4096];
    static const uint32_t rates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    for (int bright = 0; bright < 2; bright++) {
        SoundShaping shape = {.positions = {2}, .active = true};
        shape.positions[1] = (int8_t)bright;
        ParametricEq base = {0};
        HalAudioEqualizer curve = {.is_parametric = true};
        CHECK(sound_shaping_build(&curve.parametric, &base, &shape));
        for (unsigned rate = 0; rate < sizeof rates / sizeof rates[0]; rate++) {
            for (int prefix = 1; prefix <= 1 + bright; prefix++) {
                CHECK(equalizer_design(&equalizer, &curve, rates[rate]));
                double history[PARAMETRIC_FILTERS][4] = {0};
                for (int frame = 0; frame < 4096; frame++) {
                    double value = frame == 0 ? 1.0 : 0.0;
                    for (int index = 0; index < prefix; index++) {
                        EqualizerSection k = equalizer.sections[index];
                        double *h = history[index];
                        double next =
                            (k.b0 * value + k.b1 * h[0] + k.b2 * h[1] + k.a1 * h[2] + k.a2 * h[3]) /
                            (double)(1 << PARAMETRIC_BITS);
                        h[1] = h[0];
                        h[0] = value;
                        h[3] = h[2];
                        h[2] = next;
                        value = next;
                    }
                    impulse[frame] = value;
                }
                for (int frame = 0; frame < 4096; frame++) {
                    int32_t sample = impulse[4095 - frame] < 0 ? -FULL_SCALE : FULL_SCALE;
                    words[2 * frame] = (uint32_t)sample << 8;
                    words[2 * frame + 1] = (uint32_t)-sample << 8;
                }
                equalizer.section_count = prefix;
                equalizer_run(&equalizer, words, 4096);
                for (int frame = 0; frame < 4096; frame++) {
                    CHECK(abs(sample_at((uint32_t)frame, 0)) < FULL_SCALE);
                    CHECK(abs(sample_at((uint32_t)frame, 1)) < FULL_SCALE);
                }
                if (bright == 0) {
                    CHECK(abs(sample_at(4095, 0)) > FULL_SCALE * 9 / 10);
                }
            }
        }
    }
}

static int32_t reference_clamp(int32_t value)
{
    return value > FULL_SCALE ? FULL_SCALE : value < -FULL_SCALE - 1 ? -FULL_SCALE - 1 : value;
}

static void reference_run(Equalizer *state, uint32_t *buffer, uint32_t frames)
{
    const uint32_t mask = (UINT32_C(1) << EQUALIZER_COEFFICIENT_BITS) - 1u;
    for (int section = 0; section < state->section_count; section++) {
        EqualizerSection k = state->sections[section];
        for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
            EqualizerHistory h = state->history[channel][section];
            for (uint32_t frame = 0; frame < frames; frame++) {
                uint32_t index = frame * EQUALIZER_CHANNELS + (uint32_t)channel;
                int32_t x0 = (int32_t)buffer[index] >> 8;
                int64_t sum = (int64_t)h.error + (int64_t)k.b0 * x0 + (int64_t)k.b1 * h.x1 +
                              (int64_t)k.b2 * h.x2 + (int64_t)k.a1 * h.y1 + (int64_t)k.a2 * h.y2;
                h.error = (uint32_t)sum & mask;
                int32_t y0 = reference_clamp((int32_t)(sum >> EQUALIZER_COEFFICIENT_BITS));
                buffer[index] = (uint32_t)y0 << 8;
                h.x2 = h.x1;
                h.x1 = x0;
                h.y2 = h.y1;
                h.y1 = y0;
            }
            state->history[channel][section] = h;
        }
    }
}

static void check_histories_match(const Equalizer *expected, const Equalizer *actual)
{
    for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
        for (int section = 0; section < actual->section_count; section++) {
            CHECK_EQUAL(expected->history[channel][section].x1,
                        actual->history[channel][section].x1);
            CHECK_EQUAL(expected->history[channel][section].x2,
                        actual->history[channel][section].x2);
            CHECK_EQUAL(expected->history[channel][section].y1,
                        actual->history[channel][section].y1);
            CHECK_EQUAL(expected->history[channel][section].y2,
                        actual->history[channel][section].y2);
            CHECK_EQUAL(expected->history[channel][section].error,
                        actual->history[channel][section].error);
        }
    }
}

static void fill_test_noise(uint32_t *buffer, uint32_t count, int shift)
{
    uint32_t seed = 0x12345678u;
    for (uint32_t index = 0; index < count; index++) {
        seed = seed * 1664525u + 1013904223u;
        int32_t sample = (int32_t)seed >> shift;
        buffer[index] = (uint32_t)sample << 8;
    }
}

static void check_equalizer_pair(const Equalizer *base, int shift)
{
    static uint32_t given[2 * 2048];
    static uint32_t snapshot[2 * 2048];
    static uint32_t made[2 * 2048];
    static uint32_t expected[2 * 2048];
    static const uint32_t chunks[] = {1, 2, 3, 7, 16, 17, 255, 512, 1235};
    Equalizer in_place = *base;
    Equalizer copied = *base;
    Equalizer reference = *base;
    fill_test_noise(given, 2 * 2048, shift);
    memcpy(snapshot, given, sizeof given);
    memcpy(words, given, sizeof given);
    memcpy(expected, given, sizeof given);
    memset(made, 0x5A, sizeof made);
    uint32_t offset = 0;
    for (size_t chunk = 0; chunk < sizeof chunks / sizeof chunks[0]; chunk++) {
        equalizer_run(&in_place, words + 2 * offset, chunks[chunk]);
        equalizer_run_copy(&copied, given + 2 * offset, made + 2 * offset, chunks[chunk]);
        reference_run(&reference, expected + 2 * offset, chunks[chunk]);
        offset += chunks[chunk];
    }
    CHECK_EQUAL(0, memcmp(snapshot, given, sizeof given));
    CHECK_EQUAL(0, memcmp(expected, words, sizeof expected));
    CHECK_EQUAL(0, memcmp(expected, made, sizeof expected));
    check_histories_match(&reference, &in_place);
    check_histories_match(&reference, &copied);
}

static void check_matches_reference(const HalAudioEqualizer *curve, uint32_t rate)
{
    CHECK(equalizer_design(&equalizer, curve, rate));
    check_equalizer_pair(&equalizer, 10);
}

static void optimized_sections_match_direct_form_bit_for_bit(void)
{
    static const int8_t ten_band[SETTINGS_EQUALIZER_BANDS] = {6, -4, 5, -3, 6, -4, 5, -3, 6, -4};
    HalAudioEqualizer custom = custom_curve(ten_band);
    HalAudioEqualizer autoeq = {
        .is_parametric = true,
        .parametric = {.count = 8,
                       .preamp = -48,
                       .filters = {{105, 70, 45, PARAMETRIC_LOW_SHELF, true},
                                   {210, 110, -22, PARAMETRIC_PEAK, true},
                                   {650, 140, 14, PARAMETRIC_PEAK, true},
                                   {1800, 180, 28, PARAMETRIC_PEAK, true},
                                   {3200, 240, -35, PARAMETRIC_PEAK, true},
                                   {5800, 320, -42, PARAMETRIC_PEAK, true},
                                   {8500, 200, 20, PARAMETRIC_PEAK, true},
                                   {10000, 70, -15, PARAMETRIC_HIGH_SHELF, true}}},
    };
    HalAudioEqualizer single = one_band(1000, 6);
    HalAudioEqualizer single_scaled = one_band(1000, 6);
    single_scaled.pre_gain = 16384;
    HalAudioEqualizer cuts = {.band_hz = {125, 1000, 4000},
                              .gain_half_db = {-4, -6, -3},
                              .band_count = 3,
                              .pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
    HalAudioEqualizer preamp = {.is_parametric = true, .parametric = {.preamp = -62}};
    check_matches_reference(&custom, 44100);
    check_matches_reference(&custom, 192000);
    check_matches_reference(&autoeq, 48000);
    check_matches_reference(&autoeq, 192000);
    check_matches_reference(&single, 192000);
    check_matches_reference(&single_scaled, 192000);
    check_matches_reference(&cuts, 48000);
    check_matches_reference(&preamp, 48000);
}

static void single_section_clipping_and_q28_fallback_match_direct_form(void)
{
    Equalizer off = {0};
    check_equalizer_pair(&off, 10);
    HalAudioEqualizer peaking_clip = one_band(1000, 10);
    CHECK(equalizer_design(&equalizer, &peaking_clip, 48000));
    check_equalizer_pair(&equalizer, 8);
    HalAudioEqualizer general_clip = one_band(1000, 10);
    general_clip.pre_gain = HAL_AUDIO_UNITY_PRE_GAIN - 1;
    CHECK(equalizer_design(&equalizer, &general_clip, 48000));
    check_equalizer_pair(&equalizer, 8);
    Equalizer wide = {.section_count = 1,
                      .sections = {{.b0 = INT32_C(2) << EQUALIZER_COEFFICIENT_BITS}}};
    check_equalizer_pair(&wide, 8);
    Equalizer wide_chain = {
        .section_count = 2,
        .sections = {{.b0 = INT32_C(2) << EQUALIZER_COEFFICIENT_BITS}, equalizer.sections[0]}};
    check_equalizer_pair(&wide_chain, 10);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_flat_curve_leaves_the_equalizer_off),
        TEST_CASE(rates_through_192_khz_have_coefficients),
        TEST_CASE(ten_bands_become_sections_for_every_band_below_two_fifths_of_the_rate),
        TEST_CASE(half_decibel_boosts_measure_half_decibels_at_the_band_centres),
        TEST_CASE(the_lowest_band_is_exact_at_96_khz),
        TEST_CASE(coefficients_follow_the_peaking_formula_at_every_rate),
        TEST_CASE(band_centres_get_their_gain_at_every_rate),
        TEST_CASE(the_curve_around_a_band_matches_its_own_rate),
        TEST_CASE(presets_with_their_pre_attenuation_never_clip_a_full_scale_sine),
        TEST_CASE(custom_curves_with_their_pre_attenuation_never_clip_a_full_scale_sine),
        TEST_CASE(channels_are_filtered_apart),
        TEST_CASE(a_redesign_starts_from_silence),
        TEST_CASE(a_single_boost_is_attenuated_by_its_peak_plus_the_margin),
        TEST_CASE(cuts_leave_headroom_for_full_scale_square_waves),
        TEST_CASE(a_full_scale_kick_through_cuts_does_not_clip),
        TEST_CASE(a_gain_change_keeps_the_filter_history_and_does_not_click),
        TEST_CASE(a_budget_keeps_the_filters_that_change_the_sound_most),
        TEST_CASE(presets_sound_the_same_under_every_budget),
        TEST_CASE(a_curve_that_loses_a_cut_stays_below_the_clamp),
        TEST_CASE(a_shorter_curve_that_peaks_no_higher_keeps_its_level),
        TEST_CASE(a_new_budget_keeps_the_history_of_the_bands_that_stay),
        TEST_CASE(a_new_budget_keeps_the_history_of_the_filters_that_stay),
        TEST_CASE(a_quick_design_only_estimates_the_level),
        TEST_CASE(equalizer_off_leaves_the_samples_alone),
        TEST_CASE(sound_shaping_extremes_do_not_clip_full_scale_music_or_transients),
        TEST_CASE(tight_headroom_survives_the_worst_sign_pattern_of_each_cascade_prefix),
        TEST_CASE(parametric_boosts_cuts_shelves_and_transients_stay_below_the_clamp),
        TEST_CASE(parametric_preamp_works_without_filters_and_nyquist_filters_are_inactive),
        TEST_CASE(optimized_sections_match_direct_form_bit_for_bit),
        TEST_CASE(single_section_clipping_and_q28_fallback_match_direct_form),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
