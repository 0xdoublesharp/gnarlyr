#include "sd.h"

#include <stddef.h>

#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "device/card_presence.h"
#include "device/card_write.h"
#include "device/mmc_clock.h"
#include "device/sd_card.h"
#include "gpio.h"
#include "hal/clock.h"
#include "mmc.h"
#include "registers.h"

#define GRF_SD_MUX_LOW 0x20u
#define GRF_SD_MUX_LOW_VALUE 0xFC005400u
#define GRF_SD_MUX_HIGH 0x24u
#define GRF_SD_MUX_HIGH_VALUE 0x003F0015u
#define GRF_DETECT_MUX 0x04u
#define GRF_DETECT_MUX_VALUE 0x00C00000u
#define GRF_DETECT_PULL 0x14u
#define GRF_DETECT_PULL_VALUE 0x00080008u
#define STATUS_READY_FOR_DATA (1u << 8)
#define STATUS_STATE_SHIFT 9
#define STATUS_STATE_MASK 0xFu
#define STATE_TRANSFER 4u

enum {
    GATE_SD_BUS = 0x18,
    GATE_SD_CARD_CLOCK = 0x6B,
    RESET_SD = 0x12,
    CMD_SEND_STATUS = 13,
    STATUS_TRIES = 1000,
    TRANSFER_READY_TIMEOUT_MS = 1000,
    POWER_SETTLE_MS = 1,
    CARD_OFF_MS = 20,
    POWER_UP_MS = 20,
    CMD_GO_IDLE = 0,
    RESET_PULSE_US = 10,
    DETECT_SETTLE_MS = 1,
    RECOVER_COOLDOWN_MS = 5000
};

static const GpioPin CARD_DETECT = {0, 11};
static uint32_t sd_fifo_depth;
const MmcHost SD_MMC_HOST = {SD_BASE, &sd_fifo_depth};

typedef struct SdRecovery {
    uint32_t at_ms;
    bool cooled;
} SdRecovery;

static SdCard card;
static bool ready;
static CardStart attempts;
static CardStartLog start_log;
static bool controller_on;
static bool detect_started;
static CardPresence presence;
static uint32_t generation;
static SdRecovery recovery;

static void log_failure(uint8_t index)
{
    uint32_t interrupts = mmc_interrupts(&SD_MMC_HOST);
    start_log.failures++;
    start_log.failed_command = index;
    start_log.failed_interrupts = interrupts;
    start_log.timeouts += (interrupts & MMC_INT_RESPONSE_TIMEOUT) != 0 ? 1u : 0u;
}

static bool host_command(void *context, SdCommand command, uint32_t response[4])
{
    (void)context;
    bool done = mmc_command(&SD_MMC_HOST, command, response);
    start_log.last_command = command.index;
    start_log.last_response = done ? response[0] : 0;
    if (!done) {
        log_failure(command.index);
    }
    return done;
}

static bool host_set_clock(void *context, SdClock clock)
{
    (void)context;
    return mmc_set_clock(&SD_MMC_HOST, clock);
}

static void host_set_bus_width(void *context, uint8_t bits)
{
    (void)context;
    mmc_set_bus_width(&SD_MMC_HOST, bits);
}

static void sd_delay_ms(uint32_t milliseconds)
{
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, milliseconds)) {
        board_audio_stream_service();
    }
}

static void host_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    sd_delay_ms(milliseconds);
}

static bool host_card_present(void *context)
{
    (void)context;
    return !gpio_read(CARD_DETECT);
}

static void host_stop(void *context)
{
    (void)context;
    cru_gate(GATE_SD_CARD_CLOCK, true);
    if (mmc_stop_clock(&SD_MMC_HOST)) {
        cru_gate(GATE_SD_CARD_CLOCK, false);
        cru_gate(GATE_SD_BUS, false);
    }
}

static bool host_switch_status(void *context, uint32_t argument, uint32_t status[16])
{
    (void)context;
    return mmc_read_sd_switch(&SD_MMC_HOST, argument, status);
}

static const SdHost HOST = {host_command, host_set_clock,    host_set_bus_width,
                            host_delay,   host_card_present, host_stop,
                            NULL,         host_switch_status};

