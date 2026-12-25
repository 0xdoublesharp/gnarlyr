#pragma once

#include "settings_screens.h"
#include "ui/choice_screen.h"
#include "ui/list_view.h"

typedef struct QuickSettingsConfig {
    SettingsContext settings;
    const Theme *theme;
    Screen *lyrics;
    Screen *up_next;
    BluetoothLink *bluetooth;
    BluetoothScreen *bluetooth_screen;
} QuickSettingsConfig;

typedef struct QuickSettingsScreen {
    Screen screen;
    QuickSettingsConfig config;
    ListModel model;
    ListView list;
    ChoiceScreen values;
    uint32_t now_ms;
    uint8_t values_row;
    uint16_t values_title;
    uint8_t previewed;
    uint16_t link_text;
} QuickSettingsScreen;

Screen *quick_settings_screen_init(QuickSettingsScreen *panel, QuickSettingsConfig config);
void quick_settings_screen_refit(QuickSettingsScreen *panel);
