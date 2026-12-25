#include "dac_live.h"

#include <stddef.h>

#include "core/seam.h"
#include "hal/clock.h"

enum {
    FADE_STEP_US = 2000,
    MUTE_SETTLE_US = 3000,
    TRANSFER_SETTLE_US = 10000,
    UNMUTE_SETTLE_US = 1000,
    ANALOG_SETTLE_US = 6000,
    FADE_IN_FLOOR = 80,
    VOLUME_RETRY_MS = 250,
};

static uint8_t volume_value;
static bool muted;
static bool guarded;
DacDiagnostics board_dac_diagnostics;
DacStereoLevel chip_volume;
DacControlState dac;
bool dac_up;

uint8_t dac_current_volume(void)
{
    return dac.volume_known ? volume_value : DAC_VOLUME_MUTED;
}

CORE_COLD void dac_live_reset(void)
{
    muted = true;
    dac.output_blocked = false;
    chip_volume = (DacStereoLevel){.left = DAC_VOLUME_MUTED, .right = DAC_VOLUME_MUTED};
}

__attribute__((noinline)) CORE_COLD void dac_wait_serving(uint32_t microseconds)
{
    uint32_t start = hal_clock_microseconds();
    do {
        if (dac.fade_service != NULL) {
            dac.fade_service();
        }
    } while (hal_clock_microseconds() - start < microseconds);
}

CORE_SEAM CORE_COLD void dac_path_output_on(void)
{
    dac_output_on(&DAC_BUS, DAC_VOLUME_MUTED);
    dac_live_reset();
}

CORE_COLD static __attribute__((noinline)) void fade_to(uint8_t target)
{
    DacStereoLevel next = {.left = dac_balance_volume(target, dac.balance_left),
                           .right = dac_balance_volume(target, dac.balance_right)};
    if (!dac_fade_volume_lr(&DAC_SERVING_BUS, &chip_volume, next, FADE_STEP_US)) {
        dac.retried_ms = hal_clock_milliseconds();
    }
}

CORE_COLD static bool apply_analog(DacAnalog next)
{
    bool applied = dac_apply_analog(&DAC_SERVING_BUS, dac.chip_analog, next);
    dac.chip_analog = applied ? next : (DacAnalog){.filter = DAC_ANALOG_UNKNOWN};
    if (!applied) {
        chip_volume.stale = true;
        dac.output_blocked = true;
        dac.retried_ms = hal_clock_milliseconds();
    }
    return applied;
}

void dac_path_skip_fade(bool skip)
{
    dac.fade_skipped = skip;
}

CORE_COLD void dac_path_set_muted(bool mute)
{
    muted = mute || dac.eq_result == DAC_EQ_FAILED;
    dac.output_blocked = false;
    if (mute) {
        dac.transfer_settling = false;
        if (!dac.fade_skipped) {
            fade_to(DAC_VOLUME_MUTED);
        }
        dac_wait_serving(MUTE_SETTLE_US);
        dac_set_muted(&DAC_BUS, true, DAC_VOLUME_MUTED);
        return;
    }
    if (muted || guarded) {
        return;
    }
    if (dac.chip_analog.filter == DAC_ANALOG_UNKNOWN) {
        if (!apply_analog(dac.analog)) {
            return;
        }
        dac_wait_serving(ANALOG_SETTLE_US);
    }
    if (dac.transfer_settling) {
        dac.transfer_settling = false;
        dac_wait_serving(TRANSFER_SETTLE_US);
    }
    uint8_t target = dac_current_volume();
    uint8_t start = dac.fade_skipped                            ? target
                    : target < DAC_VOLUME_MUTED - FADE_IN_FLOOR ? (uint8_t)(target + FADE_IN_FLOOR)
                                                                : DAC_VOLUME_MUTED;
    chip_volume.left = dac_balance_volume(start, dac.balance_left);
    chip_volume.right = dac_balance_volume(start, dac.balance_right);
    if (chip_volume.left == chip_volume.right) {
        dac_set_muted(&DAC_BUS, false, chip_volume.left);
    } else {
        DAC_BUS.set_pin(NULL, DAC_PIN_MUTE, true);
        bool written = dac_set_volume_lr(&DAC_BUS, chip_volume.left, chip_volume.right) ||
                       dac_set_volume_lr(&DAC_BUS, chip_volume.left, chip_volume.right);
        if (!written) {
            chip_volume.stale = true;
            dac.output_blocked = true;
            dac.retried_ms = hal_clock_milliseconds();
            return;
        }
        DAC_BUS.set_pin(NULL, DAC_PIN_MUTE, false);
    }
    dac_wait_serving(UNMUTE_SETTLE_US);
    fade_to(target);
}

