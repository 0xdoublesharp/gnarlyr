#include "audio_settings.h"

#include "core/i18n.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"

static void set_volumes(Player *player, const Settings *levels, bool half)
{
    player_set_wired_steps(player, 2 * levels->volume + half);
    hal_system_set_dac_volume(levels->dac_volume);
}

static AudioSettingsResult restore(SettingsStore *store, const Settings *previous)
{
    if (settings_store_publish(store, previous)) {
        return AUDIO_SETTINGS_NOT_APPLIED;
    }
    store->settings = *previous;
    return AUDIO_SETTINGS_NOT_SAVED;
}

static void follow_gain(Settings *levels, int change_db)
{
    HeadphoneAudio active = hal_audio_headphones();
    levels->volume = headphone_audio_follow_gain(active, levels->volume, change_db);
    levels->dac_volume = headphone_audio_follow_gain(active, levels->dac_volume, change_db);
}

static bool apply_gain(Player *player, const Settings *previous, const Settings *next,
                       int change_db)
{
    bool half = (player->wired_steps & 1) != 0;
    if (change_db > 0) {
        set_volumes(player, next, half);
    }
    if (!hal_audio_set_gain((HalAudioGain)next->gain)) {
        if (change_db > 0) {
            set_volumes(player, previous, half);
        }
        return false;
    }
    if (change_db < 0) {
        set_volumes(player, next, half);
    }
    return true;
}

AudioSettingsResult audio_settings_set_gain(SettingsStore *store, Player *player, GainLevel gain)
{
    Settings previous = store->settings;
    settings_capture(&previous, player);
    Settings next = previous;
    next.gain = gain;
    int change_db = hal_audio_gain_change_db((HalAudioGain)previous.gain, (HalAudioGain)gain);
    if (change_db != 0) {
        follow_gain(&next, change_db);
    }
    if (!settings_store_publish(store, &next)) {
        return AUDIO_SETTINGS_NOT_SAVED;
    }
    if (!apply_gain(player, &previous, &next, change_db)) {
        return restore(store, &previous);
    }
    return player->wired_steps / 2 == previous.volume || !player->has_track || player_save(player)
               ? AUDIO_SETTINGS_SAVED
               : AUDIO_SETTINGS_NOT_SAVED;
}

void audio_settings_cycle_gain(SettingsStore *store, Player *player, Toast *toast)
{
    static const GainLevel NEXT[] = {
        [GAIN_LOW] = GAIN_MEDIUM,
        [GAIN_MEDIUM] = GAIN_HIGH,
        [GAIN_HIGH] = GAIN_LOW,
    };
    static const StringId LABELS[] = {
        [GAIN_LOW] = STR_GAIN_LOW,
        [GAIN_MEDIUM] = STR_GAIN_MEDIUM,
        [GAIN_HIGH] = STR_GAIN_HIGH,
    };
    GainLevel next = NEXT[store->settings.gain];
    AudioSettingsResult result = audio_settings_set_gain(store, player, next);
    uint32_t now_ms = hal_clock_milliseconds();
    if (result != AUDIO_SETTINGS_SAVED) {
        toast_show(toast,
                   i18n_text(result == AUDIO_SETTINGS_NOT_APPLIED ? STR_GAIN_NOT_CHANGED
                                                                  : STR_SETTINGS_NOT_SAVED),
                   now_ms);
        return;
    }
    char message[TOAST_TEXT_BYTES];
    StringBuilder text = string_builder_make(message, sizeof message);
    i18n_format_text(&text, STR_GAIN_CHANGED, i18n_text(LABELS[next]));
    toast_show(toast, message, now_ms);
}

AudioSettingsResult audio_settings_set_filter(SettingsStore *store, Player *player,
                                              DacFilter filter)
{
    Settings previous = store->settings;
    settings_capture(&previous, player);
    Settings next = previous;
    next.dac_filter = (uint8_t)filter;
    if (!settings_store_publish(store, &next)) {
        return AUDIO_SETTINGS_NOT_SAVED;
    }
    return hal_audio_set_filter((HalAudioFilter)filter) ? AUDIO_SETTINGS_SAVED
                                                        : restore(store, &previous);
}
