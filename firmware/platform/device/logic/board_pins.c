#include "device/board_pins.h"

#include <stddef.h>

static const PinRef BOARD_DAC_PINS[] = {
    [DAC_PIN_MUTE] = {2, BOARD_DAC_MUTE_PIN, true},
    [DAC_PIN_ENABLE_A] = {BOARD_DAC_HAS_ENABLE_PINS ? 2 : 0, BOARD_DAC_HAS_ENABLE_PINS ? 14 : 0,
                          (bool)BOARD_DAC_HAS_ENABLE_PINS},
    [DAC_PIN_ENABLE_B] = {BOARD_DAC_HAS_ENABLE_PINS ? 2 : 0, BOARD_DAC_HAS_ENABLE_PINS ? 2 : 0,
                          (bool)BOARD_DAC_HAS_ENABLE_PINS},
    [DAC_PIN_RESET] = {BOARD_DAC_HAS_RESET_PIN ? 2 : 0, BOARD_DAC_HAS_RESET_PIN ? 1 : 0,
                       (bool)BOARD_DAC_HAS_RESET_PIN},
    [DAC_PIN_AMP] = {1, 4, true},
};

PinRef board_dac_pin(DacPin pin)
{
    return BOARD_DAC_PINS[pin];
}

const PinRef *board_power_pair(void)
{
#if BOARD_POWER_HAS_POWER_PAIR
    static const PinRef POWER_PAIR[BOARD_POWER_PAIR_PINS] = {{0, 14, true}, {2, 0, true}};
    return POWER_PAIR;
#else
    return NULL;
#endif
}

JackKind board_jack_kind(bool single_ended_high, bool balanced_high)
{
    if (BOARD_AUDIO_HAS_BALANCED && balanced_high != (bool)BOARD_JACK_BALANCED_ACTIVE_LOW) {
        return JACK_BALANCED;
    }
    return single_ended_high ? JACK_SINGLE_ENDED : JACK_NONE;
}
