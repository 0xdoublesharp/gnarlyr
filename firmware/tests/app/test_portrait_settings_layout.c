#include <string.h>

#include "button_settings.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "settings_choose.h"
#include "settings_screens.h"
#include "text_spy.h"
#include "ui/label.h"
#include "ui/marquee.h"

static Color pixels[HAL_DISPLAY_SHORT_SIDE * HAL_DISPLAY_LONG_SIDE];
static Theme theme;
static SettingsStore store;
static ButtonSettings buttons;
static int changed_count;

static bool choose_setting(SettingsScreens *screens, DebugSpan title, DebugSpan option)
{
    SettingsChooseTarget target = {screens, &SETTINGS_CHOOSE_TABLES};
    return settings_choose(&target, title, option);
}

static bool choose_control(DebugSpan title, DebugSpan option)
{
    return settings_choose_button(&BUTTON_CHOICES, &buttons, title, option);
}

static void settings_changed(void *context, Settings *next, bool defaults_restored)
{
    (void)defaults_restored;
    CHECK(context == &changed_count);
    store.settings = *next;
    changed_count++;
}

static DebugSpan span_of(const char *text)
{
    return (DebugSpan){.text = text, .length = strlen(text)};
}

static void open_controls(TextSize size, Orientation orientation)
{
    fake_hal_reset();
    i18n_detach();
    theme = BOARD_THEME;
    default_theme_set_text_size(&theme, size);
    default_theme_set_orientation(&theme, orientation);
    theme.colors.selection_shine = 0x001F;
    theme.colors.selection_top = 0x001F;
    theme.colors.selection_background = 0x001F;
    store.settings = settings_defaults();
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        store.settings.button_actions[index] = BUTTON_ACTION_HOME;
    }
    button_settings_init(&buttons,
                         (ButtonSettingsConfig){.settings = &store.settings, .theme = &theme});
    buttons.menu.screen.enter(&buttons.menu, 0);
}

static void check_one_line_rows(const MenuScreen *menu)
{
    CHECK_EQUAL(LIST_LINES_ONE, menu->list.lines);
    CHECK_EQUAL(theme_visible_rows(&theme), menu->list.visible_rows);
}

static void value_rows_follow_the_portrait_row_height(void)
{
    open_controls(TEXT_SIZE_LARGE, ORIENTATION_PORTRAIT);
    check_one_line_rows(&buttons.menu);
}

static bool shown_whole(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->shown, text) == 0 && strcmp(entry->rest, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool label_is_readable(const MenuScreen *menu, int index)
{
    return !rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)) ||
           shown_whole(menu->model.label(menu, index));
}

static void every_control_label_can_be_read_in_portrait(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        open_controls((TextSize)size, ORIENTATION_PORTRAIT);
        MenuScreen *menu = &buttons.menu;
        for (int index = BUTTON_ROW_FIRST; index < BUTTON_ROW_SKIP; index++) {
            list_view_select(&menu->list, index, 0);
            menu->screen.update(menu, 1400);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            text_spy_reset();
            marquee_watch_start();
            menu->screen.draw(menu, &canvas);
            check_one_line_rows(menu);
            CHECK(label_is_readable(menu, index));
            CHECK(index >= menu->list.top);
            CHECK(index < menu->list.top + menu->list.visible_rows);
        }
    }
}

static void draw_control(int row)
{
    MenuScreen *menu = &buttons.menu;
    list_view_select(&menu->list, row, 0);
    menu->screen.update(menu, 1400);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    menu->screen.draw(menu, &canvas);
}

static void every_on_off_control_shows_its_state_in_portrait(void)
{
    static const int SWITCHES[] = {BUTTON_ROW_HINTS, BUTTON_ROW_WAKE};
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        open_controls((TextSize)size, ORIENTATION_PORTRAIT);
        for (size_t index = 0; index < sizeof SWITCHES / sizeof SWITCHES[0]; index++) {
            const MenuItem *item = &buttons.items[SWITCHES[index]];
            for (int press = 0; press < 2; press++) {
                CHECK_EQUAL(SCREEN_ACTION_NONE, item->select(item->context).type);
                draw_control(SWITCHES[index]);
                CHECK(shown_whole(item->value(item->context)));
            }
        }
    }
}

static void settings_values_use_the_same_whole_label_layout_in_large_portrait(void)
{
    open_controls(TEXT_SIZE_LARGE, ORIENTATION_PORTRAIT);
    static SettingsScreens screens;
    static Player player;
    static Library library;
    static PowerPolicy power;
    static Toast toast;
    static BluetoothLink link;
    static BluetoothScreen bluetooth;
    player_init(&player, &library);
    bluetooth_screen_init(&bluetooth, &link, &theme);
    SettingsContext context = {.store = &store,
                               .player = &player,
                               .power = &power,
                               .toast = &toast,
                               .bluetooth = &bluetooth,
                               .theme = &theme};
    settings_screens_init(&screens, context, &theme);
    const MenuItem *display = &screens.groups[SETTINGS_GROUP_DISPLAY];
    Screen *screen = display->select(display->context).target;
    CHECK(screen == &screens.group_menu.screen);
    screen->enter(screen->context, 0);
    MenuScreen *menu = &screens.group_menu;
    bool has_status_bar = false;
    for (int row = 0; row < menu->model.count(menu); row++) {
        const char *label = menu->model.label(menu, row);
        has_status_bar |= label != NULL && strcmp(label, "Status bar") == 0;
    }
    CHECK(has_status_bar);
    int index = 0;
    while (index < menu->model.count(menu) &&
           strcmp(menu->model.label(menu, index), i18n_text(STR_SCREEN_TIMEOUT)) != 0) {
        index++;
    }
    CHECK(index < menu->model.count(menu));
    list_view_select(&menu->list, index, 0);
    screen->update(screen->context, 1400);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    marquee_watch_start();
    screen->draw(screen->context, &canvas);
    check_one_line_rows(menu);
    CHECK(label_is_readable(menu, index));
    CHECK(shown_whole(menu->model.detail(menu, index)));
}

