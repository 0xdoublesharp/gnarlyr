#include "emmc.h"

#include <stddef.h>

#include "app/debug_loop.h"
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "device/block_read.h"
#include "device/card_write.h"
#include "device/mmc_clock.h"
#include "device/sd_card.h"
#include "dmac.h"
#include "hal/clock.h"
#include "mmc.h"
#include "registers.h"

#define GRF_EMMC_MUX_0 0x00u
#define GRF_EMMC_MUX_0_VALUE 0xFFFF5555u
#define GRF_EMMC_MUX_1 0x04u
#define GRF_EMMC_MUX_1_VALUE 0x003F0015u
#define GRF_EMMC_MUX_2 0x24u
#define GRF_EMMC_MUX_2_VALUE 0x00C00040u
#define OCR_ARGUMENT 0x40FF8000u
#define OCR_READY (1u << 31)
#define OCR_SECTOR_MODE (1u << 30)
#define RCA_ARGUMENT 0x00020000u
#define SWITCH_BUS_WIDTH_8 0x03B70200u
#define SWITCH_HIGH_SPEED 0x03B90100u

enum {
    GATE_EMMC_BUS = 0x19,
    GATE_EMMC_CARD_CLOCK = 0x6C,
    RESET_EMMC = 0x11,
    CMD_GO_IDLE = 0,
    CMD_SEND_OP_COND = 1,
    CMD_ALL_SEND_CID = 2,
    CMD_SET_RELATIVE_ADDRESS = 3,
    CMD_SWITCH = 6,
    CMD_SELECT = 7,
    CMD_SEND_EXT_CSD = 8,
    CMD_SEND_CSD = 9,
    CMD_SEND_STATUS = 13,
    CMD_SET_BLOCK_LENGTH = 16,
    CMD_READ_SINGLE_BLOCK = 17,
    OCR_TRIES = 8000,
    OCR_WAIT_MS = 1000,
    OCR_RETRY_MS = 1,
    START_TRIES = 3,
    START_ROUNDS = 3,
    STARTED_MAGIC = 0x454D4D43,
    SPENT_MASK = 0xFFFF,
    STEP_SHIFT = 16,
    MMC_STEP_SHIFT = 20,
    STATUS_TRIES = 1000,
    EXT_CSD_SECTOR_COUNT = 212,
    EXT_CSD_DEVICE_TYPE = 196,
    MUX_SETTLE_US = 10,
    IDLE_SETTLE_US = 100,
    BLOCK_LENGTH = 512,
    SD_NAND_MIN_SECTORS = (128 * 1024 * 1024) / BLOCK_LENGTH,
    SD_NAND_MAX_SECTORS = (1024 * 1024 * 1024) / BLOCK_LENGTH,
    SD_BYTE_ADDRESS_SHIFT = 9
};

static uint32_t emmc_fifo_depth;
const MmcHost EMMC_HOST = {EMMC_BASE, &emmc_fifo_depth};
static EmmcInfo emmc;
static bool started;
static uint32_t started_magic;
static uint8_t start_rounds;

static uint32_t card_rca(void)
{
#if EMMC_MAY_BE_SD
    return emmc.rca;
#else
    return RCA_ARGUMENT;
#endif
}

static bool command(uint8_t index, uint32_t argument, SdResponse response, uint32_t words[4])
{
    return mmc_command(&EMMC_HOST, (SdCommand){index, argument, response, false}, words);
}

static bool power_controller(void)
{
    cru_gate(GATE_EMMC_BUS, true);
    cru_gate(GATE_EMMC_CARD_CLOCK, true);
    cru_reset(RESET_EMMC, false);
    register_write(GRF_BASE + GRF_EMMC_MUX_0, GRF_EMMC_MUX_0_VALUE);
    register_write(GRF_BASE + GRF_EMMC_MUX_1, GRF_EMMC_MUX_1_VALUE);
    register_write(GRF_BASE + GRF_EMMC_MUX_2, GRF_EMMC_MUX_2_VALUE);
    board_delay_us(MUX_SETTLE_US);
    mmc_reset_controller(&EMMC_HOST);
    bool clocked = mmc_set_clock(&EMMC_HOST, SD_CLOCK_IDENTIFY);
    mmc_power_cycle(&EMMC_HOST);
    return clocked;
}

