#include "ledger_module.h"

#ifdef RTC_DAC_BUS
#include "board.h"
#include "device/rtc_time.h"
#include "hal/clock.h"

enum {
    RTC_STOP = 0x20,
    SECONDS_PER_MINUTE = 60
};

static HalRtcRead clock_transfer(uint32_t utc_s, int16_t offset_minutes)
{
    if (utc_s == 0) {
        return hal_system_rtc_read();
    }
    if (offset_minutes == INT16_MAX) {
        offset_minutes = hal_clock_wall().offset_minutes;
    }
    uint32_t local = utc_s + (uint32_t)(offset_minutes * SECONDS_PER_MINUTE);
    return hal_system_rtc_set(local);
}

static void clock_start(int16_t offset_minutes)
{
    HalRtcRead read = hal_system_rtc_read();
    uint32_t local;
    if (read.status == HAL_RTC_OK && (read.registers[0] & RTC_STOP) == 0 &&
        rtc_time_trusted(read.registers, &local)) {
        uint32_t utc = local - (uint32_t)(offset_minutes * SECONDS_PER_MINUTE);
        board_wall_time_set((HalWallTime){utc, offset_minutes, HAL_WALL_PLAYER});
    }
}
#endif

const LedgerModuleEntry LEDGER_MODULE_ENTRY = {
    .magic = LEDGER_MODULE_MAGIC,
    .log_reload = listening_log_reload,
    .spoken_begin = spoken_store_begin,
    .free_sectors = volume_space_free_sectors,
    .live_begin = usb_live_begin,
    .live_start = usb_live_start,
    .live_receive = usb_live_eq_receive,
    .live_curve = usb_live_curve,
#ifdef RTC_DAC_BUS
    .clock_transfer = clock_transfer,
    .clock_start = clock_start,
#endif
};
