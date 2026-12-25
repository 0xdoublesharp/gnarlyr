#include "core/parametric.h"

enum {
    POWER_BITS = 20,
    POWER_UNIT = 1 << POWER_BITS,
    POWER_TEN = 10 * POWER_UNIT,
    POWER_TENTH = 104858,
    DECADE_TENTHS = 100
};

typedef struct CascadePower {
    uint64_t power;
    int decade_db;
} CascadePower;

static __attribute__((noinline)) uint64_t scale_down(uint64_t value, uint64_t limit, int *decade_db)
{
    while (value >= limit) {
        value = (value * POWER_TENTH + POWER_UNIT / 2) >> POWER_BITS;
        *decade_db += DECADE_TENTHS;
    }
    return value;
}

static CascadePower cascade_power(const ParametricSection *sections, int count, uint32_t hz,
                                  uint32_t rate)
{
    int64_t angle = INT64_C(1686629714) * hz / rate;
    int64_t cosine = parametric_cosine(angle);
    int64_t sine = parametric_cosine(INT64_C(421657428) - angle);
    uint64_t power = POWER_UNIT;
    int decade_db = 0;
    for (int index = 0; index < count; index++) {
        uint64_t step = parametric_power_at(&sections[index], cosine, sine);
        if (step == 0) {
            return (CascadePower){0, -1200};
        }
        step = scale_down(step, UINT64_C(1) << 30, &decade_db);
        power = (power * step + POWER_UNIT / 2) >> POWER_BITS;
        power = scale_down(power, POWER_TEN, &decade_db);
        while (power > 0 && power < POWER_UNIT) {
            power *= 10;
            decade_db -= DECADE_TENTHS;
        }
    }
    return (CascadePower){power, decade_db};
}

static bool power_greater(CascadePower first, CascadePower second)
{
    return first.decade_db > second.decade_db ||
           (first.decade_db == second.decade_db && first.power > second.power);
}

static int power_to_db(CascadePower value)
{
    if (value.power == 0) {
        return -1200;
    }
    int db = value.decade_db + parametric_decibels(value.power);
    return db > 1200 ? 1200 : db < -1200 ? -1200 : db;
}

int parametric_cascade_response(const ParametricSection *sections, int count, uint32_t hz,
                                uint32_t rate)
{
    return power_to_db(cascade_power(sections, count, hz, rate));
}

int16_t parametric_response(const ParametricEq *eq, uint32_t hz, uint32_t rate)
{
    if (!parametric_valid(eq) || rate == 0) {
        return 0;
    }
    ParametricSection sections[PARAMETRIC_FILTERS];
    int count = 0;
    for (int index = 0; index < eq->count && index < PARAMETRIC_FILTERS; index++) {
        if (parametric_design(&sections[count], &eq->filters[index], rate)) {
            count++;
        }
    }
    return (int16_t)parametric_cascade_response(sections, count, hz, rate);
}

uint16_t parametric_tone_pre_gain(const ParametricEq *eq, const ParametricSection *sections,
                                  int count, uint32_t rate)
{
    if (!parametric_valid(eq) || rate == 0 || rate > PARAMETRIC_MAX_RATE) {
        return 0;
    }
    if (count == 0) {
        return (uint16_t)((uint64_t)parametric_amplitude(eq->preamp) * 32768 >> PARAMETRIC_BITS);
    }
    CascadePower peak = {POWER_UNIT, 0};
    uint64_t frequency = UINT64_C(20) << 16;
    for (int point = 0; point < 64 + eq->count + 2; point++) {
        uint32_t hz = point < 64                ? (uint32_t)(frequency >> 16)
                      : point < 64 + eq->count  ? eq->filters[point - 64].hz
                      : point == 64 + eq->count ? 0
                                                : rate / 2;
        hz = hz > rate / 2 ? rate / 2 : hz;
        CascadePower current = cascade_power(sections, count, hz, rate);
        if (power_greater(current, peak)) {
            peak = current;
        }
        frequency = frequency * 73131 >> 16;
    }
    int peak_db = power_to_db(peak);
    int allowed = eq->preamp < -peak_db ? eq->preamp : -peak_db;
    return (uint16_t)((uint64_t)parametric_amplitude(allowed) * 32768 >> PARAMETRIC_BITS);
}

uint16_t parametric_sections_pre_gain(const ParametricEq *eq, const ParametricSection *sections,
                                      int count, uint32_t rate)
{
    uint16_t tone = parametric_tone_pre_gain(eq, sections, count, rate);
    uint16_t safe = tone != 0 ? parametric_cascade_pre_gain(sections, count, rate, false) : 0;
    return safe < tone ? safe : tone;
}

uint16_t parametric_pre_gain(const ParametricEq *eq, uint32_t rate)
{
    if (!parametric_valid(eq) || rate == 0 || rate > PARAMETRIC_MAX_RATE) {
        return 0;
    }
    ParametricSection sections[PARAMETRIC_FILTERS];
    int count = 0;
    for (int index = 0; index < eq->count && index < PARAMETRIC_FILTERS; index++) {
        if (eq->filters[index].gain != 0 &&
            parametric_design(&sections[count], &eq->filters[index], rate)) {
            count++;
        }
    }
    return parametric_sections_pre_gain(eq, sections, count, rate);
}
