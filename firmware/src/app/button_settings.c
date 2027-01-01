#include "button_settings.h"

#include <stddef.h>
#include <string.h>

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
    STR_BUTTON_NEXT_ALBUM,
    STR_BUTTON_PREVIOUS_ALBUM,
    STR_QUICK_MENU,
};
static const StringId CHORD_ACTIONS[BUTTON_CHORD_COUNT] = {
    STR_BUTTON_DEFAULT, STR_BUTTON_SKIP_TRACKS, STR_BUTTON_SEEK, STR_VOLUME, STR_OFF,
};

typedef struct PlaybackRow {
    StringId label;
    StringId action;
    IconId icon;
    int8_t wheel;
} PlaybackRow;

static const PlaybackRow ROWS[] = {
    {STR_BUTTON_VOL_UP_TAP, STR_BUTTON_RAISE_VOLUME, ICON_SPEAKER, -1},
    {STR_BUTTON_VOL_UP_HOLD, STR_BUTTON_KEEP_RAISING, ICON_SPEAKER, -1},
    {STR_BUTTON_VOL_DOWN_TAP, STR_BUTTON_LOWER_VOLUME, ICON_SPEAKER, -1},
    {STR_BUTTON_VOL_DOWN_HOLD, STR_BUTTON_KEEP_LOWERING, ICON_SPEAKER, -1},
#if BOARD_INPUT_HAS_WHEEL
    {STR_CHIP_CENTER, STR_BUTTON_PLAY_OR_PAUSE, ICON_PLAY, -1},
    {STR_CHIP_HOLD_CENTER, STR_BUTTON_TRACK_ACTIONS, ICON_PLAY, -1},
    {STR_SIDE_CW, STR_QUICK_SETTINGS, ICON_TURN_CW, WHEEL_BUTTON_SIDE_RIGHT},
    {STR_SIDE_CCW, STR_CHIP_BACK, ICON_TURN_CCW, WHEEL_BUTTON_SIDE_LEFT},
    {STR_BUTTON_CENTER_VOL, STR_BUTTON_SKIP_TRACK, ICON_PLAY, -1},
    {STR_CHIP_POWER_WHEEL, STR_BUTTON_SEEK, ICON_CONTROLS, WHEEL_BUTTON_POWER_TURN},
    {STR_CHIP_WHEEL, STR_QUICK_MENU, ICON_CONTROLS, WHEEL_BUTTON_TURN},
    {STR_BUTTON_DOUBLE_CENTER, STR_CHIP_BACK, ICON_PLAY, WHEEL_BUTTON_DOUBLE_CENTER},
#else
    {STR_BUTTON_PLAY_TAP, STR_BUTTON_PLAY_OR_PAUSE, ICON_PLAY, -1},
    {STR_BUTTON_PLAY_HOLD, STR_BUTTON_TRACK_ACTIONS, ICON_PLAY, -1},
    {STR_BUTTON_MENU_TAP, STR_QUICK_SETTINGS, ICON_KEY_MENU, -1},
    {STR_BUTTON_MENU_HOLD, STR_LYRICS, ICON_KEY_MENU, -1},
    {STR_BUTTON_HOLD_PLAY_VOL, STR_BUTTON_SKIP_TRACK, ICON_PLAY, -1},
    {STR_BUTTON_HOLD_MENU_VOL, STR_BUTTON_SEEK, ICON_KEY_MENU, -1},
#endif
};

static const ButtonSettings *owner_of(const void *row)
{
    return ((const MenuItem *)row)->shown_context;
}

static int row_of(const void *context)
{
    return (int)((const MenuItem *)context - owner_of(context)->items);
}

static void publish(const ButtonSettings *buttons, Settings *next, bool defaults_restored)
{
    if (buttons->config.changed != NULL) {
        buttons->config.changed(buttons->config.context, next, defaults_restored);
    } else {
        *buttons->config.settings = *next;
    }
}

#if !BOARD_INPUT_HAS_WHEEL || defined ECHO_DEBUG_LOOP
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

#endif

static ScreenAction open_choice(ButtonSettings *buttons, ChoiceConfig choice)
{
    choice.theme = buttons->config.theme;
    return screen_action_push(choice_screen_init(&buttons->choice, choice));
}

