#pragma once

#include <stdbool.h>

#include "player.h"
#include "settings_store.h"
#include "ui/toast.h"

typedef enum AudioSettingsResult {
    AUDIO_SETTINGS_SAVED,
    AUDIO_SETTINGS_NOT_SAVED,
    AUDIO_SETTINGS_NOT_APPLIED
} AudioSettingsResult;

AudioSettingsResult audio_settings_set_gain(SettingsStore *store, Player *player, GainLevel gain);
void audio_settings_cycle_gain(SettingsStore *store, Player *player, Toast *toast);
AudioSettingsResult audio_settings_set_filter(SettingsStore *store, Player *player,
                                              DacFilter filter);
