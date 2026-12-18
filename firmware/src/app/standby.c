#include "standby.h"
#include "app/app.h"

#include "core/seam.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/power.h"

CORE_SEAM void standby_follow(Standby *standby, PowerPolicy *power, const Settings *settings)
{
    static const uint32_t DURATIONS[] = {1800000, 7200000, 28800000};
    power->standby_enabled = settings->standby_enabled;
    uint8_t option = settings->standby_power_off_option;
    power->standby_duration_ms = DURATIONS[option < 3 ? option : 1];
    if (standby->active == power->standby_active) {
        return;
    }
    standby->active = power->standby_active;
    HalBattery battery = hal_power_battery();
    uint32_t now_ms = hal_clock_milliseconds();
    uint16_t mv = battery.known ? battery.millivolts : 0;
    if (standby->active) {
        standby->entries++;
        standby->entry_ms = now_ms;
        standby->entry_mv = mv;
        HalBluetoothState state = hal_bluetooth_status()->state;
        standby->bluetooth_enabled =
            state == HAL_BLUETOOTH_STARTING || state >= HAL_BLUETOOTH_READY;
        app_release_audio();
        hal_audio_release();
    } else {
        standby->wakes++;
        standby->wake_ms = now_ms;
        standby->wake_mv = mv;
        standby->waking = true;
    }
    app_bluetooth_standby();
}

void standby_frame(Standby *standby)
{
    if (standby->waking) {
        standby->latency_ms = hal_clock_milliseconds() - standby->wake_ms;
        standby->waking = false;
    }
}
