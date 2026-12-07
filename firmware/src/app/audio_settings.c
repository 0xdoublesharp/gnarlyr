#include "audio_settings.h"

#include "hal/audio.h"
#include "hal/system.h"

static void set_volumes(Player *player, const Settings *levels)
{
    player_set_volume(player, PLAYER_OUTPUT_WIRED, levels->volume);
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
    if (change_db > 0) {
        set_volumes(player, next);
    }
    if (!hal_audio_set_gain((HalAudioGain)next->gain)) {
        if (change_db > 0) {
            set_volumes(player, previous);
        }
        return false;
    }
    if (change_db < 0) {
        set_volumes(player, next);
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
    return player->volume == previous.volume || !player->has_track || player_save(player)
               ? AUDIO_SETTINGS_SAVED
               : AUDIO_SETTINGS_NOT_SAVED;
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
