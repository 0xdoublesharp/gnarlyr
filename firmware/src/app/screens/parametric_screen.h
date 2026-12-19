#pragma once

#include "equalizer_plot.h"
#include "equalizer_screen.h"
#include "settings/parametric_file.h"
#include "ui/footer_hints.h"
#include "ui/navigation.h"

typedef struct ParametricScreenConfig {
    Settings *settings;
    bool (*commit)(void *context, const ParametricEq *eq, int slot);
    void (*preview)(void *context, const SettingsEqualizerCurve *curve);
    void *context;
    const Theme *theme;
    int slot;
    const ParametricBank *bank;
    bool (*shape_commit)(void *context, const ParametricEq *eq, const SoundShaping *shape,
                         int slot);
} ParametricScreenConfig;

typedef struct ParametricScreen {
    Screen screen;
    ParametricScreenConfig config;
    ParametricEq working;
    ParametricEq kept;
    EqualizerResponse *response;
    ListModel model;
    ListView list;
    char (*labels)[48];
    char (*details)[48];
    uint32_t now_ms;
    int filter;
    int slot;
    bool adjusting;
    bool previewing;
    SoundShaping shaping;
    SoundShaping kept_shaping;
    ParametricEq base;
    int base_slot;
    int kept_base_slot;
    StringId notice;
    StringId base_error;
    bool shaping_mode;
    bool shaping_requested;
    bool new_requested;
} ParametricScreen;

Screen *parametric_screen_init(ParametricScreen *editor, ParametricScreenConfig config);
FooterHints parametric_screen_hints(bool adjusting);
EqualizerPlotLayout parametric_screen_layout(const ParametricScreen *editor);
void parametric_screen_refit(ParametricScreen *editor);
void sound_shaping_screen_enter(ParametricScreen *editor);
ScreenAction sound_shaping_screen_key(ParametricScreen *editor, NavigationIntent intent);
void sound_shaping_screen_texts(ParametricScreen *editor);
Rect sound_shaping_screen_slider(const ParametricScreen *editor, Canvas *canvas, Rect area);
