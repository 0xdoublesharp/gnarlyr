#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/frame_stats.h"
#include "core/standby.h"
#include "core/strings.h"
#include "gfx/canvas.h"
#include "gfx/rect.h"
#include "hal/power.h"
#include "settings/usb_audio.h"

typedef enum AppUsbView {
    APP_USB_CONNECTING,
    APP_USB_STORAGE,
    APP_USB_DAC,
    APP_USB_POWER
} AppUsbView;

struct UsbScene;

struct HeadphoneProfiles;

typedef struct AppDacSettings {
    uint8_t volume;
    uint8_t gain;
    uint8_t output;
    uint8_t headphones;
    bool headphones_fixed;
    bool use_screen_timeout;
    bool large_volume;
    UsbAudioChoices usb_audio;
#if BOARD_INPUT_HAS_WHEEL
    bool buttons_wake;
    bool double_back;
#endif
    uint32_t screen_timeout_ms;
} AppDacSettings;

typedef struct AppUsbStatus {
    AppUsbView view;
    const char *detail;
    const char *information;
    const struct UsbScene *scene;
} AppUsbStatus;

struct Canvas;
struct Theme;
typedef void (*AppUsbRenderer)(struct Canvas *canvas, const struct Theme *theme, HalBattery battery,
                               AppUsbStatus status);

void app_start(void);
void app_start_after_storage(void);
int16_t app_clock_offset(void);
bool app_store_clock_offset(int16_t offset, bool from_storage);
void app_step(void);
void app_stop(void);
const FrameStats *app_frame_stats(void);
const char *app_screen_title(void);
int app_screen_depth(void);
uint16_t app_status_items(void);
Rect app_status_item_area(uint16_t item);
Rect app_header_title_area(void);
void app_show_progress(const char *title, const char *message);
void app_show_notice(const char *title, const char *message);
void app_show_usb_status(AppUsbStatus status);
void app_show_usb_area(AppUsbStatus status, Rect area);
void app_draw_usb_tile(const AppUsbStatus *status, Canvas *tile);
void app_show_usb_tile(Canvas *tile, Rect area);
const struct Theme *app_theme(void);
void app_set_usb_renderer(AppUsbRenderer renderer);
bool app_usb_battery_changed(const HalBattery *before, const HalBattery *after);
void app_wake(void);
void app_resume_after_usb(void);
void app_open_usb_modes(void);
void app_ask_usb_mode(void);
void app_release_audio(void);
uint8_t app_usb_brightness(void);
void app_bluetooth_off(void);
AppDacSettings app_dac_settings(void);
void app_restore_wired_volume(void);
void app_remember_dac(const AppDacSettings *settings);
const struct HeadphoneProfiles *app_headphone_profiles(void);
void app_request_rescan(void);
void app_request_rescan_if_music_changed(void);
void app_note_internal_music_written(void);
void app_leave_storage(void);
void app_release_usb_glyphs(void);
void app_show_splash(void);
void app_draw_start(void);
bool app_charging(void);
bool app_theme_pack_active(void);
uint32_t app_pass_interval_ms(void);
bool app_preparing(void);

void app_reload(StringId toast);

const Standby *app_standby(void);
const struct BatteryEstimate *app_battery_estimate(void);
