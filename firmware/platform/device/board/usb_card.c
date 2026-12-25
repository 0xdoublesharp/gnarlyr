#include "usb_card.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"
#include "device/card_write.h"
#include "device/emmc_layout.h"
#include "device/mmc_clock.h"
#include "device/sd_card.h"
#include "emmc.h"
#include "fifo_words.h"
#include "hal/clock.h"
#include "mmc.h"
#include "mmc_registers.h"
#include "registers.h"
#include "sd.h"

#define INT_WRITE_ERRORS 0xBB82u
#define INT_WRITE_FAILED 0xBA80u
#define EMMC_RCA_ARGUMENT 0x00020000u

enum {
    CMD_STOP_TRANSMISSION = 12,
    CMD_SEND_STATUS = 13,
    CMD_SET_BLOCK_COUNT = 23,
    CMD_APP = 55,
    BLOCK_BYTES = 512,
    COMMAND_TIMEOUT_MS = 100,
    DATA_TIMEOUT_MS = 500,
    BUSY_TIMEOUT_MS = 1000,
    READY_TIMEOUT_MS = 1000,
    IDLE_CLOCK_MASK = 63
};

typedef struct UsbCard {
    const MmcHost *host;
    uint32_t rca;
    uint32_t moved_ms;
    CardStream stream;
    uint8_t idle_polls;
    bool sd;
    bool stalled;
    bool fast;
    bool reading;
} UsbCard;

static UsbCard cards[USB_CARD_COUNT];
static UsbCardSpeed speed;
static const EmmcInfo *storage;

static uint32_t read_mmc(const UsbCard *card, uint32_t offset)
{
    return register_read(card->host->base + offset);
}

static void write_mmc(const UsbCard *card, uint32_t offset, uint32_t value)
{
    register_write(card->host->base + offset, value);
}

static bool settled(const UsbCard *card, uint32_t offset, uint32_t bits, uint32_t timeout_ms)
{
    uint32_t start = hal_clock_milliseconds();
    while ((read_mmc(card, offset) & bits) != 0) {
        if (hal_clock_milliseconds() - start > timeout_ms) {
            return false;
        }
    }
    return true;
}

static bool command(const UsbCard *card, uint8_t index, uint32_t argument)
{
    uint32_t response[4];
    SdCommand sent = {index, argument, SD_RESPONSE_SHORT, false};
    return mmc_command(card->host, sent, response) && mmc_card_status_ok(response[0]);
}

static bool app_commands(const UsbCard *card)
{
    return card->sd || emmc_is_sd(storage);
}

static bool pre_count(void *context, uint32_t count)
{
    const UsbCard *card = context;
    if (app_commands(card) && !command(card, CMD_APP, card->rca)) {
        return false;
    }
    return command(card, CMD_SET_BLOCK_COUNT, count);
}

static bool start_data(const UsbCard *card, uint32_t command, uint32_t argument, uint32_t bytes)
{
    if (!settled(card, MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS)) {
        return false;
    }
    if ((read_mmc(card, MMC_STATUS) & STATUS_FIFO_EMPTY) == 0) {
        write_mmc(card, MMC_CTRL, read_mmc(card, MMC_CTRL) | CTRL_FIFO_RESET);
        if (!settled(card, MMC_CTRL, CTRL_FIFO_RESET, COMMAND_TIMEOUT_MS)) {
            return false;
        }
    }
    write_mmc(card, MMC_BLKSIZ, bytes < BLOCK_BYTES ? bytes : BLOCK_BYTES);
    write_mmc(card, MMC_BYTCNT, bytes);
    write_mmc(card, MMC_RINTSTS, INT_ALL);
    write_mmc(card, MMC_CMDARG, argument);
    write_mmc(card, MMC_CMD, CMD_BASE | CMD_DATA_READ | command);
    return settled(card, MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS);
}

static bool begin(void *context, uint8_t index, uint32_t address, uint32_t count)
{
    UsbCard *card = context;
    card->stalled = false;
    card->idle_polls = 0;
    uint32_t direction = card->reading ? 0u : CMD_WRITE;
    return start_data(card, direction | index, address, BLOCK_BYTES * count);
}

static uint32_t move_words(const UsbCard *card, uint32_t *words, uint32_t count)
{
    uint32_t level =
        (read_mmc(card, MMC_STATUS) >> STATUS_FIFO_COUNT_SHIFT) & STATUS_FIFO_COUNT_MASK;
    uint32_t depth = *card->host->fifo_depth;
    uint32_t ready = card->reading ? level : (level < depth ? depth - level : 0);
    uint32_t moved = ready < count ? ready : count;
    uint32_t fifo = card->host->base + MMC_FIFO;
    if (card->reading) {
        fifo_words_read(words, fifo, moved);
    } else {
        fifo_words_write(fifo, words, moved);
    }
    return moved;
}

