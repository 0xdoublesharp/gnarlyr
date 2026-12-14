#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "core/seam.h"
#include "cru.h"
#include "dac.h"
#include "device/audio_math.h"
#include "device/dac_sequence.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "registers.h"

#define I2C0_BASE 0x40040000u
#define I2S1_BASE 0x40030000u
#define ACODEC_BASE 0x40090000u

#define I2C_CON (I2C0_BASE + 0x00u)
#define I2C_CLKDIV (I2C0_BASE + 0x04u)
#define I2C_MRXADDR (I2C0_BASE + 0x08u)
#define I2C_MRXRADDR (I2C0_BASE + 0x0Cu)
#define I2C_MTXCNT (I2C0_BASE + 0x10u)
#define I2C_MRXCNT (I2C0_BASE + 0x14u)
#define I2C_IEN (I2C0_BASE + 0x18u)
#define I2C_IPD (I2C0_BASE + 0x1Cu)
#define I2C_TXDATA (I2C0_BASE + 0x100u)
#define I2C_RXDATA (I2C0_BASE + 0x200u)

#define I2S_TXCR (I2S1_BASE + 0x00u)
#define I2S_RXCR (I2S1_BASE + 0x04u)
#define I2S_CKR (I2S1_BASE + 0x08u)
#define I2S_FIFOLR (I2S1_BASE + 0x0Cu)
#define I2S_DMACR (I2S1_BASE + 0x10u)
#define I2S_INTCR (I2S1_BASE + 0x14u)
#define I2S_INTSR (I2S1_BASE + 0x18u)
#define I2S_XFER (I2S1_BASE + 0x1Cu)
#define I2S_CLR (I2S1_BASE + 0x20u)
#define I2S_TXDR (I2S1_BASE + 0x24u)

#define ACODEC_MUX_CONTROL (ACODEC_BASE + 0x200u)
#define ACODEC_M4 (ACODEC_BASE + 0x204u)
#define ACODEC_M5 (ACODEC_BASE + 0x208u)
#define ACODEC_M6 (ACODEC_BASE + 0x20Cu)
#define ACODEC_M7 (ACODEC_BASE + 0x210u)
#define ACODEC_MUX_ENABLE (ACODEC_BASE + 0x214u)

#define GRF_PIN_GROUPS (GRF_BASE + 0xBCu)
#define GRF_I2C0_GROUP_A 0x00030000u
#define GRF_I2S1_GROUP_A 0x20000000u
#define CRU_ACODEC_SELECT 0x00200020u
#define CRU_I2S_SOURCE 0x80008000u
#define CRU_I2S_DIVIDER 0x007F0004u
#define CRU_I2S_OUTPUT 0x03000000u
#define CRU_I2S_CLOCK 0x10000000u
#define I2S_FORMAT_16_BIT_STEREO 0x000Fu
#define I2S_FORMAT_32_BIT_WORDS 0x401Fu
#define I2S_INTERRUPTS 0x01F00102u
#define I2S_INTERRUPTS_FOR_DMA 0x01F00102u
#define I2S_UNDERRUN 0x00000002u
#define I2S_CLEAR_UNDERRUN 0x00000004u
#define I2S_DMA_TX 0x00000110u
#define I2C_MRXADDR_VALID 0x01000000u

