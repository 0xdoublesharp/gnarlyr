#pragma once

#include "equalizer_compare.h"
#include "equalizer_presets.h"
#include "settings/equalizer_response.h"
#include "ui/choice_screen.h"

typedef struct EqualizerBrowserConfig {
    ChoiceConfig choice;
    const Settings *settings;
    EqualizerPresets *presets;
    void (*preview)(void *context, const SettingsEqualizerCurve *curve);
} EqualizerBrowserConfig;

typedef struct EqualizerBrowser {
    ChoiceScreen choice;
    EqualizerBrowserConfig config;
    EqualizerResponse *response;
    EqualizerCompare compare;
    ScreenAction (*choose_key)(void *context, KeyEvent event, uint32_t now_ms);
    void (*choice_enter)(void *context, uint32_t now_ms);
    int preview_index;
    bool valid;
    bool previewing;
} EqualizerBrowser;

void equalizer_browser_begin(EqualizerBrowser *browser);
ScreenAction equalizer_browser_key(EqualizerBrowser *browser, ChoiceScreen *choice, KeyEvent event,
                                   uint32_t now_ms);
void equalizer_browser_leave(EqualizerBrowser *browser);
void equalizer_browser_follow(EqualizerBrowser *browser, ChoiceScreen *choice);
void equalizer_browser_refit(EqualizerBrowser *browser);
Rect equalizer_browser_plot_area(const Theme *theme);
Screen *equalizer_browser_init(EqualizerBrowser *browser, EqualizerBrowserConfig config);