static bool feed(void *context, uint32_t *words, uint32_t count, uint32_t *accepted)
{
    UsbCard *card = context;
    if ((read_mmc(card, MMC_RINTSTS) & INT_WRITE_ERRORS) != 0) {
        return false;
    }
    uint32_t sent = move_words(card, words, count);
    *accepted = sent;
    if (sent > 0) {
        card->stalled = false;
        card->idle_polls = 0;
        return true;
    }
    if (!card->stalled) {
        card->stalled = true;
        card->moved_ms = hal_clock_milliseconds();
        card->idle_polls = 0;
        return true;
    }
    return (++card->idle_polls & IDLE_CLOCK_MASK) != 0 ||
           hal_clock_milliseconds() - card->moved_ms <= DATA_TIMEOUT_MS;
}

static bool end(void *context)
{
    const UsbCard *card = context;
    uint32_t start = hal_clock_milliseconds();
    while ((read_mmc(card, MMC_RINTSTS) & (INT_DATA_OVER | INT_WRITE_FAILED)) == 0) {
        if (hal_clock_milliseconds() - start > DATA_TIMEOUT_MS) {
            return false;
        }
    }
    bool clean = (read_mmc(card, MMC_RINTSTS) & INT_WRITE_FAILED) == 0;
    write_mmc(card, MMC_RINTSTS, INT_ALL);
    return clean;
}

static bool stop(void *context)
{
    const UsbCard *card = context;
    write_mmc(card, MMC_RINTSTS, INT_ALL);
    write_mmc(card, MMC_CMDARG, card->rca);
    write_mmc(card, MMC_CMD,
              CMD_BASE | CMD_STOP_ABORT | CMD_RESPONSE | CMD_CHECK_CRC | CMD_STOP_TRANSMISSION);
    uint32_t start = hal_clock_milliseconds();
    while ((read_mmc(card, MMC_RINTSTS) & INT_COMMAND_DONE) == 0) {
        if (hal_clock_milliseconds() - start > COMMAND_TIMEOUT_MS) {
            return false;
        }
    }
    uint32_t errors =
        INT_RESPONSE_ERROR | INT_RESPONSE_TIMEOUT | INT_RESPONSE_CRC | INT_HARDWARE_LOCKED;
    bool answered = (read_mmc(card, MMC_RINTSTS) & errors) == 0;
    write_mmc(card, MMC_RINTSTS, INT_ALL);
    return settled(card, MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS) && answered;
}

static bool wait_ready(void *context)
{
    const UsbCard *card = context;
    uint32_t response[4];
    SdCommand status = {CMD_SEND_STATUS, card->rca, SD_RESPONSE_SHORT, false};
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, READY_TIMEOUT_MS)) {
        if (mmc_command(card->host, status, response)) {
            if (!card->reading && !mmc_card_status_ok(response[0])) {
                return false;
            }
            if (mmc_in_transfer_state(response[0])) {
                return true;
            }
        }
    }
    return false;
}

static const CardStreamOps SD_OPS = {pre_count,           begin, feed, end, stop, wait_ready,
                                     &cards[USB_CARD_SD], false};
static const CardStreamOps EMMC_OPS = {
    pre_count, begin, feed, end, stop, wait_ready, &cards[USB_CARD_INTERNAL], true};
static const CardStreamOps SD_NAND_OPS = {
    pre_count, begin, feed, end, stop, wait_ready, &cards[USB_CARD_INTERNAL], false};

static const CardStreamOps *stream_ops(const UsbCard *card)
{
    if (card->sd) {
        return &SD_OPS;
    }
    return emmc_is_sd(storage) ? &SD_NAND_OPS : &EMMC_OPS;
}

static bool locate_sd(UsbCard *card, uint32_t lba, uint32_t count, uint32_t *address)
{
    if (!sd_present()) {
        return false;
    }
    uint32_t sectors = sd_sector_count();
    if (lba >= sectors || count > sectors - lba) {
        return false;
    }
    const SdCard *info = sd_card_info();
    card->rca = sd_card_rca_argument(info);
    *address = sd_card_address(info, lba);
    return true;
}

static bool locate_internal(const UsbCard *card, uint32_t lba, uint32_t count, uint32_t *address)
{
    const EmmcLayout *layout = &storage->layout;
    uint32_t sector = layout->volume_start + lba;
    *address = emmc_address(storage, sector);
    return emmc_layout_in_volume(layout, lba, count) &&
           (card->reading || emmc_layout_allows_write(layout, sector, count));
}

static bool open_stream(void *context, uint32_t lba, uint32_t count, bool read)
{
    UsbCard *card = &cards[(uintptr_t)context];
    CardStreamStart start = {0, count, read};
    card->reading = read;
    bool found = card->sd ? locate_sd(card, lba, count, &start.address)
                          : locate_internal(card, lba, count, &start.address);
    card->stream.ops = NULL;
    return found && card_stream_open(&card->stream, stream_ops(card), start);
}

static bool feed_stream(void *context, uint32_t *words, uint32_t count, uint32_t *accepted)
{
    UsbCard *card = &cards[(uintptr_t)context];
    return card_stream_feed(&card->stream, words, count, accepted);
}

