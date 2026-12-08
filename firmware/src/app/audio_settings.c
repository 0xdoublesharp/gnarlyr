#include "audio_settings.h"

#include "core/i18n.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"

static void set_volumes(Player *player, uint8_t music, uint8_t usb)
{
    player_set_volume(player, PLAYER_OUTPUT_WIRED, music);
    hal_system_set_dac_volume(usb);
}

static AudioSettingsResult restore(SettingsStore *store, const Settings *previous)
{
    if (settings_store_publish(store, previous)) {
        return AUDIO_SETTINGS_NOT_APPLIED;
    }
    store->settings = *previous;
    return AUDIO_SETTINGS_NOT_SAVED;
}

AudioSettingsResult audio_settings_set_gain(SettingsStore *store, Player *player, GainLevel gain)
{
    Settings previous = store->settings;
    settings_capture(&previous, player);
    Settings next = previous;
    next.gain = gain;
    uint8_t rise = hal_audio_gain_rise_db((HalAudioGain)previous.gain, (HalAudioGain)gain);
    if (rise != 0) {
        HeadphoneAudio active = hal_audio_headphones();
        next.volume = headphone_audio_rise_volume(active, previous.volume, rise);
        next.dac_volume = headphone_audio_rise_volume(active, previous.dac_volume, rise);
    }
    if (!settings_store_publish(store, &next)) {
        return AUDIO_SETTINGS_NOT_SAVED;
    }
    if (rise != 0) {
        set_volumes(player, next.volume, next.dac_volume);
    }
    if (!hal_audio_set_gain((HalAudioGain)gain)) {
        if (rise != 0) {
            set_volumes(player, previous.volume, previous.dac_volume);
        }
        return restore(store, &previous);
    }
    return player->volume == previous.volume || !player->has_track || player_save(player)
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
