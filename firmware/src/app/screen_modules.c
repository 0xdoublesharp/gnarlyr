#include "screen_modules.h"

#include <stddef.h>

#include "app_screens.h"
#include "default_theme.h"
#include "hal/display.h"
#include "hal/system.h"
#include "modules/modules.h"

typedef struct ModuleSpan {
    uint32_t offset;
    uint32_t size;
} ModuleSpan;

static const ModuleSpan SPANS[SCREEN_MODULE_COUNT] = {
    [SCREEN_MODULE_EQUALIZER] = {offsetof(AppScreens, modules.equalizer), sizeof(EqualizerUi)},
    [SCREEN_MODULE_LIBRARY] = {offsetof(AppScreens, modules.library), sizeof(LibraryModuleScreens)},
    [SCREEN_MODULE_LISTENING] = {offsetof(AppScreens, modules.listening),
                                 sizeof(ProfileModuleScreens)},
    [SCREEN_MODULE_VIEWS] = {offsetof(AppScreens, modules.views), sizeof(ViewsModuleScreens)},
    [SCREEN_MODULE_PLAYING] = {offsetof(AppScreens, modules.playing), sizeof(PlayingModuleScreens)},
    [SCREEN_MODULE_SETTINGS] = {offsetof(AppScreens, modules.settings),
                                sizeof(SettingsModuleScreens)},
};

ScreenModule screen_modules_playing(const AppScreens *screens)
{
    const SettingsStore *store = screens->context.settings;
    NowPlayingStyle style =
        store != NULL ? settings_now_playing_style(&store->settings) : NOW_PLAYING_COVER;
    bool disc = screens->context.player != NULL && screens->context.player->disc.minutes != 0;
    if (screens->stage_missing || (!disc && !settings_now_playing_uses_stage(style))) {
        return SCREEN_MODULE_PLAYING;
    }
    return disc || style != NOW_PLAYING_CASSETTE ? SCREEN_MODULE_STAGE : SCREEN_MODULE_TAPE;
}

ScreenModule screen_modules_of(const AppScreens *screens, const Screen *screen)
{
    uintptr_t at = (uintptr_t)screen - (uintptr_t)screens;
    if (at - offsetof(AppScreens, browse) < sizeof(BrowsePool) ||
        screen == &screens->now_playing.screen) {
        return screen_modules_playing(screens);
    }
    if (at - offsetof(AppScreens, modules.format) < sizeof(FormatModuleScreens)) {
        return SCREEN_MODULE_FORMAT;
    }
    for (int module = SCREEN_MODULE_NONE + 1; module < SCREEN_MODULE_COUNT; module++) {
        if (at - SPANS[module].offset < SPANS[module].size) {
            return (ScreenModule)module;
        }
    }
    return SCREEN_MODULE_NONE;
}

static void drop_settings_preview(AppScreens *screens, SettingsScreens *settings)
{
    const Settings *saved = &screens->context.settings->settings;
    settings->preview = (SettingsPreview){.choice = STRING_COUNT};
    settings_store_apply_hardware(saved);
    player_set_replay_gain(screens->context.player, saved->replay_gain);
}

static void cancel_settings_previews(AppScreens *screens)
{
    SettingsScreens *settings = &screens->modules.settings.settings;
    if ((screens->bound_modules & (1u << SCREEN_MODULE_SETTINGS)) == 0 ||
        settings->preview.choice == STRING_COUNT) {
        return;
    }
    const ScreenModuleEntry *entry = hal_system_load_module(SCREEN_MODULE_SETTINGS);
    if (entry != NULL && entry->magic == SCREEN_MODULE_MAGIC(SCREEN_MODULE_SETTINGS)) {
        settings->preview_settings(settings, false);
    } else {
        drop_settings_preview(screens, settings);
    }
}

static void cancel_quick_preview(AppScreens *screens)
{
    QuickSettingsScreen *quick = &screens->modules.equalizer.quick_settings;
    if (quick->previewed != 0) {
        hal_display_set_brightness(screens->context.settings->settings.brightness);
        quick->previewed = (uint8_t)(quick->values.list.selected + SETTINGS_BRIGHTNESS_MIN);
    }
}

