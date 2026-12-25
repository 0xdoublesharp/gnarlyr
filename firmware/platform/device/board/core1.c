#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "core/bytes.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "core1_images.h"
#include "device/core1_control.h"
#include "device/image_crc.h"
#include "emmc.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "registers.h"

enum {
    LOWEST_PLL_MHZ = CORE1_LOWEST_PLL_MHZ,
    CORE1_RAM_BYTES = 0x60000,
    WORD_BYTES = 4,
    DECODE_TIMEOUT_MS = 10000,
    REPLY_TIMEOUT_MS = CORE1_IMAGE_REPLY_MS,
    SECTOR_BYTES = CORE1_IMAGE_SECTOR_BYTES,
    MP3_PROGRAM_OFFSET = 0x240000,
    FLAC_PROGRAM_OFFSET = 0x280000,
    M4A_PROGRAM_OFFSET = 0x2A0200,
    VORBIS_PROGRAM_OFFSET = 0x260200,
    OPUS_PROGRAM_OFFSET = 0x2C0200,
    DSD_PROGRAM_OFFSET = CORE1_IMAGE_DSD_OFFSET,
    APE_PROGRAM_OFFSET = 0x300600,
    WMA_PROGRAM_OFFSET = 0x320800,
    PROGRAM_MAGIC = CORE1_IMAGE_MAGIC,
    STAGING_SECTORS = BOARD_SCRATCH_WORDS * WORD_BYTES / SECTOR_BYTES
};

bool board_core1_active;
static bool accel_known;
static uint32_t accel_classes;

static HalCore1Accel run_accel_test(bool keep_running);
static uint8_t power_steps;
static uint32_t power_step_ms;
static uint16_t loaded_image_sector;
Core1Program board_core1_streaming_program;

static uint32_t bus_read(void *context, uint32_t address)
{
    (void)context;
    return register_read(address);
}

static void bus_write(void *context, uint32_t address, uint32_t value)
{
    (void)context;
    register_write(address, value);
}

static void bus_delay_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    uint32_t start = hal_clock_milliseconds();
    do {
        (void)board_audio_stream_service();
    } while (!deadline_elapsed(hal_clock_milliseconds(), start, milliseconds));
}

static uint32_t bus_now_ms(void *context)
{
    (void)context;
    return hal_clock_milliseconds();
}

static const Core1Bus BUS = {bus_read, bus_write, bus_delay_ms, bus_now_ms, NULL};

__attribute__((noinline)) static Core1Result stop_core1(void)
{
    board_core1_active = false;
    loaded_image_sector = 0;
    return core1_stop(&BUS);
}

static HalCore1Status status_of(Core1Result result)
{
    switch (result) {
    case CORE1_OK:
        return HAL_CORE1_RAN;
    case CORE1_NO_POWER:
        return HAL_CORE1_NO_POWER;
    case CORE1_NO_REPLY:
        return HAL_CORE1_NO_REPLY;
    case CORE1_BAD_REPLY:
        return HAL_CORE1_BAD_REPLY;
    case CORE1_NO_STOP:
        return HAL_CORE1_NO_STOP;
    case CORE1_TOO_BIG:
        return HAL_CORE1_BAD_REPLY;
    }
    return HAL_CORE1_BAD_REPLY;
}

static bool copy_program_sectors(uint32_t first_sector, uint32_t size, uint32_t expected_crc)
{
    uint32_t crc = 0;
    for (uint32_t done = 0; done < size; done += sizeof board_scratch) {
        uint32_t chunk =
            size - done < sizeof board_scratch ? size - done : (uint32_t)sizeof board_scratch;
        uint32_t sectors = (chunk + SECTOR_BYTES - 1) / SECTOR_BYTES;
        if (!emmc_read(NULL, first_sector + done / SECTOR_BYTES, sectors, board_scratch)) {
            return false;
        }
        crc = image_crc_update(crc, (const uint8_t *)board_scratch, chunk);
        for (uint32_t word = 0; word * WORD_BYTES < chunk; word++) {
            register_write(CORE1_CODE_BASE + done + word * WORD_BYTES, board_scratch[word]);
        }
    }
    return crc == expected_crc;
}

