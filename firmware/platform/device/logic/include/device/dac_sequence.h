#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/dac_identity.h"
#include "device/audio_math.h"
#include "hal/audio.h"

enum {
    DAC_MCLK_22_5792_MHZ = 22579200,
    DAC_MCLK_24_576_MHZ = 24576000,
    DAC_CRYSTAL_HZ = DAC_MCLK_22_5792_MHZ,
    DAC_GAIN_HIGH_VALUE = 0x31,
    DAC_GAIN_LOW_VALUE = BOARD_AUDIO_GAIN_LOW_REG,
    DAC_GAIN_MEDIUM_VALUE = BOARD_AUDIO_GAIN_MEDIUM_REG
};

typedef enum DacPin {
    DAC_PIN_MUTE,
    DAC_PIN_ENABLE_A,
    DAC_PIN_ENABLE_B,
    DAC_PIN_RESET,
    DAC_PIN_AMP
} DacPin;

typedef enum DacResult {
    DAC_READY,
    DAC_NO_REPLY,
    DAC_NOT_READY
} DacResult;

typedef struct DacBus {
    bool (*write)(void *context, uint8_t address, uint32_t map, uint8_t value);
    bool (*read)(void *context, uint8_t address, uint32_t map, uint8_t *value);
    void (*set_pin)(void *context, DacPin pin, bool level);
    void (*delay_us)(void *context, uint32_t microseconds);
    void *context;
    const bool *dop;
    const bool *wideband;
} DacBus;

typedef enum DacCurve {
    DAC_CURVE_SINGLE_ENDED,
    DAC_CURVE_BALANCED,
    DAC_CURVE_BLUETOOTH
} DacCurve;

typedef struct DacAnalog {
    uint8_t gain;
    uint8_t filter;
} DacAnalog;

struct DacEqProgram;

typedef struct DacPcmReclock {
    const AudioRate *rate;
    bool (*set_clock)(const AudioRate *rate);
    uint8_t filter;
    bool wideband;
    const struct DacEqProgram *equalizer;
    bool disable_equalizer;
} DacPcmReclock;

static inline uint8_t dac_gain_register(uint8_t gain)
{
    return gain == HAL_AUDIO_GAIN_HIGH     ? DAC_GAIN_HIGH_VALUE
           : gain == HAL_AUDIO_GAIN_MEDIUM ? DAC_GAIN_MEDIUM_VALUE
                                           : DAC_GAIN_LOW_VALUE;
}

enum {
    DAC_ANALOG_FILTERS = 5,
    DAC_ANALOG_UNKNOWN = DAC_ANALOG_FILTERS,
    DAC_LEFT_ADDRESS = 0x60,
    DAC_RIGHT_ADDRESS = 0x66,
    DAC_RATE_192K = 6,
    DAC_VOLUME_LEVELS = 60,
    DAC_VOLUME_MUTED = 0xFF
};

void dac_power_pins(const DacBus *bus);
void dac_read_identity(const DacBus *bus, DacIdentity *chips);
bool dac_probe(const DacBus *bus);
DacResult dac_configure(const DacBus *bus, uint8_t rate_byte, DacAnalog analog);
bool dac_reclock_pcm(const DacBus *bus, DacPcmReclock next);
bool dac_apply_analog(const DacBus *bus, DacAnalog before, DacAnalog after);
void dac_output_on(const DacBus *bus, uint8_t volume);
void dac_output_off(const DacBus *bus, bool equalizing);
void dac_set_muted(const DacBus *bus, bool muted, uint8_t volume);
bool dac_set_volume(const DacBus *bus, uint8_t volume);
bool dac_set_volume_lr(const DacBus *bus, uint8_t left, uint8_t right);
uint8_t dac_volume_value(uint8_t level, DacCurve curve, HalAudioGain gain);
uint8_t dac_ramp_next(uint8_t current, uint8_t target);

typedef struct DacLevel {
    uint8_t applied;
    bool stale;
} DacLevel;

bool dac_fade_volume(const DacBus *bus, DacLevel *level, uint8_t target, uint32_t step_us);

typedef struct DacStereoLevel {
    uint8_t left;
    uint8_t right;
    bool stale;
} DacStereoLevel;

uint8_t dac_balance_attenuation(uint32_t gain, uint32_t trim);
uint8_t dac_balance_volume(uint8_t volume, uint8_t attenuation);
bool dac_fade_volume_lr(const DacBus *bus, DacStereoLevel *level, DacStereoLevel target,
                        uint32_t step_us);

bool dac_sequence_power_down(const DacBus *bus);
bool dac_sequence_power_up(const DacBus *bus);

typedef struct DacDiagnostics {
    uint32_t start_us;
    uint32_t stop_us;
    uint32_t gain_us;
    uint8_t power[2];
    uint8_t valid;
    uint8_t overflow;
    bool up;
} DacDiagnostics;
