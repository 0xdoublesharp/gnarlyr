#include "app_state.h"

#include <stddef.h>
#include <stdint.h>

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "cover_tint.h"
#include "debug_loop_internal.h"
#include "hal/display.h"
#include "hal/system.h"
#include "language.h"
#include "modules/modules.h"

__attribute__((noinline)) const void *app_use_module(ScreenModule module)
{
    return screen_modules_use(&app_screens, module);
}

__attribute__((noinline)) static const ScreenModuleEntry *use_playing_module(void)
{
    return (const ScreenModuleEntry *)app_use_module(screen_modules_playing(&app_screens));
}

__attribute__((noinline)) static bool module_bound(ScreenModule module)
{
    return (app_screens.bound_modules & (1u << (unsigned)module)) != 0;
}

__attribute__((noinline)) static bool bound_top(ScreenModule module, const Screen *screen)
{
    return module_bound(module) && app_top_screen() == screen;
}

__attribute__((noinline)) static bool push_screen(Screen *screen, uint32_t now_ms)
{
    return app_apply_action(screen_action_push(screen), now_ms);
}

Screen *app_top_screen(void)
{
    return screen_stack_top(&app.stack);
}

Rect app_whole_screen(void)
{
    const ThemeMetrics *metrics = &app.theme.metrics;
    return (Rect){0, 0, metrics->screen_width, metrics->screen_height};
}

bool app_mixtape_busy(void)
{
    return module_bound(SCREEN_MODULE_VIEWS) && app_screens.modules.views.mixtapes.stage != 0;
}

static bool discovery_is_top(void)
{
    const Screen *top = app_top_screen();
    const DiscoveryScreen *discovery = &app_screens.modules.library.discovery;
    return module_bound(SCREEN_MODULE_LIBRARY) &&
           (top == &discovery->screen || top == &discovery->info_screen);
}

static void cancel_discovery(void)
{
    DiscoveryScreen *screen = &app_screens.modules.library.discovery;
    if (!discovery_is_top() && screen->request == DISCOVERY_REQUEST_NONE && !screen->saving_tags) {
        return;
    }
    const LibraryModuleEntry *module =
        (const LibraryModuleEntry *)app_use_module(SCREEN_MODULE_LIBRARY);
    if (module != NULL && module->cancel != NULL) {
        module->cancel(&app_screens);
    }
}

static void cancel_export(void)
{
    if (!bound_top(SCREEN_MODULE_LISTENING, &app_screens.modules.listening.listening.screen)) {
        return;
    }
    const ListeningModuleEntry *module =
        (const ListeningModuleEntry *)app_use_module(SCREEN_MODULE_LISTENING);
    if (module != NULL) {
        module->cancel(&app_screens);
    }
}

const Settings *app_preview_settings(void)
{
    SettingsScreens *screens = &app_screens.modules.settings.settings;
    if (bound_top(SCREEN_MODULE_SETTINGS, &screens->choice.screen)) {
        return screens->preview_settings(screens, true);
    }
    QuickSettingsScreen *quick = &app_screens.modules.equalizer.quick_settings;
    if (quick->values_title == STR_BRIGHTNESS && app_top_screen() == &quick->values.screen) {
        uint8_t level = (uint8_t)(quick->values.list.selected + SETTINGS_BRIGHTNESS_MIN);
        uint8_t shown = quick->previewed != 0 ? quick->previewed : app_settings.settings.brightness;
        if (level != shown) {
            quick->previewed = level;
            hal_display_set_brightness(level);
        }
    }
    return &app_settings.settings;
}

void app_cancel_edits(void)
{
    screen_modules_cancel_previews(&app_screens);
    cancel_discovery();
    cancel_export();
    if (app_mixtape_busy()) {
        const ViewsModuleEntry *module =
            (const ViewsModuleEntry *)app_use_module(SCREEN_MODULE_VIEWS);
        if (module != NULL && module->cancel != NULL) {
            module->cancel(&app_screens.modules.views.mixtapes);
        }
    }
    player_queue_cancel(&app_player);
}

