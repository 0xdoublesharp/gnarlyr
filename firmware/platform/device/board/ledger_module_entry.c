#include "ledger_module.h"

#ifdef RTC_DAC_BUS
#include "board.h"
#include "device/rtc_time.h"
#include "hal/clock.h"

enum {
    RTC_STOP = 0x20,
    SECONDS_PER_MINUTE = 60
};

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
    .clock_read = hal_system_rtc_read,
    .clock_start = clock_start,
#endif
};
