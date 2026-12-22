#include "app_state.h"

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "cover_tint.h"
#include "debug_loop_internal.h"
#include "debug_runner.h"
#include "default_theme.h"
#include "extra_font.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"
#include "language.h"
#include "library_rescan.h"
#include "listening_effects.h"
#include "modules/modules.h"
#include "music_check.h"
#include "screens/charge_screen.h"
#include "wall_time.h"

AppState app;

Screen *app_top_screen(void)
{
    return screen_stack_top(&app.stack);
}

Rect app_whole_screen(void)
{
    const ThemeMetrics *metrics = &app.theme.metrics;
    return (Rect){0, 0, metrics->screen_width, metrics->screen_height};
}

__attribute__((noinline)) CORE_COLD void app_capture_settings(void)
{
    if (!app.prepare_pending || app.headphones.active.ceiling != 0) {
        settings_capture(&app.settings.settings, &app.player);
    }
}

void app_save_settings(void)
{
    app_capture_settings();
    settings_store_save(&app.settings);
    battery_model_save(&app.settings.battery);
}

static ListeningObservation listening_observation(void)
{
    ListeningOutput output =
        app.bluetooth.connected && !app.bluetooth.wired ? LISTENING_OUTPUT_BLUETOOTH
        : hal_audio_jack() == HAL_AUDIO_JACK_BALANCED   ? LISTENING_OUTPUT_BALANCED
                                                        : LISTENING_OUTPUT_SINGLE_ENDED;
    return (ListeningObservation){player_playback_status(&app.player), app.player.current_token,
                                  output};
}

static void flush_listening(void)
{
    if (app.listening_loaded) {
        listening_store_flush(&app.listening, listening_observation(), hal_clock_milliseconds());
    }
}

bool app_mixtape_busy(void)
{
    return (app.screens.bound_modules & (1u << SCREEN_MODULE_VIEWS)) != 0 &&
           app.screens.modules.views.mixtapes.stage != 0;
}

static bool discovery_is_top(void)
{
    return (app.screens.bound_modules & (1u << SCREEN_MODULE_LIBRARY)) != 0 &&
           app_top_screen() == &app.screens.modules.library.discovery.screen;
}

static void cancel_discovery(void)
{
    DiscoveryScreen *screen = &app.screens.modules.library.discovery;
    if (!discovery_is_top() && screen->request == DISCOVERY_REQUEST_NONE) {
        return;
    }
    const LibraryModuleEntry *module =
        (const LibraryModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_LIBRARY);
    if (module != NULL && module->cancel != NULL) {
        module->cancel(&app.screens);
    }
}

static void cancel_export(void)
{
    if ((app.screens.bound_modules & (1u << SCREEN_MODULE_LISTENING)) == 0 ||
        app_top_screen() != &app.screens.modules.listening.listening.screen) {
        return;
    }
    const ListeningModuleEntry *module =
        (const ListeningModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_LISTENING);
    if (module != NULL) {
        module->cancel(&app.screens);
    }
}

static const Settings *preview_settings(void)
{
    if ((app.screens.bound_modules & (1u << SCREEN_MODULE_SETTINGS)) != 0) {
        SettingsScreens *screens = &app.screens.modules.settings.settings;
        if (app_top_screen() == &screens->choice.screen) {
            return screens->preview_settings(screens, true);
        }
    }
    QuickSettingsScreen *quick = &app.screens.modules.equalizer.quick_settings;
    if (quick->values_title == STR_BRIGHTNESS && app_top_screen() == &quick->values.screen) {
        uint8_t level = (uint8_t)(quick->values.list.selected + SETTINGS_BRIGHTNESS_MIN);
        uint8_t shown = quick->previewed != 0 ? quick->previewed : app.settings.settings.brightness;
        if (level != shown) {
            quick->previewed = level;
            hal_display_set_brightness(level);
        }
    }
    return &app.settings.settings;
}

void app_cancel_edits(void)
{
    screen_modules_cancel_previews(&app.screens);
    cancel_discovery();
    cancel_export();
    if (app_mixtape_busy()) {
        const ViewsModuleEntry *module =
            (const ViewsModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_VIEWS);
        if (module != NULL && module->cancel != NULL) {
            module->cancel(&app.screens.modules.views.mixtapes);
        }
    }
    player_queue_cancel(&app.player);
}

static void continue_mixtape(uint32_t now_ms)
{
    if (app_mixtape_busy() && app_top_screen() != &app.screens.modules.views.mixtapes.screen) {
        const ViewsModuleEntry *module =
            (const ViewsModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_VIEWS);
        if (module != NULL && module->step != NULL) {
            module->step(&app.screens.modules.views.mixtapes, now_ms);
        }
    }
}

__attribute__((noinline)) static CORE_COLD void flush_session_edits(void)
{
    app_cancel_edits();
    flush_listening();
    spoken_store_flush(&app.spoken, player_playback_status(&app.player), hal_clock_milliseconds());
}

void app_save_session(void)
{
    flush_session_edits();
    player_save(&app.player);
    if (app.bluetooth.unsaved) {
        bluetooth_link_save(&app.bluetooth);
    }
    app_save_settings();
}