static const uint16_t PROGRAM_SECTORS[] = {
    [CORE1_PROGRAM_FLAC] = FLAC_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_MP3] = MP3_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_M4A] = M4A_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_VORBIS] = VORBIS_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_OPUS] = OPUS_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_DSD] = DSD_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_APE] = APE_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_WMA] = WMA_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_QOA] = FLAC_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_USB_EQ] = DSD_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_EQ_PIPE] = DSD_PROGRAM_OFFSET / SECTOR_BYTES,
    [CORE1_PROGRAM_WAVPACK] = APE_PROGRAM_OFFSET / SECTOR_BYTES,
};
_Static_assert(CORE1_COMMAND_USB_EQ - CORE1_COMMAND_QOA_STREAM ==
                       CORE1_PROGRAM_USB_EQ - CORE1_PROGRAM_QOA &&
                   CORE1_COMMAND_EQ_PIPE - CORE1_COMMAND_USB_EQ ==
                       CORE1_PROGRAM_EQ_PIPE - CORE1_PROGRAM_USB_EQ &&
                   CORE1_COMMAND_WAVPACK_STREAM - CORE1_COMMAND_QOA_STREAM ==
                       CORE1_PROGRAM_WAVPACK - CORE1_PROGRAM_QOA,
               "the programs that share an image follow their commands");

static Core1Result place_program_copy(uint32_t slot, uint32_t sector)
{
    if (BOARD_EMMC_SLOT_2_HALF_AREA && slot == 0) {
        return CORE1_NO_REPLY;
    }
    uint32_t header_sector = slot + sector;
    if (!emmc_read(NULL, header_sector, 1, board_scratch)) {
        return CORE1_NO_REPLY;
    }
    const uint8_t *header = (const uint8_t *)board_scratch;
    uint32_t size = bytes_le32(header + 4);
    uint32_t crc = bytes_le32(header + 8);
    if (bytes_le32(header) != PROGRAM_MAGIC || size == 0 || size > CORE1_CODE_BYTES) {
        return CORE1_BAD_REPLY;
    }
    core1_hold(&BUS);
    if (!copy_program_sectors(header_sector + 1, size, crc)) {
        return CORE1_BAD_REPLY;
    }
    core1_prepare(&BUS);
    return CORE1_OK;
}

static Core1Result place_program(Core1Program program)
{
    EmmcInfo info;
    loaded_image_sector = 0;
    if (hal_system_restart_pending() || !emmc_start(&info)) {
        return CORE1_NO_REPLY;
    }
    uint32_t sector = PROGRAM_SECTORS[program];
    Core1Result result = place_program_copy(emmc_readable_slot(&info.layout, false), sector);
    if (result != CORE1_OK) {
        result = place_program_copy(emmc_readable_slot(&info.layout, true), sector);
    }
    if (result == CORE1_OK) {
        loaded_image_sector = (uint16_t)sector;
    }
    return result;
}

static Core1Result load_program(Core1Program program)
{
    uint16_t sector = PROGRAM_SECTORS[program];
    Core1Result result = CORE1_OK;
    if (board_core1_active && sector != 0 && loaded_image_sector == sector) {
        result = core1_load(&BUS, NULL, 0);
    } else {
        result = place_program(program);
    }
    if (result == CORE1_OK) {
        uint32_t command = program < CORE1_PROGRAM_QOA
                               ? CORE1_COMMAND_STREAM
                               : CORE1_COMMAND_QOA_STREAM + program - CORE1_PROGRAM_QOA;
        register_write(CORE1_SHARED_COMMAND, command);
        register_write(CORE1_SHARED_ACCEL_CLASSES, accel_classes);
    }
    return result;
}

static Core1Result start_loaded_program(Core1Program program)
{
    Core1Result result = load_program(program);
    return result == CORE1_OK ? core1_run(&BUS, REPLY_TIMEOUT_MS) : result;
}

static Core1Result start_stream_core(Core1Program program, uint32_t pll_mhz)
{
    uint32_t divider = core1_divider_for(pll_mhz);
    if (board_core1_active) {
        core1_warm_reset(&BUS, pll_mhz, divider);
        if (start_loaded_program(program) == CORE1_OK) {
            return CORE1_OK;
        }
        (void)stop_core1();
    }
    Core1Result result = core1_power_up(&BUS, pll_mhz, divider);
    return result == CORE1_OK ? start_loaded_program(program) : result;
}

CORE_SEAM bool board_core1_start_stream(Core1Program program)
{
    if (board_core1_active && board_core1_streaming_program == program) {
        return true;
    }
    if (program == CORE1_PROGRAM_FLAC && !accel_known) {
        (void)run_accel_test(true);
    } else if (!board_core1_active) {
        board_core1_stop();
    }
    uint32_t pll_mhz = hal_system_clock_mhz();
    if (pll_mhz < LOWEST_PLL_MHZ) {
        board_core1_stop();
        return false;
    }
    board_start_record_step(HAL_START_STEP_CORE1_START);
    Core1Result result = start_stream_core(program, pll_mhz);
    board_start_record_step_done();
    if (result != CORE1_OK) {
        (void)stop_core1();
        return false;
    }
    board_core1_active = true;
    board_core1_streaming_program = program;
    return true;
}

