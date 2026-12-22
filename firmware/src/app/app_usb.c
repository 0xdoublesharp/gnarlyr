#include "app_render.h"
#include "app_state.h"

#include "core/seam.h"
#include "hal/audio.h"
#include "hal/power.h"
#include "screens/charge_screen.h"

typedef struct UsbStatusFrame {
    const AppUsbStatus *status;
    HalBattery battery;
} UsbStatusFrame;

static void draw_usb_status(void *context, Canvas *canvas)
{
    const UsbStatusFrame *frame = context;
    AppUsbRenderer draw = app.usb_renderer;
    if (draw == NULL) {
        draw = usb_screen_draw_fallback;
    }
    draw(canvas, app_board_theme(), frame->battery, *frame->status);
}

CORE_SEAM void app_show_usb_status(AppUsbStatus status)
{
    UsbStatusFrame frame = {.status = &status, .battery = hal_power_battery()};
    if (!app.display_on) {
        app_set_display(true);
    }
    bool themed = app.themes.active;
    app_render((FrameDrawer){.draw = draw_usb_status, .context = &frame}, false);
    if (themed && !app.themes.active) {
        app_render((FrameDrawer){.draw = draw_usb_status, .context = &frame}, false);
    }
    app_light_after_first_frame();
}

CORE_SEAM void app_show_usb_area(AppUsbStatus status, Rect area)
{
    UsbStatusFrame frame = {.status = &status, .battery = hal_power_battery()};
    app_render_area(area, (FrameDrawer){.draw = draw_usb_status, .context = &frame});
    frame_diff_mask(&app.frame_diff, area);
    frame_diff_mask(&app.frame_diff, (Rect){0, 0, 0, 0});
}

void app_draw_usb_tile(const AppUsbStatus *status, Canvas *tile)
{
    UsbStatusFrame frame = {.status = status, .battery = hal_power_battery()};
    draw_usb_status(&frame, tile);
}

static void copy_tile(void *context, Canvas *canvas)
{
    const Canvas *tile = context;
    Rect area = canvas->bounds;
    Color *to = canvas->pixels;
    for (int y = area.y; y < area.y + area.height; y++) {
        const Color *from =
            tile->pixels + (y - tile->bounds.y) * tile->bounds.width - tile->bounds.x;
        for (int x = area.x; x < area.x + area.width; x++) {
            *to++ = from[x];
        }
    }
}

void app_show_usb_tile(Canvas *tile, Rect area)
{
    app_render_area(area, (FrameDrawer){.draw = copy_tile, .context = tile});
    frame_diff_mask(&app.frame_diff, area);
    frame_diff_mask(&app.frame_diff, (Rect){0, 0, 0, 0});
}

uint8_t app_usb_brightness(void)
{
    return app.settings.settings.brightness;
}

CORE_COLD AppDacSettings app_dac_settings(void)
{
    const Settings *settings = &app.settings.settings;
    return (AppDacSettings){.volume = settings->dac_volume,
                            .gain = (uint8_t)settings->gain,
                            .output = (uint8_t)settings->output,
                            .headphones = app.headphones.profiles.current,
                            .headphones_fixed = app.headphones.file.needs_reload,
                            .use_screen_timeout = settings->dac_screen_timeout,
                            .large_volume = settings->large_volume,
                            .usb_audio = usb_audio_unpack(settings->usb_audio),
#if BOARD_INPUT_HAS_WHEEL
                            .buttons_wake = settings->buttons_wake,
                            .double_back = settings->wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] == 0,
#endif
                            .screen_timeout_ms = app.power.timeout_ms};
}

const HeadphoneProfiles *app_headphone_profiles(void)
{
    return &app.headphones.profiles;
}

void app_restore_wired_volume(void)
{
    player_set_wired_steps(&app.player, app.player.wired_steps);
}

CORE_COLD void app_remember_dac(const AppDacSettings *settings)
{
    if (settings->headphones != app.headphones.profiles.current) {
        hal_audio_set_headphones(app.headphones.active);
        app.headphones_chosen = (uint8_t)(settings->headphones + 1);
    }
    int change_db = hal_audio_gain_change_db((HalAudioGain)app.settings.settings.gain,
                                             (HalAudioGain)settings->gain);
    if (change_db != 0) {
        uint8_t steps = app.player.wired_steps;
        uint8_t level = headphone_audio_follow_gain(hal_audio_headphones(), steps / 2, change_db);
        player_set_wired_steps(&app.player, 2 * level + (steps & 1));
        (void)player_save(&app.player);
        app_capture_settings();
    }
    app.settings.settings.dac_screen_timeout = settings->use_screen_timeout;
    app.settings.settings.usb_audio =
        usb_audio_pack(app.settings.settings.usb_audio, settings->usb_audio);
    app.settings.settings.dac_volume = settings->volume;
    app.settings.settings.gain = (GainLevel)settings->gain;
    app.settings.settings.output = (OutputJack)settings->output;
    settings_store_save(&app.settings);
}