static void abandon_data(const UsbCard *card)
{
    uint32_t bus = read_mmc(card, MMC_CTYPE);
    uint32_t marks = read_mmc(card, MMC_FIFOTH);
    write_mmc(card, MMC_CTRL, CTRL_RESET_ALL);
    (void)settled(card, MMC_CTRL, CTRL_RESET_ALL, COMMAND_TIMEOUT_MS);
    write_mmc(card, MMC_CTYPE, bus);
    write_mmc(card, MMC_FIFOTH, marks);
    write_mmc(card, MMC_RINTSTS, INT_ALL);
    write_mmc(card, MMC_CMD, CMD_UPDATE_CLOCK);
    (void)settled(card, MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS);
}

static bool close_stream(void *context, bool complete)
{
    UsbCard *card = &cards[(uintptr_t)context];
    bool open = card->stream.ops != NULL;
    if (open && (!complete || card->stream.failed)) {
        abandon_data(card);
    }
    bool closed = open && card_stream_close(&card->stream, complete);
    if (!closed) {
        usb_card_slow_down((uint8_t)(uintptr_t)context);
        if (open && card->sd && sd_present() && !wait_ready(card)) {
            sd_forget();
        }
    }
    return closed;
}

const MscStream USB_CARD_STREAM = {open_stream, feed_stream, close_stream};

CORE_COLD void usb_card_prepare(const EmmcInfo *internal)
{
    storage = internal;
    speed = (UsbCardSpeed){0};
    cards[USB_CARD_INTERNAL] = (UsbCard){.host = &EMMC_HOST, .rca = EMMC_RCA_ARGUMENT};
#if EMMC_MAY_BE_SD
    cards[USB_CARD_INTERNAL].rca = internal->rca;
#endif
    cards[USB_CARD_SD] = (UsbCard){.host = &SD_MMC_HOST, .sd = true};
}

static void describe(uint8_t lun, bool running)
{
    const UsbCard *card = &cards[lun];
    speed.hcon[lun] = running ? read_mmc(card, MMC_HCON) : 0u;
    speed.fifo_words[lun] = running ? (uint16_t)*card->host->fifo_depth : 0u;
}

CORE_COLD void usb_card_start_sd(void)
{
    bool ready = sd_card_ready();
    describe(USB_CARD_SD, ready);
    bool on_pll = (register_read(CRU_BASE + CRU_MMC_DIVIDERS) & MMC_CRYSTAL_SOURCE) == 0;
    cards[USB_CARD_SD].fast = ready && on_pll;
    speed.fast =
        (uint8_t)((cards[USB_CARD_INTERNAL].fast ? 1u : 0u) | (cards[USB_CARD_SD].fast ? 2u : 0u));
}

CORE_COLD void usb_card_resume(uint8_t fast)
{
    if ((fast & USB_CARD_FAST_INTERNAL) != 0 && !emmc_is_sd(storage)) {
        (void)mmc_set_clock(&EMMC_HOST, SD_CLOCK_HIGH_SPEED);
    }
    if ((fast & USB_CARD_FAST_SD) != 0 && sd_present() && sd_card_ready()) {
        (void)mmc_set_clock(&SD_MMC_HOST, SD_CLOCK_HIGH_SPEED);
    }
}

CORE_COLD void usb_card_speed_up(bool internal_ready)
{
    describe(USB_CARD_INTERNAL, internal_ready);
    cards[USB_CARD_INTERNAL].fast =
        !emmc_is_sd(storage) && internal_ready && mmc_set_clock(&EMMC_HOST, SD_CLOCK_HIGH_SPEED);
    usb_card_start_sd();
}

CORE_SEAM CORE_COLD void usb_card_clear_fast(uint8_t lun)
{
    if (lun < USB_CARD_COUNT) {
        if (lun == USB_CARD_SD && sd_card_ready()) {
            mmc_set_clock(&SD_MMC_HOST, SD_CLOCK_TRANSFER);
        }
        cards[lun].fast = false;
    }
}

CORE_COLD bool usb_card_slow_down(uint8_t lun)
{
    UsbCard *card = &cards[lun];
    if (!card->fast) {
        return false;
    }
    card->fast = false;
    if ((card->sd && !sd_card_ready()) || !mmc_set_clock(card->host, SD_CLOCK_TRANSFER)) {
        return false;
    }
    speed.fallbacks = (uint8_t)(speed.fallbacks < UINT8_MAX ? speed.fallbacks + 1 : UINT8_MAX);
    return true;
}

CORE_SEAM CORE_COLD uint8_t usb_card_speed_down(void)
{
    uint8_t resume = 0;
    for (uint8_t lun = 0; lun < USB_CARD_COUNT; lun++) {
        UsbCard *card = &cards[lun];
        if (card->fast && (!card->sd || sd_card_ready()) &&
            mmc_set_clock(card->host, SD_CLOCK_TRANSFER)) {
            resume = (uint8_t)(resume | (1u << lun));
        }
        card->fast = false;
    }
    return resume;
}

CORE_COLD const UsbCardSpeed *usb_card_speed(void)
{
    return &speed;
}
