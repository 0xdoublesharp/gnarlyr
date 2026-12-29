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
    AppUsbRenderer draw = app_render_state.usb_renderer;
    if (draw == NULL) {
        draw = usb_screen_draw_fallback;
    }
    draw(canvas, app_board_theme(), frame->battery, *frame->status);
}

CORE_SEAM void app_show_usb_status(AppUsbStatus status)
{
    UsbStatusFrame frame = {.status = &status, .battery = hal_power_battery()};
    if (!app_power_state.display_on) {
        app_set_display(true);
    }
    bool themed = app.themes.active;
    app_render((FrameDrawer){.draw = draw_usb_status, .context = &frame}, false);
    if (themed && !app.themes.active) {
        app_render((FrameDrawer){.draw = draw_usb_status, .context = &frame}, false);
    }
    app_light_after_first_frame();
}

__attribute__((noinline)) static void render_usb_area(Rect area, FrameDrawer drawer)
{
    app_render_area(area, drawer);
    frame_diff_mask(&app_render_state.frame_diff, area);
    frame_diff_mask(&app_render_state.frame_diff, (Rect){0, 0, 0, 0});
}

CORE_SEAM void app_show_usb_area(AppUsbStatus status, Rect area)
{
    UsbStatusFrame frame = {.status = &status, .battery = hal_power_battery()};
    render_usb_area(area, (FrameDrawer){.draw = draw_usb_status, .context = &frame});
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
    render_usb_area(area, (FrameDrawer){.draw = copy_tile, .context = tile});
}

uint8_t app_usb_brightness(void)
{
    return app_settings.settings.brightness;
}

CORE_COLD AppDacSettings app_dac_settings(void)
{
    const Settings *settings = &app_settings.settings;
    return (AppDacSettings){.volume = settings->dac_volume,
                            .gain = (uint8_t)settings->gain,
                            .output = (uint8_t)settings->output,
                            .headphones = app_headphones.profiles.current,
                            .headphones_fixed = app_headphones.file.needs_reload,
                            .use_screen_timeout = settings->dac_screen_timeout,
                            .large_volume = settings->large_volume,
                            .usb_audio = usb_audio_unpack(settings->usb_audio),
#if BOARD_INPUT_HAS_WHEEL
                            .buttons_wake = settings->buttons_wake,
                            .double_back = settings->wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] == 0,
#endif
                            .screen_timeout_ms = app_power_state.power.timeout_ms};
}

const HeadphoneProfiles *app_headphone_profiles(void)
{
    return &app_headphones.profiles;
}

void app_restore_wired_volume(void)
{
    player_set_wired_steps(&app_player, app_player.wired_steps);
}

CORE_COLD void app_remember_dac(const AppDacSettings *settings)
{
    if (settings->headphones != app_headphones.profiles.current) {
        hal_audio_set_headphones(app_headphones.active);
        app_jobs.headphones_chosen = (uint8_t)(settings->headphones + 1);
    }
    int change_db = hal_audio_gain_change_db((HalAudioGain)app_settings.settings.gain,
                                             (HalAudioGain)settings->gain);
    if (change_db != 0) {
        uint8_t steps = headphone_audio_follow_steps_anchored(
            &app_settings.wired_gain, hal_audio_headphones().ceiling, app_player.wired_steps,
            change_db, app_settings.settings.fine_volume);
        player_set_wired_steps(&app_player, steps);
        (void)player_save(&app_player);
        app_capture_settings();
    }
    app_settings.dac_gain.state = 0;
    app_settings.settings.dac_screen_timeout = settings->use_screen_timeout;
    app_settings.settings.usb_audio =
        usb_audio_pack(app_settings.settings.usb_audio, settings->usb_audio);
    app_settings.settings.dac_volume = settings->volume;
    app_settings.settings.gain = (GainLevel)settings->gain;
    app_settings.settings.output = (OutputJack)settings->output;
    settings_store_save(&app_settings);
}
