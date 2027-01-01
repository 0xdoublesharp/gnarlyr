#include "audio_settings.h"

#include "core/i18n.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"

typedef struct GainLevels {
    uint8_t wired_steps;
    uint8_t dac_volume;
} GainLevels;

typedef struct GainChange {
    GainLevels previous;
    GainLevels next;
    GainLevel gain;
    int change_db;
} GainChange;

static void set_volumes(Player *player, GainLevels levels)
{
    player_set_wired_steps(player, levels.wired_steps);
    hal_system_set_dac_volume(levels.dac_volume);
}

static AudioSettingsResult restore(SettingsStore *store, const Settings *previous)
{
    if (settings_store_publish(store, previous)) {
        return AUDIO_SETTINGS_NOT_APPLIED;
    }
    store->settings = *previous;
    return AUDIO_SETTINGS_NOT_SAVED;
}

static bool apply_gain(Player *player, const GainChange *change)
{
    if (change->change_db > 0) {
        set_volumes(player, change->next);
    }
    if (!hal_audio_set_gain((HalAudioGain)change->gain)) {
        if (change->change_db > 0) {
            set_volumes(player, change->previous);
        }
        return false;
    }
    if (change->change_db < 0) {
        set_volumes(player, change->next);
    }
    return true;
}

AudioSettingsResult audio_settings_set_gain(SettingsStore *store, Player *player, GainLevel gain)
{
    Settings previous = store->settings;
    settings_capture(&previous, player);
    Settings next = previous;
    next.gain = gain;
    GainChange change = {
        .previous = {player->wired_steps, previous.dac_volume},
        .next = {player->wired_steps, previous.dac_volume},
        .gain = gain,
        .change_db = hal_audio_gain_change_db((HalAudioGain)previous.gain, (HalAudioGain)gain)};
    HeadphoneGainAnchor wired_anchor = store->wired_gain;
    HeadphoneGainAnchor dac_anchor = store->dac_gain;
    if (change.change_db != 0) {
        uint8_t ceiling = hal_audio_headphones().ceiling;
        change.next.wired_steps = headphone_audio_follow_steps_anchored(
            &wired_anchor, ceiling, change.previous.wired_steps, change.change_db,
            previous.fine_volume);
        next.volume = (uint8_t)(change.next.wired_steps / 2);
        next.dac_volume = headphone_audio_follow_gain_anchored(
            &dac_anchor, ceiling, previous.dac_volume, change.change_db);
        change.next.dac_volume = next.dac_volume;
    }
    if (!settings_store_publish(store, &next)) {
        return AUDIO_SETTINGS_NOT_SAVED;
    }
    if (!apply_gain(player, &change)) {
        return restore(store, &previous);
    }
    store->wired_gain = wired_anchor;
    store->dac_gain = dac_anchor;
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
