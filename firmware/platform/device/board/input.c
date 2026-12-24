#include "hal/input.h"
#include "app_state.h"
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "debug_probe.h"
#include "device/battery_gauge.h"
#include "device/headset_monitor.h"
#include "device/key_ladder.h"
#include "device/key_scanner.h"
#if BOARD_INPUT_HAS_WHEEL
#include "device/wheel_encoder.h"
#endif
#include "gpio.h"
#include "hal/clock.h"
#include "irq.h"
#include "registers.h"

#define ADC_RESULT (SARADC_BASE + 0x00u)
#define ADC_CONTROL (SARADC_BASE + 0x08u)
#define ADC_RESULT_MASK 0x3FFu
#define ADC_CHANNEL_MASK 0x7u
#define ADC_KEY_CHANNEL 0x1u
#define ADC_BATTERY_CHANNEL 0x0u
#define ADC_HEADSET_CHANNEL 0x2u
#define ADC_POWER_ON (1u << 3)
#define ADC_START (1u << 4)
#define ADC_INTERRUPT_STATUS (1u << 6)

static const GpioPin POWER_KEY = {2, 5};
#if BOARD_INPUT_HAS_WHEEL
static const GpioPin WHEEL_PIN_A = {2, 12};
static const GpioPin WHEEL_PIN_B = {2, 13};
static const GpioPin WHEEL_SELECT_KEY = {2, 14};
#endif

enum {
    SCANS_PER_BATTERY_READING = 200,
    SCANS_PER_HEADSET_READING = 4,
    SCANS_PER_WATCHED_KEY_READING = 4,
    WATCHED_SCANS = 400,
    BOOT_READING_WAIT_MS = 2,
    UNANSWERED_NOTICE_MS = 60000
};

static uint16_t key_adc;

uint16_t hal_input_key_adc(void)
{
    uint32_t primask = irq_save();
    uint16_t reading = key_adc;
    irq_restore(primask);
    return reading;
}

bool hal_input_decode_key(uint16_t reading, Key *key)
{
#if BOARD_INPUT_HAS_WHEEL
    if (reading < 50u) {
        *key = KEY_VOLUME_UP;
        return true;
    }
    if (reading >= 100u && reading < 200u) {
        *key = KEY_VOLUME_DOWN;
        return true;
    }
    return false;
#else
    return key_ladder_decode(reading, key);
#endif
}

static KeyScanner scanner;
#if BOARD_INPUT_HAS_WHEEL
static WheelEncoder wheel;
#endif
static BatteryGauge gauge;
static HeadsetMonitor headset;
static uint32_t watched_scans;
static bool conversion_started;
static uint32_t pending_channel;
static uint32_t scans;

static void start_conversion(uint32_t channel)
{
    uint32_t control = register_read(ADC_CONTROL) & ~ADC_START;
    register_write(ADC_CONTROL, control);
    control &= ~(ADC_CHANNEL_MASK | ADC_INTERRUPT_STATUS);
    register_write(ADC_CONTROL, control | channel | ADC_POWER_ON | ADC_START);
}

static uint8_t pressed_keys(uint16_t reading)
{
#if BOARD_INPUT_HAS_WHEEL
    uint8_t mask = gpio_read(WHEEL_SELECT_KEY) ? 0u : (uint8_t)(1u << KEY_PLAY);
    Key key;
    if (hal_input_decode_key(reading, &key)) {
        mask = (uint8_t)(1u << key);
    }
    return gpio_read(POWER_KEY) ? (uint8_t)(mask | (1u << KEY_POWER)) : mask;
#else
    uint8_t held = (uint8_t)(scanner.stable & ~(1u << KEY_POWER));
    uint8_t mask = key_ladder_held_mask(reading, held);
    return gpio_read(POWER_KEY) ? (uint8_t)(mask | (1u << KEY_POWER)) : mask;
#endif
}

static void record_battery(void)
{
    if (battery_gauge_known(&gauge)) {
        board_start_record_battery(battery_gauge_millivolts(&gauge));
    }
}

