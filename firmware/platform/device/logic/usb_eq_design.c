#include "device/equalizer.h"
#include "device/usb_eq_filter.h"

enum {
    ONE = INT32_C(1) << PARAMETRIC_BITS,
    GAIN_SHIFT = 13,
    BASE_CYCLES = 45,
    PEAK_CYCLES = 61,
    SHELF_CYCLES = 79
};

static UsbEqKind kind_of(uint8_t type)
{
    return type == PARAMETRIC_LOW_SHELF    ? USB_EQ_LOW_SHELF
           : type == PARAMETRIC_HIGH_SHELF ? USB_EQ_HIGH_SHELF
                                           : USB_EQ_PEAK;
}

static UsbEqSection section_of(const ParametricSection *from, UsbEqKind kind)
{
    int32_t newest = 2 * (from->b0 - ONE);
    int32_t oldest = 2 * (from->b2 + from->a2);
    if (kind == USB_EQ_LOW_SHELF) {
        oldest = (from->b0 - ONE) + (from->b1 + from->a1) + (from->b2 + from->a2) - newest;
    }
    return (UsbEqSection){.newest = newest,
                          .oldest = oldest,
                          .a1 = (int32_t)((uint32_t)from->a1 << 2),
                          .a2 = (int32_t)((uint32_t)from->a2 << 2),
                          .kind = kind};
}

static uint32_t section_cycles(uint32_t kind)
{
    return kind == USB_EQ_NONE ? 0 : kind == USB_EQ_PEAK ? PEAK_CYCLES : SHELF_CYCLES;
}

static bool design_parametric(UsbEqBank *bank, const ParametricEq *eq, uint32_t rate)
{
    ParametricSection designed[PARAMETRIC_FILTERS] = {0};
    uint32_t spare = USB_EQ_CYCLES_PER_SECOND / rate - BASE_CYCLES;
    int count = 0;
    for (int index = 0; index < eq->count && index < PARAMETRIC_FILTERS; index++) {
        const ParametricFilter *filter = &eq->filters[index];
        UsbEqKind kind = kind_of(filter->type);
        if (filter->gain != 0 && section_cycles(kind) <= spare &&
            parametric_design(&designed[count], filter, rate)) {
            spare -= section_cycles(kind);
            bank->sections[index] = section_of(&designed[count++], kind);
        }
    }
    bank->gain = (int32_t)parametric_sections_pre_gain(eq, designed, count, rate) << GAIN_SHIFT;
    return count != 0 || bank->gain != HAL_AUDIO_UNITY_PRE_GAIN << GAIN_SHIFT;
}

static bool design_bands(UsbEqBank *bank, const HalAudioEqualizer *curve, uint32_t rate)
{
    static Equalizer designed;
    HalAudioEqualizer bands = *curve;
    bands.pre_gain = HAL_AUDIO_UNITY_PRE_GAIN;
    if (!equalizer_design(&designed, &bands, rate)) {
        return false;
    }
    for (int index = 0; index < designed.section_count; index++) {
        EqualizerSection from = designed.sections[index];
        ParametricSection section = {from.b0, from.b1, from.b2, from.a1, from.a2};
        bank->sections[index] = section_of(&section, USB_EQ_PEAK);
    }
    bank->gain = (int32_t)curve->pre_gain << GAIN_SHIFT;
    return true;
}

bool usb_eq_design(UsbEqBank *bank, const HalAudioEqualizer *curve, uint32_t rate)
{
    for (int slot = 0; slot < USB_EQ_SLOTS; slot++) {
        bank->sections[slot] = (UsbEqSection){0};
    }
    bank->gain = HAL_AUDIO_UNITY_PRE_GAIN << GAIN_SHIFT;
    return curve->is_parametric ? design_parametric(bank, &curve->parametric, rate)
                                : design_bands(bank, curve, rate);
}

uint32_t usb_eq_frame_cycles(const UsbEqBank *bank)
{
    uint32_t cycles = BASE_CYCLES;
    for (int slot = 0; slot < USB_EQ_SLOTS; slot++) {
        cycles += section_cycles(bank->sections[slot].kind);
    }
    return cycles;
}
