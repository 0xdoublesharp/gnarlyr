#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/sd_card.h"

#define MMC_INT_DATA_CRC (1u << 7)
#define MMC_INT_RESPONSE_TIMEOUT (1u << 8)

typedef enum MmcStep {
    MMC_STEP_NONE,
    MMC_STEP_BUSY_BEFORE,
    MMC_STEP_COMMAND_START,
    MMC_STEP_FIFO,
    MMC_STEP_DATA_WAIT,
    MMC_STEP_DATA_ERROR,
    MMC_STEP_BUSY_AFTER,
    MMC_STEP_TRANSFER_STATE,
    MMC_STEP_STOP
} MmcStep;

typedef struct MmcFailure {
    MmcStep step;
    uint32_t interrupts;
    uint32_t status;
    uint32_t count;
} MmcFailure;

typedef struct MmcHost {
    uint32_t base;
    uint32_t *fifo_depth;
} MmcHost;

void mmc_reset_controller(const MmcHost *host);
void mmc_power_cycle(const MmcHost *host);
void mmc_set_power(const MmcHost *host, bool on);
bool mmc_powered(const MmcHost *host);
uint32_t mmc_interrupts(const MmcHost *host);
bool mmc_command(const MmcHost *host, SdCommand command, uint32_t response[4]);
bool mmc_read_block(const MmcHost *host, uint8_t index, uint32_t address, uint32_t *words);
bool mmc_read_blocks(const MmcHost *host, uint32_t address, uint32_t count, uint32_t stop_argument,
                     uint32_t *words);
bool mmc_write_blocks(const MmcHost *host, uint8_t index, uint32_t address, uint32_t count,
                      const uint32_t *words);
bool mmc_stop(const MmcHost *host, uint32_t argument);
bool mmc_set_clock(const MmcHost *host, SdClock clock);
void mmc_clock_init(const MmcHost *host);
bool mmc_clock_accept(const MmcHost *host, uint8_t limit_mhz);
bool mmc_park_pll(void);
void mmc_resume_pll(uint32_t mhz);
void mmc_set_bus_width(const MmcHost *host, uint8_t bits);
bool mmc_stop_clock(const MmcHost *host);
void mmc_note_failure(const MmcHost *host, MmcStep step);
MmcFailure mmc_last_failure(void);
uint32_t mmc_last_interrupts(void);
bool mmc_wait_not_busy(const MmcHost *host);

bool mmc_read_sd_switch(const MmcHost *host, uint32_t argument, uint32_t words[16]);
bool mmc_read_sd_status(const MmcHost *host, uint32_t words[16]);