static void status_bar_choices_fit_every_size_and_orientation_and_save_independently(void)
{
    static SettingsScreens screens;
    static Player player;
    static Library library;
    static PowerPolicy power;
    static Toast toast;
    static BluetoothLink link;
    static BluetoothScreen bluetooth;
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            open_controls((TextSize)size, (Orientation)orientation);
            player_init(&player, &library);
            bluetooth_screen_init(&bluetooth, &link, &theme);
            SettingsContext context = {.store = &store,
                                       .player = &player,
                                       .power = &power,
                                       .toast = &toast,
                                       .bluetooth = &bluetooth,
                                       .theme = &theme};
            settings_screens_init(&screens, context, &theme);
            CHECK(strcmp(screens.groups[SETTINGS_GROUP_BUTTONS].label,
                         i18n_text(STR_SETTINGS_BUTTONS)) == 0);
            for (int row = 0; row < SETTINGS_STATUS_COUNT; row++) {
                const MenuItem *item = &screens.status_items[row];
                CHECK(text_width(theme.fonts.body, item->label) <=
                      theme.metrics.screen_width - 2 * theme.metrics.padding);
                CHECK(item->value(item->context) != NULL);
                ScreenAction action = item->select(item->context);
                bool opens = row == 0 || row == 4 || row == 5;
                CHECK_EQUAL(opens, item->opens);
                CHECK_EQUAL(opens, action.target != NULL);
            }
            store.settings.status_items = 0xD0;
            DebugSpan title = {i18n_text(STR_STATUS_VOLUME), 0};
            title.length = strlen(title.text);
            DebugSpan option = {i18n_text(STR_ON), 0};
            option.length = strlen(option.text);
            CHECK(choose_setting(&screens, title, option));
            CHECK_EQUAL(0xD0 | SETTINGS_STATUS_VOLUME, store.settings.status_items);
            title = (DebugSpan){i18n_text(STR_STATUS_LAYOUT), 0};
            title.length = strlen(title.text);
            option = (DebugSpan){i18n_text(STR_STATUS_COMPACT), 0};
            option.length = strlen(option.text);
            CHECK(choose_setting(&screens, title, option));
            CHECK(store.settings.status_bar_compact);
            CHECK_EQUAL(0xD0 | SETTINGS_STATUS_VOLUME, store.settings.status_items);
            option = (DebugSpan){i18n_text(STR_STATUS_STANDARD), 0};
            option.length = strlen(option.text);
            CHECK(choose_setting(&screens, title, option));
            CHECK(!store.settings.status_bar_compact);
        }
    }
}

static void open_default_buttons(TextSize size)
{
    open_controls(size, ORIENTATION_LANDSCAPE);
    store.settings = settings_defaults();
    buttons.menu.screen.enter(&buttons.menu, 0);
}

static void default_button_values_fit_beside_their_labels_in_landscape(void)
{
    for (int size = TEXT_SIZE_SMALL; size <= TEXT_SIZE_MEDIUM; size++) {
        open_default_buttons((TextSize)size);
        check_one_line_rows(&buttons.menu);
    }
}

static void buttons_name_the_effective_action_and_mark_only_changed_ones_custom(void)
{
    static const StringId defaults[PLAYBACK_BUTTON_COUNT] = {
        STR_BUTTON_RAISE_VOLUME,  STR_BUTTON_KEEP_RAISING,
        STR_BUTTON_LOWER_VOLUME,  STR_BUTTON_KEEP_LOWERING,
        STR_BUTTON_PLAY_OR_PAUSE, STR_BUTTON_TRACK_ACTIONS,
        STR_QUICK_SETTINGS,       BOARD_INPUT_HAS_WHEEL ? STR_CHIP_BACK : STR_LYRICS};
    open_default_buttons(TEXT_SIZE_MEDIUM);
    MenuScreen *menu = &buttons.menu;
    int up_hold = BUTTON_ROW_FIRST + PLAYBACK_VOLUME_UP_HOLD;
    CHECK(strcmp(i18n_text(STR_BUTTON_KEEP_RAISING), menu->model.detail(menu, up_hold)) == 0);
    store.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_NEXT;
    CHECK_EQUAL(BUTTON_ROW_FIRST, menu->list.selected);
    CHECK_EQUAL(LIST_ROW_SECTION, menu->model.role(menu, 0));
    CHECK(strcmp(i18n_text(STR_NOW_PLAYING), menu->model.label(menu, 0)) == 0);
    for (int button = 0; button < PLAYBACK_BUTTON_COUNT; button++) {
        int row = BUTTON_ROW_FIRST + button;
        bool custom = button == PLAYBACK_VOLUME_UP_HOLD;
        const char *shown = custom ? "Next track \xC2\xB7 Custom" : i18n_text(defaults[button]);
        CHECK(strcmp(shown, menu->model.detail(menu, row)) == 0);
        CHECK(menu->model.icon(menu, row) != ICON_NONE);
    }
    store.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_VOLUME_UP;
    CHECK(strcmp("Keep raising volume \xC2\xB7 Custom", menu->model.detail(menu, up_hold)) == 0);
    store.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_VOLUME_DOWN;
    CHECK(strcmp("Keep lowering volume \xC2\xB7 Custom", menu->model.detail(menu, up_hold)) == 0);
    CHECK(strcmp(i18n_text(STR_BUTTON_SKIP_TRACK), menu->model.detail(menu, BUTTON_ROW_SKIP)) == 0);
    CHECK(strcmp(i18n_text(STR_BUTTON_SEEK), menu->model.detail(menu, BUTTON_ROW_SEEK)) == 0);
    CHECK(menu->model.opens(menu, BUTTON_ROW_SKIP));
    CHECK(menu->model.opens(menu, BUTTON_ROW_SEEK));
    CHECK_EQUAL(LIST_ROW_SECTION, menu->model.role(menu, BUTTON_ROW_EVERY_SCREEN));
    StringId global = BOARD_INPUT_HAS_WHEEL ? STR_ON : STR_BUTTON_SCREEN_ACTION;
    CHECK(strcmp(i18n_text(global), menu->model.detail(menu, BUTTON_ROW_LONG)) == 0);
}

