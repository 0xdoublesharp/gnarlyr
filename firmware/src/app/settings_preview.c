#include "settings_preview.h"

#include <string.h>

#include "hal/audio.h"
#include "hal/display.h"
#include "settings_screens.h"

void settings_preview_apply(Settings *settings, SettingsPreview preview)
{
    switch (preview.choice) {
    case STR_STATUS_LAYOUT:
        settings->status_bar_compact = preview.index != 0;
        break;
    case STR_THEME:
        settings->appearance = (AppearanceTheme)preview.index;
        break;
    case STR_COLOR:
        settings->accent = (AccentColor)preview.index;
        break;
    case STR_BRIGHTNESS:
        settings->brightness = (uint8_t)(preview.index + SETTINGS_BRIGHTNESS_MIN);
        break;
    case STR_TEXT_SIZE:
        settings->text_size = (TextSize)preview.index;
        break;
    case STR_ORIENTATION:
        settings->orientation = orientation_at(preview.index);
        break;
    case STR_OUTPUT:
        settings->output = (OutputJack)preview.index;
        break;
    case STR_REPLAY_GAIN:
        settings->replay_gain.mode = (uint8_t)preview.index;
        break;
    case STR_PREVENT_CLIPPING:
        settings->replay_gain.prevent_clipping = preview.index != 0;
        break;
    case STR_REPLAY_GAIN_PREAMP:
        settings->replay_gain.preamp = (int8_t)(preview.index + REPLAY_GAIN_PREAMP_MIN);
        break;
    case STR_REPLAY_GAIN_UNTAGGED:
        settings->replay_gain.untagged = (uint8_t)preview.index;
        break;
    default:
        break;
    }
}

_Static_assert((int)OUTPUT_AUTO == (int)HAL_AUDIO_OUTPUT_AUTO &&
                   (int)OUTPUT_SINGLE_ENDED == (int)HAL_AUDIO_OUTPUT_SINGLE_ENDED &&
                   (int)OUTPUT_BALANCED == (int)HAL_AUDIO_OUTPUT_BALANCED,
               "saved and HAL outputs match");

static void apply_changes(const Settings *before, const Settings *after, Player *player)
{
    if (before->brightness != after->brightness) {
        hal_display_set_brightness(after->brightness);
    }
    if (before->output != after->output) {
        hal_audio_set_output((HalAudioOutput)after->output);
    }
    if (memcmp(&before->replay_gain, &after->replay_gain, sizeof before->replay_gain) != 0) {
        player_set_replay_gain(player, after->replay_gain);
    }
}

void settings_preview_follow(SettingsPreview *applied, SettingsPreview next, const Settings *saved,
                             Player *player)
{
    if (applied->choice == next.choice && applied->index == next.index) {
        return;
    }
    Settings before = *saved;
    Settings after = *saved;
    settings_preview_apply(&before, *applied);
    settings_preview_apply(&after, next);
    apply_changes(&before, &after, player);
    *applied = next;
}

const Settings *settings_preview_shown(SettingsScreens *screens, bool active)
{
    static Settings shown;
    SettingsPreview next = {.choice = STRING_COUNT};
    if (active && screens->choice_preview != STRING_COUNT && screens->choice.list.selected >= 0 &&
        screens->choice.list.selected < screens->choice.config.option_count) {
        next = (SettingsPreview){screens->choice_preview, screens->choice.list.selected};
    }
    settings_preview_follow(&screens->preview, next, &screens->context.store->settings,
                            screens->context.player);
    shown = screens->context.store->settings;
    if (active) {
        settings_preview_apply(&shown, next);
    }
    return &shown;
}