void app_screen_changed(void)
{
#if BOARD_INPUT_HAS_WHEEL
    app.back_side = 0;
#endif
    app_use_screen_key_behaviors();
    debug_loop_screen(app_top_screen()->title, screen_stack_depth(&app.stack));
}

static bool now_playing_ready(void)
{
    if (app_top_screen() == &app.screens.now_playing.screen && app.now_playing_magic == 0 &&
        app.now_playing_retry_ms != 0 && !deadline_reached(app.now_ms, app.now_playing_retry_ms)) {
        return true;
    }
    const PlayingModuleEntry *entry = (const PlayingModuleEntry *)screen_modules_use(
        &app.screens, screen_modules_playing(&app.screens));
    if (entry != NULL) {
        entry->now_playing_attach(&app.screens.now_playing);
        app.now_playing_magic = entry->module.magic;
    } else {
        now_playing_fallback_attach(&app.screens.now_playing);
        app.now_playing_magic = 0;
        app.now_playing_retry_ms = (app.now_ms + APP_NOW_PLAYING_RETRY_MS) | 1u;
    }
    return true;
}

bool app_now_playing_owned(void)
{
    const ScreenModuleEntry *loaded = hal_system_loaded_module();
    return loaded != NULL && loaded->magic == app.now_playing_magic;
}

static void follow_record_colors(void)
{
    if (app.theme.appearance != APPEARANCE_SLEEVE || cover_tint.record == app.covers.full_record ||
        app.screens.home_art.unavailable || app_slide_running() || app_fade_running()) {
        return;
    }
    const ScreenModuleEntry *entry =
        screen_modules_use(&app.screens, screen_modules_playing(&app.screens));
    if (entry != NULL) {
        entry->art_update(&app.screens.home_art, app.now_ms);
    }
}

static bool screen_ready(const Screen *screen)
{
    if (screen == &app.screens.now_playing.screen) {
        return now_playing_ready();
    }
    if (screen == &app.screens.home.screen) {
        screen_modules_prepare_home(&app.screens);
        follow_record_colors();
    }
    ScreenModule module = screen_modules_of(&app.screens, screen);
    return module == SCREEN_MODULE_NONE || screen_modules_use(&app.screens, module) != NULL;
}

static bool modules_agree(const Screen *first, const Screen *second)
{
    ScreenModule one = screen_modules_of(&app.screens, first);
    ScreenModule other = screen_modules_of(&app.screens, second);
    return one == SCREEN_MODULE_NONE || other == SCREEN_MODULE_NONE || one == other;
}

CORE_SEAM void app_start_slide(Screen *leaving, int depth_before, uint32_t now_ms)
{
    if (app_top_screen() == leaving) {
        return;
    }
    app.slide.active = false;
    if (app.settings.settings.screen_transition == SCREEN_TRANSITION_OFF ||
        !modules_agree(leaving, app_top_screen())) {
        return;
    }
    bool deeper = screen_stack_depth(&app.stack) > depth_before;
    app.leaving = leaving;
    app_load_letters(app_top_screen());
    slide_start(&app.slide, now_ms, deeper ? SLIDE_FORWARD : SLIDE_BACK);
}

static const SettingsModuleEntry *settings_module(void)
{
    return (const SettingsModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_SETTINGS);
}

void app_explain_missing_screen(uint32_t now_ms)
{
    StringId text = hal_system_restart_pending() ? STR_RESTART_TO_FINISH : STR_SCREEN_MISSING;
    toast_show(&app.toast, i18n_text(text), now_ms);
}

CORE_COLD void app_cycle_gain(void)
{
    const SettingsModuleEntry *entry = settings_module();
    if (entry == NULL) {
        app_explain_missing_screen(app.now_ms);
    } else {
        entry->cycle_gain(&app.settings, &app.player, &app.toast);
    }
    app_settle_screens(app.now_ms);
}

void app_go_home(uint32_t now_ms)
{
    app_cancel_edits();
    app.slide.active = false;
    if (screen_stack_apply(&app.stack, screen_action_pop_to_root(), now_ms)) {
        app_screen_changed();
    }
    screen_ready(app_top_screen());
}

void app_settle_screens(uint32_t now_ms)
{
    if (!screen_ready(app_top_screen())) {
        app_explain_missing_screen(now_ms);
        app_go_home(now_ms);
    }
    if (app_slide_running() &&
        (!modules_agree(app.leaving, app_top_screen()) || !screen_ready(app.leaving))) {
        app.slide.active = false;
    }
}

bool app_top_owned(uint32_t now_ms)
{
    Screen *top = app_top_screen();
    if (app_slide_running() || top != &app.screens.now_playing.screen || !app_now_playing_owned()) {
        app_settle_screens(now_ms);
    }
    return app_top_screen() == top;
}

static Screen *next_top(ScreenAction action)
{
    switch (action.type) {
    case SCREEN_ACTION_PUSH:
    case SCREEN_ACTION_REPLACE:
        return action.target;
    case SCREEN_ACTION_POP:
        return screen_stack_below_top(&app.stack);
    case SCREEN_ACTION_POP_TO_ROOT:
    case SCREEN_ACTION_NONE:
        break;
    }
    return NULL;
}