#if BOARD_INPUT_HAS_WHEEL
static void every_wheel_control_ignores_saved_menu_mappings_and_can_be_changed(void)
{
    open_controls(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    store.settings.volume_chords[1] = BUTTON_CHORD_OFF;
    const MenuItem *rows = &buttons.items[BUTTON_ROW_FIRST];
    CHECK(strcmp(rows[PLAYBACK_PLAY_TAP].label, i18n_text(STR_CHIP_CENTER)) == 0);
    CHECK(strcmp(rows[PLAYBACK_PLAY_HOLD].label, i18n_text(STR_CHIP_HOLD_CENTER)) == 0);
    CHECK(strcmp(buttons.items[BUTTON_ROW_SKIP].label, i18n_text(STR_BUTTON_CENTER_VOL)) == 0);
    const int indices[] = {PLAYBACK_MENU_TAP, PLAYBACK_MENU_HOLD, PLAYBACK_BUTTON_COUNT + 1,
                           BUTTON_ROW_TURN - BUTTON_ROW_FIRST,
                           BUTTON_ROW_DOUBLE - BUTTON_ROW_FIRST};
    const StringId labels[] = {STR_SIDE_CW, STR_SIDE_CCW, STR_CHIP_POWER_WHEEL, STR_CHIP_WHEEL,
                               STR_BUTTON_DOUBLE_CENTER};
    const StringId actions[] = {STR_QUICK_SETTINGS, STR_CHIP_BACK, STR_BUTTON_SEEK, STR_QUICK_MENU,
                                STR_CHIP_BACK};
    const WheelButton controls[] = {WHEEL_BUTTON_SIDE_RIGHT, WHEEL_BUTTON_SIDE_LEFT,
                                    WHEEL_BUTTON_POWER_TURN, WHEEL_BUTTON_TURN,
                                    WHEEL_BUTTON_DOUBLE_CENTER};
    for (int index = 0; index < 5; index++) {
        const MenuItem *row = &rows[indices[index]];
        CHECK(row->opens && row->select != NULL);
        CHECK(strcmp(row->label, i18n_text(labels[index])) == 0);
        CHECK(strcmp(row->value(row->context), i18n_text(actions[index])) == 0);
        (void)row->select(row->context);
        const ChoiceConfig *choice = &buttons.choice.config;
        CHECK_EQUAL(index == 2 || index == 3 ? (int)BUTTON_CHORD_COUNT : (int)BUTTON_ACTION_COUNT,
                    choice->option_count);
        choice->choose(choice->context, 1);
        CHECK_EQUAL(1, store.settings.wheel_buttons[controls[index]]);
    }
}
#endif

static void the_chord_rows_choose_actions_and_sections_are_skipped(void)
{
    open_default_buttons(TEXT_SIZE_MEDIUM);
    MenuScreen *menu = &buttons.menu;
    list_view_select(&menu->list, BUTTON_ROW_SKIP, 0);
    KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    int configurable = BOARD_INPUT_HAS_WHEEL ? 1 : 2;
    for (int index = 0; index < configurable; index++) {
        int row = BUTTON_ROW_SKIP + index;
        list_view_select(&menu->list, row, 0);
        CHECK_EQUAL(SCREEN_ACTION_PUSH, menu->screen.handle_key(menu, play, 0).type);
        const ChoiceConfig *choice = &buttons.choice.config;
        CHECK_EQUAL(BUTTON_CHORD_COUNT, choice->option_count);
        CHECK_EQUAL(STR_BUTTON_DEFAULT, choice->option_ids[BUTTON_CHORD_DEFAULT]);
        CHECK_EQUAL(STR_BUTTON_SKIP_TRACKS, choice->option_ids[BUTTON_CHORD_SKIP]);
        CHECK_EQUAL(STR_BUTTON_SEEK, choice->option_ids[BUTTON_CHORD_SEEK]);
        CHECK_EQUAL(STR_VOLUME, choice->option_ids[BUTTON_CHORD_VOLUME]);
        CHECK_EQUAL(STR_OFF, choice->option_ids[BUTTON_CHORD_OFF]);
        CHECK_EQUAL(BUTTON_CHORD_DEFAULT, choice->current(choice->context));
        choice->choose(choice->context, BUTTON_CHORD_COUNT);
        CHECK_EQUAL(BUTTON_CHORD_DEFAULT, choice->current(choice->context));
        choice->choose(choice->context, BUTTON_CHORD_VOLUME);
        CHECK_EQUAL(BUTTON_CHORD_VOLUME, store.settings.volume_chords[index]);
        CHECK(strcmp("Volume \xC2\xB7 Custom", menu->model.detail(menu, row)) == 0);
    }
    list_view_select(&menu->list, BUTTON_ROW_SKIP, 0);
    KeyEvent next = {.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS};
    for (int row = BUTTON_ROW_SKIP + 1; row <= BUTTON_ROW_EVERY_SCREEN; row++) {
        menu->screen.handle_key(menu, next, 0);
    }
    CHECK_EQUAL(BUTTON_ROW_LONG, menu->list.selected);
}

static void a_playback_row_offers_seek_forward_and_rewind(void)
{
    open_default_buttons(TEXT_SIZE_MEDIUM);
    const MenuItem *row = &buttons.items[BUTTON_ROW_FIRST + PLAYBACK_VOLUME_UP_HOLD];
    CHECK_EQUAL(SCREEN_ACTION_PUSH, row->select(row->context).type);
    const ChoiceConfig *choice = &buttons.choice.config;
    CHECK_EQUAL(STR_BUTTON_SEEK_FORWARD, choice->option_ids[BUTTON_ACTION_SEEK_FORWARD]);
    CHECK_EQUAL(STR_BUTTON_REWIND, choice->option_ids[BUTTON_ACTION_REWIND]);
    choice->choose(choice->context, BUTTON_ACTION_SEEK_FORWARD);
    CHECK_EQUAL(BUTTON_ACTION_SEEK_FORWARD, choice->current(choice->context));
    CHECK(strcmp("Seek forward \xC2\xB7 Custom", row->value(row->context)) == 0);
    choice->choose(choice->context, BUTTON_ACTION_REWIND);
    CHECK_EQUAL(BUTTON_ACTION_REWIND, choice->current(choice->context));
    CHECK(strcmp("Rewind \xC2\xB7 Custom", row->value(row->context)) == 0);
}

static void a_playback_row_offers_cycle_gain(void)
{
    open_default_buttons(TEXT_SIZE_MEDIUM);
    const MenuItem *row = &buttons.items[BUTTON_ROW_FIRST + PLAYBACK_PLAY_TAP];
    CHECK_EQUAL(SCREEN_ACTION_PUSH, row->select(row->context).type);
    const ChoiceConfig *choice = &buttons.choice.config;
    CHECK_EQUAL(STR_BUTTON_CYCLE_GAIN, choice->option_ids[BUTTON_ACTION_CYCLE_GAIN]);
    choice->choose(choice->context, BUTTON_ACTION_CYCLE_GAIN);
    CHECK_EQUAL(BUTTON_ACTION_CYCLE_GAIN, choice->current(choice->context));
    CHECK(strcmp("Cycle gain \xC2\xB7 Custom", row->value(row->context)) == 0);
}

static void control_choices_validate_names_and_report_each_change(void)
{
    open_controls(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    changed_count = 0;
    buttons.config.changed = settings_changed;
    buttons.config.context = &changed_count;

    CHECK(choose_control(span_of(i18n_text(STR_MENU_LONG_ACTION)),
                         span_of(i18n_text(STR_SLEEP_TIMER))));
    CHECK_EQUAL(5, store.settings.long_press_action);
    CHECK_EQUAL(1, changed_count);

    CHECK(choose_control(span_of(i18n_text(STR_BUTTON_VOLUME_UP_TAP)),
                         span_of(i18n_text(STR_BUTTON_HOME))));
    CHECK_EQUAL(BUTTON_ACTION_HOME, store.settings.button_actions[PLAYBACK_VOLUME_UP_TAP]);
    CHECK_EQUAL(2, changed_count);

    CHECK(!choose_control(span_of(i18n_text(STR_MENU_LONG_ACTION)), span_of("Not an action")));
    CHECK(!choose_control(span_of("Not a button"), span_of(i18n_text(STR_BUTTON_HOME))));
    CHECK_EQUAL(2, changed_count);
}

static void control_menu_recovers_invalid_values_and_bounds_choice_callbacks(void)
{
    open_controls(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    changed_count = 0;
    buttons.config.changed = settings_changed;
    buttons.config.context = &changed_count;

    store.settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = UINT8_MAX;
    const MenuItem *volume_up = &buttons.items[BUTTON_ROW_FIRST + PLAYBACK_VOLUME_UP_TAP];
    CHECK(strcmp(volume_up->value(volume_up->context), i18n_text(STR_BUTTON_RAISE_VOLUME)) == 0);
    ScreenAction action = volume_up->select(volume_up->context);
    CHECK(action.target == &buttons.choice.screen);
    CHECK_EQUAL(UINT8_MAX, buttons.choice.config.current(buttons.choice.config.context));
    buttons.choice.config.choose(buttons.choice.config.context, -1);
    buttons.choice.config.choose(buttons.choice.config.context, BUTTON_ACTION_COUNT);
    CHECK_EQUAL(0, changed_count);
    buttons.choice.config.choose(buttons.choice.config.context, BUTTON_ACTION_NEXT);
    CHECK_EQUAL(BUTTON_ACTION_NEXT, store.settings.button_actions[PLAYBACK_VOLUME_UP_TAP]);
    CHECK_EQUAL(1, changed_count);

    store.settings.long_press_action = UINT8_MAX;
    const MenuItem *long_row = &buttons.items[BUTTON_ROW_LONG];
#if BOARD_INPUT_HAS_WHEEL
    CHECK(strcmp(long_row->label, i18n_text(STR_WHEEL_ACCELERATION)) == 0);
    CHECK(strcmp(long_row->value(long_row->context), i18n_text(STR_ON)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, long_row->select(long_row->context).type);
    CHECK(store.settings.slow_wheel);
    const MenuItem *feedback = &buttons.items[BUTTON_ROW_FEEDBACK];
    CHECK(strcmp(feedback->value(feedback->context), i18n_text(STR_ON)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, feedback->select(feedback->context).type);
    CHECK(store.settings.hide_wheel_feedback && store.settings.slow_wheel);
    const MenuItem *back = &buttons.items[BUTTON_ROW_BACK_HINT];
    CHECK(strcmp(back->value(back->context), i18n_text(STR_ON)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, back->select(back->context).type);
    CHECK(store.settings.hide_back_hint);
    CHECK(strcmp(back->value(back->context), i18n_text(STR_OFF)) == 0);
    CHECK(strcmp(feedback->value(feedback->context), i18n_text(STR_OFF)) == 0);
    CHECK(strcmp(long_row->value(long_row->context), i18n_text(STR_OFF)) == 0);
#else
    CHECK(strcmp(long_row->value(long_row->context), i18n_text(STR_BUTTON_SCREEN_ACTION)) == 0);
    action = long_row->select(long_row->context);
    CHECK(action.target == &buttons.choice.screen);
    buttons.choice.config.choose(buttons.choice.config.context, -1);
    buttons.choice.config.choose(buttons.choice.config.context, 6);
    CHECK_EQUAL(1, changed_count);
    buttons.choice.config.choose(buttons.choice.config.context, 1);
    CHECK_EQUAL(1, store.settings.long_press_action);
#endif
    CHECK_EQUAL(2 + 2 * BOARD_INPUT_HAS_WHEEL, changed_count);

    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        store.settings.button_actions[index] = UINT8_MAX;
    }
    store.settings.long_press_action = UINT8_MAX;
    action = buttons.items[BUTTON_ROW_RESET].select(buttons.items[BUTTON_ROW_RESET].context);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK_EQUAL(0, store.settings.long_press_action);
    CHECK(!store.settings.slow_wheel && !store.settings.hide_wheel_feedback &&
          !store.settings.hide_back_hint);
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        CHECK_EQUAL(settings_default_button_action((PlaybackButton)index),
                    store.settings.button_actions[index]);
    }
    CHECK_EQUAL(3 + 2 * BOARD_INPUT_HAS_WHEEL, changed_count);
}

static void debug_choices_handle_dynamic_options_and_reject_unknown_text(void)
{
    open_controls(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    static SettingsScreens screens;
    static Player player;
    static Library library;
    static PowerPolicy power;
    static Toast toast;
    static BluetoothLink link;
    static BluetoothScreen bluetooth;
    player_init(&player, &library);
    bluetooth_screen_init(&bluetooth, &link, &theme);
    SettingsContext context = {.store = &store,
                               .player = &player,
                               .power = &power,
                               .toast = &toast,
                               .bluetooth = &bluetooth,
                               .theme = &theme};
    settings_screens_init(&screens, context, &theme);

    CHECK(choose_setting(&screens, span_of(i18n_text(STR_BRIGHTNESS)), span_of("5")));
    CHECK_EQUAL(SETTINGS_BRIGHTNESS_MIN + 4, store.settings.brightness);
    uint8_t brightness = store.settings.brightness;
    uint8_t status_items = store.settings.status_items;
    CHECK(!choose_setting(&screens, span_of(i18n_text(STR_BRIGHTNESS)), span_of("Not a level")));
    CHECK(
        !choose_setting(&screens, span_of(i18n_text(STR_STATUS_VOLUME)), span_of("Not an option")));
    CHECK(!choose_setting(&screens, span_of("Not a setting"), span_of(i18n_text(STR_ON))));
    CHECK_EQUAL(brightness, store.settings.brightness);
    CHECK_EQUAL(status_items, store.settings.status_items);
}

static SettingsScreens grouped;

static void open_grouped(void)
{
    static Player player;
    static Library library;
    static PowerPolicy power;
    static Toast toast;
    static BluetoothLink link;
    static BluetoothScreen bluetooth;
    open_controls(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    player_init(&player, &library);
    bluetooth_link_start(&link, &toast, 0);
    bluetooth_screen_init(&bluetooth, &link, &theme);
    SettingsContext context = {.store = &store,
                               .player = &player,
                               .power = &power,
                               .toast = &toast,
                               .bluetooth = &bluetooth,
                               .theme = &theme};
    Screen *screen = settings_screens_init(&grouped, context, &theme);
    screen->enter(screen->context, 0);
}

static int changed_option(const SettingChoice *choice)
{
    SettingsContext *context = &grouped.context;
    switch (choice->title) {
    case STR_LANGUAGE:
        return 1;
    case STR_USB_MODE:
        for (int index = 0; index < choice->option_count; index++) {
            if (choice->options[index] == STR_PLUG_DAC) {
                return index;
            }
        }
        CHECK(false);
        return 0;
    case STR_BATTERY_READOUT:
        return 2;
    default:
        return (SETTINGS_CHOOSE_TABLES.current(choice, context) + 1) % choice->option_count;
    }
}

static void settings_write_failure_keeps_regular_choices_and_side_effects_unchanged(void)
{
    open_grouped();
    store = (SettingsStore){.settings = settings_defaults(), .equalizer_slot = 2};
    SettingsContext *context = &grouped.context;
    bool language_requested = false;
    context->language_requested = &language_requested;
    *context->languages = (LanguageList){.count = 2, .codes = {"en", "fr"}};
    settings_store_restore_playback(&store, context->player, 0);
    settings_store_apply_hardware(&store.settings);
    CHECK(settings_store_save(&store));
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);

    Settings previous = store.settings;
    Player player = *context->player;
    Theme previous_theme = theme;
    PowerPolicy power = *context->power;
    BatteryEstimate battery = store.battery;
    for (int index = 0; index < SETTINGS_CHOICE_COUNT; index++) {
        const SettingChoice *choice = &SETTINGS_CHOOSE_TABLES.choices[index];
        if (choice->title == STR_SLEEP_TIMER || choice->title == STR_PREFERRED_OUTPUT) {
            continue;
        }
        context->toast->visible = false;
        SETTINGS_CHOOSE_TABLES.choose(choice, context, changed_option(choice));
        CHECK(context->toast->visible);
        CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), context->toast->text) == 0);
        CHECK(memcmp(&previous, &store.settings, sizeof previous) == 0);
        CHECK(memcmp(&player, context->player, sizeof player) == 0);
        CHECK(memcmp(&previous_theme, &theme, sizeof theme) == 0);
        CHECK(memcmp(&power, context->power, sizeof power) == 0);
        CHECK(memcmp(&battery, &store.battery, sizeof battery) == 0);
        CHECK(!language_requested);
        CHECK_EQUAL(2, store.equalizer_slot);
        CHECK_EQUAL(previous.brightness, fake_hal_display_brightness());
        CHECK_EQUAL(HAL_AUDIO_OUTPUT_AUTO, fake_hal_audio_output());
        CHECK_EQUAL(previous.gain, fake_hal_audio_gain());
        CHECK_EQUAL(previous.dac_filter, fake_hal_audio_filter());
        CHECK_EQUAL(previous.volume, fake_hal_audio_volume());
        CHECK_EQUAL(HAL_USB_MODE_STORAGE, fake_hal_usb_mode());
        CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    }
}

static void preferred_output_is_saved_only_when_the_bluetooth_record_can_be_written(void)
{
    open_grouped();
    DebugSpan title = span_of(i18n_text(STR_PREFERRED_OUTPUT));
    BluetoothLink *link = grouped.context.bluetooth->link;
    CHECK(!link->saved.prefer_bluetooth);
    CHECK(choose_setting(&grouped, title, span_of(i18n_text(STR_BLUETOOTH))));
    CHECK(link->saved.prefer_bluetooth);
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK(saved.prefer_bluetooth);
    fake_hal_fail_file_writes(BLUETOOTH_STORE_PATH);
    CHECK(choose_setting(&grouped, title, span_of(i18n_text(STR_RECAP_WIRED))));
    CHECK(link->saved.prefer_bluetooth);
    CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), grouped.context.toast->text) == 0);
    bluetooth_store_load(&saved);
    CHECK(saved.prefer_bluetooth);
}