void board_core1_park(void)
{
    if (!board_core1_active) {
        core1_park(&BUS);
    }
}

static EqPipeStart power_for_pipe(uint32_t pll_mhz)
{
    uint32_t waited_ms = hal_clock_milliseconds() - power_step_ms;
    if (power_steps > 0 && waited_ms < CORE1_POWER_STEP_MS) {
        return EQ_PIPE_WAITING;
    }
    if (power_steps == 1 && !core1_powered(&BUS)) {
        return waited_ms < CORE1_POWER_TIMEOUT_MS ? EQ_PIPE_WAITING : EQ_PIPE_FAILED;
    }
    power_step_ms += waited_ms;
    if (core1_power_step(&BUS, pll_mhz, core1_divider_for(pll_mhz), power_steps)) {
        power_steps++;
    } else {
        power_steps = 0;
        board_core1_active = true;
        board_core1_streaming_program = CORE1_PROGRAM_HELD;
    }
    return EQ_PIPE_WAITING;
}

static EqPipeStart load_pipe(uint32_t pll_mhz)
{
    core1_warm_reset(&BUS, pll_mhz, core1_divider_for(pll_mhz));
    board_core1_streaming_program = CORE1_PROGRAM_HELD;
    if (load_program(CORE1_PROGRAM_EQ_PIPE) != CORE1_OK) {
        return EQ_PIPE_FAILED;
    }
    core1_release(&BUS);
    board_core1_streaming_program = CORE1_PROGRAM_STARTING;
    power_step_ms = hal_clock_milliseconds();
    return EQ_PIPE_WAITING;
}

static EqPipeStart await_pipe(void)
{
    Core1Result reply = core1_reply(&BUS);
    if (reply == CORE1_OK) {
        board_core1_streaming_program = CORE1_PROGRAM_EQ_PIPE;
        return EQ_PIPE_READY;
    }
    if (reply == CORE1_NO_REPLY && hal_clock_milliseconds() - power_step_ms < REPLY_TIMEOUT_MS) {
        return EQ_PIPE_WAITING;
    }
    loaded_image_sector = 0;
    board_core1_hold();
    return EQ_PIPE_FAILED;
}

EqPipeStart board_core1_start_eq_pipe(void)
{
    if (board_core1_active && board_core1_streaming_program == CORE1_PROGRAM_EQ_PIPE) {
        return EQ_PIPE_READY;
    }
    uint32_t pll_mhz = hal_system_clock_mhz();
    if (pll_mhz < LOWEST_PLL_MHZ) {
        return EQ_PIPE_FAILED;
    }
    if (!board_core1_active) {
        return power_for_pipe(pll_mhz);
    }
    return board_core1_streaming_program == CORE1_PROGRAM_STARTING ? await_pipe()
                                                                   : load_pipe(pll_mhz);
}

void board_core1_hold(void)
{
    if (board_core1_active && board_core1_streaming_program != CORE1_PROGRAM_HELD) {
        core1_hold(&BUS);
        board_core1_streaming_program = CORE1_PROGRAM_HELD;
    }
}

void board_core1_stop(void)
{
    if (board_core1_active || power_steps > 0) {
        power_steps = 0;
        board_start_record_step(HAL_START_STEP_CORE1_STOP);
        (void)stop_core1();
        board_start_record_step_done();
    }
}

uint32_t board_core1_program(void)
{
    return board_core1_streaming() ? (uint32_t)board_core1_streaming_program + 1u : 0u;
}

CORE_SEAM bool board_core1_streaming(void)
{
    return board_core1_active;
}

HalCore1Load hal_system_core1_load(void)
{
    if (!board_core1_active) {
        return (HalCore1Load){0};
    }
    return (HalCore1Load){.elapsed_cycles = register_read(CORE1_SHARED_CYCLES),
                          .idle_cycles = register_read(CORE1_SHARED_IDLE_CYCLES)};
}

static Core1Result run_flac_command(uint32_t pll_mhz, uint32_t command, uint32_t timeout_ms,
                                    uint32_t *mhz)
{
    uint32_t divider = core1_divider_for(pll_mhz);
    *mhz = pll_mhz / divider;
    Core1Result result = core1_power_up(&BUS, pll_mhz, divider);
    if (result == CORE1_OK) {
        result = place_program(CORE1_PROGRAM_FLAC);
    }
    if (result == CORE1_OK) {
        register_write(CORE1_SHARED_COMMAND, command);
        result = core1_run(&BUS, timeout_ms);
    }
    return result;
}