static void cancel_work_left_behind(const Screen *next)
{
    ScreenModule module = next != NULL ? screen_modules_of(&app.screens, next) : SCREEN_MODULE_NONE;
    if (module == SCREEN_MODULE_NONE) {
        return;
    }
    if (app_mixtape_busy() && module != SCREEN_MODULE_VIEWS) {
        app_cancel_edits();
    }
    if (module != SCREEN_MODULE_LISTENING) {
        cancel_export();
    }
}

bool app_apply_action(ScreenAction action, uint32_t now_ms)
{
    Screen *next = next_top(action);
    if (app.themes.previewing && action.type != SCREEN_ACTION_NONE) {
        screen_modules_cancel_previews(&app.screens);
    }
    EqualizerUi *equalizer = &app.screens.modules.equalizer;
    bool eq_screen = app_top_screen() == &equalizer->browser.choice.screen ||
                     app_top_screen() == &equalizer->graphic.screen ||
                     app_top_screen() == &equalizer->parametric.screen ||
                     app_top_screen() == &equalizer->quick_settings.values.screen;
    if ((app_top_screen() == &app.screens.modules.settings.settings.choice.screen || eq_screen) &&
        (action.type == SCREEN_ACTION_POP || action.type == SCREEN_ACTION_POP_TO_ROOT ||
         (next != NULL && next != app_top_screen()))) {
        screen_modules_cancel_previews(&app.screens);
    }
    cancel_work_left_behind(next);
    if (discovery_is_top() &&
        ((next != NULL && next != &app.screens.modules.library.discovery.screen) ||
         action.type == SCREEN_ACTION_POP_TO_ROOT)) {
        cancel_discovery();
    }
    if (next == NULL || screen_ready(next)) {
        return screen_stack_apply(&app.stack, action, now_ms);
    }
    app_explain_missing_screen(now_ms);
    if (action.type == SCREEN_ACTION_POP) {
        app_go_home(now_ms);
    } else {
        app_settle_screens(now_ms);
    }
    return false;
}

static bool may_show_now_playing(void)
{
    Screen *top = app_top_screen();
    return app.player.has_track && app.player.state == PLAYER_PLAYING &&
           top != &app.screens.now_playing.screen && !top->stays_on_wake;
}

void app_show_now_playing(uint32_t now_ms)
{
    if (may_show_now_playing() &&
        app_apply_action(screen_action_push(&app.screens.now_playing.screen), now_ms)) {
        app_screen_changed();
    }
}

static void update_screen(uint32_t now_ms)
{
    app_top_owned(now_ms);
    Screen *screen = app_top_screen();
    if (screen->update != NULL) {
        screen->update(screen->context, now_ms);
        app.render_wanted |= screen->redraw;
        screen->redraw = false;
    }
}

static void open_covers(void)
{
    cover_cache_open(&app.covers, &app.library.library);
    cover_tint.record = 0;
    cover_tint.tinted = false;
}

CORE_COLD static void start_playback(bool cold_start)
{
    flush_listening();
    app.listening_loaded = false;
    library_store_open(&app.library);
    int steps = app.player.wired_steps;
    player_init(&app.player, &app.library.library);
    settings_store_restore_playback(&app.settings, &app.player, hal_clock_microseconds());
    player_restore(&app.player, cold_start);
    int saved = 2 * app.settings.settings.volume;
    bool half = steps == saved + 1 && app.settings.settings.fine_volume;
    player_set_wired_steps(&app.player, half ? steps : saved);
    favorites_store_load(&app.favorites, &app.library.library);
    spoken_store_load(&app.spoken, &app.library.library);
    player_set_resume(&app.player, spoken_store_resume(&app.spoken));
    open_covers();
}

static void follow_appearance(void)
{
    const Settings *shown = preview_settings();
    if (shown->orientation != app.shown_orientation) {
        app_apply_orientation(shown->orientation);
    }
    AppearanceTheme appearance = app.themes.stored || app.themes.previewing
                                     ? (AppearanceTheme)app.themes.shown_base
                                     : shown->appearance;
    default_theme_set_appearance(&app.theme, appearance);
    default_theme_set_accent(&app.theme, shown->accent);
    theme_runtime_apply(&app.themes, &app.theme);
    notice_theme.colors = app.theme.colors;
    notice_theme.horizon = app.theme.horizon;
    notice_theme.header_rule = app.theme.header_rule;
    default_theme_set_text_size(&app.theme, shown->text_size);
    default_theme_set_status_bar(&app.theme, shown->status_bar_compact);
    app.theme.hide_hints = !shown->button_hints;
    app.theme.covers_across = shown->covers_across;
    app.theme.marquee.once = !shown->everscroll;
    notice_theme.marquee.once = !shown->everscroll;
}

static void start_hardware(uint32_t now_ms)
{
    power_policy_init(&app.power, settings_screen_timeout_ms(&app.settings.settings), now_ms);
    power_policy_set_auto_off(&app.power, settings_auto_off_ms(&app.settings.settings), now_ms);
    settings_store_apply_hardware(&app.settings.settings);
    app_set_display(true);
}