static void a_failed_button_action_write_keeps_the_previous_mapping(void)
{
    open_grouped();
    store = (SettingsStore){.settings = settings_defaults()};
    CHECK(settings_store_save(&store));
    fake_hal_fail_internal_writes(SETTINGS_BUTTONS_PATH);
    const MenuItem *row = &grouped.buttons.items[BUTTON_ROW_FIRST + PLAYBACK_PLAY_TAP];
    row->select(row->context);
    ChoiceConfig *choice = &grouped.buttons.choice.config;
    choice->choose(choice->context, BUTTON_ACTION_NEXT);
    CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), grouped.context.toast->text) == 0);
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, store.settings.button_actions[PLAYBACK_PLAY_TAP]);
}

#if BOARD_INPUT_HAS_HEADSET_REMOTE
static void a_failed_headset_mode_write_leaves_settings_and_hardware_unchanged(void)
{
    open_grouped();
    store = (SettingsStore){.settings = settings_defaults()};
    CHECK(settings_store_save(&store));
    fake_hal_fail_internal_writes(SETTINGS_BUTTONS_PATH);
    const MenuItem *row = &grouped.buttons.items[BUTTON_ROW_HEADSET_HOLD];
    row->select(row->context);
    CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), grouped.context.toast->text) == 0);
    CHECK(!store.settings.headset_hold_volume);
    CHECK(!fake_hal_headset_hold_volume());
}
#endif

