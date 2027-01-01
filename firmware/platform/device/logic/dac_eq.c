#include "device/dac_eq.h"

#include "core/seam.h"
#include "device/audio_math.h"

enum {
    FILTER_CONTROL_1 = 0x09000A,
    FILTER_CONTROL_2 = 0x09000B,
    FILTER_COEFFICIENT_FIRST = 0x09000C,
    SOS1_ENABLE = 0xC0,
    SOS2_ENABLE = 0x30,
    SOS3_ENABLE = 0x02,
    SOS1_CONTROL_PORT = 0x08,
    SOS2_CONTROL_PORT = 0x04,
    SOS_COUNT = 3,
    WIDEBAND_RATE = 192000,
    NOS_FILTER_INDEX = 4,
    DAC_COEFFICIENT_BITS = 15,
    DAC_COEFFICIENT_ONE = 1 << DAC_COEFFICIENT_BITS,
    SOFTWARE_COEFFICIENT_ONE = 1 << EQUALIZER_COEFFICIENT_BITS,
    COEFFICIENT_SHIFT = EQUALIZER_COEFFICIENT_BITS - DAC_COEFFICIENT_BITS,
    COEFFICIENT_STEP = 1 << COEFFICIENT_SHIFT,
    COEFFICIENT_MIN = -2 * SOFTWARE_COEFFICIENT_ONE,
    COEFFICIENT_MAX = 2 * SOFTWARE_COEFFICIENT_ONE - COEFFICIENT_STEP,
    ERROR_DIVISOR = 88,
    A0 = 3,
    A1,
    A2,
    TERMS,
    COEFFICIENT_BYTES = 3,
    SOS_BYTES = (TERMS - 1) * COEFFICIENT_BYTES
};

static int32_t absolute(int32_t value)
{
    return value < 0 ? -value : value;
}

__attribute__((noinline)) static bool polynomial_matches(const int32_t *exact,
                                                         const int32_t *rounded)
{
    for (int32_t sign = -1; sign <= 1; sign += 2) {
        int32_t level = rounded[0] + sign * rounded[1] + rounded[2];
        int32_t width = rounded[0] - rounded[2];
        int32_t error = level * COEFFICIENT_STEP - exact[0] - sign * exact[1] - exact[2];
        error = absolute(error * ERROR_DIVISOR / COEFFICIENT_STEP);
        level = absolute(level);
        if (error > level ||
            (int64_t)(error * error) * DAC_COEFFICIENT_ONE > (int64_t)width * width * level) {
            return false;
        }
    }
    return true;
}

static bool encode_section(const EqualizerSection *section, uint8_t *bytes)
{
    const int32_t exact[TERMS] = {section->b0,
                                  section->b1,
                                  section->b2,
                                  SOFTWARE_COEFFICIENT_ONE,
                                  (int32_t)(0u - (uint32_t)section->a1),
                                  (int32_t)(0u - (uint32_t)section->a2)};
    int32_t rounded[TERMS];
    for (int index = 0; index < TERMS; index++) {
        int32_t value = exact[index];
        if (value < COEFFICIENT_MIN || value > COEFFICIENT_MAX) {
            return false;
        }
        rounded[index] = (value + COEFFICIENT_STEP / 2 - (value < 0)) >> COEFFICIENT_SHIFT;
        if (index != A0) {
            uint32_t bits = (uint32_t)rounded[index];
            bytes[0] = (uint8_t)bits;
            bytes[1] = (uint8_t)(bits >> 8);
            bytes[2] = (uint8_t)((bits >> 16) & 1u);
            bytes += COEFFICIENT_BYTES;
        }
    }
    int32_t pole_limit = DAC_COEFFICIENT_ONE + rounded[A2];
    return rounded[A2] < DAC_COEFFICIENT_ONE && absolute(rounded[A1]) < pole_limit &&
           polynomial_matches(exact, rounded) && polynomial_matches(exact + A0, rounded + A0);
}

static bool crystal_runs_filters_at(uint32_t sample_rate)
{
    return sample_rate != WIDEBAND_RATE || DAC_CRYSTAL_HZ == DAC_MCLK_24_576_MHZ;
}

CORE_COLD bool dac_eq_from_equalizer(const Equalizer *eq, uint32_t sample_rate, DacEqProgram *out)
{
    *out = (DacEqProgram){0};
    /* A gapless join can restore dropped filters without reprogramming the DAC. */
    if (!eq || eq->shortened || eq->section_count < 1 || eq->section_count > SOS_COUNT ||
        !audio_clock_rate(sample_rate) || !crystal_runs_filters_at(sample_rate)) {
        return false;
    }
    for (int index = 0; index < eq->section_count; index++) {
        if (!encode_section(&eq->sections[index], out->coeffs + index * SOS_BYTES)) {
            return false;
        }
    }
    out->control1 = SOS1_ENABLE;
    out->control2 = SOS1_CONTROL_PORT;
    if (eq->section_count >= 2) {
        out->control1 |= SOS2_ENABLE;
        out->control2 |= SOS2_CONTROL_PORT;
    }
    if (eq->section_count == 3) {
        out->control1 |= SOS3_ENABLE;
    }
    out->enabled = true;
    return true;
}

__attribute__((noinline)) static bool write_pair(const DacBus *bus, uint32_t map, uint8_t value)
{
#if BOARD_DAC_CHIPS == 1
    return bus->write(bus->context, DAC_RIGHT_ADDRESS, map, value);
#else
    bool left = bus->write(bus->context, DAC_LEFT_ADDRESS, map, value);
    return bus->write(bus->context, DAC_RIGHT_ADDRESS, map, value) && left;
#endif
}

__attribute__((noinline)) CORE_COLD bool dac_eq_disable(const DacBus *bus)
{
    bool disabled = write_pair(bus, FILTER_CONTROL_1, 0);
    return write_pair(bus, FILTER_CONTROL_2, 0) && disabled;
}

__attribute__((noinline)) CORE_COLD bool dac_eq_write(const DacBus *bus,
                                                      const DacEqProgram *program)
{
    if (!program->enabled) {
        return dac_eq_disable(bus);
    }
    for (uint32_t index = 0; index < sizeof program->coeffs; index++) {
        if (!write_pair(bus, FILTER_COEFFICIENT_FIRST + index, program->coeffs[index])) {
            goto disable;
        }
    }
    if (write_pair(bus, FILTER_CONTROL_2, program->control2) &&
        write_pair(bus, FILTER_CONTROL_1, program->control1)) {
        return true;
    }
disable:
    (void)dac_eq_disable(bus);
    return false;
}

bool dac_wideband_flatness_eligible(uint32_t sample_rate, uint8_t filter, bool hw_eq_enabled)
{
    return sample_rate == WIDEBAND_RATE && filter != NOS_FILTER_INDEX && !hw_eq_enabled;
}
