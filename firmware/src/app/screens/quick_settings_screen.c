#include "quick_settings_screen.h"

#include <stddef.h>

#include "ab_repeat.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "equalizer_browser.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "settings_actions.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"

typedef enum QuickRowKind {
    QUICK_CYCLE,
    QUICK_SUBMENU,
    QUICK_PUSH,
    QUICK_ACTION,
    QUICK_BLUETOOTH
} QuickRowKind;

typedef struct QuickRow {
    StringId label;
    StringId title;
    uint8_t kind;
    uint8_t count;
    uint8_t target;
    uint8_t plain;
    const StringId *values;
    int (*count_of)(const void *settings);
    int (*current)(const void *settings);
    const char *const *(*labels)(const SettingsContext *settings);
    void (*choose)(void *settings, int index);
} QuickRow;

static const char *headphone_names[HEADPHONE_PROFILE_LIMIT + 1];
static char slot_names[HEADPHONE_PROFILE_LIMIT][HEADPHONE_PROFILE_NAME_BYTES];

static const StringId AB_VALUES[] = {STR_OFF, STR_AB_ROW_A, STR_AB_ROW_LOOP};
static const StringId DISC_TIME_VALUES[] = {STR_DISC_TRACK_ELAPSED, STR_DISC_TRACK_REMAINING,
                                            STR_DISC_ELAPSED, STR_DISC_REMAINING};

static EqualizerBrowser *browser_of(const void *settings)
{
    return ((const SettingsContext *)settings)->equalizer->context;
}

static const ChoiceConfig *browser_choice(const void *settings)
{
    return &browser_of(settings)->choice.config;
}

static ScreenAction equalizer_key(void *context, KeyEvent event, uint32_t now_ms)
{
    ChoiceScreen *values = context;
    return equalizer_browser_key(browser_of(values->config.context), values, event, now_ms);
}

static void equalizer_update(void *context, uint32_t now_ms)
{
    ChoiceScreen *values = context;
    values->now_ms = now_ms;
    equalizer_browser_follow(browser_of(values->config.context), values);
}

static int equalizer_current(const void *settings)
{
    const ChoiceConfig *choice = browser_choice(settings);
    return choice->current(choice->context);
}

static void equalizer_choose(void *settings, int index)
{
    const ChoiceConfig *choice = browser_choice(settings);
    choice->choose(choice->context, index);
}

static int equalizer_count(const void *settings)
{
    return ((const SettingsContext *)settings)->presets->option_count;
}

static Screen *equalizer_open(void *settings, int index)
{
    const SettingsContext *context = settings;
    if (index < equalizer_presets_new_option(context->presets)) {
        return NULL;
    }
    const ChoiceConfig *choice = browser_choice(settings);
    return choice->open(choice->context, index);
}

static const char *const *equalizer_labels(const SettingsContext *settings)
{
    return settings->presets->options;
}

static int speed_count(const void *settings)
{
    return settings_action_speed_available(settings) ? SETTINGS_SPEED_COUNT : 0;
}

static int disc_time_count(const void *settings)
{
    const Player *player = ((const SettingsContext *)settings)->player;
    return player != NULL && player->disc.minutes != 0 ? 4 : 0;
}

static int disc_time_current(const void *settings)
{
    return ((const SettingsContext *)settings)->player->disc.timer;
}

static void disc_time_choose(void *settings, int index)
{
    (void)index;
    player_disc_cycle_time(((SettingsContext *)settings)->player);
}

static int shuffle_count(const void *settings)
{
    return disc_time_count(settings) == 0 ? SHUFFLE_MODE_COUNT : 0;
}

static int headphone_current(const void *settings)
{
    const HeadphoneProfiles *profiles = &((const SettingsContext *)settings)->headphones->profiles;
    return profiles->current == HEADPHONE_PROFILE_NONE ? 0 : profiles->current + 1;
}

