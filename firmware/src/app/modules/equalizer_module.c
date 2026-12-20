#include "app_state.h"
#include "hal/audio.h"
#include "hal/system.h"
#include "modules/modules.h"
#include "music_walk.h"

static bool rebuilt;

static void bind(AppScreens *screens)
{
    const AppScreensContext *context = &screens->context;
    EqualizerUi *own = &screens->modules.equalizer;
    equalizer_ui_init(own, context->settings, context->player, context->toast, context->theme);
    QuickSettingsConfig quick = {.settings = {.store = context->settings,
                                              .headphones = context->headphones,
                                              .player = context->player,
                                              .power = context->power,
                                              .equalizer = &own->browser.choice.screen,
                                              .presets = own->presets,
                                              .toast = context->toast},
                                 .theme = context->theme,
                                 .lyrics = &screens->modules.format.lyrics.screen,
                                 .up_next = &screens->modules.playing.up_next.screen,
                                 .bluetooth = context->bluetooth,
                                 .bluetooth_screen = &screens->modules.settings.bluetooth};
    quick_settings_screen_init(&own->quick_settings, quick);
    rebuilt = true;
}

static void reload(AppScreens *screens)
{
    if (rebuilt) {
        return;
    }
    rebuilt = true;
    equalizer_ui_reload(&screens->modules.equalizer);
}

static bool music_walk(uint32_t files)
{
    bool boost = files != MUSIC_WALK_MANUAL && hal_audio_status().idle;
    if (boost) {
        hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    }
    bool changed = music_walk_run(files);
    if (boost) {
        app_use_wanted_clock();
    }
    return changed;
}

const ParametricModuleEntry EQUALIZER_MODULE_ENTRY = {
    .module = SCREEN_MODULE_RELOADING_ENTRY(SCREEN_MODULE_EQUALIZER, bind, reload),
    .load = parametric_store_read,
    .matching = parametric_store_slot,
    .music_walk = music_walk};