CORE_COLD void dac_path_stream_quiet(void)
{
    dac_live_reset();
    dac_set_muted(&DAC_BUS, true, DAC_VOLUME_MUTED);
}

CORE_COLD static void apply_live_volume(uint8_t value)
{
    if (dac_up && !muted && !guarded) {
        if (dac.output_blocked || dac.chip_analog.filter == DAC_ANALOG_UNKNOWN) {
            dac_path_set_muted(false);
        } else {
            fade_to(value);
        }
    }
}

void dac_path_service(void)
{
    if (chip_volume.stale && hal_clock_milliseconds() - dac.retried_ms >= VOLUME_RETRY_MS) {
        apply_live_volume(dac_current_volume());
    }
}

CORE_COLD void dac_path_set_volume(uint8_t value, uint8_t left, uint8_t right)
{
    dac.balance_left = left;
    dac.balance_right = right;
    volume_value = value;
    dac.volume_known = true;
    apply_live_volume(value);
}

CORE_COLD static bool set_analog(DacAnalog next, void (*refresh_volume)(void))
{
    bool live =
        dac_up && (dac.chip_analog.gain != next.gain || dac.chip_analog.filter != next.filter);
    bool was_muted = muted;
    if (live) {
        dac_path_set_muted(true);
        uint32_t started = hal_clock_microseconds();
        bool changed = apply_analog(next);
        board_dac_diagnostics.gain_us = hal_clock_microseconds() - started;
        if (!changed) {
            muted = was_muted;
            return false;
        }
    }
    dac.analog = next;
    if (refresh_volume != NULL) {
        refresh_volume();
    }
    if (live && !was_muted) {
        dac_wait_serving(ANALOG_SETTLE_US);
        dac_path_set_muted(false);
    }
    return true;
}

HalAudioGain dac_path_gain(void)
{
    return (HalAudioGain)dac.analog.gain;
}

CORE_COLD bool dac_path_set_gain(HalAudioGain gain, void (*refresh_volume)(void))
{
    return set_analog((DacAnalog){(uint8_t)gain, dac.analog.filter}, refresh_volume);
}

CORE_COLD bool dac_path_set_filter(uint8_t filter)
{
    return filter < DAC_ANALOG_FILTERS && set_analog((DacAnalog){dac.analog.gain, filter}, NULL);
}

bool dac_path_is_up(void)
{
    return dac_up;
}

CORE_COLD uint32_t dac_path_discharge_remaining_ms(uint32_t needed_ms)
{
    if (!dac.ever_powered || dac_up) {
        return dac_up ? needed_ms : 0;
    }
    uint32_t elapsed = hal_clock_milliseconds() - dac.stopped_ms;
    return elapsed >= needed_ms ? 0 : needed_ms - elapsed;
}

bool dac_path_is_muted(void)
{
    return muted;
}

bool dac_path_is_guarded(void)
{
    return guarded;
}

CORE_SEAM CORE_COLD void dac_path_guard(bool held)
{
    if (guarded == held) {
        return;
    }
    guarded = held;
    if (dac_up && held) {
        dac_set_muted(&DAC_BUS, true, DAC_VOLUME_MUTED);
        chip_volume = (DacStereoLevel){.left = DAC_VOLUME_MUTED, .right = DAC_VOLUME_MUTED};
    } else if (dac_up && !muted) {
        dac_path_set_muted(false);
    }
}
