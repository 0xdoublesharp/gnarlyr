#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_screens.h"
#include "battery_model.h"
#include "bluetooth_link.h"
#include "board_layout.h"
#include "card_files.h"
#include "core/frame_pacer.h"
#include "core/key_chord.h"
#include "core/key_crossing.h"
#include "core/key_lock.h"
#include "core/key_tracker.h"
#include "core/low_battery.h"
#include "core/power_policy.h"
#include "core/wheel_turn.h"
#include "cover_cache.h"
#include "debug_screenshot.h"
#include "favorites_store.h"
#include "gfx/frame_diff.h"
#include "gfx/strip_renderer.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/power.h"
#include "headphone_store.h"
#include "library_store.h"
#include "listening_store.h"
#include "player.h"
#include "settings_store.h"
#include "standby.h"
#include "theme_runtime.h"
#include "ui/fade.h"
#include "ui/marquee.h"
#include "ui/message_screen.h"
#include "ui/screen_stack.h"
#include "ui/slide.h"
#include "ui/status_bar.h"
#include "ui/toast.h"
#include "ui/wire_motion.h"

enum {
    APP_NOW_PLAYING_RETRY_MS = 2000,
    APP_PASS_BUSY_MS = 1,
    APP_PASS_SCREEN_ON_MS = 4,
    APP_PASS_SCREEN_OFF_MS = 10,
    APP_VIEW_STAMP_CHECK_MS = 50,
    APP_VIEW_STAMP_POSITION_MS = 1000,
    APP_VIEW_STAMP_MINUTE_S = 60,
    APP_RESCAN_PROGRESS_MS = 250,
    APP_COVERS_IDLE_MS = 3000,
    APP_COVERS_PAUSED_MS = 35000,
    APP_NOTICE_TEXT_CAPACITY = 64,
    APP_NOTICE_MESSAGE_CAPACITY = 160,
    APP_TOAST_TEXT_CAPACITY = 64,
    APP_BATTERY_CHECK_MS = 250,
    APP_CHARGE_LIT_MS = 5000,
    APP_FULL_HEADER_MS = 4000,
    APP_WORK_CLOCK_MHZ = 200,
    APP_SCREEN_ON_CLOCK_MHZ = 96,
    APP_IDLE_CLOCK_MHZ = 24
};

typedef struct AppState {
    KeyTracker keys;
#ifdef ECHO_DEBUG_LOOP
    FrameStats frame_stats;
    FrameStats update_stats;
    FrameStats draw_stats;
    FrameStats send_stats;
    uint32_t send_us;
#endif
    ScreenStack stack;
    LibraryStore library;
    Player player;
    ListeningStore listening;
    SettingsStore settings;
    HeadphoneStore headphones;
    Theme theme;
    ThemeRuntime themes;
    Orientation shown_orientation;
    bool rocker_swapped[KEY_COUNT];
    FavoritesStore favorites;
    SpokenStore spoken;
    CoverCache covers;
    PowerPolicy power;
    Standby standby;
    LowBattery low_battery;
    uint32_t battery_check_ms;
    union {
        struct {
            bool rescan_requested;
            bool rescan_full;
        };
        uint16_t rescan_flags;
    };
    bool usb_power;
    bool listening_loaded;
    bool light_after_frame;
    uint8_t headphones_chosen;
    bool library_rebuilt;
    uint8_t rescan_stops;
    bool covers_pending;
    bool covers_requested;
    bool rescan_manual;
    uint16_t covers_album;
    bool language_requested;
    bool music_check_requested;
    bool music_unchecked;
    bool reload_pending;
    bool prepare_pending;
    size_t prepare_index;
    CardFilesReport prepare_report;
    StringId goodbye_text;
    Toast toast;
    uint32_t toast_composed;
    uint32_t now_playing_magic;
    uint32_t now_playing_retry_ms;
    BluetoothLink bluetooth;
    uint32_t shown_refusals;
    StatusBarState status_bar;
    char battery_text[STATUS_BAR_PERCENT_CAPACITY];
    char clock_text[STATUS_BAR_CLOCK_CAPACITY];
    char volume_text[5];
    char position_text[24];
    AppUsbRenderer usb_renderer;
    MessageScreen notice;
    char notice_message[APP_NOTICE_MESSAGE_CAPACITY];
    WireMotion motion;
    FrameDiff frame_diff;
    FramePacer pacer;
#if BOARD_INPUT_HAS_WHEEL
    uint32_t dial_ms;
    uint8_t dial_tick;
    int8_t dial_direction;
    int8_t back_side;
    bool header_over;
    bool wheel_quick;
    WheelTurn wheel_turn;
    uint32_t turned_ms;
#endif
    bool render_urgent;
    bool render_wanted;
    bool around_wanted;
    bool around_kept;
    bool view_stamp_known;
    uint32_t view_stamp;
    uint32_t view_position;
    uint32_t view_checked_ms;
    uint32_t marquee_due_ms;
    Rect bands[MARQUEE_BAND_COUNT];
    bool marquee_due;
    uint8_t band_mask;
    uint8_t wanted_bands;
    bool frame_sent;
    Fade splash;
    Fade goodbye;
    Slide slide;
    Screen *leaving;
    bool saying_goodbye;
    bool wire_fade;
    uint32_t wire_magic;
    uint32_t now_ms;
    AppOptions options;
    bool display_on;
    bool powered_off;
    bool charging;
    bool usb_chooser_charging;
    Screen *usb_chooser;
    uint32_t charge_lit_until_ms;
    KeyLock lock;
    KeyChord chord;
    KeyCrossing crossing;
    uint8_t raw_held;
    bool scrub_swallow;
    bool loader_keys;
    HalBattery charge_battery;
    HalAudioJack listener_jack;
    bool listener_bluetooth;
    bool volume_lowered;
    bool startup_pending;
    bool font_hint_shown;
    uint8_t lowered_volume;
    PlayerOutput lowered_output;
    AppScreens screens;
    HalFile extra_font;
} AppState;

