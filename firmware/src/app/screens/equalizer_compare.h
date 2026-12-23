#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "settings/equalizer_response.h"
#include "settings/settings.h"
#include "ui/screen.h"
#include "ui/theme.h"

enum {
    EQUALIZER_COMPARE_LABEL_CAPACITY = 56
};

typedef enum EqualizerCompareSide {
    EQUALIZER_COMPARE_NONE,
    EQUALIZER_COMPARE_EDITED,
    EQUALIZER_COMPARE_BEFORE
} EqualizerCompareSide;

typedef struct EqualizerCompare {
    SettingsEqualizerCurve before;
    char label[EQUALIZER_COMPARE_LABEL_CAPACITY];
    uint8_t side;
} EqualizerCompare;

typedef struct EqualizerCaption {
    Rect area;
    const EqualizerResponse *response;
} EqualizerCaption;

bool equalizer_compare_same(const SettingsEqualizerCurve *first,
                            const SettingsEqualizerCurve *second);
void equalizer_compare_begin(EqualizerCompare *compare, const Settings *settings);
bool equalizer_compare_end(EqualizerCompare *compare);
void equalizer_compare_edited(EqualizerCompare *compare);
void equalizer_compare_flip(EqualizerCompare *compare, bool edited_playing);
bool equalizer_compare_off(const EqualizerCompare *compare, const SettingsEqualizerCurve *edited);
SettingsEqualizerCurve equalizer_compare_curve(const EqualizerCompare *compare,
                                               const SettingsEqualizerCurve *edited);
const char *equalizer_compare_name(EqualizerCompare *compare, const Theme *theme, const char *name);
void equalizer_compare_show(EqualizerCompare *compare, Screen *screen, const Theme *theme,
                            const SettingsEqualizerCurve *edited);
void equalizer_compare_caption(const Screen *screen, Canvas *canvas, const Theme *theme,
                               EqualizerCaption caption);
