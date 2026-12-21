#pragma once

#include "core/i18n.h"
#include "player.h"
#include "settings/settings.h"

typedef struct SettingsPreview {
    StringId choice;
    int index;
} SettingsPreview;

struct SettingsScreens;

const Settings *settings_preview_shown(struct SettingsScreens *screens, bool active);

static inline Orientation orientation_at(int row)
{
    static const uint8_t ORDER[ORIENTATION_COUNT] = {
        ORIENTATION_LANDSCAPE, ORIENTATION_LANDSCAPE_FLIPPED, ORIENTATION_PORTRAIT,
        ORIENTATION_PORTRAIT_FLIPPED};
    return (Orientation)ORDER[row];
}

static inline int orientation_row(Orientation orientation)
{
    static const uint8_t ROWS[ORIENTATION_COUNT] = {[ORIENTATION_LANDSCAPE] = 0,
                                                    [ORIENTATION_LANDSCAPE_FLIPPED] = 1,
                                                    [ORIENTATION_PORTRAIT] = 2,
                                                    [ORIENTATION_PORTRAIT_FLIPPED] = 3};
    return ROWS[orientation];
}

void settings_preview_apply(Settings *settings, SettingsPreview preview);
void settings_preview_follow(SettingsPreview *applied, SettingsPreview next, const Settings *saved,
                             Player *player);
