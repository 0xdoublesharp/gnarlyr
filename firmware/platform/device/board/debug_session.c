#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/debug_loop.h"
#include "audio_effects.h"
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "debug_probe.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "overlay.h"
#include "usb.h"
#include "usb_registers.h"
#include "usb_session.h"

#define SCRIPT_MARK_MAGIC 0x44535352u

enum {
    MILLISECONDS_PER_MINUTE = 60000,
    MILLISECONDS = 1000,
    RECONNECT_OFF_MS = 1000
};

typedef struct ScriptMark {
    uint32_t magic;
    uint32_t line;
} ScriptMark;

typedef struct Reconnect {
    uint32_t interrupted_line;
    DebugReportLoop loop;
} Reconnect;

typedef struct PowerWatch {
    bool polled;
    bool sampled;
    uint8_t levels;
    uint8_t supply;
    uint32_t sampled_ms;
} PowerWatch;

__attribute__((section(".noinit"))) static ScriptMark script_mark;
static Reconnect reconnect;
static DebugReportAudio audio;
PowerHistory board_debug_history;
static PowerWatch watch;
BoardBatteryReading board_debug_battery;
static bool usb_kept_on;
static bool usb_supply_held_off;
uint32_t board_debug_grf[DEBUG_REPORT_GRF_WORDS];
static DebugBatteryTrace trace;

bool board_debug_usb_kept_on(void)
{
    return usb_kept_on;
}

HalUsbSense hal_system_usb_sense(void)
{
    return (HalUsbSense){.kept_on = usb_kept_on,
                         .cable = usb_vbus_present(),
                         .powered = board_usb_core_powered(),
                         .session = board_usb_core_powered() &&
                                    (read_register(GOTGCTL) & GOTGCTL_B_SESSION_VALID) != 0};
}

void board_debug_read_grf(uint32_t *words)
{
    static const uint8_t OFFSETS[DEBUG_REPORT_GRF_WORDS] = {0xE8, 0x84, 0xB4, 0xB8, 0x98};
    for (uint32_t index = 0; index < DEBUG_REPORT_GRF_WORDS; index++) {
        words[index] = register_read(GRF_BASE + OFFSETS[index]);
    }
}

void board_debug_battery_reading(uint16_t raw)
{
    board_debug_battery = (BoardBatteryReading){.known = true, .raw = raw};
}

uint32_t hal_system_power_samples(void)
{
    return board_debug_history.recorded;
}

void hal_system_hold_usb_supply_off(bool held)
{
    if (held == usb_supply_held_off) {
        return;
    }
    if (held) {
        trace = (DebugBatteryTrace){0, hal_system_idle_microseconds()};
    }
    usb_supply_held_off = held;
    board_power_sample(usb_vbus_present());
}

bool board_debug_usb_supply_held_off(void)
{
    return usb_supply_held_off;
}

static void trace_sample(uint32_t now_ms, PowerSample sample)
{
    if (usb_supply_held_off) {
        board_audio_effects_battery_trace(&trace, now_ms, sample);
    }
}

static uint8_t supply_levels(void)
{
    const PinRef *pins = board_power_pair();
    uint8_t bits = board_display_lit() ? 1u << BOARD_POWER_PAIR_PINS : 0;
    uint32_t count = BOARD_POWER_HAS_POWER_PAIR ? BOARD_POWER_PAIR_PINS : 0;
    for (uint32_t index = 0; index < count; index++) {
        if (gpio_read((GpioPin){pins[index].port, pins[index].pin})) {
            bits |= (uint8_t)(1u << index);
        }
    }
    return bits;
}

static void take_sample(uint32_t now_ms, const BatteryGauge *gauge)
{
    BatteryDisplay shown = board_power_display;
    if (!battery_gauge_known(gauge) || !shown.shown_known) {
        return;
    }
    uint8_t playing =
        (uint8_t)((debug_loop_playing() ? POWER_SAMPLE_PLAYING : 0) |
                  (board_usb_core_powered() ? POWER_SAMPLE_USB_POWERED : 0) |
                  (usb_kept_on ? POWER_SAMPLE_USB_KEPT_ON : 0) | (supply_levels() << 5));
    PowerSample sample = {.minute = (uint16_t)(now_ms / MILLISECONDS_PER_MINUTE),
                          .millivolts = (uint16_t)battery_gauge_millivolts(gauge),
                          .percent = shown.shown,
                          .flags = (uint8_t)(watch.levels | playing)};
    power_history_record(&board_debug_history, sample);
    trace_sample(now_ms, sample);
    watch.sampled = true;
    watch.sampled_ms = now_ms;
}