static void a_failed_buttons_reset_keeps_the_mappings_and_headset_mode(const char *failing_path)
{
    open_grouped();
    store = (SettingsStore){.settings = settings_defaults()};
    store.settings.long_press_action = 4;
    store.settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_NEXT;
    store.settings.headset_hold_volume = true;
    hal_input_set_headset_hold_volume(true);
    CHECK(settings_store_save(&store));
    CHECK(settings_store_save_buttons(&store, &store.settings));
    fake_hal_fail_internal_writes(failing_path);

    const MenuItem *reset = &grouped.buttons.items[BUTTON_ROW_RESET];
    reset->select(reset->context);
    CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), grouped.context.toast->text) == 0);
    CHECK_EQUAL(4, store.settings.long_press_action);
    CHECK_EQUAL(BUTTON_ACTION_NEXT, store.settings.button_actions[PLAYBACK_PLAY_TAP]);
    CHECK(store.settings.headset_hold_volume);
    CHECK(fake_hal_headset_hold_volume());
    SettingsStore loaded;
    settings_store_load(&loaded);
    CHECK_EQUAL(4, loaded.settings.long_press_action);
    CHECK_EQUAL(BUTTON_ACTION_NEXT, loaded.settings.button_actions[PLAYBACK_PLAY_TAP]);
    CHECK(loaded.settings.headset_hold_volume);
}

static void a_buttons_reset_fails_cleanly_if_settings_cannot_be_saved(void)
{
    a_failed_buttons_reset_keeps_the_mappings_and_headset_mode(SETTINGS_STORE_PATH);
}

static void a_buttons_reset_fails_cleanly_if_mappings_cannot_be_saved(void)
{
    a_failed_buttons_reset_keeps_the_mappings_and_headset_mode(SETTINGS_BUTTONS_PATH);
}

static void settings_open_with_language_fourth_and_the_guide_last(void)
{
    static const StringId order[SETTINGS_GROUP_COUNT] = {
        STR_SETTINGS_SOUND,   STR_SETTINGS_PLAYBACK,      STR_SETTINGS_DISPLAY_TEXT,
        STR_LANGUAGE,         STR_SETTINGS_POWER_BATTERY, STR_SETTINGS_CONNECTIONS,
        STR_SETTINGS_BUTTONS, STR_SETTINGS_LIBRARY,       STR_ABOUT,
        STR_QUICK_GUIDE};
    open_grouped();
    MenuScreen *menu = &grouped.menu;
    CHECK_EQUAL(SETTINGS_GROUP_COUNT, menu->model.count(menu));
    for (int row = 0; row < SETTINGS_GROUP_COUNT; row++) {
        CHECK(strcmp(i18n_text(order[row]), menu->model.label(menu, row)) == 0);
        CHECK(menu->model.icon(menu, row) != ICON_NONE);
    }
    CHECK(grouped.languages.count <= 1);
    CHECK_EQUAL(ICON_GLOBE, menu->model.icon(menu, SETTINGS_GROUP_LANGUAGE));
    CHECK(strcmp(i18n_text(STR_LANGUAGE_NAME), menu->model.detail(menu, SETTINGS_GROUP_LANGUAGE)) ==
          0);
    CHECK(menu->model.opens(menu, SETTINGS_GROUP_LANGUAGE));
}

static void settings_categories_show_only_a_submenu_chevron(void)
{
    static const int nested[] = {SETTINGS_HEADPHONES_ITEM, SETTINGS_CUSTOM_EQ_ITEM,
                                 SETTINGS_PARAMETRIC_ITEM, SETTINGS_STATUS_BAR_ITEM,
                                 SETTINGS_HOME_ITEM,       SETTINGS_HIDDEN_ITEM,
                                 SETTINGS_RESTORE_ITEM};
    open_grouped();
    MenuScreen *menu = &grouped.menu;
    for (int row = 0; row < SETTINGS_GROUP_COUNT; row++) {
        if (row != SETTINGS_GROUP_LANGUAGE) {
            CHECK(grouped.groups[row].opens);
            CHECK(grouped.groups[row].value == NULL);
            CHECK(menu->model.opens(menu, row));
            CHECK(menu->model.detail(menu, row) == NULL);
        }
    }
    for (size_t index = 0; index < sizeof nested / sizeof nested[0]; index++) {
        CHECK(grouped.items[nested[index]].opens);
        CHECK(grouped.items[nested[index]].value == NULL);
    }
}

