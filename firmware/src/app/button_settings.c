#include "button_settings.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/display.h"

static const StringId SHOWN_ACTIONS[BUTTON_ACTION_COUNT] = {
    STR_BUTTON_DEFAULT,
    STR_OFF,
    STR_BUTTON_PLAY_OR_PAUSE,
    STR_UP_NEXT,
    STR_AB_LOOP,
    STR_BUTTON_NEXT,
    STR_BUTTON_PREVIOUS,
    STR_BUTTON_RAISE_VOLUME,
    STR_BUTTON_LOWER_VOLUME,
    STR_BUTTON_HOME,
    STR_BUTTON_SEEK_FORWARD,
    STR_BUTTON_REWIND,
    STR_BUTTON_CYCLE_GAIN,
};
static const StringId CHORD_ACTIONS[BUTTON_CHORD_COUNT] = {
    STR_BUTTON_DEFAULT, STR_BUTTON_SKIP_TRACKS, STR_BUTTON_SEEK, STR_VOLUME, STR_OFF,
};

typedef struct PlaybackRow {
    StringId label;
    StringId action;
    IconId icon;
    bool fixed;
} PlaybackRow;

static const PlaybackRow ROWS[] = {
    {STR_BUTTON_VOL_UP_TAP, STR_BUTTON_RAISE_VOLUME, ICON_SPEAKER, false},
    {STR_BUTTON_VOL_UP_HOLD, STR_BUTTON_KEEP_RAISING, ICON_SPEAKER, false},
    {STR_BUTTON_VOL_DOWN_TAP, STR_BUTTON_LOWER_VOLUME, ICON_SPEAKER, false},
    {STR_BUTTON_VOL_DOWN_HOLD, STR_BUTTON_KEEP_LOWERING, ICON_SPEAKER, false},
#if BOARD_INPUT_HAS_WHEEL
    {STR_CHIP_CENTER, STR_BUTTON_PLAY_OR_PAUSE, ICON_PLAY, false},
    {STR_CHIP_HOLD_CENTER, STR_BUTTON_TRACK_ACTIONS, ICON_PLAY, false},
    {STR_SIDE_CW, STR_QUICK_SETTINGS, ICON_TURN_CW, true},
    {STR_SIDE_CCW, STR_CHIP_BACK, ICON_TURN_CCW, true},
    {STR_BUTTON_CENTER_VOL, STR_BUTTON_SKIP_TRACK, ICON_PLAY, false},
    {STR_CHIP_POWER_WHEEL, STR_BUTTON_SEEK, ICON_CONTROLS, true},
#else
    {STR_BUTTON_PLAY_TAP, STR_BUTTON_PLAY_OR_PAUSE, ICON_PLAY, false},
    {STR_BUTTON_PLAY_HOLD, STR_BUTTON_NO_ACTION, ICON_PLAY, false},
    {STR_BUTTON_MENU_TAP, STR_QUICK_SETTINGS, ICON_KEY_MENU, false},
    {STR_BUTTON_MENU_HOLD, STR_LYRICS, ICON_KEY_MENU, false},
    {STR_BUTTON_HOLD_PLAY_VOL, STR_BUTTON_SKIP_TRACK, ICON_PLAY, false},
    {STR_BUTTON_HOLD_MENU_VOL, STR_BUTTON_SEEK, ICON_KEY_MENU, false},
#endif
};

static const StringId SHOWN_LONG_ACTIONS[] = {
    STR_BUTTON_SCREEN_ACTION, STR_QUICK_SETTINGS, STR_UP_NEXT,
    STR_ADD_TO_TAPE,          STR_SHUFFLE,        STR_SLEEP_TIMER};

static void publish(const ButtonSettings *buttons, Settings *next, bool defaults_restored)
{
    if (buttons->config.changed != NULL) {
        buttons->config.changed(buttons->config.context, next, defaults_restored);
    } else {
        *buttons->config.settings = *next;
    }
}

static int long_current(const void *context)
{
    const ButtonSettings *buttons = context;
    return buttons->config.settings->long_press_action;
}

static void long_choose(void *context, int action)
{
    ButtonSettings *buttons = context;
    if (action < 0 || action >= 6) {
        return;
    }
    Settings next = *buttons->config.settings;
    next.long_press_action = (uint8_t)action;
    publish(buttons, &next, false);
}

static const char *long_value(const void *context)
{
    int action = long_current(context);
    return i18n_text(SHOWN_LONG_ACTIONS[action < 6 ? action : 0]);
}

static ScreenAction long_open(void *context)
{
    ButtonSettings *buttons = context;
    ChoiceConfig choice = {.title = i18n_text(STR_BUTTON_MENU_HOLD_EVERYWHERE),
                           .option_ids = SHOWN_LONG_ACTIONS,
                           .option_count = 6,
                           .current = long_current,
                           .choose = long_choose,
                           .context = buttons,
                           .theme = buttons->config.theme};
    return screen_action_push(choice_screen_init(&buttons->choice, choice));
}

static bool chord_entry(const ButtonEntry *entry)
{
    return entry->index >= PLAYBACK_BUTTON_COUNT;
}