#if !BOARD_STORAGE_SD_NAND
static bool wait_for_ocr(uint32_t words[4])
{
    uint32_t since = hal_clock_milliseconds();
    for (int attempt = 0;
         attempt < OCR_TRIES && !deadline_elapsed(hal_clock_milliseconds(), since, OCR_WAIT_MS);
         attempt++) {
        if (command(CMD_SEND_OP_COND, OCR_ARGUMENT, SD_RESPONSE_SHORT_NO_CRC, words) &&
            (words[0] & OCR_READY) != 0) {
#if BOARD_STORAGE_DETECT
            emmc.address_shift = (words[0] & OCR_SECTOR_MODE) != 0 ? 0 : SD_BYTE_ADDRESS_SHIFT;
            return true;
#else
            return (words[0] & OCR_SECTOR_MODE) != 0;
#endif
        }
        uint32_t retry_since = hal_clock_milliseconds();
        while (!deadline_elapsed(hal_clock_milliseconds(), retry_since, OCR_RETRY_MS)) {
            board_audio_stream_service();
        }
    }
    return false;
}
#endif

static uint32_t cid_serial(const uint32_t cid[4])
{
    return (cid[1] & 0xFFFFu) << 16 | cid[0] >> 16;
}

static void go_idle(uint32_t words[4], bool initialize)
{
    mmc_command(&EMMC_HOST, (SdCommand){CMD_GO_IDLE, 0, SD_RESPONSE_NONE, initialize}, words);
}

#if !BOARD_STORAGE_SD_NAND
static bool identify(uint32_t words[4])
{
    mmc_wait_not_busy(&EMMC_HOST);
    go_idle(words, true);
    board_delay_us(IDLE_SETTLE_US);
    if (!wait_for_ocr(words) || !command(CMD_ALL_SEND_CID, 0, SD_RESPONSE_LONG, words)) {
        return false;
    }
    emmc.serial = cid_serial(words);
    if (!command(CMD_SET_RELATIVE_ADDRESS, RCA_ARGUMENT, SD_RESPONSE_SHORT, words) ||
        !command(CMD_SEND_CSD, RCA_ARGUMENT, SD_RESPONSE_LONG, words)) {
        return false;
    }
#if BOARD_STORAGE_DETECT
    emmc.rca = RCA_ARGUMENT;
    emmc.sd = false;
    emmc.sector_count = sd_csd_sectors(words);
#endif
    return true;
}
#endif

static bool wait_for_transfer_state(void)
{
    uint32_t words[4] = {0, 0, 0, 0};
    for (int attempt = 0; attempt < STATUS_TRIES; attempt++) {
        if (!command(CMD_SEND_STATUS, card_rca(), SD_RESPONSE_SHORT, words) ||
            !mmc_card_status_ok(words[0])) {
            return false;
        }
        if (mmc_in_transfer_state(words[0])) {
            return true;
        }
    }
    return false;
}

#if !BOARD_STORAGE_SD_NAND
static bool read_sector_count(void)
{
    if (!mmc_read_block(&EMMC_HOST, CMD_SEND_EXT_CSD, 0, board_scratch)) {
        return false;
    }
#if BOARD_STORAGE_DETECT
    if (emmc.address_shift != 0) {
        return emmc.sector_count != 0;
    }
#endif
    emmc.sector_count = board_scratch[EXT_CSD_SECTOR_COUNT / 4];
    return emmc.sector_count != 0;
}

__attribute__((noinline)) static bool switch_card(uint32_t argument, uint32_t words[4])
{
    return command(CMD_SWITCH, argument, SD_RESPONSE_SHORT_BUSY, words) &&
           mmc_card_status_ok(words[0]) && wait_for_transfer_state();
}