static void open_start_screen(uint32_t start, uint32_t now_ms)
{
    Screen *path[START_PATH_CAPACITY];
    int count = app_screens_start_path(&app.screens, (StartScreen)start, path);
    for (int index = 0; index < count; index++) {
        app_apply_action(screen_action_push(path[index]), now_ms);
    }
}

CORE_COLD void app_hold_back(uint32_t now_ms)
{
    app_go_home(now_ms);
    if (app.settings.settings.hold_back_opens_start) {
        open_start_screen(app.settings.settings.start_screen, now_ms);
        app_screen_changed();
    }
}

CORE_COLD static void build_screens(uint32_t now_ms)
{
    static const AppScreensContext INITIAL_CONTEXT = {
        .options = &app.options,
        .styled_theme = &app.theme,
        .themes = &app.themes,
        .store = &app.library,
        .player = &app.player,
        .spoken = &app.spoken,
        .settings = &app.settings,
        .headphones = &app.headphones,
        .favorites = &app.favorites,
        .power = &app.power,
        .toast = &app.toast,
        .covers = &app.covers,
        .rescan_requested = &app.rescan_full,
        .covers_requested = &app.covers_requested,
        .language_requested = &app.language_requested,
        .bluetooth = &app.bluetooth,
        .listening = &app.listening,
        .motion = &app.motion,
#ifdef ECHO_DEVICE_OVERLAYS
        .stack = &app.stack,
#endif
    };
    AppScreensContext context = INITIAL_CONTEXT;
    context.theme = app_board_theme();
    Screen *root = app_screens_init(&app.screens, context);
    app.slide.active = false;
    screen_stack_init(&app.stack, root, now_ms);
}

static void start_screens(uint32_t now_ms)
{
    build_screens(now_ms);
    open_start_screen(app.settings.settings.start_screen, now_ms);
    app_screen_changed();
}

static void change_language(uint32_t now_ms)
{
    Settings *settings = &app.settings.settings;
    language_load(settings->language);
    app.toast.visible = false;
    build_screens(now_ms);
    const SettingsModuleEntry *module = settings_module();
    if (module == NULL) {
        app_explain_missing_screen(now_ms);
    } else {
        app_apply_action(screen_action_push(module->language_row(&app.screens)), now_ms);
    }
    app_use_screen_key_behaviors();
    if (!language_is(settings->language)) {
        StringBuilder code = string_builder_make(settings->language, sizeof settings->language);
        string_builder_append(&code, i18n_code());
        app_save_settings();
        toast_show(&app.toast, i18n_text(STR_LANGUAGE_FAILED), now_ms);
    }
}

CORE_COLD static void load_unread_stores(void)
{
    if (app.favorites.unread) {
        favorites_store_load(&app.favorites, &app.library.library);
    }
    if (app.spoken.unread) {
        spoken_store_load(&app.spoken, &app.library.library);
    }
}