#if !BOARD_INPUT_HAS_WHEEL
static const StringId HOLD_BACK_SCREENS[] = {STR_START_MAIN_MENU, STR_START_SCREEN};
static const StringId SHOWN_LONG_ACTIONS[] = {
    STR_BUTTON_SCREEN_ACTION, STR_QUICK_SETTINGS, STR_UP_NEXT,
    STR_ADD_TO_TAPE,          STR_SHUFFLE,        STR_SLEEP_TIMER};

static int long_current(const void *context)
{
    const ButtonSettings *buttons = context;
    return buttons->config.settings->long_press_action;
}

static int active_long_action(const ButtonSettings *buttons)
{
    int action = long_current(buttons);
    return action > 0 && action < BUTTON_LONG_ACTION_COUNT ? action : 0;
}

static const char *long_value(const void *context)
{
    return i18n_text(SHOWN_LONG_ACTIONS[active_long_action(context)]);
}

static ScreenAction long_open(void *context)
{
    return open_choice(context, (ChoiceConfig){.title = i18n_text(STR_BUTTON_MENU_HOLD_EVERYWHERE),
                                               .option_ids = SHOWN_LONG_ACTIONS,
                                               .option_count = 6,
                                               .current = long_current,
                                               .choose = long_choose,
                                               .context = context});
}

static int hold_back_current(const void *context)
{
    const ButtonSettings *buttons = context;
    return buttons->config.settings->hold_back_opens_start;
}

static const char *hold_back_value(const void *context)
{
    return i18n_text(HOLD_BACK_SCREENS[hold_back_current(context)]);
}

static void hold_back_choose(void *context, int screen)
{
    const ButtonSettings *buttons = context;
    Settings next = *buttons->config.settings;
    next.hold_back_opens_start = screen == 1;
    publish(buttons, &next, false);
}

static ScreenAction hold_back_open(void *context)
{
    return open_choice(context, (ChoiceConfig){.title = i18n_text(STR_CHIP_HOLD_BACK),
                                               .option_ids = HOLD_BACK_SCREENS,
                                               .option_count = 2,
                                               .current = hold_back_current,
                                               .choose = hold_back_choose,
                                               .context = context});
}
#endif

static bool chord_entry(int index)
{
    int wheel = ROWS[index].wheel;
    return wheel >= 0 ? wheel <= WHEEL_BUTTON_POWER_TURN : index >= PLAYBACK_BUTTON_COUNT;
}

static uint8_t *entry_action(int index, Settings *settings)
{
#if BOARD_INPUT_HAS_WHEEL
    if (ROWS[index].wheel >= 0) {
        return &settings->wheel_buttons[ROWS[index].wheel];
    }
#endif
    return chord_entry(index) ? &settings->volume_chords[index - PLAYBACK_BUTTON_COUNT]
                              : &settings->button_actions[index];
}

static int current(const void *context)
{
    return *entry_action(row_of(context) - BUTTON_ROW_FIRST, owner_of(context)->config.settings);
}

static int action_count(int index)
{
    return chord_entry(index) ? BUTTON_CHORD_COUNT : BUTTON_ACTION_COUNT;
}

static const StringId *action_labels(int index)
{
    return chord_entry(index) ? CHORD_ACTIONS : SHOWN_ACTIONS;
}

StringId button_settings_meaning(Settings *settings, PlaybackButton button)
{
    int index = (int)button;
    int action = *entry_action(index, settings);
    return action > 0 && action < action_count(index) ? action_labels(index)[action]
                                                      : ROWS[index].action;
}

StringId button_settings_quick_key(Settings *settings)
{
#if BOARD_INPUT_HAS_WHEEL
    if (settings->wheel_buttons[WHEEL_BUTTON_TURN] == BUTTON_CHORD_DEFAULT) {
        return STR_CHIP_WHEEL;
    }
#endif
    for (int i = 0; i < BUTTON_ENTRY_COUNT; i++) {
#if !BOARD_INPUT_HAS_WHEEL
        if (i == PLAYBACK_MENU_HOLD && settings->long_press_action != 0) {
            continue;
        }
#endif
        if (!chord_entry(i) && *entry_action(i, settings) == BUTTON_ACTION_QUICK_MENU) {
            return ROWS[i].label;
        }
    }
    return !BOARD_INPUT_HAS_WHEEL &&
                   settings->button_actions[PLAYBACK_PLAY_HOLD] == BUTTON_ACTION_DEFAULT
               ? STR_BUTTON_TRACK_ACTIONS
               : STR_SETTINGS;
}

