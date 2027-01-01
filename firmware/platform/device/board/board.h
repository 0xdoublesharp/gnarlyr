#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/battery_gauge.h"
#include "device/board_pins.h"
#include "device/eq_pipe.h"
#include "hal/clock.h"
#include "hal/system.h"

enum {
    BOARD_SCRATCH_WORDS = 1024,
    BOARD_DAC_RING_FRAMES = 4096,
    BOARD_DAC_SPARE_BYTES = 0x8000
};

extern uint32_t board_scratch[BOARD_SCRATCH_WORDS];

void board_clock_start(void);
void board_clock_sleep(bool sleep);
void board_note_idle_us(uint32_t microseconds);
void board_clock_record_boot(void);
uint32_t board_boot_ticks_per_microsecond(void);
void board_clock_set_rate(uint32_t ticks_per_microsecond);
void board_clock_coast_divider(uint32_t divider);
void board_clock_restart_coast(void);
void board_clock_raise(uint32_t mhz);
uint32_t board_pclk_hz(void);
void board_delay_ms(uint32_t milliseconds);
bool board_jack_poll(void);
bool board_jack_settling(void);
bool board_jack_headset_ready(void);
void board_delay_us(uint32_t microseconds);
void board_display_start(void);
void board_display_after_clock_change(void);
void board_display_service(void);
void board_backlight_off(void);
void board_backlight_full(void);
bool board_backlight_pwm_running(void);
bool board_display_lit(void);
bool board_display_shown(void);
void board_display_clear(void);
void board_input_start(void);
uint8_t board_input_held(void);
void board_glyphs_start(void);
void board_extension_start(void);
void board_extension2_start(void);
void board_wall_time_delete_file(void);
#define BOARD_LANGUAGE_TABLE_OFFSET 0x2C0100u
#define BOARD_LANGUAGE_TABLE_MAGIC 0x544C5344u

bool board_slot_read(uint32_t slot, uint32_t at, void *buffer, uint32_t length);

typedef struct BoardImageTable {
    uint32_t offset;
    uint32_t magic;
    uint32_t rows;
} BoardImageTable;

bool board_slot_table_row(uint32_t slot, const BoardImageTable *listing, uint32_t index,
                          uint32_t *row);
void board_input_sample(uint32_t now_ms);
void board_wheel_sample(uint32_t now_ms);
bool board_input_pending(void);
BatteryGauge board_battery_gauge(void);
void board_battery_restart(void);

typedef struct BoardChargePin {
    bool ready;
    bool high;
} BoardChargePin;

BoardChargePin board_power_charge_pin(void);
BatteryDisplay board_power_shown(void);
void board_systick_handler(const uint32_t *frame);
void device_systick_entry(void);
void board_stall_beat(void);
void board_wall_time_set(HalWallTime time);
void board_wall_time_keep(void);
void board_wall_time_start(void);
void board_wall_time_forget_file(void);
void board_stall_pause(bool paused);
void board_panic_stall(uint32_t pc, uint32_t lr);
void board_panic_fault(const uint32_t *frame, uint32_t status);
bool board_panic_active(void);
void board_panic_delay_ms(uint32_t milliseconds);
void board_watchdog_prepare_boot(void);
void board_watchdog_start(void);
void board_watchdog_kick(void);
void board_watchdog_after_clock_change(void);
uint16_t board_battery_boot_reading(void);
const char *board_audio_current_path(void);
typedef enum Core1Program {
    CORE1_PROGRAM_FLAC,
    CORE1_PROGRAM_MP3,
    CORE1_PROGRAM_M4A,
    CORE1_PROGRAM_VORBIS,
    CORE1_PROGRAM_OPUS,
    CORE1_PROGRAM_DSD,
    CORE1_PROGRAM_APE,
    CORE1_PROGRAM_WMA,
    CORE1_PROGRAM_QOA,
    CORE1_PROGRAM_USB_EQ,
    CORE1_PROGRAM_EQ_PIPE,
    CORE1_PROGRAM_HELD,
    CORE1_PROGRAM_STARTING,
    CORE1_PROGRAM_WAVPACK
} Core1Program;

bool board_core1_start_stream(Core1Program program);
extern bool board_core1_active;
extern Core1Program board_core1_streaming_program;
void board_core1_park(void);
EqPipeStart board_core1_start_eq_pipe(void);
void board_core1_hold(void);
void board_core1_stop(void);
bool board_core1_streaming(void);
uint32_t board_core1_program(void);
void board_audio_before_clock_change(void);
void board_audio_after_clock_change(void);
void board_audio_shut_down(void);
bool board_audio_converting(void);
bool board_audio_output_idle(void);
bool board_audio_running_low(void);
void board_audio_top_up(void);
uint32_t board_audio_plan_rest(bool dark);
void board_audio_set_attenuation(uint8_t steps);
struct DacEqProgram;
bool board_audio_prepare_usb_eq(struct DacEqProgram *programs);
bool board_audio_stream_open(uint32_t rate, bool dop, void (*service)(void),
                             const struct DacEqProgram *program);
uint32_t *board_audio_stream_ring(uint32_t *frames);
void board_audio_stream_buffer(uint32_t *buffer, uint32_t frames);
bool board_audio_stream_play(void);
void board_audio_stream_pause(void);
uint32_t board_audio_stream_consumed(void);
void board_audio_stream_close(void);
bool board_audio_stream_service(void);
void board_audio_set_stream_service(void (*service)(void));
struct CardFormat *board_audio_lend_format(void);
struct HeadsetMonitor;
const struct HeadsetMonitor *board_input_watch_headset(void);
void board_audio_return_format(void);
bool board_audio_workspace_lent(void);
bool board_input_take_key_press(void);
void board_wait_for_key(void);
void board_wait_for_power_hold(uint32_t hold_ms);
void board_main(void);
bool board_usb_listening(void);
bool board_usb_core_powered(void);
void board_power_hold(void);
void board_power_sample(bool vbus);
void board_power_tick(uint32_t now_ms);
void board_power_poll(void);
void board_loader_reboot(void);
void board_restart(void);
void board_restart_clean(void);
void board_loader_flag_clear(void);
void board_power_cut(void);
bool board_power_key_down(void);
void board_panic_poll_power(uint32_t now_ms);
void board_bluetooth_off(void);
bool board_bluetooth_powered(void);
void board_bluetooth_drain(void);
bool board_bluetooth_routed(void);
bool board_bluetooth_settling(void);
bool board_bluetooth_pin(bool mute_pin, bool level);
void board_start_record_boot(void);
void board_start_record_tick(uint32_t uptime_ms);
bool board_start_after_loader(void);
bool board_start_after_charge(void);
void board_start_record_power_off(void);
void board_start_record_step(HalStartStep step);
void board_start_record_step_done(void);
void board_start_record_battery(uint32_t millivolts);

typedef struct BoardRunSnapshot {
    uint32_t uptime_ms;
    uint32_t step;
    bool step_finished;
    uint32_t millivolts;
} BoardRunSnapshot;

BoardRunSnapshot board_start_record_snapshot(void);
void device_fault_handler(const uint32_t *frame);
void device_fault_entry(void);

bool board_audio_bluetooth_start(void);
void board_audio_resume_transfer(void);

void board_audio_output_changed(void);