CORE_COLD static void start_card_detect(void)
{
    if (detect_started) {
        return;
    }
    detect_started = true;
    register_write(GRF_BASE + GRF_DETECT_MUX, GRF_DETECT_MUX_VALUE);
    gpio_input(CARD_DETECT);
    register_write(GRF_BASE + GRF_DETECT_PULL, GRF_DETECT_PULL_VALUE);
    sd_delay_ms(DETECT_SETTLE_MS);
    presence.candidate = host_card_present(NULL);
    presence.since_ms = hal_clock_milliseconds();
    sd_delay_ms(CARD_PRESENCE_STEADY_MS);
}

void sd_reset_controller(void)
{
    cru_reset(RESET_SD, true);
    mmc_clock_init(&SD_MMC_HOST);
    board_delay_us(RESET_PULSE_US);
    cru_reset(RESET_SD, false);
}

CORE_COLD static void clock_controller(void)
{
    cru_gate(GATE_SD_BUS, true);
    cru_gate(GATE_SD_CARD_CLOCK, true);
    cru_reset(RESET_SD, false);
    register_write(GRF_BASE + GRF_SD_MUX_LOW, GRF_SD_MUX_LOW_VALUE);
    register_write(GRF_BASE + GRF_SD_MUX_HIGH, GRF_SD_MUX_HIGH_VALUE);
    sd_delay_ms(POWER_SETTLE_MS);
    controller_on = true;
}

static void power_card_off(void)
{
    mmc_stop_clock(&SD_MMC_HOST);
    mmc_set_power(&SD_MMC_HOST, false);
}

static bool power_up_card(void)
{
    clock_controller();
    start_log.powered_before = mmc_powered(&SD_MMC_HOST);
    power_card_off();
    sd_delay_ms(CARD_OFF_MS);
    mmc_reset_controller(&SD_MMC_HOST);
    sd_delay_ms(POWER_UP_MS);
    bool clocked = mmc_set_clock(&SD_MMC_HOST, SD_CLOCK_IDENTIFY);
    sd_delay_ms(POWER_SETTLE_MS);
    return clocked;
}

CORE_SEAM CORE_COLD void sd_quiesce(void)
{
    if (!controller_on) {
        return;
    }
    clock_controller();
    if (ready && mmc_set_clock(&SD_MMC_HOST, SD_CLOCK_TRANSFER)) {
        uint32_t none[4] = {0, 0, 0, 0};
        mmc_command(&SD_MMC_HOST, (SdCommand){CMD_GO_IDLE, 0, SD_RESPONSE_NONE, false}, none);
    }
    power_card_off();
    ready = false;
}

static bool bounds_ok(uint32_t lba, uint32_t count)
{
    return count != 0 && lba < card.sector_count && count <= card.sector_count - lba;
}

static bool read_blocks(uint32_t lba, uint32_t count, void *buffer)
{
    if (!sd_present() || presence.ejected || !ready || !bounds_ok(lba, count)) {
        return false;
    }
    return mmc_read_blocks(&SD_MMC_HOST, sd_card_address(&card, lba), count,
                           sd_card_rca_argument(&card), buffer);
}

bool sd_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    (void)context;
    return read_blocks(lba, count, buffer);
}

CORE_COLD static bool start_card(bool allow_high_speed);

CORE_COLD static bool recover_read(uint32_t lba, uint32_t count, void *buffer)
{
    if (recovery.cooled &&
        !deadline_elapsed(hal_clock_milliseconds(), recovery.at_ms, RECOVER_COOLDOWN_MS)) {
        return false;
    }
    ready = start_card(false);
    if (ready && read_blocks(lba, count, buffer)) {
        recovery.cooled = false;
        return true;
    }
    ready = false;
    recovery = (SdRecovery){.at_ms = hal_clock_milliseconds(), .cooled = true};
    return false;
}

CORE_COLD __attribute__((noinline)) static bool retry_read(uint32_t lba, uint32_t count,
                                                           void *buffer)
{
    if (!sd_present() || presence.ejected || !bounds_ok(lba, count)) {
        return false;
    }
    if (ready) {
        bool clocked = mmc_set_clock(&SD_MMC_HOST, SD_CLOCK_TRANSFER);
        if (clocked && read_blocks(lba, count, buffer)) {
            return true;
        }
        if (!sd_present() || (clocked && (mmc_last_interrupts() & MMC_INT_DATA_CRC) != 0)) {
            return false;
        }
    }
    return recover_read(lba, count, buffer);
}

static bool read_with_retry(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    (void)context;
    return read_blocks(lba, count, buffer) || retry_read(lba, count, buffer);
}