uint16_t board_battery_boot_reading(void)
{
    start_conversion(ADC_BATTERY_CHANNEL);
    board_delay_ms(BOOT_READING_WAIT_MS);
    return (uint16_t)(register_read(ADC_RESULT) & ADC_RESULT_MASK);
}

uint8_t board_input_held(void)
{
    uint32_t primask = irq_save();
    uint8_t held = scanner.stable;
    irq_restore(primask);
    return held;
}

CORE_COLD void board_input_start(void)
{
    gpio_mux(POWER_KEY, GPIO_FUNCTION_GPIO);
    gpio_input(POWER_KEY);
#if BOARD_INPUT_HAS_WHEEL
    static const GpioPin WHEEL_PINS[] = {WHEEL_PIN_A, WHEEL_PIN_B, WHEEL_SELECT_KEY};
    for (uint32_t index = 0; index < sizeof WHEEL_PINS / sizeof WHEEL_PINS[0]; index++) {
        gpio_mux(WHEEL_PINS[index], GPIO_FUNCTION_GPIO);
        gpio_input(WHEEL_PINS[index]);
    }
    wheel_encoder_init(&wheel);
#endif
    key_scanner_init(&scanner);
    battery_gauge_init(&gauge);
    headset_monitor_init(&headset);
    pending_channel = ADC_KEY_CHANNEL;
    start_conversion(ADC_KEY_CHANNEL);
    conversion_started = true;
}

static void take_headset_reading(uint16_t reading, uint32_t now_ms)
{
    headset_monitor_sample(&headset, reading, board_jack_headset_ready(), now_ms);
}

static void take_reading(uint16_t reading, uint32_t now_ms)
{
    switch (pending_channel) {
    case ADC_BATTERY_CHANNEL:
        battery_gauge_add(&gauge, reading);
        board_debug_battery_reading(reading);
        record_battery();
        break;
    case ADC_HEADSET_CHANNEL:
        take_headset_reading(reading, now_ms);
        break;
    default:
        key_adc = reading;
        key_scanner_sample(&scanner, pressed_keys(reading), now_ms);
        break;
    }
}

static uint32_t next_channel(void)
{
    scans++;
    if (scans % SCANS_PER_BATTERY_READING == 0) {
        return ADC_BATTERY_CHANNEL;
    }
    if (!BOARD_INPUT_HAS_HEADSET_REMOTE) {
        return ADC_KEY_CHANNEL;
    }
    if (watched_scans > 0) {
        watched_scans--;
        return scans % SCANS_PER_WATCHED_KEY_READING == 0 ? ADC_KEY_CHANNEL : ADC_HEADSET_CHANNEL;
    }
    return scans % SCANS_PER_HEADSET_READING == 0 ? ADC_HEADSET_CHANNEL : ADC_KEY_CHANNEL;
}

void board_wheel_sample(uint32_t now_ms)
{
#if BOARD_INPUT_HAS_WHEEL
    if (!conversion_started) {
        return;
    }
    if (!board_display_lit() && !app_charging()) {
        wheel.started = false;
        wheel.last_detent_ms = 0;
        wheel.head = 0;
        wheel.count = 0;
        return;
    }
    wheel.held = (uint8_t)(scanner.stable & HAL_WHEEL_MODIFIERS);
    wheel.sequence = scanner.sequence;
    wheel_encoder_sample(&wheel, gpio_read(WHEEL_PIN_A), gpio_read(WHEEL_PIN_B), now_ms);
#else
    (void)now_ms;
#endif
}

void board_input_sample(uint32_t now_ms)
{
    if (!conversion_started) {
        return;
    }
    take_reading((uint16_t)(register_read(ADC_RESULT) & ADC_RESULT_MASK), now_ms);
    pending_channel = next_channel();
    start_conversion(pending_channel);
}

void board_battery_restart(void)
{
    uint32_t primask = irq_save();
    battery_gauge_restart(&gauge);
    irq_restore(primask);
}

