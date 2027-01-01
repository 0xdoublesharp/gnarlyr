#pragma once

#include "dac.h"

typedef struct DacControlState {
    DacIdentity identity[DAC_IDENTITY_CHIPS];
    void (*fade_service)(void);
    uint32_t retried_ms;
    uint32_t stopped_ms;
    uint32_t acodec_row;
    DacAnalog analog;
    DacAnalog chip_analog;
    DacEqResult eq_result;
    uint8_t balance_left;
    uint8_t balance_right;
    bool ever_powered;
    bool volume_known;
    bool output_blocked;
    bool transfer_settling;
    bool fade_skipped;
    bool wideband_rate;
    bool wideband;
    bool dop_mode;
} DacControlState;

extern DacControlState dac;
extern bool dac_up;
extern DacDiagnostics board_dac_diagnostics;
extern DacStereoLevel chip_volume;
extern const DacBus DAC_BUS;
extern const DacBus DAC_SERVING_BUS;

void dac_live_reset(void);
uint8_t dac_current_volume(void);
void dac_wait_serving(uint32_t microseconds);