static uint8_t *entry_action(const ButtonEntry *entry, Settings *settings)
{
    return chord_entry(entry) ? &settings->volume_chords[entry->index - PLAYBACK_BUTTON_COUNT]
                              : &settings->button_actions[entry->index];
}

static int current(const void *context)
{
    const ButtonEntry *entry = context;
    return *entry_action(entry, entry->owner->config.settings);
}

static int action_count(const ButtonEntry *entry)
{
    return chord_entry(entry) ? BUTTON_CHORD_COUNT : BUTTON_ACTION_COUNT;
}

static const StringId *action_labels(const ButtonEntry *entry)
{
    return chord_entry(entry) ? CHORD_ACTIONS : SHOWN_ACTIONS;
}

static const char *value(const void *context)
{
    const ButtonEntry *entry = context;
    int action = current(context);
    if (ROWS[entry->index].fixed || action == 0 || action >= action_count(entry)) {
        return i18n_text(ROWS[entry->index].action);
    }
    static char shown[BUTTON_VALUE_BYTES];
    StringBuilder text = string_builder_make(shown, sizeof shown);
    const char *label = i18n_text(action_labels(entry)[action]);
    if (HAL_DISPLAY_SHORT_SIDE <= 170 && theme_is_portrait(entry->owner->config.theme)) {
        string_builder_append(&text, label);
        string_builder_append_char(&text, '*');
    } else {
        i18n_format_text(&text, STR_BUTTON_CUSTOM_VALUE, label);
    }
    return shown;
}

static void choose(void *context, int action)
{
    ButtonEntry *entry = context;
    if (action < 0 || action >= action_count(entry)) {
        return;
    }
    Settings next = *entry->owner->config.settings;
    *entry_action(entry, &next) = (uint8_t)action;
    publish(entry->owner, &next, false);
}

static ScreenAction open(void *context)
{
    ButtonEntry *entry = context;
    ButtonSettings *buttons = entry->owner;
    ChoiceConfig choice = {.title = i18n_text(ROWS[entry->index].label),
                           .option_ids = action_labels(entry),
                           .option_count = action_count(entry),
                           .current = current,
                           .choose = choose,
                           .context = entry,
                           .theme = buttons->config.theme};
    return screen_action_push(choice_screen_init(&buttons->choice, choice));
}

static const char *wheel_value(const void *context)
{
    const ButtonSettings *buttons = context;
    return i18n_text(buttons->config.settings->slow_wheel ? STR_OFF : STR_ON);
}

static ScreenAction toggle_wheel(void *context)
{
    ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    next.slow_wheel = !next.slow_wheel;
    publish(buttons, &next, false);
    return screen_action_none();
}

#if BOARD_INPUT_HAS_WHEEL
static const char *back_hint_value(const void *context)
{
    const ButtonSettings *buttons = context;
    return i18n_text(buttons->config.settings->hide_back_hint ? STR_OFF : STR_ON);
}

static ScreenAction toggle_back_hint(void *context)
{
    ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    next.hide_back_hint = !next.hide_back_hint;
    publish(buttons, &next, false);
    return screen_action_none();
}

static const char *feedback_value(const void *context)
{
    const ButtonSettings *buttons = context;
    return i18n_text(buttons->config.settings->hide_wheel_feedback ? STR_OFF : STR_ON);
}

static ScreenAction toggle_feedback(void *context)
{
    ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    next.hide_wheel_feedback = !next.hide_wheel_feedback;
    publish(buttons, &next, false);
    return screen_action_none();
}
#endif

#if BOARD_INPUT_HAS_HEADSET_REMOTE
static const char *headset_hold_value(const void *context)
{
    const ButtonSettings *buttons = context;
    return i18n_text(buttons->config.settings->headset_hold_volume ? STR_BUTTON_REPEAT_VOLUME
                                                                   : STR_BUTTON_SKIP_TRACKS);
}

static ScreenAction toggle_headset_hold(void *context)
{
    ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    next.headset_hold_volume = !next.headset_hold_volume;
    publish(buttons, &next, false);
    return screen_action_none();
}
#endif

static ScreenAction reset(void *context)
{
    ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        next.button_actions[index] = (uint8_t)settings_default_button_action((PlaybackButton)index);
    }
    next.volume_chords[0] = BUTTON_CHORD_DEFAULT;
    next.volume_chords[1] = BUTTON_CHORD_DEFAULT;
    next.long_press_action = 0;
    next.headset_hold_volume = false;
    if (BOARD_INPUT_HAS_WHEEL) {
        next.slow_wheel = false;
        next.hide_wheel_feedback = false;
        next.hide_back_hint = false;
    }
    publish(buttons, &next, true);
    return screen_action_none();
}

static MenuItem section(StringId label)
{
    return (MenuItem){.label = i18n_text(label), .role = LIST_ROW_SECTION};
}