static void a_script_chooses_each_volume_step_by_name(void)
{
    open_grouped();
    DebugSpan title = span_of("Volume steps");
    CHECK(choose_setting(&grouped, title, span_of("Large")));
    CHECK(store.settings.large_volume && !store.settings.fine_volume);
    CHECK(choose_setting(&grouped, title, span_of("Fine")));
    CHECK(!store.settings.large_volume && store.settings.fine_volume);
    CHECK(choose_setting(&grouped, title, span_of("Normal")));
    CHECK(!store.settings.large_volume && !store.settings.fine_volume);
    CHECK(!choose_setting(&grouped, title, span_of("On")));
}

static void stereo_width_is_independent_of_crossfeed(void)
{
    open_grouped();
    DebugSpan width = span_of(i18n_text(STR_STEREO_WIDTH));
    CHECK_EQUAL(0, store.settings.stereo_width);
    CHECK(choose_setting(&grouped, span_of(i18n_text(STR_CROSSFEED)),
                         span_of(i18n_text(STR_CROSSFEED_MEDIUM))));
    CHECK(choose_setting(&grouped, width, span_of(i18n_text(STR_CROSSFEED_HIGH))));
    CHECK_EQUAL(3, store.settings.stereo_width);
    CHECK_EQUAL(2, store.settings.crossfeed);
    CHECK(choose_setting(&grouped, width, span_of(i18n_text(STR_OFF))));
    CHECK_EQUAL(0, store.settings.stereo_width);
    CHECK_EQUAL(2, store.settings.crossfeed);
}

static void reverse_stereo_toggles_inline_and_persists_independently(void)
{
    open_grouped();
    const MenuItem *row = &grouped.items[SETTINGS_REVERSE_STEREO_ITEM];
    CHECK(!row->opens);
    CHECK(strcmp(i18n_text(STR_REVERSE_STEREO), row->label) == 0);
    CHECK(strcmp(i18n_text(STR_OFF), row->value(row->context)) == 0);
    CHECK(!store.settings.reverse_stereo);

    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK(store.settings.reverse_stereo);
    CHECK(strcmp(i18n_text(STR_ON), row->value(row->context)) == 0);
    SettingsStore loaded = {0};
    settings_store_load(&loaded);
    CHECK(loaded.settings.reverse_stereo);

    CHECK(choose_setting(&grouped, span_of(i18n_text(STR_REVERSE_STEREO)),
                         span_of(i18n_text(STR_OFF))));
    CHECK(!store.settings.reverse_stereo);
    CHECK(strcmp(i18n_text(STR_OFF), row->value(row->context)) == 0);
    settings_store_load(&loaded);
    CHECK(!loaded.settings.reverse_stereo);
}

#if BOARD_INPUT_HAS_WHEEL
static void every_settings_group_uses_one_line_rows_in_portrait(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        open_grouped();
        default_theme_set_text_size(&theme, (TextSize)size);
        default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
        for (int group = 0; group < SETTINGS_GROUP_COUNT; group++) {
            const MenuItem *row = &grouped.groups[group];
            ScreenAction opened =
                row->select != NULL ? row->select(row->context) : screen_action_none();
            if (opened.target != NULL && opened.target == &grouped.group_menu.screen) {
                opened.target->enter(opened.target->context, 0);
                check_one_line_rows(&grouped.group_menu);
            }
        }
    }
}
#endif

static int times_offered(const char *label)
{
    int times = 0;
    for (int group = 0; group < SETTINGS_GROUP_COUNT; group++) {
        const MenuItem *row = &grouped.groups[group];
        ScreenAction opened =
            row->select != NULL ? row->select(row->context) : screen_action_none();
        if (opened.target != &grouped.group_menu.screen) {
            times += strcmp(label, row->label) == 0 ? 1 : 0;
            continue;
        }
        for (int index = 0; index < grouped.group_menu.config.item_count; index++) {
            times += strcmp(label, grouped.group_menu.config.items[index].label) == 0 ? 1 : 0;
        }
    }
    return times;
}

static void every_settings_row_is_in_exactly_one_group(void)
{
    static const StringId rows[] = {STR_SHUFFLE,
                                    STR_BATTERY_TIME,
                                    STR_REPEAT,
                                    STR_BLUETOOTH,
                                    STR_SLEEP_TIMER,
                                    STR_AUTO_OFF,
                                    STR_SCREEN_TIMEOUT,
                                    STR_CLOCK_FORMAT,
                                    STR_SET_CLOCK,
                                    STR_BRIGHTNESS,
                                    STR_COLOR,
                                    STR_TEXT_SIZE,
                                    STR_ORIENTATION,
                                    STR_LANGUAGE,
                                    STR_GAIN,
                                    STR_DAC_FILTER,
                                    STR_OUTPUT,
                                    STR_EQUALIZER,
                                    STR_CUSTOM_EQ,
                                    STR_REPLAY_GAIN,
                                    STR_PREVENT_CLIPPING,
                                    STR_REPLAY_GAIN_PREAMP,
                                    STR_REPLAY_GAIN_UNTAGGED,
                                    STR_START_SCREEN,
                                    STR_SCREEN_TRANSITION,
                                    STR_EVERSCROLL,
                                    STR_COVER_FLOW_DIRECTION,
                                    STR_RESCAN_LIBRARY,
                                    STR_GENRE_VIEW,
                                    STR_VOLUME_STEPS,
                                    STR_STEREO_WIDTH,
                                    STR_REVERSE_STEREO,
                                    STR_AUTO_SCAN,
                                    STR_PREFERRED_OUTPUT,
                                    STR_HIDDEN_TRACKS,
                                    STR_USB_MODE,
                                    STR_THEME,
                                    STR_STATUS_BAR,
                                    STR_PLAYBACK_SPEED,
                                    STR_REWIND_ON_RESUME,
                                    STR_SAFE_START_VOLUME,
                                    STR_TRANSITIONS,
                                    STR_TRANSITION_LENGTH,
                                    STR_USB_ANSWER,
                                    STR_POWER_ON,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
                                    STR_PLUG_CARE_80,
#endif
                                    STR_SKIP_SILENCE,
                                    STR_SPEECH_BOOST,
                                    STR_CROSSFEED,
                                    STR_HEADPHONES,
                                    STR_BUILD_COVERS,
                                    STR_CARD_EJECT,
                                    STR_CARD_MOUNT,
                                    STR_CARD_FORMAT,
                                    STR_MUSIC_MENU,
                                    STR_HOME_SCREEN,
                                    STR_PEQ,
                                    STR_STANDBY_ENABLED,
                                    STR_STANDBY_TIMEOUT,
                                    STR_STARTUP_ANIMATION,
                                    STR_NOW_PLAYING_STYLE,
                                    STR_FOLDER_VIEW,
                                    STR_SONG_LIST_VIEW,
                                    STR_BACKUPS,
                                    STR_SETTINGS_BUTTONS,
                                    STR_ABOUT,
                                    STR_QUICK_GUIDE};
    open_grouped();
    for (size_t index = 0; index < sizeof rows / sizeof rows[0]; index++) {
        CHECK_EQUAL(1, times_offered(i18n_text(rows[index])));
    }
    int listed = 0;
    for (int group = 0; group < SETTINGS_GROUP_COUNT; group++) {
        const MenuItem *row = &grouped.groups[group];
        ScreenAction opened =
            row->select != NULL ? row->select(row->context) : screen_action_none();
        listed +=
            opened.target == &grouped.group_menu.screen ? grouped.group_menu.config.item_count : 1;
    }
    CHECK_EQUAL((int)(sizeof rows / sizeof rows[0]), listed);
    CHECK_EQUAL(0, times_offered(i18n_text(STR_CHIP_HOLD_BACK)));
    CHECK_EQUAL(0, times_offered(i18n_text(STR_BUTTON_HINTS)));
}