static const char *value(const void *context)
{
    int index = row_of(context) - BUTTON_ROW_FIRST;
#if !BOARD_INPUT_HAS_WHEEL
    if (index == PLAYBACK_MENU_HOLD) {
        int global = active_long_action(owner_of(context));
        if (global != 0) {
            return i18n_text(SHOWN_LONG_ACTIONS[global]);
        }
    }
#endif
    int action = current(context);
    if (action == 0 || action >= action_count(index)) {
        return i18n_text(ROWS[index].action);
    }
    static char shown[BUTTON_VALUE_BYTES];
    StringBuilder text = string_builder_make(shown, sizeof shown);
    StringId id = action_labels(index)[action];
    if (index == PLAYBACK_VOLUME_UP_HOLD || index == PLAYBACK_VOLUME_DOWN_HOLD) {
        if (action == BUTTON_ACTION_VOLUME_UP) {
            id = STR_BUTTON_KEEP_RAISING;
        } else if (action == BUTTON_ACTION_VOLUME_DOWN) {
            id = STR_BUTTON_KEEP_LOWERING;
        }
    }
    const char *label = i18n_text(id);
    if (BOARD_COMPACT_DISPLAY && theme_is_portrait(owner_of(context)->config.theme)) {
        string_builder_append(&text, label);
        string_builder_append_char(&text, '*');
    } else {
        i18n_format_text(&text, STR_BUTTON_CUSTOM_VALUE, label);
    }
    return shown;
}

static void choose(void *context, int action)
{
    int index = row_of(context) - BUTTON_ROW_FIRST;
    if (action < 0 || action >= action_count(index)) {
        return;
    }
    Settings next = *owner_of(context)->config.settings;
    *entry_action(index, &next) = (uint8_t)action;
    publish(owner_of(context), &next, false);
}

static ScreenAction open(void *context)
{
    ButtonSettings *buttons = (ButtonSettings *)(uintptr_t)owner_of(context);
    int index = row_of(context) - BUTTON_ROW_FIRST;
#if !BOARD_INPUT_HAS_WHEEL
    if (index == PLAYBACK_MENU_HOLD && active_long_action(buttons) != 0) {
        return long_open(buttons);
    }
#endif
    return open_choice(buttons, (ChoiceConfig){.title = i18n_text(ROWS[index].label),
                                               .option_ids = action_labels(index),
                                               .option_count = action_count(index),
                                               .current = current,
                                               .choose = choose,
                                               .context = context});
}

static bool shown_on(const Settings *settings, int row)
{
    switch (row) {
    case BUTTON_ROW_HINTS:
        return settings->button_hints;
#if BOARD_INPUT_HAS_WHEEL
    case BUTTON_ROW_LONG:
        return !settings->slow_wheel;
    case BUTTON_ROW_BACK_HINT:
        return !settings->hide_back_hint;
    case BUTTON_ROW_FEEDBACK:
        return !settings->hide_wheel_feedback;
#endif
    default:
        return settings->buttons_wake;
    }
}

static const char *switch_value(const void *context)
{
    const Settings *settings = owner_of(context)->config.settings;
    int row = row_of(context);
#if BOARD_INPUT_HAS_HEADSET_REMOTE
    if (row == BUTTON_ROW_HEADSET_HOLD) {
        return i18n_text(settings->headset_hold_volume ? STR_BUTTON_REPEAT_VOLUME
                                                       : STR_BUTTON_SKIP_TRACKS);
    }
#endif
    return i18n_text(shown_on(settings, row) ? STR_ON : STR_OFF);
}