static bool select_and_widen(uint32_t words[4], bool try_high_speed)
{
    if (!mmc_set_clock(&EMMC_HOST, SD_CLOCK_TRANSFER) ||
        !command(CMD_SELECT, RCA_ARGUMENT, SD_RESPONSE_SHORT_BUSY, words) ||
        !command(CMD_SET_BLOCK_LENGTH, BLOCK_LENGTH, SD_RESPONSE_SHORT, words) ||
        !read_sector_count()) {
        return false;
    }
    uint8_t limit = mmc_emmc_limit_mhz(((const uint8_t *)board_scratch)[EXT_CSD_DEVICE_TYPE]);
    if (!switch_card(SWITCH_BUS_WIDTH_8, words)) {
        return false;
    }
    mmc_set_bus_width(&EMMC_HOST, 8);
    return !try_high_speed || limit == 0 || !switch_card(SWITCH_HIGH_SPEED, words) ||
           mmc_clock_accept(&EMMC_HOST, limit);
}
#endif

#if EMMC_MAY_BE_SD
static bool nand_command(void *context, SdCommand request, uint32_t words[4])
{
    (void)context;
    bool ok = mmc_command(&EMMC_HOST, request, words);
    if (ok && request.index == CMD_ALL_SEND_CID) {
        emmc.serial = cid_serial(words);
    }
    return ok;
}

static bool nand_set_clock(void *context, SdClock clock)
{
    (void)context;
    return mmc_set_clock(&EMMC_HOST, clock);
}

static void nand_set_bus_width(void *context, uint8_t width)
{
    (void)context;
    mmc_set_bus_width(&EMMC_HOST, width);
}

static void nand_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, milliseconds)) {
        board_audio_stream_service();
    }
}

static bool nand_present(void *context)
{
    (void)context;
    return true;
}

static void nand_stop(void *context)
{
    (void)context;
}

static bool start_sd_nand(void)
{
    static const SdHost host = {
        nand_command, nand_set_clock, nand_set_bus_width, nand_delay, nand_present, nand_stop, NULL,
        NULL};
    SdCard card;
    if (!sd_card_init(&card, &host) || card.sector_count < SD_NAND_MIN_SECTORS ||
        card.sector_count >= SD_NAND_MAX_SECTORS) {
        return false;
    }
    emmc.sector_count = card.sector_count;
    emmc.rca = sd_card_rca_argument(&card);
    emmc.address_shift = card.high_capacity ? 0 : SD_BYTE_ADDRESS_SHIFT;
    emmc.sd = true;
    return true;
}
#endif

static bool read_single_block(void *context, uint32_t lba, uint32_t *words)
{
    (void)context;
    return mmc_read_block(&EMMC_HOST, CMD_READ_SINGLE_BLOCK, emmc_address(&emmc, lba), words);
}

static bool read_multiple_blocks(void *context, uint32_t lba, uint32_t count, uint32_t *words)
{
    (void)context;
    return mmc_read_blocks(&EMMC_HOST, emmc_address(&emmc, lba), count, card_rca(), words);
}

bool emmc_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    BlockReader reader = {read_single_block, read_multiple_blocks, context, emmc.sector_count};
    return started && block_read(&reader, lba, count, buffer);
}

static bool write_data(void *context, uint8_t command, uint32_t address, uint32_t count,
                       const uint32_t *words)
{
    (void)context;
    return mmc_write_blocks(&EMMC_HOST, command, address, count, words);
}

static bool stop_writing(void *context)
{
    (void)context;
    return mmc_stop(&EMMC_HOST, card_rca());
}

static bool wait_until_ready(void *context)
{
    (void)context;
    if (wait_for_transfer_state()) {
        return true;
    }
    mmc_note_failure(&EMMC_HOST, MMC_STEP_TRANSFER_STATE);
    return false;
}

static const CardWriter WRITER = {write_data, stop_writing, wait_until_ready, NULL};

bool emmc_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)context;
    if (!started || !emmc_layout_allows_write(&emmc.layout, lba, count)) {
        return false;
    }
    return card_write(&WRITER, emmc_address(&emmc, lba), count, buffer);
}