CORE_COLD static void report_card_files(CardFilesReport files, uint32_t now_ms)
{
    if (files.headphones_created && app.headphones.load == STORE_UNREADABLE) {
        app.headphones.file.needs_reload = false;
        app.headphones.load = STORE_EMPTY;
        app.headphones.active = headphone_audio_defaults();
        hal_audio_set_headphones(app.headphones.active);
        player_set_volume(&app.player, PLAYER_OUTPUT_WIRED, app.settings.settings.volume);
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
    if (files.card_full) {
        toast_show(&app.toast, i18n_text(STR_STORAGE_FULL), now_ms);
        debug_loop_event(DEBUG_EVENT_STORAGE, DEBUG_STORAGE_FULL);
    }
    load_unread_stores();
    CardStartScan scan =
        card_files_start_scan(files.library_created, app.library.available, app.library_rebuilt);
    if (scan.checked) {
        app.covers_pending = scan.covers_pending;
    }
    if (scan.rescan) {
        app.rescan_requested = true;
        app.rescan_stops = scan.rescan_stops;
    }
    app.music_check_requested |= scan.check_music;
}

CORE_COLD static void start_app(bool power_on)
{
    text_clear_missing_cjk();
    extra_font_open(&app.extra_font);
#ifdef ECHO_USB_OVERLAY_RENDERER
    app.usb_renderer = NULL;
#else
    app.usb_renderer = usb_screen_draw;
#endif
    uint32_t now_ms = hal_clock_milliseconds();
    app_init_key_tracker();
    frame_stats_reset(&app.frame_stats);
    frame_stats_reset(&app.update_stats);
    frame_stats_reset(&app.draw_stats);
    frame_stats_reset(&app.send_stats);
    app.pacer = (FramePacer){0};
    app.standby = (Standby){0};
    app.options = (AppOptions){.show_frame_time = false, .ignore_power_taps = false};
    app.toast = (Toast){.visible = false};
    app.powered_off = false;
    app.charging = false;
    app.usb_chooser_charging = false;
    app.usb_chooser = NULL;
    app.saying_goodbye = false;
    app.goodbye_text = STR_GOODBYE;
    low_battery_init(&app.low_battery);
    app.battery_check_ms = now_ms;
    app.splash = (Fade){.active = false};
    app.now_ms = now_ms;
    app.prepare_pending = true;
    app.startup_pending = power_on;
    app.prepare_index = 0;
    app.prepare_report = (CardFilesReport){0};
    app.theme = BOARD_THEME;
    app_apply_orientation(app.settings.settings.orientation);
    (void)hal_system_settle_user_state(false);
    settings_store_reload(&app.settings);
    language_load(app.settings.settings.language);
    app.headphones_chosen = 0;
    headphone_store_load(&app.headphones);
    theme_runtime_close(&app.themes);
    app.themes = (ThemeRuntime){.file = {.handle = -1}};
    start_playback(power_on);
    uint8_t selection;
    if (hal_internal_file_read(THEME_SELECTION_PATH, &selection, 1)) {
        const ViewsModuleEntry *themes = hal_system_load_module(SCREEN_MODULE_VIEWS);
        if (themes != NULL) {
            themes->theme_boot(&app.themes);
        }
    }
    app.screens.bound_modules = 0;
    app_apply_orientation(app.settings.settings.orientation);
    follow_appearance();
    start_hardware(now_ms);
    if (!power_on) {
        bluetooth_link_resume(&app.bluetooth, &app.toast, now_ms);
    }
    start_screens(now_ms);
    app_note_listeners();
    app.volume_lowered = false;
    if (hal_power_take_usb_start()) {
        app_start_charging();
    } else if (power_on) {
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
}

int16_t app_clock_offset(void)
{
    return app.settings.settings.clock_offset_minutes;
}

CORE_SEAM CORE_COLD bool app_store_clock_offset(int16_t offset, bool from_storage)
{
    if (from_storage) {
        settings_store_reload(&app.settings);
    } else {
        app_capture_settings();
    }
    bool saved = settings_store_set_clock_offset(&app.settings, offset);
    if (!saved) {
        toast_show(&app.toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
    }
    return saved;
}

CORE_SEAM void app_start(void)
{
    app.library_rebuilt = false;
    app.font_hint_shown = false;
#if BOARD_DISPLAY_PORTRAIT
    app.settings.settings.orientation = ORIENTATION_DEFAULT;
#endif
    start_app(true);
    app.listening.boot = (ListeningBoot){.pending = true};
}

CORE_SEAM void app_start_after_storage(void)
{
    start_app(false);
}

void app_reset_for_test(void)
{
    font_pack_detach_extra();
    app = (AppState){0};
}

void app_release_usb_glyphs(void)
{
    if (!hal_system_restart_pending()) {
        font_pack_hold(FONT_PACK_HOLD_NONE);
    }
}

static void show_work_count(bool first, StringId title, StringId pattern, uint32_t count,
                            uint32_t second)
{
    static uint32_t shown_ms;
    uint32_t now_ms = hal_clock_milliseconds();
    hal_bluetooth_service();
    if (!first && !deadline_elapsed(now_ms, shown_ms, APP_RESCAN_PROGRESS_MS)) {
        app_animate_notice();
        return;
    }
    shown_ms = now_ms;
    char text[APP_NOTICE_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, pattern, count, second);
    app_show_notice(i18n_text(title), text);
}

static void show_rescan_progress(uint32_t files, uint32_t tracks)
{
    show_work_count(files <= 1, STR_SCANNING, STR_SCAN_TRACKS, tracks, 0);
}

static void show_build_progress(uint32_t phase, uint32_t percent)
{
    static const StringId PHASE_TEXT[] = {STR_SCAN_SORTING, STR_SCAN_PLAYLISTS, STR_SCAN_SAVING};
    show_work_count(percent == 0, STR_SCANNING, PHASE_TEXT[phase % 3u], percent, 0);
}

CORE_COLD static void show_cover_progress(uint32_t done, uint32_t total)
{
    show_work_count(done == 0 || done == total, STR_BUILDING_COVERS, STR_COVERS_PROGRESS, done,
                    total);
}

static void explain_missing_font(uint32_t now_ms)
{
    if (app.font_hint_shown || app.toast.visible || !app.display_on || !text_missing_cjk_seen()) {
        return;
    }
    text_clear_missing_cjk();
    ScreenModule module = screen_modules_of(&app.screens, app_top_screen());
    if ((module == SCREEN_MODULE_PLAYING || module == SCREEN_MODULE_STAGE) &&
        !font_pack_extra_attached()) {
        char text[TOAST_TEXT_BYTES];
        StringBuilder message = string_builder_make(text, sizeof text);
        i18n_format_text(&message, STR_CJK_NEEDS_FONT, MUSIC_FONT_URL);
        toast_show(&app.toast, text, now_ms);
        app.font_hint_shown = true;
    }
}

static void explain_refusals(uint32_t now_ms)
{
    static char text[APP_TOAST_TEXT_CAPACITY];
    uint32_t count = app.player.refusal_count;
    bool fresh = count > app.shown_refusals;
    app.shown_refusals = count;
    if (fresh) {
        player_refusal_text(app.player.refusal, text, sizeof text);
        toast_show(&app.toast, text, now_ms);
    }
}

CORE_SEAM CORE_COLD bool walk_music(uint32_t files)
{
    const ParametricModuleEntry *module =
        (const ParametricModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_EQUALIZER);
    app.music_unchecked = module == NULL;
    return module != NULL && module->music_walk(files);
}

__attribute__((noinline)) static void log_scan(DebugScanPhase phase, uint32_t number)
{
    debug_loop_event(DEBUG_EVENT_SCAN,
                     (uint32_t)phase << DEBUG_SCAN_PHASE_SHIFT | (number & DEBUG_SCAN_NUMBER_MASK));
}

CORE_COLD static RescanOutcome run_covers_pass(uint32_t first_album,
                                               void (*progress)(uint32_t done, uint32_t total),
                                               char *text, uint32_t capacity)
{
    if (app.player.loaded) {
        app_release_audio();
    }
    hal_audio_release();
    hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    log_scan(DEBUG_SCAN_COVERS, first_album);
    RescanOutcome outcome = library_rescan_covers(first_album, progress, text, capacity);
    app_use_wanted_clock();
    app.covers_album = (uint16_t)outcome.covers.next_album;
    bool stopped = outcome.cover_result == SCAN_STOPPED;
    app.covers_pending = stopped;
    log_scan(stopped ? DEBUG_SCAN_COVERS_STOPPED : DEBUG_SCAN_COVERS_DONE,
             stopped ? app.covers_album : outcome.covers.covers);
    open_covers();
    uint32_t now_ms = hal_clock_milliseconds();
    if (stopped) {
        app.power.last_activity_ms = now_ms;
    }
    app_settle_screens(now_ms);
    app.render_wanted = true;
    return outcome;
}

void app_continue_covers(uint32_t now_ms)
{
    bool idle = deadline_elapsed(now_ms, app.power.last_activity_ms, APP_COVERS_IDLE_MS);
    bool rested = !app.player.loaded ||
                  (app.player.state == PLAYER_PAUSED &&
                   deadline_elapsed(now_ms, app.player.paused_since_ms, APP_COVERS_PAUSED_MS));
    if (!app.covers_pending || !idle || !rested || debug_runner_active() || hal_input_waiting() ||
        hal_system_usb_connect_pending() ||
        ((app.charging || app.power.standby_active) && !hal_power_cable())) {
        return;
    }
    char message[APP_TOAST_TEXT_CAPACITY];
    (void)run_covers_pass(app.covers_album, NULL, message, sizeof message);
}

CORE_COLD static void run_covers_manual(void)
{
    app.covers_requested = false;
    app_show_working_notice(STR_BUILDING_COVERS, i18n_text(STR_SCAN_STARTING), WIRE_SHAPE_DISC);
    char message[APP_TOAST_TEXT_CAPACITY];
    RescanOutcome outcome = run_covers_pass(app.covers_pending ? app.covers_album : 0,
                                            show_cover_progress, message, sizeof message);
    app_wake();
    toast_show(&app.toast, outcome.message, hal_clock_milliseconds());
}

CORE_COLD static void run_rescan(void)
{
    bool loaded = app.player.loaded;
    app_release_audio();
    if (!loaded) {
        player_save(&app.player);
    }
    hal_audio_release();
    app_show_working_notice(STR_SCANNING, i18n_text(STR_SCAN_STARTING), WIRE_SHAPE_DISC);
    RescanProgress progress = {show_rescan_progress, show_build_progress};
    log_scan(DEBUG_SCAN_START, 0);
    hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    uint32_t stops = app.rescan_stops | (app.rescan_full ? SCAN_FULL_REQUEST : 0);
    app.rescan_stops = 0;
    app.rescan_flags = 0;
    char message[TOAST_TEXT_BYTES];
    RescanOutcome outcome = library_rescan_run(progress, stops, message, sizeof message);
    app_use_wanted_clock();
    if (outcome.result == SCAN_OK) {
        (void)walk_music(outcome.stats.files);
        app.library_rebuilt = true;
        bool charging = app.charging;
        start_app(false);
        if (charging) {
            app_start_charging();
        }
        app.covers_pending = true;
        app.covers_album = 0;
        log_scan(DEBUG_SCAN_LIBRARY, outcome.stats.tracks);
    } else {
        debug_loop_event(DEBUG_EVENT_STORAGE, DEBUG_STORAGE_SCAN_FAILED + (uint32_t)outcome.result);
    }
    app_wake();
    toast_show(&app.toast, outcome.message, hal_clock_milliseconds());
}

void app_leave_storage(void)
{
    extra_font_close(&app.extra_font);
    flush_listening();
    listening_store_detach(&app.listening);
    app.listening_loaded = false;
}

void app_release_audio(void)
{
    flush_session_edits();
    app_save_settings();
    player_release_output(&app.player);
}

void app_bluetooth_off(void)
{
    app.standby.bluetooth_enabled = false;
    bluetooth_link_power_off(&app.bluetooth);
}

void app_bluetooth_standby(void)
{
    if (app.standby.active) {
        app.standby.bluetooth_enabled |= app.bluetooth.restarting;
        bluetooth_link_sleep(&app.bluetooth);
    } else if (app.standby.bluetooth_enabled) {
        bluetooth_link_wake(&app.bluetooth, app.standby.wake_ms);
    }
}

void app_reload(StringId toast)
{
    app.reload_pending = true;
    toast_show(&app.toast, i18n_text(toast), hal_clock_milliseconds());
    app.listening_loaded = false;
}

static void commit_dac_headphones(void)
{
    const SettingsModuleEntry *entry = app.headphones_chosen != 0 ? settings_module() : NULL;
    if (entry != NULL) {
        entry->dac_headphones(&app.headphones, (uint8_t)(app.headphones_chosen - 1), &app.player,
                              &app.settings);
    }
    app.headphones_chosen = 0;
}

void app_request_rescan(void)
{
    app.rescan_manual = true;
}

void app_note_internal_music_written(void)
{
    music_check_bump_generation();
}

void app_request_rescan_if_music_changed(void)
{
    default_theme_invalidate(&app.theme);
    app.music_check_requested = true;
}

static bool prepare_step(void)
{
    bool finished = false;
    bool pause =
        card_files_prepare_step(&app.prepare_index, &app.prepare_report, app.charging, &finished);
    if (finished) {
        app.prepare_pending = false;
        report_card_files(app.prepare_report, hal_clock_milliseconds());
    }
    return pause;
}

bool app_preparing(void)
{
    return app.prepare_pending;
}

static const DebugAppHooks DEBUG_APP_HOOKS = {.power = &app.power,
                                              .player = &app.player,
                                              .screens = &app.screens,
                                              .settings = &app.settings,
                                              .charging = &app.charging,
                                              .rescan_manual = &app.rescan_manual,
                                              .rescan_requested = &app.rescan_full,
                                              .render_urgent = &app.render_urgent,
                                              .stop_charging = app_stop_charging,
                                              .settle = app_settle_screens,
                                              .apply = app_apply_action,
                                              .open_start = open_start_screen,
                                              .changed = app_screen_changed,
                                              .frame = app_frame_debug_screenshot};

void app_combo_screenshot(void)
{
#ifdef ECHO_DEBUG_LOOP
    DebugScreenshot shot = {.slot = 0};
    app_frame_debug_screenshot(&shot);
    debug_runner_screenshot(&shot);
#endif
}

static void run_debug_script(uint32_t now_ms)
{
    debug_runner_step(
        now_ms,
        (DebugRunnerView){app_fade_running(), app.display_on, app.keys.states[KEY_POWER].held},
        &DEBUG_APP_HOOKS);
}

static void push_destination(Screen *destination, uint32_t now_ms)
{
    if (destination != NULL && app_apply_action(screen_action_push(destination), now_ms)) {
        app_screen_changed();
        app.render_urgent = true;
    }
}

static void service_discovery(uint32_t now_ms)
{
    if (!discovery_is_top()) {
        return;
    }
    const LibraryModuleEntry *module =
        (const LibraryModuleEntry *)screen_modules_use(&app.screens, SCREEN_MODULE_LIBRARY);
    if (module == NULL || module->step == NULL) {
        return;
    }
    module->step(&app.screens, now_ms);
    DiscoveryScreen *screen = &app.screens.modules.library.discovery;
    Screen *destination = screen->destination;
    screen->destination = NULL;
    push_destination(destination, now_ms);
}

static bool postpone_rescan(void)
{
    if (!app.settings.settings.manual_scan || app.rescan_manual || app.rescan_flags ||
        hal_system_restart_pending() || !app.library.available ||
        !library_store_open(&app.library) ||
        library_fingerprint(&app.library.library) != app.player.fingerprint) {
        return false;
    }
    toast_show(&app.toast, i18n_text(STR_SCAN_LATER), hal_clock_milliseconds());
    return true;
}

static bool service_background_jobs(void)
{
    if (app.prepare_pending && prepare_step()) {
        return true;
    }
    if (!app.listening_loaded && !app.prepare_pending) {
        listening_store_load(&app.listening, &app.library.library);
        app.listening_loaded = true;
    }
    if (app.music_check_requested || app.rescan_manual) {
        app.music_check_requested = false;
        if (postpone_rescan()) {
            return false;
        }
        bool changed =
            hal_system_restart_pending() || (app.rescan_manual && walk_music(MUSIC_WALK_MANUAL));
        if (!changed) {
            app_show_working_notice(STR_MUSIC, i18n_text(STR_CHECKING_MUSIC), WIRE_SHAPE_DISC);
            changed = walk_music(MUSIC_WALK_CHECK) || !library_store_open(&app.library);
        }
        if (changed) {
            app_show_notice(i18n_text(STR_MUSIC), i18n_text(STR_CHECK_CHANGED));
            app.rescan_requested = true;
            app.rescan_stops = 0;
        } else if (app.rescan_manual) {
            log_scan(DEBUG_SCAN_UP_TO_DATE, 0);
            toast_show(&app.toast,
                       i18n_text(app.music_unchecked ? STR_SCREEN_MISSING : STR_LIBRARY_UP_TO_DATE),
                       hal_clock_milliseconds());
        }
        app.rescan_manual = false;
        app.power.last_activity_ms = hal_clock_milliseconds();
    }
    if (app.rescan_flags != 0) {
        run_rescan();
        return true;
    }
    if (app.covers_requested && !hal_input_waiting()) {
        run_covers_manual();
        return true;
    }
    if (app.language_requested) {
        app.language_requested = false;
        change_language(hal_clock_milliseconds());
    }
    return false;
}

CORE_SEAM void app_step(void)
{
    if (app.powered_off) {
        return;
    }
    if (app.startup_pending) {
        app.startup_pending = false;
        if (!app.charging) {
            bluetooth_link_resume(&app.bluetooth, &app.toast, hal_clock_milliseconds());
        }
    }
    if (!app.power.standby_active && service_background_jobs()) {
        return;
    }
    uint32_t started_us = hal_clock_microseconds();
    uint32_t now_ms = hal_clock_milliseconds();
    app.now_ms = now_ms;
    hal_audio_service();
    player_catch_up(&app.player);
    hal_bluetooth_service();
    run_debug_script(now_ms);
    if (!app.charging && !app.power.standby_active) {
        continue_mixtape(now_ms);
        app_settle_screens(now_ms);
    }
    bool input_complete = app_read_input();
    app_read_headset();
    app_update_key_repeat_timing();
    if (input_complete) {
        key_tracker_update(&app.keys, now_ms);
    }
    if (!app.power.standby_active && key_lock_update(&app.lock, now_ms)) {
        toast_show(&app.toast,
                   i18n_text(app.lock.locked ? STR_BUTTONS_LOCKED : STR_BUTTONS_UNLOCKED), now_ms);
        if (!app.display_on) {
            power_policy_wake(&app.power, now_ms);
            app_set_display(true);
        }
    }
    if (app.charging) {
        app_charge_step(now_ms);
        return;
    }
    if (app_fade_running()) {
        app_drain_key_events();
    } else {
        debug_loop_boot(DEBUG_BOOT_INTERACTIVE);
        app_dispatch_key_events(now_ms);
    }
    if (app.power.standby_active) {
        if (app.usb_power) {
            app_continue_covers(now_ms);
        }
        app_update_power(now_ms);
        return;
    }
    if (app.reload_pending) {
        Toast toast = app.toast;
        app.reload_pending = false;
        app.rescan_flags = 0;
        app.music_check_requested = false;
        bool restored = hal_system_settle_user_state(true);
        start_app(false);
        toast_show(&app.toast, restored ? toast.text : i18n_text(STR_RESTORE_FAILED),
                   hal_clock_milliseconds());
        return;
    }
    if (app.saying_goodbye && fade_finished(&app.goodbye, app.now_ms)) {
        app_finish_shut_down();
    }
    if (!app.powered_off) {
        player_update(&app.player, now_ms);
        ListeningObservation seen = listening_observation();
        if (app.listening_loaded) {
            listening_store_follow(&app.listening, seen, now_ms);
        }
        app_follow_listeners();
        bluetooth_link_step(&app.bluetooth, &app.player, now_ms);
        spoken_store_follow(&app.spoken, seen.status, now_ms);
        hal_audio_set_effects(listening_effects_choose(
            &app.settings.settings, &app.headphones.profiles, app.player.spoken));
        explain_refusals(now_ms);
        debug_loop_follow(now_ms, &app.player);
        app_update_power(now_ms);
    }
    app_follow_scrub(now_ms);
    if (app.powered_off || app.charging) {
        return;
    }
    toast_update(&app.toast, now_ms);
    app_explain_lowered_volume(now_ms);
    app_top_owned(now_ms);
    if (!app.saying_goodbye) {
        if (app.display_on) {
            follow_appearance();
        }
        update_screen(now_ms);
    }
    app_follow_usb_chooser(now_ms);
    if (app.charging) {
        return;
    }
    commit_dac_headphones();
    service_discovery(now_ms);
    app_continue_covers(now_ms);
    Screen *destination;
    while ((destination = app_screens_take_destination(&app.screens, app_top_screen())) != NULL) {
        push_destination(destination, now_ms);
    }
    explain_missing_font(now_ms);
    app_compose_toast();
    app_render_when_due(now_ms, started_us);
    wire_motion_end(&app.motion, &app.notice);
    app_top_owned(now_ms);
    app_animate(app.display_on && !app_fade_running() && !app_slide_running());
}

void app_resume_after_usb(void)
{
    bool locked = app.lock.locked;
    key_tracker_release_all(&app.keys);
    app.lock = (KeyLock){.locked = locked};
    app.raw_held = 0;
    app.loader_keys = false;
    app.chord = (KeyChord){.allowed = false};
    key_crossing_reset(&app.crossing);
    app.render_urgent = true;
    app_wake();
}

const char *app_screen_title(void)
{
    return app_top_screen()->title;
}

int app_screen_depth(void)
{
    return screen_stack_depth(&app.stack);
}

void app_stop(void)
{
    if (!app.powered_off) {
        app_save_session();
    }
}

PlayerStatus app_player_status(void)
{
    return player_status(&app.player);
}

const char *app_toast_text(void)
{
    return app.toast.visible ? app.toast.text : NULL;
}

const char *app_diagnostics_value(int index)
{
    if (screen_modules_use(&app.screens, APP_ABOUT_MODULE) == NULL) {
        return NULL;
    }
    const MenuItem *item = &app_screens_about(&app.screens)->diagnostics_items[index];
    return item->value != NULL ? item->value(item->context) : NULL;
}