enum {
    GATE_GPIO1 = 0x95,
    RESET_I2C0 = 0x1A,
    RESET_I2S1 = 0x04,
    I2C_ENABLE = 0x01,
    I2C_MODE_RECEIVE = 0x02,
    I2C_START = 0x08,
    I2C_STOP = 0x10,
    I2C_NAK_LAST = 0x20,
    I2C_ALL_PENDING = 0x7F,
    I2C_TX_DONE = 0x04,
    I2C_RX_DONE = 0x08,
    I2C_START_DONE = 0x10,
    I2C_STOP_DONE = 0x20,
    I2C_NAK = 0x40,
    I2C_TIMEOUT_MS = 10,
    FIFO_TIMEOUT_MS = 10,
    I2C_BUS_KHZ = 300,
    I2C_AUTO_INCREMENT = 0x01,
    FRAME_CAPACITY = 8,
    FIFO_LEVEL_MASK = 0x3F,
    FIFO_FULL_LEVEL = 0x1E,
    TONE_RATE_HZ = 44100,
    TONE_MCLK_HZ = 11288960,
    TONE_PERIOD_SAMPLES = 100,
    TONE_AMPLITUDE = 9000,
    DURATION_CHECK_SAMPLES = 64,
    TONE_SEGMENT_MS = 2000,
    TONE_GAP_MS = 400,
    I2S_RESET_MS = 1,
    I2S_CLEAR_MS = 2,
    I2S_STOP_SETTLE_US = 200,
    FIFO_PRIME_POLLS = 64,
    WORDS_PER_FRAME = 2,
    ACODEC_SETTLE_MS = 5,
    FADE_STEP_US = 2000,
    MUTE_SETTLE_US = 3000,
    TRANSFER_SETTLE_US = 10000,
    UNMUTE_SETTLE_US = 1000,
    ANALOG_SETTLE_US = 6000,
    FADE_IN_FLOOR = 80,
    VOLUME_RETRY_MS = 250,
    SOC_AUDIO_STOP_GATES = 6
};

typedef enum I2cStage {
    I2C_STAGE_NONE,
    I2C_STAGE_START,
    I2C_STAGE_SEND,
    I2C_STAGE_NAK,
    I2C_STAGE_STOP,
    I2C_STAGE_RECEIVE
} I2cStage;

static const uint8_t SOC_AUDIO_GATES[] = {0x10, 0x11, 0x12, 0x13, 0x82, 0x83, 0x0E, 0x96};
static const GpioPin I2C_PINS[] = {{2, 10}, {2, 11}};
static const GpioPin I2S_PINS[] = {{1, 0}, {1, 1}, {1, 2}, {1, 3}};
static const DacPin DAC_PIN_LIST[] = {DAC_PIN_MUTE, DAC_PIN_ENABLE_A, DAC_PIN_ENABLE_B,
                                      DAC_PIN_RESET, DAC_PIN_AMP};

static HalToneDetail detail;
static DacIdentity identity[DAC_IDENTITY_CHIPS];
static uint8_t volume_value;
static bool volume_known;
static DacAnalog analog;
static bool dac_up;
static DacAnalog chip_analog;
static bool muted;
static bool guarded;
static bool output_blocked;
static bool transfer_settling;
static bool wideband_rate;
static bool wideband;
static DacEqResult eq_result;
DacDiagnostics board_dac_diagnostics;
static DacStereoLevel chip_volume;
static uint8_t balance_left;
static uint8_t balance_right;
static uint32_t retried_ms;
static void (*fade_service)(void);
static uint32_t acodec_row;
static bool acodec_running;

CORE_COLD static void note_failure(I2cStage stage)
{
    if (detail.stage == 0) {
        detail =
            (HalToneDetail){.stage = (uint8_t)stage, .pending = (uint8_t)register_read(I2C_IPD)};
    }
}

CORE_COLD static bool wait_pending(uint32_t bits, I2cStage stage)
{
    uint32_t start = hal_clock_milliseconds();
    while ((register_read(I2C_IPD) & bits) == 0) {
        board_audio_stream_service();
        if (hal_clock_milliseconds() - start >= I2C_TIMEOUT_MS) {
            note_failure(stage);
            return false;
        }
    }
    return true;
}

CORE_COLD HalToneDetail hal_audio_tone_detail(void)
{
    return detail;
}

CORE_COLD DacIdentity hal_audio_dac_identity(int chip)
{
    return identity[chip != 0];
}

CORE_COLD static bool i2c_start(uint32_t mode)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | mode | I2C_START);
    if (!wait_pending(I2C_START_DONE, I2C_STAGE_START)) {
        return false;
    }
    register_write(I2C_IPD, I2C_START_DONE);
    register_write(I2C_CON, I2C_ENABLE | mode);
    return true;
}