BlockDevice emmc_device(void)
{
    return (BlockDevice){emmc_read, NULL, NULL};
}

bool emmc_volume_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    return emmc_layout_in_volume(&emmc.layout, lba, count) &&
           emmc_read(context, emmc.layout.volume_start + lba, count, buffer);
}

bool emmc_volume_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    return emmc_layout_in_volume(&emmc.layout, lba, count) &&
           emmc_write(context, emmc.layout.volume_start + lba, count, buffer);
}

#if !BOARD_STORAGE_SD_NAND
static bool start_detected_sd(void)
{
#if BOARD_STORAGE_DETECT
    return start_sd_nand();
#else
    return false;
#endif
}
#endif

static uint32_t start_once(bool try_high_speed)
{
#if BOARD_STORAGE_SD_NAND
    (void)try_high_speed;
    if (!power_controller() || !start_sd_nand()) {
        return 1;
    }
#else
    if (!power_controller()) {
        return 1;
    }
    uint32_t words[4];
    if (!start_detected_sd()) {
        if (!identify(words)) {
            return 1;
        }
        if (!select_and_widen(words, try_high_speed)) {
            return 2;
        }
    }
#endif
    started = true;
    BlockDevice device = emmc_device();
    EmmcSlot2 placement = BOARD_EMMC_SLOT_2_HALF_AREA ? EMMC_SLOT_2_MINI : EMMC_SLOT_2_SEARCH;
    if (BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO) {
        placement = EMMC_SLOT_2_NEO;
    }
    started = emmc_layout_read_with(&emmc.layout, &device, emmc.sector_count,
                                    (EmmcLayoutRead){placement, board_scratch});
    return started ? 0u : 3u;
}

static void note(DebugScanPhase phase, uint32_t number)
{
    debug_loop_event(DEBUG_EVENT_SCAN,
                     (uint32_t)phase << DEBUG_SCAN_PHASE_SHIFT | (number & DEBUG_SCAN_NUMBER_MASK));
}

static void start_with_retries(void)
{
    uint32_t since = hal_clock_milliseconds();
    uint32_t step = 0;
    for (int attempt = 0; attempt < START_TRIES && !started; attempt++) {
        step = start_once(attempt == 0);
    }
    uint32_t spent = hal_clock_milliseconds() - since;
    spent = spent < SPENT_MASK ? spent : SPENT_MASK;
    started_magic = started ? STARTED_MAGIC : 0u;
    uint32_t why = step << STEP_SHIFT | (uint32_t)mmc_last_failure().step << MMC_STEP_SHIFT;
    note(started ? DEBUG_SCAN_EMMC_OK : DEBUG_SCAN_EMMC_FAILED, started ? spent : spent | why);
}

CORE_COLD bool emmc_start(EmmcInfo *info)
{
    if (!started && started_magic == STARTED_MAGIC) {
        note(DEBUG_SCAN_EMMC_FLAG_LOST, board_core1_program() << 8 | (dmac_running() ? 1u : 0u));
    }
    if (!started && start_rounds < START_ROUNDS) {
        start_rounds++;
        start_with_retries();
    }
    *info = emmc;
    return started;
}

bool emmc_ready(void)
{
    return started;
}

void emmc_reset_controller(void)
{
    cru_reset(RESET_EMMC, true);
    mmc_clock_init(&EMMC_HOST);
    board_delay_us(MUX_SETTLE_US);
    cru_reset(RESET_EMMC, false);
}

CORE_SEAM CORE_COLD void emmc_quiesce(void)
{
    if (mmc_set_clock(&EMMC_HOST, SD_CLOCK_TRANSFER)) {
        uint32_t words[4];
        go_idle(words, false);
    }
}

bool emmc_volume_start(BlockDevice *device)
{
    EmmcInfo info;
    *device = (BlockDevice){emmc_volume_read, NULL, emmc_volume_write};
    return emmc_start(&info);
}