typedef struct GroupOrder {
    SettingsGroup group;
    StringId rows[16];
} GroupOrder;

static void check_group_order(const GroupOrder *order)
{
    const MenuItem *group = &grouped.groups[order->group];
    group->select(group->context);
    int count = 0;
    while (count < 16 && order->rows[count] != 0) {
        CHECK(strcmp(i18n_text(order->rows[count]), grouped.group_menu.config.items[count].label) ==
              0);
        count++;
    }
    CHECK_EQUAL(count, grouped.group_menu.config.item_count);
}

static void settings_rows_keep_related_choices_together(void)
{
    static const GroupOrder orders[] = {
        {SETTINGS_GROUP_SOUND,
         {STR_EQUALIZER, STR_CUSTOM_EQ, STR_PEQ, STR_HEADPHONES, STR_GAIN, STR_OUTPUT,
          STR_VOLUME_STEPS, STR_SAFE_START_VOLUME, STR_REPLAY_GAIN, STR_PREVENT_CLIPPING,
          STR_REPLAY_GAIN_PREAMP, STR_REPLAY_GAIN_UNTAGGED, STR_CROSSFEED, STR_STEREO_WIDTH,
          STR_DAC_FILTER, STR_REVERSE_STEREO}},
        {SETTINGS_GROUP_PLAYBACK,
         {STR_SHUFFLE, STR_REPEAT, STR_SLEEP_TIMER, STR_TRANSITIONS, STR_TRANSITION_LENGTH,
          STR_PLAYBACK_SPEED, STR_REWIND_ON_RESUME, STR_SKIP_SILENCE, STR_SPEECH_BOOST}},
        {SETTINGS_GROUP_DISPLAY,
         {STR_BRIGHTNESS, STR_SCREEN_TIMEOUT, STR_THEME, STR_COLOR, STR_TEXT_SIZE, STR_ORIENTATION,
          STR_COVER_FLOW_DIRECTION, STR_NOW_PLAYING_STYLE, STR_SET_CLOCK, STR_CLOCK_FORMAT,
          STR_STATUS_BAR, STR_HOME_SCREEN, STR_MUSIC_MENU, STR_START_SCREEN, STR_SCREEN_TRANSITION,
          STR_EVERSCROLL}},
        {SETTINGS_GROUP_POWER,
         {STR_AUTO_OFF, STR_STANDBY_ENABLED, STR_STANDBY_TIMEOUT, STR_POWER_ON,
          STR_STARTUP_ANIMATION, STR_BATTERY_TIME,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
          STR_PLUG_CARE_80
#endif
         }},
        {SETTINGS_GROUP_CONNECTIONS,
         {STR_BLUETOOTH, STR_PREFERRED_OUTPUT, STR_USB_MODE, STR_USB_ANSWER}},
        {SETTINGS_GROUP_LIBRARY,
         {STR_RESCAN_LIBRARY, STR_AUTO_SCAN, STR_BUILD_COVERS, STR_GENRE_VIEW, STR_FOLDER_VIEW,
          STR_SONG_LIST_VIEW, STR_HIDDEN_TRACKS, STR_BACKUPS, STR_CARD_EJECT, STR_CARD_MOUNT,
          STR_CARD_FORMAT}}};
    static const StringId status[SETTINGS_STATUS_COUNT] = {
        STR_STATUS_LAYOUT,   STR_STATUS_VOLUME, STR_STATUS_REPEAT, STR_STATUS_POSITION,
        STR_BATTERY_READOUT, STR_BATTERY_STYLE, STR_CLOCK};
    open_grouped();
    for (size_t index = 0; index < sizeof orders / sizeof orders[0]; index++) {
        check_group_order(&orders[index]);
    }
    for (int row = 0; row < SETTINGS_STATUS_COUNT; row++) {
        CHECK(strcmp(i18n_text(status[row]), grouped.status_items[row].label) == 0);
    }
}

#if !BOARD_INPUT_HAS_WHEEL
static void check_hold_back_lists_both_screens_and_choose_the_second(void)
{
    const MenuItem *item = &grouped.buttons.items[BUTTON_ROW_HOLD_BACK];
    CHECK(strcmp(i18n_text(STR_CHIP_HOLD_BACK), item->label) == 0);
    CHECK(strcmp(i18n_text(STR_START_MAIN_MENU), item->value(item->context)) == 0);
    ScreenAction action = item->select(item->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    ChoiceScreen *page = &grouped.buttons.choice;
    CHECK(action.target == &page->screen);
    page->screen.enter(page, 0);
    CHECK_EQUAL(2, page->model.count(page));
    CHECK_EQUAL(0, page->list.selected);
    CHECK(strcmp(i18n_text(STR_START_MAIN_MENU), page->model.label(page, 0)) == 0);
    CHECK(strcmp(i18n_text(STR_START_SCREEN), page->model.label(page, 1)) == 0);
    page->config.choose(page->config.context, 1);
    CHECK(strcmp(i18n_text(STR_START_SCREEN), item->value(item->context)) == 0);
}
#endif

static void buttons_save_hold_back_and_button_hints_and_reset_them(void)
{
    open_grouped();
    store = (SettingsStore){.settings = settings_defaults()};
    CHECK(settings_store_save(&store));
    const MenuItem *group = &grouped.groups[SETTINGS_GROUP_BUTTONS];
    group->select(group->context);
    const MenuItem *hints = &grouped.buttons.items[BUTTON_ROW_HINTS];
    CHECK(strcmp(i18n_text(STR_BUTTON_HINTS), hints->label) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, hints->select(hints->context).type);
    CHECK(strcmp(i18n_text(STR_OFF), hints->value(hints->context)) == 0);
#if !BOARD_INPUT_HAS_WHEEL
    check_hold_back_lists_both_screens_and_choose_the_second();
#endif
    SettingsStore loaded;
    settings_store_load(&loaded);
    CHECK(!loaded.settings.button_hints);
    CHECK_EQUAL(!BOARD_INPUT_HAS_WHEEL, loaded.settings.hold_back_opens_start);
    CHECK_EQUAL(settings_defaults().buttons_wake, loaded.settings.buttons_wake);

    const MenuItem *reset = &grouped.buttons.items[BUTTON_ROW_RESET];
    reset->select(reset->context);
    settings_store_load(&loaded);
    CHECK(loaded.settings.button_hints);
    CHECK(!loaded.settings.hold_back_opens_start);
}

static void dependent_settings_appear_only_when_their_feature_is_enabled(void)
{
    open_grouped();
    const MenuItem *accent = &grouped.items[SETTINGS_ACCENT_ITEM];
    const MenuItem *clipping = &grouped.items[SETTINGS_CLIPPING_ITEM];
    const MenuItem *timeout = &grouped.items[SETTINGS_STANDBY_TIMEOUT_ITEM];
    CHECK(!accent->shown(accent->shown_context));
    CHECK(!clipping->shown(clipping->shown_context));
    CHECK(!timeout->shown(timeout->shown_context));
    store.settings.appearance = APPEARANCE_GRAPHITE;
    theme.appearance = APPEARANCE_GRAPHITE;
    store.settings.replay_gain.mode = REPLAY_GAIN_TRACK;
    store.settings.standby_enabled = true;
    CHECK(accent->shown(accent->shown_context));
    CHECK(clipping->shown(clipping->shown_context));
    CHECK(timeout->shown(timeout->shown_context));
    CHECK(!clipping->opens);
    CHECK(store.settings.replay_gain.prevent_clipping);
    CHECK_EQUAL(SCREEN_ACTION_NONE, clipping->select(clipping->context).type);
    CHECK(!store.settings.replay_gain.prevent_clipping);
}

static void resetting_buttons_persists_the_defaults_and_shows_feedback(void)
{
    open_grouped();
    store.settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_NEXT;
    store.settings.long_press_action = 4;
    store.settings.headset_hold_volume = true;
    hal_input_set_headset_hold_volume(true);
    CHECK(settings_store_save(&store));
    const MenuItem *reset = &grouped.buttons.items[BUTTON_ROW_RESET];
    CHECK_EQUAL(LIST_ROW_DANGER_DIVIDED, reset->role);
    CHECK_EQUAL(SCREEN_ACTION_NONE, reset->select(reset->context).type);
    CHECK(strcmp(grouped.context.toast->text, i18n_text(STR_DONE)) == 0);
    SettingsStore loaded;
    settings_store_load(&loaded);
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, loaded.settings.button_actions[PLAYBACK_PLAY_TAP]);
    CHECK_EQUAL(0, loaded.settings.long_press_action);
    CHECK(!loaded.settings.headset_hold_volume);
    CHECK(!store.settings.headset_hold_volume);
    CHECK(!fake_hal_headset_hold_volume());
}