CORE_COLD static bool i2c_stop(void)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | I2C_STOP);
    bool stopped = wait_pending(I2C_STOP_DONE, I2C_STAGE_STOP);
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, 0);
    return stopped;
}

CORE_COLD static bool i2c_send(const uint8_t *bytes, uint32_t count)
{
    if (!i2c_start(0)) {
        i2c_stop();
        return false;
    }
    for (uint32_t word = 0; word * 4 < count; word++) {
        uint32_t value = 0;
        for (uint32_t byte = 0; byte < 4 && word * 4 + byte < count; byte++) {
            value |= (uint32_t)bytes[word * 4 + byte] << (8 * byte);
        }
        register_write(I2C_TXDATA + 4 * word, value);
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_MTXCNT, count);
    bool sent = wait_pending(I2C_TX_DONE | I2C_NAK, I2C_STAGE_SEND);
    if (sent && (register_read(I2C_IPD) & I2C_NAK) != 0) {
        note_failure(I2C_STAGE_NAK);
        sent = false;
    }
    return i2c_stop() && sent;
}

__attribute__((noinline)) CORE_COLD static uint32_t frame_header(uint8_t *frame, uint8_t address,
                                                                 uint32_t map)
{
    frame[0] = address;
    frame[1] = (uint8_t)(map >> 16);
    frame[2] = (uint8_t)(map >> 8);
    frame[3] = (uint8_t)map;
    frame[4] = I2C_AUTO_INCREMENT;
    return 5;
}

CORE_COLD static bool dac_write(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    (void)context;
    uint8_t frame[FRAME_CAPACITY];
    uint32_t length = frame_header(frame, address, map);
    frame[length++] = value;
    return i2c_send(frame, length);
}

CORE_COLD bool dac_read(void *context, uint8_t address, uint32_t map, uint8_t *value)
{
    (void)context;
    uint8_t frame[FRAME_CAPACITY];
    if (!i2c_send(frame, frame_header(frame, address, map))) {
        return false;
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_IEN, 0);
    register_write(I2C_MRXADDR, I2C_MRXADDR_VALID + address + 1u);
    register_write(I2C_MRXRADDR, 0);
    if (!i2c_start(I2C_MODE_RECEIVE)) {
        i2c_stop();
        return false;
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, register_read(I2C_CON) | I2C_NAK_LAST);
    register_write(I2C_MRXCNT, 1);
    bool received = wait_pending(I2C_RX_DONE, I2C_STAGE_RECEIVE);
    *value = (uint8_t)register_read(I2C_RXDATA);
    bool ok = i2c_stop() && received;
    uint32_t chip = address == DAC_LEFT_ADDRESS ? 0 : 1;
    if (ok && map == 0x0F0000 && (*value & 0x80)) {
        board_dac_diagnostics.overflow |= (uint8_t)(1u << chip);
    }
    if (map == 0x020000) {
        board_dac_diagnostics.power[chip] = *value;
        board_dac_diagnostics.valid =
            (uint8_t)((board_dac_diagnostics.valid & ~(1u << chip)) | ((ok ? 1u : 0u) << chip));
    }
    return ok;
}

CORE_COLD static void dac_set_pin(void *context, DacPin pin, bool level)
{
    (void)context;
    if (pin == DAC_PIN_MUTE || pin == DAC_PIN_ENABLE_A) {
        level = board_bluetooth_pin(pin == DAC_PIN_MUTE, level);
    }
    if (pin == DAC_PIN_MUTE && guarded) {
        level = true;
    }
    PinRef ref = board_dac_pin(pin);
    if (ref.present) {
        gpio_output((GpioPin){ref.port, ref.pin}, level);
    }
}