static MenuItem playback_row(ButtonSettings *buttons, int index)
{
    const PlaybackRow *row = &ROWS[index];
    buttons->entries[index] = (ButtonEntry){.owner = buttons, .index = index};
    return (MenuItem){.label = i18n_text(row->label),
                      .select = row->fixed ? NULL : open,
                      .context = &buttons->entries[index],
                      .value = value,
                      .opens = !row->fixed,
                      .icon = (uint8_t)row->icon};
}

static MenuItem global_control(ButtonSettings *buttons)
{
    if (BOARD_INPUT_HAS_WHEEL) {
        return (MenuItem){.label = i18n_text(STR_WHEEL_ACCELERATION),
                          .select = toggle_wheel,
                          .context = buttons,
                          .value = wheel_value,
                          .icon = ICON_CONTROLS};
    }
    return (MenuItem){.label = i18n_text(STR_BUTTON_MENU_HOLD_EVERYWHERE),
                      .select = long_open,
                      .context = buttons,
                      .value = long_value,
                      .opens = true,
                      .icon = ICON_KEY_MENU};
}

static void bind_rows(ButtonSettings *buttons)
{
    MenuItem *items = buttons->items;
    items[0] = section(STR_NOW_PLAYING);
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT + 2; index++) {
        items[BUTTON_ROW_FIRST + index] = playback_row(buttons, index);
    }
    items[BUTTON_ROW_EVERY_SCREEN] = section(STR_BUTTONS_EVERY_SCREEN);
    items[BUTTON_ROW_LONG] = global_control(buttons);
#if BOARD_INPUT_HAS_WHEEL
    items[BUTTON_ROW_BACK_HINT] = (MenuItem){.label = i18n_text(STR_WHEEL_BACK_HINT),
                                             .select = toggle_back_hint,
                                             .context = buttons,
                                             .value = back_hint_value,
                                             .icon = ICON_TURN_CCW};
    items[BUTTON_ROW_FEEDBACK] = (MenuItem){.label = i18n_text(STR_WHEEL_FEEDBACK),
                                            .select = toggle_feedback,
                                            .context = buttons,
                                            .value = feedback_value,
                                            .icon = ICON_CONTROLS};
#endif
#if BOARD_INPUT_HAS_HEADSET_REMOTE
    items[BUTTON_ROW_HEADSET_HOLD] = (MenuItem){.label = i18n_text(STR_BUTTON_HEADSET_VOL_HOLD),
                                                .select = toggle_headset_hold,
                                                .context = buttons,
                                                .value = headset_hold_value,
                                                .icon = ICON_SPEAKER};
#endif
    items[BUTTON_ROW_RESET] = (MenuItem){.label = i18n_text(STR_RESET_BUTTONS),
                                         .select = reset,
                                         .context = buttons,
                                         .role = LIST_ROW_DANGER_DIVIDED};
}

Screen *button_settings_init(ButtonSettings *buttons, ButtonSettingsConfig config)
{
    buttons->config = config;
    bind_rows(buttons);
    MenuConfig menu = {.title = i18n_text(STR_SETTINGS_BUTTONS),
                       .items = buttons->items,
                       .item_count = BUTTON_ROW_COUNT,
                       .theme = config.theme,
                       .detail_below = true};
    Screen *screen = menu_screen_init(&buttons->menu, menu);
    list_view_select(&buttons->menu.list, BUTTON_ROW_FIRST, 0);
    return screen;
}

#ifdef ECHO_DEBUG_LOOP
static const StringId ACTIONS[BUTTON_ACTION_COUNT] = {
    STR_BUTTON_DEFAULT,
    STR_OFF,
    STR_BUTTON_PLAY_PAUSE,
    STR_UP_NEXT,
    STR_AB_LOOP,
    STR_BUTTON_NEXT,
    STR_BUTTON_PREVIOUS,
    STR_BUTTON_VOLUME_UP,
    STR_BUTTON_VOLUME_DOWN,
    STR_BUTTON_HOME,
    STR_BUTTON_SEEK_FORWARD,
    STR_BUTTON_REWIND,
    STR_BUTTON_CYCLE_GAIN,
};
static const StringId BUTTONS[PLAYBACK_BUTTON_COUNT] = {
    STR_BUTTON_VOLUME_UP_TAP,    STR_BUTTON_VOLUME_UP_HOLD, STR_BUTTON_VOLUME_DOWN_TAP,
    STR_BUTTON_VOLUME_DOWN_HOLD, STR_BUTTON_PLAY_TAP,       STR_BUTTON_PLAY_HOLD,
    STR_BUTTON_MENU_TAP,         STR_BUTTON_MENU_HOLD,
};
static const StringId LONG_ACTIONS[] = {STR_LONG_CURRENT, STR_QUICK_SETTINGS, STR_UP_NEXT,
                                        STR_ADD_TO_TAPE,  STR_SHUFFLE,        STR_SLEEP_TIMER};

const ButtonChoices BUTTON_CHOICES = {.buttons = BUTTONS,
                                      .actions = ACTIONS,
                                      .long_actions = LONG_ACTIONS,
                                      .long_title = STR_MENU_LONG_ACTION,
                                      .choose = choose,
                                      .long_choose = long_choose};
#endif