CORE_SEAM BatteryGauge board_battery_gauge(void)
{
    uint32_t primask = irq_save();
    BatteryGauge copy = gauge;
    irq_restore(primask);
    return copy;
}

CORE_COLD HalInputKind hal_input_next_event(HalInputEvent *event)
{
    uint32_t primask = irq_save();
    HalInputKind kind = HAL_INPUT_NONE;
#if BOARD_INPUT_HAS_WHEEL
    uint16_t key_sequence = 0;
    bool has_key = key_scanner_peek_sequence(&scanner, &key_sequence);
    if (wheel_encoder_next_before(&wheel, event != NULL ? &event->wheel : NULL, has_key,
                                  key_sequence)) {
        kind = HAL_INPUT_WHEEL;
    } else
#endif
    {
        HalKeyTransition transition;
        if (key_scanner_next(&scanner, event != NULL ? &event->key : &transition)) {
            kind = HAL_INPUT_KEY;
        }
    }
    irq_restore(primask);
    if (event != NULL) {
        event->kind = kind;
    }
    return kind;
}

CORE_COLD bool hal_input_next_transition(HalKeyTransition *transition)
{
    uint32_t primask = irq_save();
    bool found = key_scanner_next(&scanner, transition);
    irq_restore(primask);
    return found;
}

#if BOARD_INPUT_HAS_WHEEL
CORE_COLD bool hal_input_next_wheel(HalWheelEvent *event)
{
    uint32_t primask = irq_save();
    uint16_t key_sequence = 0;
    bool has_key = key_scanner_peek_sequence(&scanner, &key_sequence);
    bool found = wheel_encoder_next_before(&wheel, event, has_key, key_sequence);
    irq_restore(primask);
    return found;
}

CORE_COLD void hal_input_drop_wheel(void)
{
    uint32_t primask = irq_save();
    wheel_encoder_clear_queue(&wheel);
    irq_restore(primask);
}
#endif

bool hal_input_waiting(void)
{
    uint32_t primask = irq_save();
    bool waiting = key_scanner_pending(&scanner);
#if BOARD_INPUT_HAS_WHEEL
    waiting = waiting || wheel.count != 0;
#endif
    irq_restore(primask);
    return waiting;
}

bool board_input_pending(void)
{
    return hal_input_waiting() || headset.remote.count != 0;
}

bool hal_input_next_headset_command(HalHeadsetCommand *command)
{
    uint32_t primask = irq_save();
    bool found = headset_remote_next(&headset.remote, command);
    irq_restore(primask);
    return found;
}

void hal_input_set_headset_hold_volume(bool repeat_volume)
{
    uint32_t primask = irq_save();
    headset_remote_set_hold_volume(&headset.remote, repeat_volume);
    irq_restore(primask);
}

CORE_SEAM CORE_COLD void board_wait_for_power_hold(uint32_t hold_ms)
{
    uint32_t pressed_at_ms = hal_clock_milliseconds();
    for (;;) {
        board_display_service();
        app_animate_notice();
        uint32_t now_ms = hal_clock_milliseconds();
        if (!board_power_key_down()) {
            pressed_at_ms = now_ms;
        } else if (deadline_elapsed(now_ms, pressed_at_ms, hold_ms)) {
            return;
        }
    }
}

PROOF_SEAM bool board_input_take_key_press(void)
{
    HalInputEvent input;
    return hal_input_next_event(&input) == HAL_INPUT_KEY && input.key.pressed;
}

CORE_SEAM CORE_COLD void board_wait_for_key(void)
{
    while (hal_input_next_event(NULL) != HAL_INPUT_NONE) {
    }
    uint32_t since_ms = hal_clock_milliseconds();
    for (;;) {
        board_display_service();
        if (board_input_take_key_press() ||
            deadline_elapsed(hal_clock_milliseconds(), since_ms, UNANSWERED_NOTICE_MS)) {
            return;
        }
        if (!hal_input_waiting()) {
            board_profile_wait();
        }
    }
}

const HeadsetMonitor *board_input_watch_headset(void)
{
    watched_scans = WATCHED_SCANS;
    return &headset;
}