static ScreenAction flip(void *context)
{
    Settings next = *owner_of(context)->config.settings;
    int row = row_of(context);
#if BOARD_INPUT_HAS_WHEEL
    next.slow_wheel ^= row == BUTTON_ROW_LONG;
    next.hide_wheel_feedback ^= row == BUTTON_ROW_FEEDBACK;
    next.hide_back_hint ^= row == BUTTON_ROW_BACK_HINT;
#endif
#if BOARD_INPUT_HAS_HEADSET_REMOTE
    next.headset_hold_volume ^= row == BUTTON_ROW_HEADSET_HOLD;
#endif
    next.button_hints ^= row == BUTTON_ROW_HINTS;
    next.buttons_wake ^= row == BUTTON_ROW_WAKE;
    publish(owner_of(context), &next, false);
    return screen_action_none();
}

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
    next.hold_back_opens_start = false;
    next.button_hints = true;
    next.headset_hold_volume = false;
    next.buttons_wake = BOARD_INPUT_HAS_WHEEL;
#if BOARD_INPUT_HAS_WHEEL
    memset(next.wheel_buttons, 0, sizeof next.wheel_buttons);
#endif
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

static void playback_row(const ButtonSettings *owner, MenuItem *item, int index)
{
    const PlaybackRow *row = &ROWS[index];
    *item = (MenuItem){.label = i18n_text(row->label),
                       .select = open,
                       .context = item,
                       .shown_context = owner,
                       .value = value,
                       .opens = true,
                       .icon = (uint8_t)row->icon};
}

static void switch_row(const ButtonSettings *owner, MenuItem *item, StringId label, IconId icon)
{
    *item = (MenuItem){.label = i18n_text(label),
                       .select = flip,
                       .context = item,
                       .shown_context = owner,
                       .value = switch_value,
                       .icon = (uint8_t)icon};
}

static void bind_shared_rows(ButtonSettings *buttons)
{
    MenuItem *items = buttons->items;
#if BOARD_INPUT_HAS_WHEEL
    switch_row(buttons, &items[BUTTON_ROW_LONG], STR_WHEEL_ACCELERATION, ICON_CONTROLS);
    switch_row(buttons, &items[BUTTON_ROW_BACK_HINT], STR_WHEEL_BACK_HINT, ICON_TURN_CCW);
    switch_row(buttons, &items[BUTTON_ROW_FEEDBACK], STR_WHEEL_FEEDBACK, ICON_CONTROLS);
#else
    items[BUTTON_ROW_LONG] = (MenuItem){.label = i18n_text(STR_BUTTON_MENU_HOLD_EVERYWHERE),
                                        .select = long_open,
                                        .context = buttons,
                                        .value = long_value,
                                        .opens = true,
                                        .icon = ICON_KEY_MENU};
    items[BUTTON_ROW_HOLD_BACK] = (MenuItem){.label = i18n_text(STR_CHIP_HOLD_BACK),
                                             .select = hold_back_open,
                                             .context = buttons,
                                             .value = hold_back_value,
                                             .opens = true,
                                             .icon = ICON_START};
#endif
    switch_row(buttons, &items[BUTTON_ROW_HINTS], STR_BUTTON_HINTS, ICON_INFO);
#if BOARD_INPUT_HAS_HEADSET_REMOTE
    switch_row(buttons, &items[BUTTON_ROW_HEADSET_HOLD], STR_BUTTON_HEADSET_VOL_HOLD, ICON_SPEAKER);
#endif
    switch_row(buttons, &items[BUTTON_ROW_WAKE], STR_BUTTONS_WAKE_SCREEN, ICON_CONTROLS);
}

static void bind_rows(ButtonSettings *buttons)
{
    MenuItem *items = buttons->items;
    items[0] = section(STR_NOW_PLAYING);
    for (int index = 0; index < BUTTON_ENTRY_COUNT; index++) {
        playback_row(buttons, &items[BUTTON_ROW_FIRST + index], index);
    }
    items[BUTTON_ROW_EVERY_SCREEN] = section(STR_BUTTONS_EVERY_SCREEN);
    bind_shared_rows(buttons);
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
                       .small_detail = true};
    Screen *screen = menu_screen_init(&buttons->menu, menu);
    buttons->menu.list.compact_portrait = HAL_DISPLAY_SHORT_SIDE < 240;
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
    STR_BUTTON_NEXT_ALBUM,
    STR_BUTTON_PREVIOUS_ALBUM,
    STR_QUICK_MENU,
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