static void dac_delay(void *context, uint32_t microseconds)
{
    (void)context;
    uint32_t start = hal_clock_microseconds();
    do {
        board_audio_stream_service();
    } while (hal_clock_microseconds() - start < microseconds);
}

static bool dop_mode;
static const DacBus BUS = {dac_write, dac_read, dac_set_pin, dac_delay, NULL, &dop_mode, &wideband};

CORE_COLD static void set_soc_clocks(bool on)
{
    uint32_t count = on ? sizeof SOC_AUDIO_GATES : SOC_AUDIO_STOP_GATES;
    for (uint32_t index = 0; index < count; index++) {
        cru_gate(SOC_AUDIO_GATES[index], on);
    }
}

CORE_COLD static void start_i2c(void)
{
    gpio_mux(I2C_PINS[0], GPIO_FUNCTION_ALTERNATE);
    gpio_mux(I2C_PINS[1], GPIO_FUNCTION_ALTERNATE);
    register_write(GRF_PIN_GROUPS, GRF_I2C0_GROUP_A);
    cru_reset(RESET_I2C0, true);
    dac_delay(NULL, 200);
    cru_reset(RESET_I2C0, false);
    register_write(I2C_CON, 0);
    register_write(I2C_CLKDIV, i2c_clock_divider(board_pclk_hz(), I2C_BUS_KHZ));
}

CORE_COLD static void set_bits(uint32_t address, uint32_t mask, uint32_t bits)
{
    register_write(address, (register_read(address) & ~mask) | bits);
}

CORE_COLD static uint32_t acodec_key(const uint8_t *row)
{
    return (uint32_t)row[0] | (uint32_t)row[1] << 8 | (uint32_t)row[2] << 16 |
           (uint32_t)row[3] << 24;
}

CORE_COLD static void start_acodec(const uint8_t *row)
{
    uint32_t key = acodec_key(row);
    if (acodec_running && acodec_row == key) {
        return;
    }
    cru_write(0x10, CRU_ACODEC_SELECT);
    set_bits(ACODEC_MUX_CONTROL, 1u << 2, 0);
    set_bits(ACODEC_MUX_ENABLE, 1u << 2, 1u << 2);
    set_bits(ACODEC_MUX_CONTROL, 3u << 3, 2u << 3);
    register_write(ACODEC_M4, row[0]);
    register_write(ACODEC_M5, row[1]);
    register_write(ACODEC_M6, row[2]);
    set_bits(ACODEC_M7, 0xFu << 4, (uint32_t)row[3] << 4);
    set_bits(ACODEC_MUX_ENABLE, 1u << 0, 0);
    set_bits(ACODEC_MUX_ENABLE, 1u << 2, 0);
    dac_delay(NULL, ACODEC_SETTLE_MS * 1000u);
    set_bits(ACODEC_MUX_CONTROL, 1u << 2, 1u << 2);
    acodec_row = key;
    acodec_running = true;
}

CORE_COLD static void stop_acodec(void)
{
    acodec_running = false;
    set_bits(ACODEC_MUX_CONTROL, 1u << 2, 0);
    set_bits(ACODEC_MUX_ENABLE, (1u << 2) | (1u << 0), (1u << 2) | (1u << 0));
}

__attribute__((noinline)) CORE_COLD static void clear_i2s_tx(uint32_t settle_us)
{
    register_write(I2S_CLR, 1);
    if (settle_us != 0) {
        dac_delay(NULL, settle_us);
    }
    uint32_t start = hal_clock_milliseconds();
    while (register_read(I2S_CLR) != 0 && hal_clock_milliseconds() - start < I2C_TIMEOUT_MS) {
        board_audio_stream_service();
    }
}