extern AppState app;
extern Theme notice_theme;

Screen *app_top_screen(void);
Rect app_whole_screen(void);
bool app_mixtape_busy(void);
bool app_now_playing_owned(void);
void app_cancel_edits(void);
void app_save_settings(void);
void app_save_session(void);
void app_explain_missing_screen(uint32_t now_ms);
void app_cycle_gain(void);
void app_screen_changed(void);
void app_go_home(uint32_t now_ms);
void app_hold_back(uint32_t now_ms);
void app_settle_screens(uint32_t now_ms);
bool app_top_owned(uint32_t now_ms);
bool app_apply_action(ScreenAction action, uint32_t now_ms);
void app_show_now_playing(uint32_t now_ms);
void app_combo_screenshot(void);
void app_start_slide(Screen *leaving, int depth_before, uint32_t now_ms);
void draw_shifted(Screen *screen, Canvas *canvas, int x, Rect area);

bool app_read_input(void);
void app_read_headset(void);
void app_follow_scrub(uint32_t now_ms);
void app_drain_key_events(void);
bool app_next_input_event(KeyEvent *event);
#if BOARD_INPUT_HAS_WHEEL
void app_take_wheel(HalWheelEvent wheel);
#endif
void app_dispatch_key_events(uint32_t now_ms);
void app_use_screen_key_behaviors(void);
void app_init_key_tracker(void);
void app_update_key_repeat_timing(void);

void app_use_wanted_clock(void);
void app_light_after_first_frame(void);
void app_set_display(bool on);
void app_lower_start_volume(PlayerOutput output);
void app_note_listeners(void);
void app_follow_listeners(void);
void app_explain_lowered_volume(uint32_t now_ms);
void app_light_charge_screen(void);
void app_start_charging(void);
void app_stop_charging(uint32_t now_ms);
void app_shut_down(StringId text);
void app_finish_shut_down(void);
void app_update_power(uint32_t now_ms);
void app_follow_usb_chooser(uint32_t now_ms);
void app_charge_step(uint32_t now_ms);
bool walk_music(uint32_t files);
void app_continue_covers(uint32_t now_ms);

void app_apply_orientation(Orientation orientation);
const Theme *app_board_theme(void);
bool app_fade_running(void);
bool app_slide_running(void);
void app_start_fade(Fade *fade, const FadeTiming *timings, bool wire);
void app_capture_settings(void);
void app_load_letters(Screen *screen);
void app_render(FrameDrawer drawer, bool drawer_paints_everything);
void app_compose_toast(void);
void app_animate(bool visible);
void app_draw_frame(void *context, Canvas *canvas);
void app_animate_notice(void);
void app_show_working_notice(StringId title, const char *message, WireShape shape);
void app_render_when_due(uint32_t now_ms, uint32_t started_us);
void app_frame_debug_screenshot(DebugScreenshot *shot);
void app_start_goodbye_fade(bool wire);