void app_continue_mixtape(uint32_t now_ms)
{
    if (app_mixtape_busy() && app_top_screen() != &app_screens.modules.views.mixtapes.screen) {
        const ViewsModuleEntry *module =
            (const ViewsModuleEntry *)app_use_module(SCREEN_MODULE_VIEWS);
        if (module != NULL && module->step != NULL) {
            module->step(&app_screens.modules.views.mixtapes, now_ms);
        }
    }
}

void app_screen_changed(void)
{
    if (app_top_screen() != &app_screens.now_playing.screen) {
        app_screens.now_playing.quick.action = QUICK_CLOSED;
    }
#if BOARD_INPUT_HAS_WHEEL
    app_input_state.back_side = 0;
#endif
    app_use_screen_key_behaviors();
    debug_loop_screen(app_top_screen()->title, screen_stack_depth(&app.stack));
}

static bool now_playing_ready(void)
{
    if (app_top_screen() == &app_screens.now_playing.screen && app.now_playing_magic == 0 &&
        app.now_playing_retry_ms != 0 && !deadline_reached(app.now_ms, app.now_playing_retry_ms)) {
        return true;
    }
    const PlayingModuleEntry *entry = (const PlayingModuleEntry *)use_playing_module();
    if (entry != NULL) {
        entry->now_playing_attach(&app_screens.now_playing);
        app.now_playing_magic = entry->module.magic;
    } else {
        now_playing_fallback_attach(&app_screens.now_playing);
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
    if (app.theme.appearance != APPEARANCE_SLEEVE || cover_tint.record == app_covers.full_record ||
        app_screens.home_art.unavailable || app_slide_running() || app_fade_running()) {
        return;
    }
    const ScreenModuleEntry *entry = use_playing_module();
    if (entry != NULL) {
        entry->art_update(&app_screens.home_art, app.now_ms);
    }
}

static bool screen_ready(const Screen *screen)
{
    if (screen == &app_screens.now_playing.screen) {
        return now_playing_ready();
    }
    if (screen == &app_screens.home.screen) {
        screen_modules_prepare_home(&app_screens);
        follow_record_colors();
    }
    ScreenModule module = screen_modules_of(&app_screens, screen);
    return module == SCREEN_MODULE_NONE || app_use_module(module) != NULL;
}

static bool modules_agree(const Screen *first, const Screen *second)
{
    ScreenModule one = screen_modules_of(&app_screens, first);
    ScreenModule other = screen_modules_of(&app_screens, second);
    return one == SCREEN_MODULE_NONE || other == SCREEN_MODULE_NONE || one == other;
}

CORE_SEAM void app_start_slide(Screen *leaving, int depth_before, uint32_t now_ms)
{
    if (app_top_screen() == leaving) {
        return;
    }
    app_render_state.slide.active = false;
    if (app_settings.settings.screen_transition == SCREEN_TRANSITION_OFF ||
        !modules_agree(leaving, app_top_screen())) {
        return;
    }
    bool deeper = screen_stack_depth(&app.stack) > depth_before;
    app_render_state.leaving = leaving;
    app_load_letters(app_top_screen());
    slide_start(&app_render_state.slide, now_ms, deeper ? SLIDE_FORWARD : SLIDE_BACK);
}

const SettingsModuleEntry *app_settings_module(void)
{
    return (const SettingsModuleEntry *)app_use_module(SCREEN_MODULE_SETTINGS);
}

CORE_COLD void app_explain_missing_screen(uint32_t now_ms)
{
    app_show_toast_id_at(hal_system_restart_pending() ? STR_RESTART_TO_FINISH : STR_SCREEN_MISSING,
                         now_ms);
}

CORE_COLD static bool cycle_gain_blocked(void)
{
    enum {
        BLOCKED = (1u << SCREEN_MODULE_SETTINGS) | (1u << SCREEN_MODULE_LIBRARY) |
            (1u << SCREEN_MODULE_LISTENING) | (1u << SCREEN_MODULE_EQUALIZER) |
            (1u << SCREEN_MODULE_TRIAL)
    };
    ScreenModule module = screen_modules_of(&app_screens, app_top_screen());
    return app_mixtape_busy() || app.themes.previewing ||
           app_screens.modules.library.discovery.request != DISCOVERY_REQUEST_NONE ||
           ((1u << (unsigned)module) & BLOCKED) != 0;
}

CORE_COLD void app_cycle_gain(void)
{
    if (cycle_gain_blocked()) {
        return;
    }
    const SettingsModuleEntry *entry = app_settings_module();
    if (entry == NULL) {
        app_explain_missing_screen(app.now_ms);
    } else {
        entry->cycle_gain(&app_settings, &app_player, &app.toast);
    }
    app_settle_screens(app.now_ms);
}

void app_go_home(uint32_t now_ms)
{
    app_cancel_edits();
    app_render_state.slide.active = false;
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
    if (app_slide_running() && (!modules_agree(app_render_state.leaving, app_top_screen()) ||
                                !screen_ready(app_render_state.leaving))) {
        app_render_state.slide.active = false;
    }
}

bool app_top_owned(uint32_t now_ms)
{
    Screen *top = app_top_screen();
    if (app_slide_running() || top != &app_screens.now_playing.screen || !app_now_playing_owned()) {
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
    ScreenModule module = next != NULL ? screen_modules_of(&app_screens, next) : SCREEN_MODULE_NONE;
    if (module != SCREEN_MODULE_LISTENING) {
        cancel_export();
    }
    if (module == SCREEN_MODULE_NONE) {
        return;
    }
    if (app_mixtape_busy() && module != SCREEN_MODULE_VIEWS) {
        app_cancel_edits();
    }
}

_Static_assert(offsetof(AppModuleScreens, settings.settings.choice.screen) <= UINT16_MAX &&
                   offsetof(AppModuleScreens, equalizer.browser.choice.screen) <= UINT16_MAX &&
                   offsetof(AppModuleScreens, equalizer.graphic.screen) <= UINT16_MAX &&
                   offsetof(AppModuleScreens, equalizer.parametric.screen) <= UINT16_MAX &&
                   offsetof(AppModuleScreens, equalizer.quick_settings.values.screen) <= UINT16_MAX,
               "preview screen offsets fit in uint16_t");

static bool is_preview_screen(const Screen *top)
{
    static const uint16_t OFFSETS[] = {
        (uint16_t)offsetof(AppModuleScreens, settings.settings.choice.screen),
        (uint16_t)offsetof(AppModuleScreens, equalizer.browser.choice.screen),
        (uint16_t)offsetof(AppModuleScreens, equalizer.graphic.screen),
        (uint16_t)offsetof(AppModuleScreens, equalizer.parametric.screen),
        (uint16_t)offsetof(AppModuleScreens, equalizer.quick_settings.values.screen),
    };
    uintptr_t at = (uintptr_t)top - (uintptr_t)&app_screens.modules;
    for (size_t index = 0; index < sizeof OFFSETS / sizeof OFFSETS[0]; index++) {
        if (at == OFFSETS[index]) {
            return true;
        }
    }
    return false;
}

bool app_apply_action(ScreenAction action, uint32_t now_ms)
{
    if (action.type == SCREEN_ACTION_NONE) {
        return false;
    }
    Screen *top = app_top_screen();
    Screen *next = next_top(action);
    bool leaves = action.type == SCREEN_ACTION_POP || action.type == SCREEN_ACTION_POP_TO_ROOT ||
                  (next != NULL && next != top);
    if (app.themes.previewing || (leaves && is_preview_screen(top))) {
        screen_modules_cancel_previews(&app_screens);
    }
    cancel_work_left_behind(next);
    if (leaves && discovery_is_top()) {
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
    return app_player.has_track && app_player.state == PLAYER_PLAYING &&
           top != &app_screens.now_playing.screen && !top->stays_on_wake;
}

void app_show_now_playing(uint32_t now_ms)
{
    if (may_show_now_playing() && push_screen(&app_screens.now_playing.screen, now_ms)) {
        app_screen_changed();
    }
}

void app_open_start_screen(uint32_t start, uint32_t now_ms)
{
    Screen *path[START_PATH_CAPACITY];
    int count = app_screens_start_path(&app_screens, (StartScreen)start, path);
    for (int index = 0; index < count; index++) {
        push_screen(path[index], now_ms);
    }
}

CORE_COLD void app_hold_back(uint32_t now_ms)
{
    app_go_home(now_ms);
    if (app_settings.settings.hold_back_opens_start) {
        app_open_start_screen(app_settings.settings.start_screen, now_ms);
        app_screen_changed();
    }
}

CORE_COLD void app_build_screens(uint32_t now_ms)
{
    static const AppScreensContext INITIAL_CONTEXT = {
        .options = &app.options,
        .styled_theme = &app.theme,
        .themes = &app.themes,
        .store = &app_library,
        .player = &app_player,
        .spoken = &app_spoken,
        .settings = &app_settings,
        .headphones = &app_headphones,
        .favorites = &app_favorites,
        .power = &app_power_state.power,
        .toast = &app.toast,
        .covers = &app_covers,
        .rescan_requested = &app_jobs.rescan_full,
        .covers_requested = &app_jobs.covers_requested,
        .language_requested = &app_jobs.language_requested,
        .bluetooth = &app_bluetooth,
        .listening = &app_listening,
        .motion = &app_notice.motion,
#ifdef ECHO_DEVICE_OVERLAYS
        .stack = &app.stack,
#endif
    };
    AppScreensContext context = INITIAL_CONTEXT;
    context.theme = app_board_theme();
    Screen *root = app_screens_init(&app_screens, context);
    app_render_state.slide.active = false;
    screen_stack_init(&app.stack, root, now_ms);
}

void app_start_screens(uint32_t now_ms)
{
    app_build_screens(now_ms);
    app_open_start_screen(app_settings.settings.start_screen, now_ms);
    app_screen_changed();
}

CORE_COLD void app_change_language(uint32_t now_ms)
{
    Settings *settings = &app_settings.settings;
    language_load(settings->language);
    app.toast.visible = false;
    app_build_screens(now_ms);
    const SettingsModuleEntry *module = app_settings_module();
    if (module == NULL) {
        app_explain_missing_screen(now_ms);
    } else {
        push_screen(module->language_row(&app_screens), now_ms);
    }
    app_use_screen_key_behaviors();
    if (!language_is(settings->language)) {
        StringBuilder code = string_builder_make(settings->language, sizeof settings->language);
        string_builder_append(&code, i18n_code());
        app_save_settings();
        app_show_toast_id_at(STR_LANGUAGE_FAILED, now_ms);
    }
}

void app_commit_dac_headphones(void)
{
    const SettingsModuleEntry *entry =
        app_jobs.headphones_chosen != 0 ? app_settings_module() : NULL;
    if (entry != NULL) {
        entry->dac_headphones(&app_headphones, (uint8_t)(app_jobs.headphones_chosen - 1),
                              &app_player, &app_settings);
    }
    app_jobs.headphones_chosen = 0;
}

__attribute__((noinline)) void app_push_destination(Screen *destination, uint32_t now_ms)
{
    if (destination != NULL && push_screen(destination, now_ms)) {
        app_screen_changed();
        app_render_state.render_urgent = true;
    }
}

void app_service_discovery(uint32_t now_ms)
{
    if (!discovery_is_top()) {
        return;
    }
    const LibraryModuleEntry *module =
        (const LibraryModuleEntry *)app_use_module(SCREEN_MODULE_LIBRARY);
    if (module == NULL || module->step == NULL) {
        return;
    }
    module->step(&app_screens, now_ms);
    DiscoveryScreen *screen = &app_screens.modules.library.discovery;
    Screen *destination = screen->destination;
    screen->destination = NULL;
    app_push_destination(destination, now_ms);
}