CORE_COLD static void start_i2s(uint32_t divider, uint32_t format, uint32_t interrupts,
                                bool transfer)
{
    cru_reset(RESET_I2S1, true);
    dac_delay(NULL, I2S_RESET_MS * 1000u);
    cru_reset(RESET_I2S1, false);
    for (uint32_t index = 0; index < sizeof I2S_PINS / sizeof I2S_PINS[0]; index++) {
        gpio_mux(I2S_PINS[index], GPIO_FUNCTION_ALTERNATE);
    }
    register_write(GRF_PIN_GROUPS, GRF_I2S1_GROUP_A);
    cru_write(0x20, CRU_I2S_SOURCE);
    cru_write(0x20, CRU_I2S_DIVIDER);
    cru_write(0x20, CRU_I2S_OUTPUT);
    cru_write(0x20, CRU_I2S_CLOCK);
    register_write(I2S_XFER, 0);
    clear_i2s_tx(I2S_CLEAR_MS * 1000u);
    register_write(I2S_TXCR, format);
    register_write(I2S_RXCR, format);
    register_write(I2S_CKR, i2s_clock_register(divider));
    register_write(I2S_INTCR, interrupts);
    if (transfer) {
        register_write(I2S_XFER, 1);
    }
}

CORE_COLD static void set_i2s_divider(uint32_t divider)
{
    register_write(I2S_XFER, 0);
    register_write(I2S_CKR, i2s_clock_register(divider));
    register_write(I2S_XFER, 1);
}

CORE_COLD static bool fifo_full(void)
{
    return (register_read(I2S_FIFOLR) & FIFO_LEVEL_MASK) >= FIFO_FULL_LEVEL;
}

CORE_COLD static bool feed(int16_t left, int16_t right)
{
    if (fifo_full()) {
        uint32_t start = hal_clock_milliseconds();
        while (fifo_full()) {
            if (hal_clock_milliseconds() - start >= FIFO_TIMEOUT_MS) {
                return false;
            }
        }
    }
    register_write(I2S_TXDR, (uint32_t)(uint16_t)left | (uint32_t)(uint16_t)right << 16);
    return true;
}

CORE_COLD static bool play_for(const int16_t *samples, int count, uint32_t duration_ms)
{
    uint32_t start = hal_clock_milliseconds();
    int index = 0;
    for (uint32_t fed = 0;; fed++) {
        if (fed % DURATION_CHECK_SAMPLES == 0 && hal_clock_milliseconds() - start >= duration_ms) {
            return true;
        }
        int16_t sample = samples != NULL ? samples[index] : 0;
        if (!feed(sample, sample)) {
            return false;
        }
        index = index + 1 < count ? index + 1 : 0;
    }
}

CORE_COLD static void stop_i2s(void)
{
    register_write(I2S_DMACR, 0);
    register_write(I2S_XFER, 0);
    cru_reset(RESET_I2S1, true);
    for (uint32_t index = 0; index < sizeof I2S_PINS / sizeof I2S_PINS[0]; index++) {
        gpio_mux(I2S_PINS[index], GPIO_FUNCTION_GPIO);
        gpio_input(I2S_PINS[index]);
    }
}

static HalToneResult result_of(DacResult result)
{
    return result == DAC_NOT_READY ? HAL_TONE_NOT_READY : HAL_TONE_SETUP_FAILED;
}

static uint8_t current_volume(void)
{
    return volume_known ? volume_value : DAC_VOLUME_MUTED;
}

CORE_COLD static bool play_tone_segments(void)
{
    static int16_t samples[TONE_PERIOD_SAMPLES];
    tone_fill(samples, TONE_PERIOD_SAMPLES, TONE_AMPLITUDE);
    dac_output_on(&BUS, current_volume());
    chip_volume.left = current_volume();
    chip_volume.right = current_volume();
    if (!play_for(samples, TONE_PERIOD_SAMPLES, TONE_SEGMENT_MS) ||
        !play_for(NULL, 1, TONE_GAP_MS)) {
        return false;
    }
    set_i2s_divider(i2s_divider_rounded(TONE_MCLK_HZ, TONE_RATE_HZ));
    return play_for(samples, TONE_PERIOD_SAMPLES, TONE_SEGMENT_MS) &&
           play_for(NULL, 1, TONE_GAP_MS);
}

