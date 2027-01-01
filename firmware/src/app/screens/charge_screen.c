#include "charge_screen.h"

#include "core/i18n.h"
#include "core/seam.h"
#include "hal/clock.h"
#include "ui/message_screen.h"

enum {
    FULL_PERCENT = 100
};

static int shown_percent(uint8_t percent)
{
    return percent < FULL_PERCENT ? percent : FULL_PERCENT;
}

static StringId power_state(HalBattery battery)
{
    if (!battery.usb_power) {
        return STR_POWER_BATTERY;
    }
    if (battery.charge_disabled || battery.charge_idle) {
        return battery.charge_disabled ? STR_CHARGE_DISABLED : STR_CHARGING_SLOWLY;
    }
    if (battery.charging) {
        return STR_CHARGING;
    }
    return battery.known && battery.percent >= FULL_PERCENT ? STR_CHARGED : STR_POWER_USB;
}

const char *charge_screen_text(HalBattery battery)
{
    return i18n_text(power_state(battery));
}

bool app_usb_battery_changed(const HalBattery *before, const HalBattery *after)
{
    return before->known != after->known || before->charging != after->charging ||
           before->charge_idle != after->charge_idle || before->usb_power != after->usb_power ||
           before->charge_disabled != after->charge_disabled ||
           (after->known && !after->charge_disabled &&
            (shown_percent(before->percent) != shown_percent(after->percent) ||
             (!after->usb_power && before->millivolts != after->millivolts)));
}

static StringId usb_title(AppUsbView view)
{
    if (view == APP_USB_CONNECTING) {
        return STR_POWER_CONNECTING;
    }
    if (view == APP_USB_STORAGE) {
        return STR_PLUG_COMPUTER;
    }
    return view == APP_USB_DAC ? STR_PLUG_DAC : STR_POWER_TITLE;
}

const char *charge_screen_usb_title(AppUsbView view)
{
    return i18n_text(usb_title(view));
}

CORE_SEAM void usb_screen_draw_fallback(Canvas *canvas, const Theme *theme, HalBattery battery,
                                        AppUsbStatus status)
{
    Rect area = message_draw_header(canvas, theme, charge_screen_usb_title(status.view));
    area.height /= 2;
    message_draw(canvas, theme, area, charge_screen_text(battery));
    area.y += area.height;
    message_draw(canvas, theme, area, status.detail);
}

void charge_screen_draw_at(Canvas *canvas, const Theme *theme, HalBattery battery, uint32_t now_ms)
{
    charge_art_draw(canvas, theme, battery, now_ms);
}