static void the_headset_row_appears_only_with_a_headset_remote(void)
{
    open_grouped();
    const MenuConfig *menu = &grouped.buttons.menu.config;
    int rows = 0;
    for (int index = 0; index < menu->item_count; index++) {
        const char *label = menu->items[index].label;
        CHECK(label != NULL);
        rows += label == i18n_text(STR_BUTTON_HEADSET_VOL_HOLD) ? 1 : 0;
    }
    CHECK_EQUAL(BOARD_INPUT_HAS_HEADSET_REMOTE, rows);
}

#if BOARD_INPUT_HAS_HEADSET_REMOTE
static void the_headset_row_toggles_with_play_and_saves_each_mode(void)
{
    open_grouped();
    const MenuItem *group = &grouped.groups[SETTINGS_GROUP_BUTTONS];
    ScreenAction action = group->select(group->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    MenuScreen *menu = &grouped.buttons.menu;
    CHECK(action.target == &menu->screen);
    const MenuItem *row = &grouped.buttons.items[BUTTON_ROW_HEADSET_HOLD];
    CHECK(row->label != NULL && strcmp(row->label, "Headset Vol hold") == 0);
    CHECK(row->value != NULL);
    if (row->value == NULL) {
        return;
    }
    CHECK(strcmp(row->value(row->context), "Skip tracks") == 0);
    CHECK(!row->opens);
    menu->screen.enter(menu, 0);
    list_view_select(&menu->list, BUTTON_ROW_HEADSET_HOLD, 0);
    const KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    static const char *const values[] = {"Repeat volume", "Skip tracks"};
    for (int index = 0; index < 2; index++) {
        action = menu->screen.handle_key(menu, play, (uint32_t)index);
        CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
        CHECK(strcmp(row->value(row->context), values[index]) == 0);
        CHECK_EQUAL(index == 0, fake_hal_headset_hold_volume());
        SettingsStore loaded = {0};
        settings_store_load(&loaded);
        CHECK_EQUAL(index == 0, loaded.settings.headset_hold_volume);
    }
}
#endif

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(settings_open_with_language_fourth_and_the_guide_last),
        TEST_CASE(settings_categories_show_only_a_submenu_chevron),
        TEST_CASE(every_settings_row_is_in_exactly_one_group),
        TEST_CASE(a_script_chooses_each_volume_step_by_name),
        TEST_CASE(stereo_width_is_independent_of_crossfeed),
        TEST_CASE(reverse_stereo_toggles_inline_and_persists_independently),
        TEST_CASE(settings_rows_keep_related_choices_together),
        TEST_CASE(buttons_save_hold_back_and_button_hints_and_reset_them),
        TEST_CASE(dependent_settings_appear_only_when_their_feature_is_enabled),
        TEST_CASE(settings_write_failure_keeps_regular_choices_and_side_effects_unchanged),
        TEST_CASE(preferred_output_is_saved_only_when_the_bluetooth_record_can_be_written),
        TEST_CASE(a_failed_button_action_write_keeps_the_previous_mapping),
#if BOARD_INPUT_HAS_HEADSET_REMOTE
        TEST_CASE(a_failed_headset_mode_write_leaves_settings_and_hardware_unchanged),
#endif
        TEST_CASE(a_buttons_reset_fails_cleanly_if_settings_cannot_be_saved),
        TEST_CASE(a_buttons_reset_fails_cleanly_if_mappings_cannot_be_saved),
        TEST_CASE(resetting_buttons_persists_the_defaults_and_shows_feedback),
        TEST_CASE(the_headset_row_appears_only_with_a_headset_remote),
#if BOARD_INPUT_HAS_HEADSET_REMOTE
        TEST_CASE(the_headset_row_toggles_with_play_and_saves_each_mode),
#endif
        TEST_CASE(status_bar_choices_fit_every_size_and_orientation_and_save_independently),
        TEST_CASE(value_rows_follow_the_portrait_row_height),
        TEST_CASE(every_control_label_can_be_read_in_portrait),
        TEST_CASE(every_on_off_control_shows_its_state_in_portrait),
        TEST_CASE(default_button_values_fit_beside_their_labels_in_landscape),
        TEST_CASE(buttons_name_the_effective_action_and_mark_only_changed_ones_custom),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(every_wheel_control_ignores_saved_menu_mappings_and_can_be_changed),
#endif
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(every_settings_group_uses_one_line_rows_in_portrait),
#endif
        TEST_CASE(the_chord_rows_choose_actions_and_sections_are_skipped),
        TEST_CASE(settings_values_use_the_same_whole_label_layout_in_large_portrait),
        TEST_CASE(a_playback_row_offers_seek_forward_and_rewind),
        TEST_CASE(a_playback_row_offers_cycle_gain),
        TEST_CASE(control_choices_validate_names_and_report_each_change),
        TEST_CASE(control_menu_recovers_invalid_values_and_bounds_choice_callbacks),
        TEST_CASE(debug_choices_handle_dynamic_options_and_reject_unknown_text),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
