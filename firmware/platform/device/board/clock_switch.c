#include <stdbool.h>
#include <stdint.h>

#include "board.h"
#include "core/seam.h"
#include "device/core1_pace.h"
#include "device/pll.h"
#include "dmac.h"
#include "hal/system.h"
#include "irq.h"
#include "mmc.h"
#include "registers.h"

void board_clock_lower_for_playback(void);

#define PLL_CON0 (CRU_BASE + 0x00u)
#define PLL_CON1 (CRU_BASE + 0x04u)
#define PLL_CON2 (CRU_BASE + 0x08u)
#define CRU_MODE (CRU_BASE + 0x10u)
#define CRU_CLOCK_SELECT (CRU_BASE + 0x14u)
#define CRU_PCLK_SELECT (CRU_BASE + 0x18u)
#define GRF_SPEED (GRF_BASE + 0xC4u)

#define CON1_PREPARE 0x80008000u
#define CON1_POWER_DOWN 0x40004000u
#define CON1_POWER_UP 0x40000000u
#define CON1_LOCKED 0x400u
#define CON2_BEFORE_POWER_UP 0x08000000u
#define CON2_KEPT_BITS 0x0F000000u
#define CON2_POWER_DOWN_BITS 0x0D000000u
#define MODE_FROM_CRYSTAL 0x00010000u
#define MODE_FROM_PLL 0x00010001u
#define MODE_CLEAR_DIVIDER 0x3F000000u
#define MODE_ON_PLL 0x1u
#define SYSTEM_CLOCK_SELECT_MASK 0x0FFF0000u
#define PCLK_UNDIVIDED 0x03000000u
#define CORE_SPEED_SLOW 0x30400000u
#define BUS_SPEED_SLOW 0xC0000000u
#define CORE_DIVIDER_FIELD 0x00070000u

enum {
    CRYSTAL_MHZ = 24,
    HZ_PER_MHZ = 1000000,
    LOCK_POLL_LIMIT = 1 << 19,
    DIVIDER_SETTLE_US = 10,
    COAST_FROM_MHZ = 200,
    COAST_DIVIDER = 2,
    IDLE_FROM_MHZ = 96,
    IDLE_DIVIDER = 4
};

static uint32_t current_mhz;
static uint32_t extra_divider;
static uint32_t coast_divider;
static bool dark_playback;
static HalBootClocks boot_clocks;

static void leave_pll(void)
{
    register_write(CRU_MODE, MODE_FROM_CRYSTAL);
    register_write(CRU_CLOCK_SELECT, SYSTEM_CLOCK_SELECT_MASK);
    register_write(CRU_PCLK_SELECT, PCLK_UNDIVIDED);
}

static void power_down_pll(void)
{
    register_write(PLL_CON2, register_read(PLL_CON2) | CON2_POWER_DOWN_BITS);
    register_write(PLL_CON1, CON1_POWER_DOWN);
}

static void use_slow_speed_bits(void)
{
    register_write(GRF_SPEED, CORE_SPEED_SLOW);
    register_write(GRF_SPEED, BUS_SPEED_SLOW);
}

static void run_from_crystal(void)
{
    register_write(CRU_MODE, MODE_CLEAR_DIVIDER);
    leave_pll();
    register_write(CRU_MODE, MODE_CLEAR_DIVIDER);
    board_clock_set_rate(CRYSTAL_MHZ);
    power_down_pll();
    use_slow_speed_bits();
    current_mhz = CRYSTAL_MHZ;
    board_watchdog_after_clock_change();
}

static void program_pll(const PllSetting *setting)
{
    register_write(PLL_CON1, CON1_PREPARE);
    register_write(PLL_CON1, CON1_POWER_DOWN);
    register_write(PLL_CON2, CON2_BEFORE_POWER_UP);
    register_write(PLL_CON0, setting->con0);
    register_write(PLL_CON1, setting->con1);
    register_write(PLL_CON2, register_read(PLL_CON2) & CON2_KEPT_BITS);
    register_write(PLL_CON1, CON1_POWER_UP);
    register_write(GRF_SPEED, setting->core_speed_bits);
    register_write(GRF_SPEED, setting->bus_speed_bits);
}

static bool wait_for_lock(void)
{
    uint32_t polls = LOCK_POLL_LIMIT;
    while ((register_read(PLL_CON1) & CON1_LOCKED) == 0) {
        if (--polls == 0) {
            return false;
        }
    }
    return true;
}

static bool run_from_pll(uint32_t mhz)
{
    PllSetting setting;
    if (!pll_setting_for(mhz, &setting)) {
        return false;
    }
    if ((register_read(CRU_MODE) & MODE_ON_PLL) != 0) {
        run_from_crystal();
    }
    program_pll(&setting);
    if (!wait_for_lock()) {
        run_from_crystal();
        return false;
    }
    register_write(CRU_CLOCK_SELECT, setting.clock_select & SYSTEM_CLOCK_SELECT_MASK);
    board_delay_us(DIVIDER_SETTLE_US);
    register_write(CRU_PCLK_SELECT, setting.pclk_select);
    board_delay_us(DIVIDER_SETTLE_US);
    register_write(CRU_MODE, MODE_FROM_PLL);
    board_clock_set_rate(mhz);
    current_mhz = mhz;
    board_watchdog_after_clock_change();
    return true;
}