static void cancel_equalizer_previews(AppScreens *screens)
{
    cancel_quick_preview(screens);
    if ((screens->bound_modules & (1u << SCREEN_MODULE_EQUALIZER)) == 0) {
        return;
    }
    EqualizerUi *ui = &screens->modules.equalizer;
    bool previewing = ui->browser.previewing || ui->graphic.previewing || ui->parametric.previewing;
    ui->browser.previewing = false;
    ui->browser.preview_index = -1;
    ui->graphic.previewing = false;
    ui->parametric.previewing = false;
    if (previewing) {
        settings_store_apply_equalizer(&screens->context.settings->settings);
    }
}

static void cancel_theme_preview(AppScreens *screens)
{
    if (screens->context.themes != NULL && screens->context.themes->previewing) {
        const ViewsModuleEntry *entry = hal_system_load_module(SCREEN_MODULE_VIEWS);
        if (entry != NULL) {
            entry->theme_restore(screens->context.themes);
            default_theme_invalidate(screens->context.styled_theme);
        }
    }
}

static void cancel_listening_export(AppScreens *screens)
{
    const ScreenModuleEntry *loaded = hal_system_loaded_module();
    if (loaded != NULL && loaded->magic == SCREEN_MODULE_MAGIC(SCREEN_MODULE_LISTENING) &&
        (screens->bound_modules & (1u << SCREEN_MODULE_LISTENING)) != 0) {
        ((const ListeningModuleEntry *)loaded)->cancel(screens);
    }
}

void screen_modules_cancel_previews(AppScreens *screens)
{
    cancel_listening_export(screens);
    cancel_theme_preview(screens);
    cancel_settings_previews(screens);
    cancel_equalizer_previews(screens);
}

const ScreenModuleEntry *screen_modules_use(AppScreens *screens, ScreenModule module)
{
    if (module != SCREEN_MODULE_LISTENING) {
        cancel_listening_export(screens);
    }
    if (screens->context.themes == NULL || !screens->context.themes->previewing) {
        if (module != SCREEN_MODULE_SETTINGS) {
            cancel_settings_previews(screens);
        }
        if (module != SCREEN_MODULE_EQUALIZER) {
            cancel_equalizer_previews(screens);
        }
    }
    const ScreenModuleEntry *entry = hal_system_load_module((uint32_t)module);
    if ((module == SCREEN_MODULE_STAGE || module == SCREEN_MODULE_TAPE) &&
        (entry == NULL || entry->magic != SCREEN_MODULE_MAGIC(module))) {
        screens->stage_missing = true;
        module = SCREEN_MODULE_PLAYING;
        entry = hal_system_load_module((uint32_t)module);
    }
    if (entry == NULL || entry->magic != SCREEN_MODULE_MAGIC(module)) {
        screens->home.config.panel.update = NULL;
        screens->home.config.panel.draw = NULL;
        screens->home_art.unavailable = true;
        return NULL;
    }
    uint32_t bound = 1u << module;
    if (entry->use_language((uint32_t)module)) {
        screens->bound_modules &= ~bound;
    }
    if ((screens->bound_modules & bound) == 0) {
        screens->bound_modules |= bound;
        entry->bind(screens);
    }
    if (entry->reload != NULL) {
        entry->reload(screens);
    }
    screens->home_art.module = (uint8_t)module;
    screens->home_art.unavailable = false;
    screens->home.config.panel.update = entry->art_update;
    screens->home.config.panel.draw = entry->art_draw;
    return entry;
}

void screen_modules_prepare_home(AppScreens *screens)
{
    HomeArt *art = &screens->home_art;
    if (!art->unavailable) {
        ScreenModule module =
            art->module != 0 ? (ScreenModule)art->module : screen_modules_playing(screens);
        art->unavailable = screen_modules_use(screens, module) == NULL;
    }
}