HalCore1Test hal_system_core1_test(void)
{
    if (board_core1_active || power_steps > 0) {
        return (HalCore1Test){.status = HAL_CORE1_BUSY};
    }
    uint32_t pll_mhz = hal_system_clock_mhz();
    if (pll_mhz < LOWEST_PLL_MHZ) {
        return (HalCore1Test){.status = HAL_CORE1_NEEDS_PLL};
    }
    HalCore1Test test = {.status = HAL_CORE1_RAN};
    Core1Result result =
        run_flac_command(pll_mhz, CORE1_COMMAND_BENCH, REPLY_TIMEOUT_MS, &test.mhz);
    if (result == CORE1_OK) {
        test.cycles = (HalLoopCycles){.register_centi = register_read(CORE1_SHARED_REGISTER_CENTI),
                                      .memory_centi = register_read(CORE1_SHARED_MEMORY_CENTI)};
    }
    Core1Result stopped = stop_core1();
    test.status = status_of(result != CORE1_OK ? result : stopped);
    return test;
}

static bool streaming_music(void)
{
    const char *current = board_audio_current_path();
    return board_core1_active && current != NULL && current[0] != '\0';
}

static HalCore1Accel accel_results(HalCore1Accel result)
{
    uint32_t status = register_read(CORE1_SHARED_ACCEL_STATUS);
    uint32_t failed = register_read(CORE1_SHARED_ACCEL_FAILED);
    uint32_t ticks_per_us = result.mhz == 0 ? 1 : result.mhz;
    result.narrow_ok = (status & CORE1_ACCEL_NARROW) != 0;
    result.wide_ok = (status & CORE1_ACCEL_WIDE) != 0;
    result.timed_out = (status & CORE1_ACCEL_TIMED_OUT) != 0;
    result.failed_vector = (uint8_t)(failed >> 16);
    result.failed_sample = failed & 0xFFFFu;
    result.hardware_us = register_read(CORE1_SHARED_ACCEL_HARDWARE_TICKS) / ticks_per_us;
    result.software_us = register_read(CORE1_SHARED_ACCEL_SOFTWARE_TICKS) / ticks_per_us;
    accel_known = true;
    accel_classes = status & (CORE1_ACCEL_NARROW | CORE1_ACCEL_WIDE);
    return result;
}

static HalCore1Accel run_accel_test(bool keep_running)
{
    board_core1_stop();
    uint32_t pll_mhz = hal_system_clock_mhz();
    if (pll_mhz < LOWEST_PLL_MHZ) {
        return (HalCore1Accel){.status = HAL_CORE1_NEEDS_PLL};
    }
    HalCore1Accel result = {.status = HAL_CORE1_RAN};
    Core1Result ran =
        run_flac_command(pll_mhz, CORE1_COMMAND_ACCEL, DECODE_TIMEOUT_MS, &result.mhz);
    if (ran == CORE1_OK) {
        result = accel_results(result);
        if (keep_running && !result.timed_out) {
            board_core1_active = true;
            board_core1_streaming_program = CORE1_PROGRAM_HELD;
            return result;
        }
    }
    Core1Result stopped = stop_core1();
    result.status = status_of(ran != CORE1_OK ? ran : stopped);
    return result;
}

HalCore1Accel hal_system_core1_accel_test(void)
{
    if (streaming_music()) {
        return (HalCore1Accel){.status = HAL_CORE1_BUSY};
    }
    return run_accel_test(false);
}

static bool lent;

void *hal_system_borrow_scratch(uint32_t *size)
{
    board_audio_shut_down();
    board_core1_stop();
    if (hal_system_clock_mhz() < LOWEST_PLL_MHZ) {
        hal_system_set_clock_mhz(LOWEST_PLL_MHZ);
    }
    uint32_t pll_mhz = hal_system_clock_mhz();
    *size = 0;
    if (core1_power_up(&BUS, pll_mhz, core1_divider_for(pll_mhz)) != CORE1_OK) {
        (void)stop_core1();
        return NULL;
    }
    lent = true;
    *size = CORE1_RAM_BYTES;
    return (void *)(uintptr_t)CORE1_CODE_BASE;
}

CORE_SEAM void hal_system_return_scratch(void)
{
    if (lent) {
        (void)stop_core1();
        lent = false;
    }
}