void board_clock_record_boot(void)
{
    uint32_t mode = register_read(CRU_MODE);
    uint32_t clock_select = register_read(CRU_CLOCK_SELECT);
    uint32_t con0 = register_read(PLL_CON0);
    uint32_t con1 = register_read(PLL_CON1);
    boot_clocks = (HalBootClocks){.mode = mode,
                                  .clock_select = clock_select,
                                  .pclk_select = register_read(CRU_PCLK_SELECT),
                                  .pll_con0 = con0,
                                  .pll_con1 = con1,
                                  .core_hz = pll_core_hz(mode, clock_select, con0, con1)};
}

HalBootClocks hal_system_boot_clocks(void)
{
    return boot_clocks;
}

uint32_t board_boot_ticks_per_microsecond(void)
{
    return pll_ticks_per_microsecond(boot_clocks.core_hz);
}

uint32_t board_pclk_hz(void)
{
    PllSetting setting;
    if (current_mhz == 0) {
        uint32_t core_hz = board_boot_ticks_per_microsecond() * HZ_PER_MHZ;
        return pll_pclk_hz(core_hz, boot_clocks.pclk_select);
    }
    if (current_mhz == CRYSTAL_MHZ || !pll_setting_for(current_mhz, &setting)) {
        return CRYSTAL_MHZ * HZ_PER_MHZ;
    }
    return setting.pclk_hz;
}

uint32_t hal_system_clock_mhz(void)
{
    return current_mhz != 0 ? current_mhz : board_boot_ticks_per_microsecond();
}

static bool switch_clock(uint32_t mhz)
{
    if (mhz == CRYSTAL_MHZ) {
        run_from_crystal();
        return true;
    }
    return run_from_pll(mhz);
}

static uint32_t wanted_divider(bool coast)
{
    if (!coast || board_usb_core_powered() || board_backlight_pwm_running()) {
        return 1;
    }
    if (current_mhz == COAST_FROM_MHZ) {
        return coast_divider != 0 ? coast_divider : COAST_DIVIDER;
    }
    return current_mhz == IDLE_FROM_MHZ ? IDLE_DIVIDER : 1;
}

static void use_divider(uint32_t divider)
{
    if (divider == extra_divider + 1u) {
        return;
    }
    uint32_t primask = irq_save();
    register_write(CRU_CLOCK_SELECT, CORE_DIVIDER_FIELD | (divider - 1u));
    board_clock_set_rate(current_mhz / divider);
    extra_divider = divider - 1u;
    irq_restore(primask);
}

void hal_system_coast(bool coast)
{
    use_divider(wanted_divider(coast));
}

void board_clock_coast_divider(uint32_t divider)
{
    coast_divider = divider;
    if (extra_divider != 0 && current_mhz == COAST_FROM_MHZ) {
        use_divider(divider);
    }
}

static bool retune(uint32_t mhz, bool keep_audio)
{
    if (!mmc_park_pll()) {
        return false;
    }
    uint32_t previous = current_mhz;
    uint32_t primask = irq_save();
    bool switched = switch_clock(mhz);
    if (keep_audio) {
        if (!switched) {
            (void)switch_clock(previous);
        }
        if (board_core1_streaming()) {
            register_write(CORE1_PACE_PLL_STATE, current_mhz);
        }
        dark_playback = current_mhz == IDLE_FROM_MHZ;
    }
    irq_restore(primask);
    mmc_resume_pll(current_mhz);
    return switched;
}

static bool change_clock(uint32_t mhz, bool keep_audio)
{
    bool suspend = !keep_audio && dmac_running() && !dmac_suspended();
    if (suspend) {
        dmac_suspend();
    }
    board_start_record_step(HAL_START_STEP_CLOCK_SWITCH);
    bool switched = retune(mhz, keep_audio);
    board_start_record_step_done();
    if (suspend) {
        board_audio_resume_transfer();
    }
    board_display_after_clock_change();
    return switched;
}

void board_clock_lower_for_playback(void)
{
    if (current_mhz == COAST_FROM_MHZ && !board_usb_core_powered()) {
        hal_system_coast(false);
        (void)change_clock(IDLE_FROM_MHZ, true);
    }
}

void board_clock_raise(uint32_t mhz)
{
    if (hal_system_clock_mhz() < mhz) {
        (void)change_clock(mhz, false);
    }
}

CORE_SEAM bool hal_system_set_clock_mhz(uint32_t mhz)
{
    hal_system_coast(false);
    uint32_t current = hal_system_clock_mhz();
    if ((mhz == current && current_mhz != 0) || (mhz < current && board_usb_core_powered())) {
        return true;
    }
    if (dark_playback && mhz == COAST_FROM_MHZ) {
        return change_clock(mhz, true);
    }
    dark_playback = false;
    board_audio_before_clock_change();
    bool switched = change_clock(mhz, false);
    board_audio_after_clock_change();
    return switched;
}
