#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/battery_estimate.h"
#include "core/headphone_audio.h"
#include "parametric_store.h"
#include "player.h"
#include "settings/settings.h"

extern const char SETTINGS_STORE_PATH[];
static const char SETTINGS_BUTTONS_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/buttons.bin";

typedef struct SettingsStore {
    Settings settings;
    ParametricStore parametric;
    BatteryEstimate battery;
    HeadphoneGainAnchor wired_gain;
    HeadphoneGainAnchor dac_gain;
    int8_t equalizer_slot;
    uint8_t saved[SETTINGS_FILE_SIZE];
    bool has_saved;
    uint8_t saved_buttons[SETTINGS_BUTTONS_FILE_SIZE];
    bool has_saved_buttons;
    bool values_failed;
    bool unread;
} SettingsStore;

void settings_store_load(SettingsStore *store);
void settings_store_reload(SettingsStore *store);
void settings_store_read(SettingsStore *store);
bool settings_store_save(SettingsStore *store);
bool settings_store_save_buttons(SettingsStore *store, const Settings *settings);
bool settings_store_set_clock_offset(SettingsStore *store, int16_t offset);
void settings_capture(Settings *settings, const Player *player);
bool settings_store_publish(SettingsStore *store, const Settings *next);
void settings_store_restore_playback(const SettingsStore *store, Player *player, uint32_t seed);
void settings_store_apply_hardware(const Settings *settings);
void settings_store_apply_equalizer(const Settings *settings);