void board_debug_power_levels(bool vbus, bool pin_high, uint32_t now_ms, const BatteryGauge *gauge)
{
    uint8_t levels =
        (uint8_t)((vbus ? POWER_SAMPLE_VBUS : 0) | (pin_high ? POWER_SAMPLE_CHARGE_PIN : 0));
    bool changed = !watch.polled || levels != watch.levels;
    if (changed) {
        debug_loop_event(DEBUG_EVENT_POWER, levels);
    }
    if (BOARD_POWER_HAS_POWER_PAIR &&
        (vbus || (watch.supply & ((1u << BOARD_POWER_PAIR_PINS) - 1u)))) {
        uint8_t supply = supply_levels();
        if (!watch.polled || supply != watch.supply) {
            debug_loop_event(DEBUG_EVENT_SUPPLY, supply);
            watch.supply = supply;
        }
    }
    watch.levels = levels;
    watch.polled = true;
    if (!watch.sampled ||
        deadline_elapsed(now_ms, watch.sampled_ms, POWER_HISTORY_INTERVAL_S * MILLISECONDS)) {
        take_sample(now_ms, gauge);
    }
}

void board_debug_boot(void)
{
    board_debug_read_grf(board_debug_grf);
    if (script_mark.magic == SCRIPT_MARK_MAGIC) {
        reconnect.interrupted_line = script_mark.line;
    }
    script_mark = (ScriptMark){SCRIPT_MARK_MAGIC, 0};
}

uint32_t board_debug_interrupted_line(void)
{
    return reconnect.interrupted_line;
}

void hal_system_script_mark(uint32_t line)
{
    script_mark.line = line;
}

static void note_connect(DebugLoopConnect result)
{
    reconnect.loop.last_connect = (uint8_t)result;
    debug_loop_event(DEBUG_EVENT_USB_CONNECT, result);
}

bool board_debug_take_reconnect(void)
{
    if (!usb_session_take_reconnect()) {
        return false;
    }
    reconnect.loop.attempts++;
    reconnect.loop.cable_at_connect = usb_vbus_present();
    note_connect(DEBUG_LOOP_CONNECT_WAITING);
    return true;
}

bool board_debug_usb_forced(void)
{
    return usb_session_forced();
}

DebugReportLoop board_debug_loop(void)
{
    return reconnect.loop;
}

void board_debug_note_restarted(void)
{
    reconnect.loop.restarted = true;
    usb_session_shared()->reconnect.requested = true;
}

static void note_audio(void)
{
    audio.state = hal_audio_status().state;
    audio.stats = hal_audio_stats();
    audio.running = audio.stats.elapsed_us != 0;
}

CORE_COLD void hal_system_save_report(uint32_t reason)
{
    if (usb_session_shared()->reconnect.in_session || hal_system_restart_pending()) {
        return;
    }
    board_stall_pause(true);
    note_audio();
    board_audio_shut_down();
    const UsbOverlayEntry *usb = board_usb_overlay_load();
    if (usb != NULL && usb->magic == USB_OVERLAY_MAGIC) {
        usb->report(usb_session_shared(), reason);
    }
    board_stall_pause(false);
}

void board_debug_keep_usb_on(bool kept_on)
{
    usb_kept_on = kept_on;
}

CORE_COLD void board_debug_listen_stopped(void)
{
    if (!usb_session_reconnect_stopped()) {
        return;
    }
    reconnect.loop.unanswered++;
    note_connect(DEBUG_LOOP_CONNECT_NO_HOST);
    hal_system_save_report(DEBUG_REPORT_NO_HOST);
}

void board_debug_power_off(void)
{
    usb_supply_held_off = false;
    uint32_t reason = debug_loop_take_shutdown();
    if (reason != DEBUG_REPORT_NONE) {
        hal_system_save_report(reason);
    }
}

void board_debug_usb_starting(bool dac)
{
    debug_runner_abort();
    usb_supply_held_off = false;
    board_power_sample(usb_vbus_present());
    usb_session_reconnect_started();
    if (usb_session_shared()->reconnect.forced) {
        reconnect.loop.answered++;
        note_connect(DEBUG_LOOP_CONNECT_ANSWERED);
    }
    note_audio();
    debug_loop_event(DEBUG_EVENT_USB_START, dac);
}

void board_debug_usb_ended(void)
{
    usb_session_reconnect_ended();
    debug_loop_event(DEBUG_EVENT_USB_END, (uint32_t)hal_system_usb_last().end);
}

const DebugReportAudio *board_debug_audio(void)
{
    return &audio;
}