CORE_COLD static void use_dac_pins_as_gpio(void)
{
    for (uint32_t index = 0; index < sizeof DAC_PIN_LIST / sizeof DAC_PIN_LIST[0]; index++) {
        PinRef ref = board_dac_pin(DAC_PIN_LIST[index]);
        if (ref.present) {
            gpio_mux((GpioPin){ref.port, ref.pin}, GPIO_FUNCTION_GPIO);
        }
    }
}

CORE_COLD static void identify_once(void)
{
    if (identity[0].source != DAC_IDENTITY_NOT_READ) {
        return;
    }
    HalToneDetail kept = detail;
    dac_read_identity(&BUS, identity);
    detail = kept;
}

__attribute__((noinline)) CORE_COLD static void stop_soc_audio(void)
{
    stop_i2s();
    stop_acodec();
    set_soc_clocks(false);
}

CORE_COLD static void reset_chip_volume(void)
{
    chip_volume = (DacStereoLevel){.left = DAC_VOLUME_MUTED, .right = DAC_VOLUME_MUTED};
}

CORE_COLD static HalToneResult start_audio_path(const AudioRate *rate, uint32_t divider,
                                                uint32_t format, uint32_t interrupts, bool transfer)
{
    uint32_t started = hal_clock_microseconds();
    detail = (HalToneDetail){.stage = I2C_STAGE_NONE, .pending = 0};
    cru_gate(GATE_GPIO1, true);
    use_dac_pins_as_gpio();
    dac_power_pins(&BUS);
    set_soc_clocks(true);
    start_i2c();
    identify_once();
    if (!dac_probe(&BUS)) {
        dac_output_off(&BUS, false);
        set_soc_clocks(false);
        return HAL_TONE_NO_DAC;
    }
    start_acodec(rate->acodec);
    start_i2s(divider, format, interrupts, transfer);
    DacResult configured = dac_configure(&BUS, rate->dac_byte, analog);
    if (configured != DAC_READY) {
        dac_output_off(&BUS, false);
        stop_soc_audio();
        return result_of(configured);
    }
    board_dac_diagnostics.start_us = hal_clock_microseconds() - started;
    dac_up = true;
    chip_analog = analog;
    muted = true;
    wideband = wideband_rate = rate->rate == 192000 && !dop_mode;
    eq_result = DAC_EQ_OFF;
    reset_chip_volume();
    return HAL_TONE_PLAYED;
}

CORE_COLD static void stop_audio_path(void)
{
    uint32_t started = hal_clock_microseconds();
    bool was_up = dac_up;
    dac_up = false;
    if (was_up) {
        register_write(I2S_XFER, 1);
    }
    dac_output_off(&BUS, eq_result != DAC_EQ_OFF);
    board_dac_diagnostics.stop_us = hal_clock_microseconds() - started;
    reset_chip_volume();
    stop_soc_audio();
}

CORE_COLD HalToneResult hal_audio_test_tone(void)
{
    hal_audio_dma_tone_stop();
    dop_mode = false;
    const AudioRate *rate = audio_clock_rate(TONE_RATE_HZ);
    HalToneResult result = start_audio_path(rate, i2s_divider_truncated(rate->mclk, rate->rate),
                                            I2S_FORMAT_16_BIT_STEREO, I2S_INTERRUPTS, true);
    if (result != HAL_TONE_PLAYED) {
        return result;
    }
    bool played = play_tone_segments();
    stop_audio_path();
    return played ? HAL_TONE_PLAYED : HAL_TONE_STALLED;
}

CORE_SEAM CORE_COLD HalToneResult dac_path_start(uint32_t sample_rate, bool dop)
{
    const AudioRate *rate = audio_clock_rate(sample_rate);
    if (rate == NULL) {
        return HAL_TONE_SETUP_FAILED;
    }
    dop_mode = dop;
    return start_audio_path(rate, i2s_divider_rounded(rate->mclk, rate->rate),
                            I2S_FORMAT_32_BIT_WORDS, I2S_INTERRUPTS_FOR_DMA, false);
}