static const char *const *headphone_labels(const SettingsContext *settings)
{
    const HeadphoneProfiles *profiles = &settings->headphones->profiles;
    headphone_names[0] = i18n_text(STR_OFF);
    for (int slot = 0; slot < HEADPHONE_PROFILE_LIMIT; slot++) {
        headphone_names[slot + 1] =
            slot < profiles->count ? profiles->slots[slot].name : slot_names[slot];
        if (slot >= profiles->count) {
            StringBuilder text =
                string_builder_make(slot_names[slot], HEADPHONE_PROFILE_NAME_BYTES);
            i18n_format_counts(&text, STR_HEADPHONE_SLOT, (uint32_t)slot + 1, 0);
        }
    }
    return headphone_names;
}

static void headphone_choose(void *context, int index)
{
    SettingsContext *settings = context;
    HeadphoneProfiles profiles = settings->headphones->profiles;
    headphone_store_fill_slots(&profiles, settings->store->settings.crossfeed);
    profiles.current = index == 0 ? HEADPHONE_PROFILE_NONE : (uint8_t)(index - 1);
    if (!headphone_store_commit(settings->headphones, &profiles, settings->player,
                                settings->store)) {
        toast_show(settings->toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
        return;
    }
    int slot = equalizer_presets_headphone_slot(profiles.current);
    if (slot >= 0 && slot < EQUALIZER_SLOT_COUNT &&
        equalizer_presets_slot_used(settings->presets, slot)) {
        equalizer_choose(settings, equalizer_presets_slot_option(settings->presets, slot));
    }
}

static int ab_current(const void *settings)
{
    const Player *player = ((const SettingsContext *)settings)->player;
    return player != NULL ? (int)(player->ab_repeat % 3u) : 0;
}

static void ab_step(void *context, int index)
{
    (void)index;
    SettingsContext *settings = context;
    ab_repeat_step(settings->player, settings->power, settings->toast, hal_clock_milliseconds());
}

static int brightness_current(const void *context)
{
    const SettingsContext *settings = context;
    return settings->store->settings.brightness - SETTINGS_BRIGHTNESS_MIN;
}

static const char *const *brightness_options(const SettingsContext *settings)
{
    (void)settings;
    return SETTINGS_ACTION_BRIGHTNESS_LABELS;
}

static void brightness_choose(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.brightness = (uint8_t)(index + SETTINGS_BRIGHTNESS_MIN);
    if (settings_action_publish(settings, &next)) {
        hal_display_set_brightness(next.brightness);
    }
}

static const QuickRow ROWS[] = {
    {STR_UP_NEXT, STR_UP_NEXT, QUICK_PUSH, 1, offsetof(QuickSettingsConfig, up_next), 0, NULL, NULL,
     NULL, NULL, NULL},
    {.label = STR_BLUETOOTH, .kind = QUICK_BLUETOOTH},
    {STR_SHUFFLE, STR_SHUFFLE, QUICK_CYCLE, SHUFFLE_MODE_COUNT, 0, 0,
     SETTINGS_ACTION_SHUFFLE_LABELS, shuffle_count, settings_action_current_shuffle, NULL,
     settings_action_choose_shuffle},
    {STR_REPEAT, STR_REPEAT, QUICK_CYCLE, REPEAT_MODE_COUNT, 0, 0, SETTINGS_ACTION_REPEAT_LABELS,
     NULL, settings_action_current_repeat, NULL, settings_action_choose_repeat},
    {STR_SLEEP_TIMER, STR_SLEEP_TIMER, QUICK_SUBMENU, SLEEP_TIMER_OPTION_COUNT, 0, 0,
     SETTINGS_ACTION_SLEEP_LABELS, NULL, settings_action_current_sleep, NULL,
     settings_action_choose_sleep},
    {STR_BRIGHTNESS, STR_BRIGHTNESS, QUICK_SUBMENU, SETTINGS_BRIGHTNESS_OPTIONS, 0, 0, NULL, NULL,
     brightness_current, brightness_options, brightness_choose},
    {STR_EQUALIZER, STR_EQUALIZER, QUICK_SUBMENU, 0, 0, 0, NULL, equalizer_count, equalizer_current,
     equalizer_labels, equalizer_choose},
    {STR_HEADPHONES, STR_HEADPHONES, QUICK_SUBMENU, HEADPHONE_PROFILE_LIMIT + 1, 0, 0, NULL, NULL,
     headphone_current, headphone_labels, headphone_choose},
    {STR_SPEED, STR_PLAYBACK_SPEED, QUICK_SUBMENU, 0, 0, SETTINGS_SPEED_NORMAL,
     SETTINGS_SPEED_LABELS, speed_count, settings_action_current_speed, NULL,
     settings_action_choose_speed},
    {STR_LYRICS, STR_LYRICS, QUICK_PUSH, 1, offsetof(QuickSettingsConfig, lyrics), 0, NULL, NULL,
     NULL, NULL, NULL},
    {STR_AB_LOOP, STR_AB_LOOP, QUICK_ACTION, 3, 0, 0, AB_VALUES, NULL, ab_current, NULL, ab_step},
    {STR_DISC_TIME, STR_DISC_TIME, QUICK_CYCLE, 4, 0, 0, DISC_TIME_VALUES, disc_time_count,
     disc_time_current, NULL, disc_time_choose},
    {STR_NOW_PLAYING_STYLE, STR_NOW_PLAYING_STYLE, QUICK_SUBMENU, NOW_PLAYING_STYLE_COUNT, 0, 0,
     SETTINGS_ACTION_NOW_PLAYING_LABELS, NULL, settings_action_current_now_playing, NULL,
     settings_action_choose_now_playing},
};

enum {
    ROW_COUNT = sizeof ROWS / sizeof ROWS[0]
};

static int value_count(const QuickSettingsScreen *panel, const QuickRow *row)
{
    if (row->kind == QUICK_BLUETOOTH) {
        return panel->config.bluetooth != NULL;
    }
    return row->count_of != NULL ? row->count_of(&panel->config.settings) : row->count;
}

static const QuickRow *row_at(const QuickSettingsScreen *panel, int index)
{
    const QuickRow *row = ROWS;
    while (value_count(panel, row) == 0 || index-- > 0) {
        row++;
    }
    return row;
}

static int count(const void *context)
{
    int shown = 0;
    for (int index = 0; index < ROW_COUNT; index++) {
        shown += value_count(context, &ROWS[index]) > 0;
    }
    return shown;
}

static const char *label(const void *context, int index)
{
    return i18n_text(row_at(context, index)->label);
}

static bool named_device(const char *name)
{
    static const char NO_NAME[] = "NO NAME";
    size_t index = 0;
    while (index < sizeof NO_NAME - 1 && name[index] == NO_NAME[index]) {
        index++;
    }
    return name[0] != '\0' && !(index == sizeof NO_NAME - 1 && name[index] == '\0');
}

static const char *bluetooth_detail(const BluetoothLink *link)
{
    if (!link->saved.enabled) {
        return i18n_text(STR_OFF);
    }
    if (link->connected) {
        return named_device(link->linked.name) ? link->linked.name : i18n_text(STR_ON);
    }
    if (!link->dozing && (link->has_target || link->attempting)) {
        return i18n_text(STR_BT_CONNECTING);
    }
    return i18n_text(link->saved.count > 0 ? STR_BT_NOT_CONNECTED : STR_ON);
}

static uint16_t bluetooth_state(const BluetoothLink *link)
{
    if (!link->saved.enabled) {
        return 0;
    }
    uint16_t state = 1u;
    if (link->connected) {
        uint32_t tail = link->linked.address[HAL_BLUETOOTH_ADDRESS_SIZE - 1];
        uint32_t named = named_device(link->linked.name) ? 16u : 0u;
        state |= (uint16_t)(2u | named | (tail << 8));
    } else if (!link->dozing && (link->has_target || link->attempting)) {
        state |= 4u;
    } else if (link->saved.count > 0) {
        state |= 8u;
    }
    return state;
}

static const char *detail(const void *context, int index)
{
    const QuickSettingsScreen *panel = context;
    const QuickRow *row = row_at(panel, index);
    if (row->kind == QUICK_BLUETOOTH) {
        return bluetooth_detail(panel->config.bluetooth);
    }
    if (row->current == NULL) {
        return NULL;
    }
    int current = row->current(&panel->config.settings);
    return row->values != NULL ? i18n_text(row->values[current])
                               : row->labels(&panel->config.settings)[current];
}

static bool opens(const void *context, int index)
{
    uint8_t kind = row_at(context, index)->kind;
    return kind == QUICK_SUBMENU || kind == QUICK_PUSH || kind == QUICK_BLUETOOTH;
}

static IconId row_icon(const void *context, int index)
{
    static const uint8_t icons[] = {ICON_QUEUE,      ICON_BLUETOOTH_SMALL, ICON_SHUFFLE_SMALL,
                                    ICON_REPEAT,     ICON_TIMEOUT,         ICON_COMPUTER,
                                    ICON_SETTINGS,   ICON_AUDIO,           ICON_GAIN,
                                    ICON_KEY_MENU,   ICON_REPEAT,          ICON_DISC,
                                    ICON_NOW_PLAYING};
    _Static_assert(sizeof icons == ROW_COUNT, "Every quick setting needs an icon");
    return (IconId)icons[row_at(context, index) - ROWS];
}

static ListRowRole role(const void *context, int index)
{
    const QuickSettingsScreen *panel = context;
    const QuickRow *row = row_at(panel, index);
    if (row->kind == QUICK_BLUETOOTH) {
        return panel->config.bluetooth->saved.enabled ? LIST_ROW_ACTIVE : LIST_ROW_PLAIN;
    }
    if (row->current != NULL && row->current(&panel->config.settings) != row->plain) {
        return LIST_ROW_ACTIVE;
    }
    return LIST_ROW_PLAIN;
}

static Screen *open_values(QuickSettingsScreen *panel, const QuickRow *row)
{
    panel->values_row = (uint8_t)(row - ROWS);
    panel->values_title = (uint16_t)row->title;
    ChoiceConfig config = {.title = i18n_text(row->title),
                           .options =
                               row->labels != NULL ? row->labels(&panel->config.settings) : NULL,
                           .option_ids = row->values,
                           .option_count = value_count(panel, row),
                           .current = row->current,
                           .choose = row->choose,
                           .context = &panel->config.settings,
                           .theme = panel->config.theme};
    Screen *screen = choice_screen_init(&panel->values, config);
    if (row->choose == equalizer_choose) {
        panel->values.config.open = equalizer_open;
        equalizer_browser_begin(browser_of(config.context));
        screen->handle_key = equalizer_key;
        screen->update = equalizer_update;
    }
    return screen;
}

void quick_settings_screen_refit(QuickSettingsScreen *panel)
{
    ChoiceScreen *values = &panel->values;
    if (values->screen.context == NULL) {
        return;
    }
    const QuickRow *row = &ROWS[panel->values_row];
    int shown = value_count(panel, row);
    values->config.option_count = shown;
    values->config.options = row->labels != NULL ? row->labels(&panel->config.settings) : NULL;
    if (values->list.selected >= shown && shown > 0) {
        list_view_select(&values->list, shown - 1, values->now_ms);
    }
}

static ScreenAction select_row(void *context, int index)
{
    QuickSettingsScreen *panel = context;
    const QuickRow *row = row_at(panel, index);
    SettingsContext *settings = &panel->config.settings;
    switch (row->kind) {
    case QUICK_PUSH:
        return screen_action_push(*(Screen **)((char *)&panel->config + row->target));
    case QUICK_SUBMENU:
        return screen_action_push(open_values(panel, row));
    case QUICK_CYCLE:
        row->choose(settings, (row->current(settings) + 1) % row->count);
        break;
    case QUICK_BLUETOOTH:
        if (panel->config.bluetooth_screen != NULL) {
            return bluetooth_screen_open(panel->config.bluetooth_screen);
        }
        break;
    default:
        row->choose(settings, 0);
    }
    list_view_restart_marquee(&panel->list, panel->now_ms);
    return screen_action_none();
}

static const FooterHint PANEL_HINTS[] = {{FOOTER_KEY_PLAY, STR_HINT_CHANGE},
                                         {FOOTER_KEY_BACK, STR_HINT_CLOSE}};
static const FooterHints PANEL_FOOTER = {
    .items = PANEL_HINTS, .count = BOARD_INPUT_HAS_WHEEL ? 1 : 2, .align = FOOTER_ALIGN_START};
static const FooterHint OPEN_HINTS[] = {{FOOTER_KEY_PLAY, STR_HINT_OPEN},
                                        {FOOTER_KEY_BACK, STR_HINT_CLOSE}};
static const FooterHints OPEN_FOOTER = {
    .items = OPEN_HINTS, .count = BOARD_INPUT_HAS_WHEEL ? 1 : 2, .align = FOOTER_ALIGN_START};

static Rect rows_area(const Theme *theme)
{
    Rect area = theme_content_area(theme);
    int change = footer_hints_height(theme, PANEL_FOOTER);
    int open = footer_hints_height(theme, OPEN_FOOTER);
    area.height -= change > open ? change : open;
    return area;
}

static void refresh_selection(QuickSettingsScreen *panel, uint32_t now_ms)
{
    panel->now_ms = now_ms;
    if (panel->list.selected >= count(panel)) {
        list_view_select(&panel->list, count(panel) - 1, now_ms);
    }
}

static void enter(void *context, uint32_t now_ms)
{
    QuickSettingsScreen *panel = context;
    refresh_selection(panel, now_ms);
    equalizer_presets_scan(panel->config.settings.presets);
    list_view_fit_rows(&panel->list,
                       list_view_rows_in(&panel->list, rows_area(panel->config.theme).height));
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    QuickSettingsScreen *panel = context;
    refresh_selection(panel, now_ms);
    return list_navigation_handle(&panel->list, event, now_ms,
                                  (ListSelection){.select = select_row, .context = panel});
}

static void update(void *context, uint32_t now_ms)
{
    QuickSettingsScreen *panel = context;
    refresh_selection(panel, now_ms);
    const BluetoothLink *link = panel->config.bluetooth;
    uint16_t state = link != NULL ? bluetooth_state(link) : UINT16_MAX;
    panel->screen.redraw |= state != panel->link_text;
    panel->link_text = state;
}

static void draw(void *context, Canvas *canvas)
{
    QuickSettingsScreen *panel = context;
    const Theme *theme = panel->config.theme;
    canvas_fill_rect(canvas, theme_content_area(theme), theme->colors.background);
    header_draw(canvas, theme, panel->screen.title);
    Rect area = rows_area(theme);
    list_view_draw(&panel->list, canvas, area, panel->now_ms);
    Rect content = theme_content_area(theme);
    FooterHints footer = opens(panel, panel->list.selected) ? OPEN_FOOTER : PANEL_FOOTER;
    footer_hints_draw(canvas, theme, footer_hints_area(theme, content, footer), footer);
}

Screen *quick_settings_screen_init(QuickSettingsScreen *panel, QuickSettingsConfig config)
{
    *panel = (QuickSettingsScreen){.config = config};
    panel->model = (ListModel){.context = panel,
                               .count = count,
                               .label = label,
                               .detail = detail,
                               .opens = opens,
                               .role = role,
                               .icon = row_icon,
                               .small_detail = true};
    panel->screen = (Screen){.title = i18n_text(STR_QUICK_SETTINGS),
                             .context = panel,
                             .rests = true,
                             .enter = enter,
                             .handle_key = handle_key,
                             .update = update,
                             .draw = draw};
    list_view_init(&panel->list, &panel->model, config.theme, 0);
    return &panel->screen;
}