CORE_COLD static bool start_card(bool allow_high_speed)
{
    start_card_detect();
    start_log.detected = host_card_present(NULL);
    if (!start_log.detected) {
        return false;
    }
    if (!power_up_card()) {
        host_stop(NULL);
        return false;
    }
    uint32_t started_ms = hal_clock_milliseconds();
    start_log.attempts++;
    start_log.ready = sd_card_init(&card, &HOST);
    if (start_log.ready && allow_high_speed && card.high_speed &&
        !mmc_clock_accept(&SD_MMC_HOST, MMC_SD_HIGH_SPEED_MHZ)) {
        host_stop(NULL);
        start_log.ready = false;
    }
    start_log.init_ms = hal_clock_milliseconds() - started_ms;
    return start_log.ready;
}

CORE_COLD bool sd_start(BlockDevice *device)
{
    *device = (BlockDevice){read_with_retry, NULL, sd_write};
    sd_present();
    if (!presence.present || presence.ejected) {
        return false;
    }
    if (!ready && card_start_due(&attempts, hal_clock_milliseconds())) {
        ready = start_card(true);
        if (ready) {
            recovery.cooled = false;
        }
    }
    return ready;
}

static bool wait_for_transfer_state(void)
{
    uint32_t words[4] = {0, 0, 0, 0};
    SdCommand status = {CMD_SEND_STATUS, sd_card_rca_argument(&card), SD_RESPONSE_SHORT, false};
    uint32_t started_ms = hal_clock_milliseconds();
    for (int attempt = 0; attempt < STATUS_TRIES; attempt++) {
        if (!sd_present() ||
            deadline_elapsed(hal_clock_milliseconds(), started_ms, TRANSFER_READY_TIMEOUT_MS)) {
            return false;
        }
        if (mmc_command(&SD_MMC_HOST, status, words) && (words[0] & STATUS_READY_FOR_DATA) != 0 &&
            ((words[0] >> STATUS_STATE_SHIFT) & STATUS_STATE_MASK) == STATE_TRANSFER) {
            return true;
        }
    }
    return false;
}

static bool write_data(void *context, uint8_t command, uint32_t address, uint32_t count,
                       const uint32_t *words)
{
    (void)context;
    return mmc_write_blocks(&SD_MMC_HOST, command, address, count, words);
}

static bool stop_writing(void *context)
{
    (void)context;
    return sd_present() && mmc_stop(&SD_MMC_HOST, sd_card_rca_argument(&card));
}

static bool wait_until_ready(void *context)
{
    (void)context;
    if (wait_for_transfer_state()) {
        return true;
    }
    mmc_note_failure(&SD_MMC_HOST, MMC_STEP_TRANSFER_STATE);
    return false;
}

static const CardWriter WRITER = {write_data, stop_writing, wait_until_ready, NULL};

bool sd_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)context;
    if (!sd_present() || presence.ejected || !ready || lba >= card.sector_count ||
        count > card.sector_count - lba) {
        return false;
    }
    return card_write(&WRITER, sd_card_address(&card, lba), count, buffer);
}

uint32_t sd_sector_count(void)
{
    return ready ? card.sector_count : 0;
}

bool sd_present(void)
{
    start_card_detect();
    bool raw = host_card_present(NULL);
    bool before = presence.present;
    bool present = card_presence_update(&presence, raw, hal_clock_milliseconds());
    if (present != before) {
        generation++;
        ready = false;
        recovery.cooled = false;
        attempts = (CardStart){0};
        if (!present) {
            presence.ejected = false;
        }
    }
    return present && raw;
}

bool sd_ejected(void)
{
    return presence.ejected;
}

CORE_COLD void sd_eject(bool eject)
{
    presence.ejected = eject;
    sd_forget();
    generation++;
}

uint32_t sd_generation(void)
{
    return generation;
}

CORE_COLD void sd_forget(void)
{
    ready = false;
    recovery.cooled = false;
    attempts = (CardStart){0};
}

const SdCard *sd_card_info(void)
{
    return &card;
}

bool sd_card_ready(void)
{
    return ready;
}

CORE_COLD CardStartLog sd_start_log(void)
{
    CardStartLog log = start_log;
    log.raw_now = detect_started && host_card_present(NULL);
    log.present_now = presence.present;
    log.ejected_now = presence.ejected;
    return log;
}