CORE_SEAM CORE_COLD void dac_path_stop(void)
{
    stop_audio_path();
}

void dac_path_set_fade_service(void (*service)(void))
{
    fade_service = service;
}

__attribute__((noinline)) CORE_COLD static void wait_serving(uint32_t microseconds)
{
    uint32_t start = hal_clock_microseconds();
    do {
        if (fade_service != NULL) {
            fade_service();
        }
    } while (hal_clock_microseconds() - start < microseconds);
}

CORE_SEAM CORE_COLD void dac_path_output_on(void)
{
    dac_output_on(&BUS, DAC_VOLUME_MUTED);
    reset_chip_volume();
    muted = true;
}

static void serving_delay(void *context, uint32_t microseconds)
{
    (void)context;
    wait_serving(microseconds);
}

static const DacBus SERVING_BUS = {dac_write, dac_read,  dac_set_pin, serving_delay,
                                   NULL,      &dop_mode, &wideband};

CORE_COLD bool dac_path_set_equalizer(const DacEqProgram *program)
{
    if (!dac_up || !muted || dop_mode || (program == NULL && eq_result == DAC_EQ_OFF)) {
        return false;
    }
    eq_result = dac_sequence_equalizer(&SERVING_BUS, program, analog.filter, wideband_rate);
    if (eq_result == DAC_EQ_FAILED) {
        eq_result = dac_sequence_equalizer(&SERVING_BUS, NULL, analog.filter, wideband_rate);
    }
    wideband = wideband_rate && eq_result == DAC_EQ_OFF;
    return eq_result == DAC_EQ_ON;
}

CORE_COLD static __attribute__((noinline)) void fade_to(uint8_t target)
{
    DacStereoLevel next = {.left = dac_balance_volume(target, balance_left),
                           .right = dac_balance_volume(target, balance_right)};
    if (!dac_fade_volume_lr(&SERVING_BUS, &chip_volume, next, FADE_STEP_US)) {
        retried_ms = hal_clock_milliseconds();
    }
}

CORE_COLD static bool apply_analog(DacAnalog next)
{
    bool applied = dac_apply_analog(&SERVING_BUS, chip_analog, next);
    chip_analog = applied ? next : (DacAnalog){.filter = DAC_ANALOG_UNKNOWN};
    return applied;
}

CORE_COLD void dac_path_set_muted(bool mute)
{
    muted = mute || eq_result == DAC_EQ_FAILED;
    output_blocked = false;
    if (mute) {
        transfer_settling = false;
        fade_to(DAC_VOLUME_MUTED);
        wait_serving(MUTE_SETTLE_US);
        dac_set_muted(&BUS, true, DAC_VOLUME_MUTED);
        return;
    }
    if (muted || guarded || (chip_analog.filter == DAC_ANALOG_UNKNOWN && !apply_analog(analog))) {
        return;
    }
    if (transfer_settling) {
        transfer_settling = false;
        wait_serving(TRANSFER_SETTLE_US);
    }
    uint8_t target = current_volume();
    uint8_t start = target < DAC_VOLUME_MUTED - FADE_IN_FLOOR ? (uint8_t)(target + FADE_IN_FLOOR)
                                                              : DAC_VOLUME_MUTED;
    chip_volume.left = dac_balance_volume(start, balance_left);
    chip_volume.right = dac_balance_volume(start, balance_right);
    if (chip_volume.left == chip_volume.right) {
        dac_set_muted(&BUS, false, chip_volume.left);
    } else {
        dac_set_pin(NULL, DAC_PIN_MUTE, true);
        bool written = false;
        for (int attempt = 0; attempt < 2 && !written; attempt++) {
            written = dac_set_volume_lr(&BUS, chip_volume.left, chip_volume.right);
        }
        if (!written) {
            chip_volume.stale = true;
            output_blocked = true;
            retried_ms = hal_clock_milliseconds();
            return;
        }
        dac_set_pin(NULL, DAC_PIN_MUTE, false);
    }
    wait_serving(UNMUTE_SETTLE_US);
    fade_to(target);
}

CORE_COLD void dac_path_stream_quiet(void)
{
    muted = true;
    reset_chip_volume();
    dac_set_muted(&BUS, true, DAC_VOLUME_MUTED);
}

CORE_COLD static void apply_live_volume(uint8_t value)
{
    if (dac_up && !muted && !guarded && chip_analog.filter != DAC_ANALOG_UNKNOWN) {
        if (output_blocked) {
            dac_path_set_muted(false);
        } else {
            fade_to(value);
        }
    }
}

void dac_path_service(void)
{
    if (chip_volume.stale && hal_clock_milliseconds() - retried_ms >= VOLUME_RETRY_MS) {
        apply_live_volume(current_volume());
    }
}

CORE_COLD void dac_path_set_volume(uint8_t value, uint8_t left, uint8_t right)
{
    balance_left = left;
    balance_right = right;
    volume_value = value;
    volume_known = true;
    apply_live_volume(value);
}

uint8_t dac_overflow_flags(void)
{
    return board_dac_diagnostics.overflow;
}

CORE_COLD static bool set_analog(DacAnalog next, void (*refresh_volume)(void))
{
    bool live = dac_up && (chip_analog.gain != next.gain || chip_analog.filter != next.filter);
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
    analog = next;
    if (refresh_volume != NULL) {
        refresh_volume();
    }
    if (live && !was_muted) {
        wait_serving(ANALOG_SETTLE_US);
        dac_path_set_muted(false);
    }
    return true;
}

HalAudioGain dac_path_gain(void)
{
    return (HalAudioGain)analog.gain;
}

CORE_COLD bool dac_path_set_gain(HalAudioGain gain, void (*refresh_volume)(void))
{
    return set_analog((DacAnalog){.gain = (uint8_t)gain, .filter = analog.filter}, refresh_volume);
}

CORE_COLD bool dac_path_set_filter(uint8_t filter)
{
    return filter < DAC_ANALOG_FILTERS &&
           set_analog((DacAnalog){.gain = analog.gain, .filter = filter}, NULL);
}

bool dac_path_is_up(void)
{
    return dac_up;
}

bool dac_path_is_muted(void)
{
    return muted;
}

bool dac_path_is_guarded(void)
{
    return guarded;
}

CORE_SEAM bool dac_path_take_underrun(void)
{
    if (!dac_up || (register_read(I2S_INTSR) & I2S_UNDERRUN) == 0) {
        return false;
    }
    register_write(I2S_INTCR, I2S_INTERRUPTS_FOR_DMA | I2S_CLEAR_UNDERRUN);
    return true;
}

CORE_SEAM CORE_COLD void dac_path_start_transfer(bool pad)
{
    if (pad) {
        register_write(I2S_TXDR, 0);
    }
    register_write(I2S_DMACR, I2S_DMA_TX);
    for (int poll = 0;
         poll < FIFO_PRIME_POLLS && (register_read(I2S_FIFOLR) & FIFO_LEVEL_MASK) < WORDS_PER_FRAME;
         poll++) {
    }
    register_write(I2S_XFER, 1);
    transfer_settling = true;
}

CORE_SEAM CORE_COLD void dac_path_stop_transfer(void)
{
    register_write(I2S_DMACR, 0);
    register_write(I2S_XFER, 0);
    dac_delay(NULL, I2S_STOP_SETTLE_US);
    clear_i2s_tx(0);
}

CORE_SEAM CORE_COLD void dac_path_guard(bool held)
{
    if (guarded == held) {
        return;
    }
    guarded = held;
    if (dac_up && held) {
        dac_set_muted(&BUS, true, DAC_VOLUME_MUTED);
        reset_chip_volume();
    } else if (dac_up && !muted) {
        dac_path_set_muted(false);
    }
}
