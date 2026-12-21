#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "screen_snapshot.h"
#include "settings_screens.h"
#include "test_pack.h"
#include "text_spy.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/status_bar.h"

enum {
    PROMPT_MS = 15000,
    LARGEST_SIDE = 480,
    PLACES = 4,
    ALWAYS_PLACE = 3
};

static Color pixels[LARGEST_SIDE * LARGEST_SIDE];

static const HalBattery ON_A_CABLE = {
    .known = true, .percent = 80, .usb_power = true, .charging = true, .millivolts = 4000};

static SettingsScreens screens;
static SettingsStore store;
static Player player;
static Toast toast;
static Theme theme;

static void start_in(HalBattery battery, const uint8_t *pack, uint32_t size)
{
    fake_hal_reset();
    fake_hal_set_battery(battery);
    i18n_detach();
    if (pack != NULL) {
        CHECK(i18n_attach(pack, size));
        uint32_t segment = test_pack_segment_of(STR_PLUG_PAUSED);
        I18nSegment row = test_pack_segment(pack, segment);
        CHECK(segment == 0 || i18n_attach_segment(segment, pack + row.offset, &row));
    }
    theme = BOARD_THEME;
    settings_store_load(&store);
    toast = (Toast){0};
    SettingsContext context = {.store = &store, .player = &player, .toast = &toast};
    settings_screens_init(&screens, context, &theme);
}

static void start(HalBattery battery)
{
    start_in(battery, NULL, 0);
}

static Screen *open_chooser(bool prompt)
{
    start(ON_A_CABLE);
    Screen *screen = settings_screens_usb_modes(&screens, prompt);
    screen->enter(screen->context, 0);
    return screen;
}

static const char *label(int row)
{
    const PlugChooser *chooser = &screens.usb;
    return chooser->model.label(chooser->model.context, row);
}

static bool mark(int row)
{
    return screens.usb.choices.marked == row;
}

static const char *shown_line(void)
{
    static PlugLine scratch;
    return plug_chooser_line(&screens.usb, &scratch);
}

static ScreenAction key(Screen *screen, Key pressed, KeyGesture gesture, uint32_t now_ms)
{
    return screen->handle_key(screen->context, (KeyEvent){.key = pressed, .gesture = gesture},
                              now_ms);
}

static ScreenAction press(Screen *screen, Key pressed, uint32_t now_ms)
{
    return key(screen, pressed, KEY_GESTURE_PRESS, now_ms);
}

static void use_theme(int appearance, int orientation, int size)
{
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
}

static void save_always(PlugMode mode)
{
    Settings next = store.settings;
    plug_mode_save(&next, mode);
    CHECK(settings_store_publish(&store, &next));
}

static Screen *open_at(int place)
{
    if (place == ALWAYS_PLACE) {
        save_always(PLUG_MODE_CHARGE_80);
        place = PLUG_PLACE_SWITCH;
    }
    if (place == PLUG_PLACE_SETTINGS) {
        int index = 0;
        while (index + 1 < SETTINGS_ITEM_COUNT &&
               screens.items[index].label != i18n_text(STR_USB_ANSWER)) {
            index++;
        }
        const MenuItem *item = &screens.items[index];
        Screen *answer = item->select(item->context).target;
        answer->enter(answer->context, 0);
        return answer;
    }
    Screen *screen = settings_screens_usb_modes(&screens, place == PLUG_PLACE_PROMPT);
    screen->enter(screen->context, 0);
    return screen;
}

static const PlugChooser *chooser_at(int place)
{
    return place == PLUG_PLACE_SETTINGS ? &screens.plug : &screens.usb;
}

static bool player_offers(PlugMode mode)
{
    bool charge_control =
        mode == PLUG_MODE_USB_POWER || mode == PLUG_MODE_CHARGE_80 || mode == PLUG_MODE_FULL_ONCE;
    return BOARD_POWER_HAS_USB_SUPPLY_CONTROL || !charge_control;
}

static int offered_among(const PlugMode *modes, int count)
{
    int total = 0;
    for (int index = 0; index < count; index++) {
        total += player_offers(modes[index]) ? 1 : 0;
    }
    return total;
}

static bool the_player_lacks(PlugMode mode)
{
    if (player_offers(mode)) {
        return false;
    }
    for (int place = 0; place < PLACES; place++) {
        start(ON_A_CABLE);
        open_at(place);
        const PlugChooser *chooser = chooser_at(place);
        CHECK(chooser->choices.count > 0);
        for (int row = 0; row < chooser->choices.count; row++) {
            CHECK(plug_chooser_mode(chooser, row) != mode);
        }
    }
    return true;
}

static int prompt_rows_named(void)
{
    static const PlugMode MODES[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                     PLUG_MODE_DAC};
    static const char *const NAMES[] = {"Connect to computer", "Charge & play",
                                        "Run from USB power", "USB audio (DAC)"};
    int row = 0;
    for (int index = 0; index < 4; index++) {
        if (player_offers(MODES[index])) {
            CHECK(strcmp(NAMES[index], label(row)) == 0);
            row++;
        }
    }
    return row;
}

static void the_prompt_offers_connect_to_computer_first_then_charge_usb_power_and_the_dac(void)
{
    Screen *screen = open_chooser(true);
    CHECK(strcmp("Computer found", screen->title) == 0);
    int rows = prompt_rows_named();
    CHECK_EQUAL(rows, screens.usb.choices.count);
    CHECK_EQUAL(0, screens.usb.list.selected);
    for (int row = 0; row < rows; row++) {
        CHECK(!mark(row));
    }
}

static void the_highlighted_mode_explains_what_happens_to_the_music(void)
{
    Screen *screen = open_chooser(true);
    CHECK(strcmp("Music drives, firmware updates, companion app.", shown_line()) == 0);
    press(screen, KEY_VOLUME_UP, 100);
    CHECK(strcmp("Charges the battery while you keep listening.", shown_line()) == 0);
}

static void the_prompt_counts_down_to_charging(void)
{
    Screen *screen = open_chooser(true);
    CHECK(strcmp("Charging in 15 s", screens.usb.countdown) == 0);
    screen->update(screen->context, 10000);
    CHECK(strcmp("Charging in 5 s", screens.usb.countdown) == 0);
    CHECK(screens.usb.redraw);
    CHECK(!screens.usb.expired);
}

static void the_prompt_lapses_after_fifteen_quiet_seconds(void)
{
    Screen *screen = open_chooser(true);
    screen->update(screen->context, PROMPT_MS - 1);
    CHECK(!screens.usb.expired);
    screen->update(screen->context, PROMPT_MS);
    CHECK(screens.usb.expired);
}

static void the_countdown_shows_in_the_header_without_the_charging_bolt(void)
{
    Screen *screen = open_chooser(true);
    CHECK(strcmp("Charging in 15 s", screen->header_status) == 0);
    CHECK(screen->hides_charging);
    Screen *modes = open_chooser(false);
    CHECK(modes->header_status == NULL);
    CHECK(!modes->hides_charging);
}

static bool shows_paused(const Screen *screen)
{
    PlugLine scratch;
    const char *header = screen->header_status;
    const char *text = BOARD_COMPACT_DISPLAY ? plug_chooser_note(&screens.usb, &scratch) : header;
    bool header_free = !BOARD_COMPACT_DISPLAY || header == NULL;
    return header_free && text != NULL && strcmp("Auto-charge paused", text) == 0;
}

static void the_first_volume_press_pauses_auto_charge(void)
{
    Screen *screen = open_chooser(true);
    screens.usb.redraw = false;
    press(screen, KEY_VOLUME_UP, 10000);
    CHECK(screens.usb.paused);
    CHECK(screens.usb.redraw);
    CHECK(shows_paused(screen));
    CHECK_EQUAL(1, screens.usb.list.selected);
    screen->update(screen->context, 600000);
    CHECK(!screens.usb.expired);
    CHECK(shows_paused(screen));
}

static void other_keys_leave_the_countdown_running(void)
{
    Screen *screen = open_chooser(true);
    key(screen, KEY_MENU, KEY_GESTURE_PRESS, 10000);
    CHECK(!screens.usb.paused);
    screen->update(screen->context, PROMPT_MS);
    CHECK(screens.usb.expired);
}

static void one_press_of_play_connects_to_the_computer(void)
{
    Screen *screen = open_chooser(true);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 200).type);
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_STORAGE, fake_hal_requested_usb_mode());
    CHECK_EQUAL(USB_CONNECT_ASK, store.settings.usb_connect);
}

static void play_on_usb_power_holds_charging_off_without_changing_the_saved_answer(void)
{
    if (the_player_lacks(PLUG_MODE_USB_POWER)) {
        return;
    }
    Screen *screen = open_chooser(true);
    press(screen, KEY_VOLUME_UP, 100);
    press(screen, KEY_VOLUME_UP, 150);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 200).type);
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
    CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
    CHECK_EQUAL(PLUG_MODE_ASK, plug_mode_saved(&store.settings));
}

static void holding_play_always_does_this_and_says_so(void)
{
    Screen *screen = open_chooser(true);
    press(screen, KEY_VOLUME_DOWN, 100);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, 200).type);
    CHECK_EQUAL(HAL_USB_MODE_DAC, fake_hal_requested_usb_mode());
    CHECK_EQUAL(PLUG_MODE_DAC, plug_mode_saved(&store.settings));
    CHECK_EQUAL(HAL_USB_ANSWER_DAC, fake_hal_usb_answer());
    CHECK(strcmp("Always: USB audio (DAC)", toast.text) == 0);
}

static void back_leaves_the_prompt_in_charge_mode(void)
{
    start(ON_A_CABLE);
    hal_power_set_battery_care(PLUG_CARE_USB);
    Screen *screen = settings_screens_usb_modes(&screens, true);
    screen->enter(screen->context, 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_BACK, 100).type);
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
    CHECK_EQUAL(PLUG_CARE_FULL, fake_hal_battery_care_mode());
    CHECK_EQUAL(PLUG_MODE_ASK, plug_mode_saved(&store.settings));

    start(ON_A_CABLE);
    hal_power_set_battery_care(PLUG_CARE_USB);
    Screen *manual = settings_screens_usb_modes(&screens, false);
    manual->enter(manual->context, 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(manual, KEY_BACK, 100).type);
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
}

static void usb_mode_opened_by_hand_neither_counts_down_nor_lapses(void)
{
    Screen *screen = open_chooser(false);
    CHECK(strcmp("USB mode", screen->title) == 0);
    CHECK_EQUAL(1, screens.usb.list.selected);
    screen->update(screen->context, 600000);
    CHECK(!screens.usb.expired);
    CHECK(plug_chooser_has_footer(&screens.usb));
}

static void usb_mode_marks_play_on_usb_power_while_charging_is_held_off(void)
{
    if (the_player_lacks(PLUG_MODE_USB_POWER)) {
        return;
    }
    start(ON_A_CABLE);
    hal_power_set_battery_care(PLUG_CARE_USB);
    Screen *screen = settings_screens_usb_modes(&screens, false);
    screen->enter(screen->context, 0);
    CHECK_EQUAL(2, screens.usb.list.selected);
    CHECK(mark(2));
    CHECK(!mark(1));
}

static bool select_mode(Screen *screen, PlugMode mode)
{
    for (int step = 0; step < PLUG_MODE_COUNT; step++) {
        if (plug_chooser_mode(&screens.usb, screens.usb.list.selected) == mode) {
            return true;
        }
        press(screen, KEY_VOLUME_UP, 100);
    }
    return plug_chooser_mode(&screens.usb, screens.usb.list.selected) == mode;
}

static void always_from_the_prompt(PlugMode mode)
{
    Screen *screen = settings_screens_usb_modes(&screens, true);
    screen->enter(screen->context, 0);
    CHECK(select_mode(screen, mode));
    CHECK_EQUAL(SCREEN_ACTION_POP, key(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, 200).type);
}

static Screen *usb_mode_on_its_last_row(void)
{
    Screen *screen = settings_screens_usb_modes(&screens, false);
    screen->enter(screen->context, 0);
    list_view_select(&screens.usb.list, screens.usb.choices.count - 1, 0);
    return screen;
}

static PlugMode saved_after_a_restart(void)
{
    SettingsStore restored;
    settings_store_load(&restored);
    return plug_mode_saved(&restored.settings);
}

static bool asks_again_instead_of(const char *always)
{
    PlugLine scratch;
    const char *note = plug_chooser_note(&screens.usb, &scratch);
    char expected[PLUG_LINE_CAPACITY];
    snprintf(expected, sizeof expected, "Always: %s", always);
    if (note == NULL || strcmp(expected, note) != 0) {
        return false;
    }
    snprintf(expected, sizeof expected, "Instead of Always: %s", always);
    return strcmp(BOARD_COMPACT_DISPLAY ? "Choose when you plug in" : expected, shown_line()) == 0;
}

static void usb_mode_offers_ask_every_time_after_an_always_answer(void)
{
    start(ON_A_CABLE);
    always_from_the_prompt(PLUG_MODE_DAC);
    CHECK_EQUAL(PLUG_MODE_DAC, saved_after_a_restart());
    int requests = fake_hal_usb_mode_requests();
    static const PlugMode SWITCH[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                      PLUG_MODE_DAC, PLUG_MODE_ASK};
    Screen *screen = usb_mode_on_its_last_row();
    CHECK_EQUAL(offered_among(SWITCH, 5), screens.usb.choices.count);
    CHECK(strcmp("Ask every time", label(screens.usb.choices.count - 1)) == 0);
    CHECK(asks_again_instead_of("USB audio (DAC)"));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 300).type);
    CHECK_EQUAL(PLUG_MODE_ASK, plug_mode_saved(&store.settings));
    CHECK_EQUAL(PLUG_MODE_ASK, saved_after_a_restart());
    CHECK_EQUAL(HAL_USB_ANSWER_ASK, fake_hal_usb_answer());
    CHECK_EQUAL(requests, fake_hal_usb_mode_requests());
    CHECK(strcmp("Will ask when plugged in", toast.text) == 0);
    settings_screens_usb_modes(&screens, false);
    CHECK_EQUAL(offered_among(SWITCH, 4), screens.usb.choices.count);
}

static void asking_again_keeps_this_plug_in_on_usb_power(void)
{
    if (the_player_lacks(PLUG_MODE_USB_POWER)) {
        return;
    }
    start(ON_A_CABLE);
    always_from_the_prompt(PLUG_MODE_USB_POWER);
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
    Screen *screen = usb_mode_on_its_last_row();
    CHECK(asks_again_instead_of("Run from USB power"));
    CHECK_EQUAL(SCREEN_ACTION_POP, key(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, 300).type);
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
    CHECK_EQUAL(PLUG_MODE_ASK, saved_after_a_restart());
}

static Screen *when_plugged_in(void)
{
    return open_at(PLUG_PLACE_SETTINGS);
}

static void when_plugged_in_ask_undoes_an_always_answer(void)
{
    start(ON_A_CABLE);
    always_from_the_prompt(PLUG_MODE_COMPUTER);
    CHECK_EQUAL(PLUG_MODE_COMPUTER, saved_after_a_restart());
    Screen *screen = when_plugged_in();
    CHECK_EQUAL(PLUG_MODE_COMPUTER, plug_chooser_mode(&screens.plug, screens.plug.list.selected));
    press(screen, KEY_VOLUME_DOWN, 300);
    CHECK_EQUAL(PLUG_MODE_ASK, plug_chooser_mode(&screens.plug, screens.plug.list.selected));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 400).type);
    CHECK_EQUAL(PLUG_MODE_ASK, saved_after_a_restart());
    CHECK_EQUAL(HAL_USB_ANSWER_ASK, fake_hal_usb_answer());
}

static void save_battery_care(void)
{
    Screen *screen = when_plugged_in();
    press(screen, KEY_VOLUME_DOWN, 10);
    press(screen, KEY_PLAY, 20);
    CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
}

static void ask_every_time_names_a_saved_battery_care(void)
{
    if (the_player_lacks(PLUG_MODE_CHARGE_80)) {
        return;
    }
    start(ON_A_CABLE);
    save_battery_care();
    usb_mode_on_its_last_row();
    CHECK(asks_again_instead_of("Battery care (80%)"));
}

static void battery_care_keeps_its_limit_when_usb_mode_chooses_charge_and_play(void)
{
    if (the_player_lacks(PLUG_MODE_CHARGE_80)) {
        return;
    }
    start(ON_A_CABLE);
    save_battery_care();
    Screen *screen = settings_screens_usb_modes(&screens, false);
    screen->enter(screen->context, 0);
    CHECK_EQUAL(PLUG_MODE_CHARGE, plug_chooser_mode(&screens.usb, screens.usb.list.selected));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 300).type);
    CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
    CHECK_EQUAL(PLUG_MODE_CHARGE_80, saved_after_a_restart());
}

static Screen *usb_mode_on(PlugMode mode)
{
    Screen *screen = settings_screens_usb_modes(&screens, false);
    screen->enter(screen->context, 0);
    CHECK(select_mode(screen, mode));
    return screen;
}

static void charge_to_100_this_time_lifts_the_limit_until_the_next_plug_in(void)
{
    if (the_player_lacks(PLUG_MODE_FULL_ONCE)) {
        return;
    }
    for (int gesture = 0; gesture < 2; gesture++) {
        start(ON_A_CABLE);
        save_battery_care();
        Screen *screen = usb_mode_on(PLUG_MODE_FULL_ONCE);
        CHECK(strcmp("Charge to 100% this time", label(screens.usb.list.selected)) == 0);
        CHECK(strcmp("Lifts the 80% limit until you unplug.", shown_line()) == 0);
        KeyGesture play = gesture == 0 ? KEY_GESTURE_PRESS : KEY_GESTURE_LONG_PRESS;
        CHECK_EQUAL(SCREEN_ACTION_POP, key(screen, KEY_PLAY, play, 300).type);
        CHECK_EQUAL(PLUG_CARE_FULL_ONCE, fake_hal_battery_care_mode());
        CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
        CHECK(strcmp("Charging to 100% until unplugged", toast.text) == 0);
        CHECK_EQUAL(PLUG_MODE_CHARGE_80, saved_after_a_restart());
        screen = settings_screens_usb_modes(&screens, false);
        CHECK_EQUAL(PLUG_MODE_FULL_ONCE,
                    plug_chooser_mode(&screens.usb, screens.usb.choices.cursor));
        fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 4000});
        fake_hal_set_battery(ON_A_CABLE);
        CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
    }
}

static void charge_and_play_puts_the_limit_back_after_a_full_charge_this_time(void)
{
    if (the_player_lacks(PLUG_MODE_FULL_ONCE)) {
        return;
    }
    start(ON_A_CABLE);
    save_battery_care();
    Screen *screen = usb_mode_on(PLUG_MODE_FULL_ONCE);
    press(screen, KEY_PLAY, 300);
    screen = usb_mode_on(PLUG_MODE_CHARGE);
    press(screen, KEY_PLAY, 400);
    CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
}

static void every_line_fits_its_rows(const PlugChooser *chooser)
{
    PlugChooserLayout computed = plug_chooser_layout(chooser);
    const PlugChooserLayout *layout = &computed;
    int most = theme_is_portrait(&theme) ? 3 : 2;
    int rows = chooser->beside > 0 ? chooser->beside : chooser->line_rows;
    bool scrolling = BOARD_COMPACT_DISPLAY && rows == 1;
    CHECK(BOARD_COMPACT_DISPLAY ? rows >= 1 && rows <= most : rows == most || chooser->beside > 0);
    for (int row = 0; row < chooser->choices.count; row++) {
        PlugLine scratch;
        const char *line = plug_chooser_row_line(chooser, row, &scratch);
        CHECK(scrolling || label_wrap_count(theme.fonts.small, line, layout->line.width) <= rows);
        CHECK(chooser->heights[row] >= theme.metrics.row_height);
    }
    CHECK(rows * font_line_height(theme.fonts.small) <= layout->line.height);
    static const FooterHint ALWAYS[] = {{FOOTER_KEY_HOLD_PLAY, STR_HINT_ALWAYS}};
    FooterHints footer = {.items = ALWAYS, .count = 1, .align = FOOTER_ALIGN_END};
    CHECK(!plug_chooser_has_footer(chooser) ||
          footer_hints_lines(&theme, footer, layout->footer.width - 2 * theme.metrics.padding) ==
              1);
    CHECK(layout->title.height == 0 ||
          label_wrap_count(theme.fonts.header, chooser->screen.title, layout->title.width) <= 2);
    Rect title = header_title_bounds(&theme);
    CHECK(text_width(theme.fonts.header, chooser->screen.title) <= title.width);
    CHECK(plug_chooser_shown_rows(chooser) >= 1);
}

static void the_header_status_is_laid_out(const PlugChooser *chooser, const char *status)
{
    StatusBarState bar = {.battery_known = true,
                          .battery_percent = 80,
                          .usb_power = true,
                          .hides_charging = true,
                          .position = status};
    bar.title_width =
        chooser->screen.untitled_header ? 0 : text_width(theme.fonts.header, chooser->screen.title);
    StatusBarLayout layout;
    status_bar_layout(&theme, &bar, &layout);
    CHECK((layout.items & STATUS_BAR_POSITION) != 0);
}

static void every_header_status_fits(const PlugChooser *chooser)
{
    if (!chooser->timed) {
        return;
    }
    the_header_status_is_laid_out(chooser, chooser->countdown);
    if (!BOARD_COMPACT_DISPLAY && !chooser->screen.untitled_header) {
        the_header_status_is_laid_out(chooser, i18n_text(STR_PLUG_PAUSED));
    }
}

static void draw_variant(Screen *screen, const char *name, int variant)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    screen->draw(screen->context, &canvas);
    screen_snapshot_write(&canvas, name, variant);
}

static void every_chooser_draws_at_every_theme_size_and_orientation(void)
{
    static const char *const NAMES[PLACES] = {"plug-prompt", "plug-usb-mode", "plug-settings",
                                              "plug-usb-mode-always"};
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                for (int place = 0; place < PLACES; place++) {
                    start(ON_A_CABLE);
                    use_theme(appearance, orientation, size);
                    Screen *screen = open_at(place);
                    every_line_fits_its_rows(chooser_at(place));
                    every_header_status_fits(chooser_at(place));
                    draw_variant(screen, NAMES[place], appearance * 100 + orientation * 10 + size);
                }
            }
        }
    }
}

static void battery_care_can_be_selected_and_persists_at_every_size(void)
{
    if (the_player_lacks(PLUG_MODE_CHARGE_80)) {
        return;
    }
    for (int turn = 0; turn < 2; turn++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start(ON_A_CABLE);
            use_theme(0, turn == 0 ? ORIENTATION_LANDSCAPE : ORIENTATION_PORTRAIT, size);
            Screen *screen = open_at(PLUG_PLACE_SETTINGS);
            press(screen, KEY_VOLUME_DOWN, 10);
            CHECK_EQUAL(PLUG_MODE_CHARGE_80,
                        plug_chooser_mode(&screens.plug, screens.plug.list.selected));
            CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 20).type);
            CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
            SettingsStore restored;
            settings_store_load(&restored);
            CHECK_EQUAL(PLUG_CARE_80, restored.settings.battery_care);
            CHECK_EQUAL(USB_CONNECT_CHARGE, restored.settings.usb_connect);
            screen = open_at(PLUG_PLACE_SETTINGS);
            CHECK_EQUAL(screens.plug.list.selected, screens.plug.choices.marked);
            draw_variant(screen, "battery-care", turn * TEXT_SIZE_COUNT + size);
        }
    }
}

static void each_mode_has_its_own_figure(void)
{
    start(ON_A_CABLE);
    use_theme(APPEARANCE_NEON_NOIR, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    Screen *screen = open_at(PLUG_PLACE_SETTINGS);
    press(screen, KEY_VOLUME_UP, 10);
    for (int row = 0; row < PLUG_SAVED_MODE_COUNT; row++) {
        list_view_select(&screens.plug.list, row, 0);
        draw_variant(screen, "plug-figure", row);
    }
}

static void a_low_battery_shows_why_usb_power_charges_first(void)
{
    if (the_player_lacks(PLUG_MODE_USB_POWER)) {
        return;
    }
    start((HalBattery){.known = true, .percent = 9, .usb_power = true, .millivolts = 3620});
    Screen *screen = settings_screens_usb_modes(&screens, true);
    screen->enter(screen->context, 0);
    press(screen, KEY_VOLUME_UP, 100);
    press(screen, KEY_VOLUME_UP, 150);
    CHECK(strcmp("Battery low: charges first", shown_line()) == 0);
    draw_variant(screen, "plug-low-battery", 0);
}

static void the_layout_stays_on_the_screen(const PlugChooser *chooser)
{
    PlugChooserLayout computed = plug_chooser_layout(chooser);
    const PlugChooserLayout *layout = &computed;
    Rect screen = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    CHECK(layout->art.height >= theme.metrics.row_height);
    CHECK(layout->art.width >= theme.metrics.row_height);
    CHECK(layout->list.y >= layout->art.y + layout->art.height ||
          layout->list.x >= layout->art.x + layout->art.width);
    bool beside = chooser->beside > 0;
    CHECK(!beside || !theme_is_portrait(&theme));
    CHECK(beside || layout->line.y >= layout->list.y + layout->list.height);
    CHECK(!beside || layout->line.x + layout->line.width <= layout->column);
    CHECK(!beside || layout->line.y >= layout->art.y + layout->art.height);
    CHECK(!beside || layout->cue.height == 0 ||
          layout->line.y + layout->line.height <= layout->cue.y);
    CHECK(layout->line.y + layout->line.height <= layout->footer.y);
    CHECK(layout->cue.height == 0 || layout->cue.y + layout->cue.height <= layout->footer.y);
    CHECK(layout->footer.y + layout->footer.height <= screen.height);
    CHECK(layout->line.x + layout->line.width <= screen.width);
}

static void every_chooser_fits_every_size_and_orientation(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        for (int turn = 0; turn < 2; turn++) {
            for (int place = 0; place < PLACES; place++) {
                start(ON_A_CABLE);
                use_theme(0, turn == 0 ? ORIENTATION_LANDSCAPE : ORIENTATION_PORTRAIT, size);
                Screen *screen = open_at(place);
                const PlugChooser *chooser = chooser_at(place);
                the_layout_stays_on_the_screen(chooser);
                for (int row = 0; row < chooser->choices.count; row++) {
                    press(screen, KEY_VOLUME_DOWN, 100 + (uint32_t)row);
                    CHECK(chooser->list.selected >= chooser->list.top);
                    CHECK(chooser->list.selected <
                          chooser->list.top + plug_chooser_shown_rows(chooser));
                }
            }
        }
    }
}

static void every_choice_keeps_its_full_name_in_both_orientations(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        for (int turn = 0; turn < 2; turn++) {
            start(ON_A_CABLE);
            use_theme(0, turn == 0 ? ORIENTATION_LANDSCAPE : ORIENTATION_PORTRAIT, size);
            open_at(PLUG_PLACE_PROMPT);
            CHECK_EQUAL(screens.usb.choices.count, prompt_rows_named());
        }
    }
}

static void medium_landscape_shows_all_four_choices_and_the_explanation(void)
{
    for (int place = PLUG_PLACE_PROMPT; place <= PLUG_PLACE_SWITCH; place++) {
        start(ON_A_CABLE);
        use_theme(0, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
        open_at(place);
        const PlugChooser *chooser = chooser_at(place);
        CHECK_EQUAL(chooser->choices.count, plug_chooser_shown_rows(chooser));
        CHECK_EQUAL(0, chooser->cue_area.height);
        CHECK(2 * font_line_height(theme.fonts.small) <= plug_chooser_layout(chooser).line.height);
    }
}

static void the_portrait_prompt_moves_its_title_into_the_body(void)
{
    start(ON_A_CABLE);
    use_theme(0, ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM);
    Screen *screen = open_at(PLUG_PLACE_PROMPT);
    CHECK(screen->untitled_header);
    CHECK(plug_chooser_layout(&screens.usb).title.height > 0);
    use_theme(0, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    screen = open_at(PLUG_PLACE_PROMPT);
    CHECK(!screen->untitled_header);
    CHECK_EQUAL(0, plug_chooser_layout(&screens.usb).title.height);
    use_theme(0, ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM);
    screen = open_at(PLUG_PLACE_SWITCH);
    CHECK(!screen->untitled_header);
}

static void the_portrait_prompt_says_paused_in_the_body(void)
{
    start(ON_A_CABLE);
    use_theme(0, ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM);
    Screen *screen = open_at(PLUG_PLACE_PROMPT);
    press(screen, KEY_VOLUME_DOWN, 100);
    CHECK(screens.usb.paused);
    CHECK(screen->header_status == NULL);
    draw_variant(screen, "plug-paused-portrait", 0);
}

static const char *const PLUG_WORDS[][3] = {
    {"Computer found", "Computer gefunden",
     "\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x94\xE3\x83\xA5\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xBC\xE3\x82"
     "\x92\xE6\xA4\x9C\xE5\x87\xBA"},
    {"Auto-charge paused", "Auto-Laden pausiert",
     "\xE8\x87\xAA\xE5\x8B\x95\xE5\x85\x85\xE9\x9B\xBB\xE3\x82\x92\xE4\xB8\x80\xE6\x99\x82\xE5\x81"
     "\x9C\xE6\xAD\xA2"},
    {"Charging in {0} s", "Laden in {0} s",
     "{0}\xE7\xA7\x92\xE5\xBE\x8C\xE3\x81\xAB\xE5\x85\x85\xE9\x9B\xBB"},
    {"Connect to computer", "Mit Computer verbinden",
     "\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x94\xE3\x83\xA5\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xBC\xE3\x81"
     "\xAB\xE6\x8E\xA5\xE7\xB6\x9A"},
    {"Charge & play", "Laden & abspielen",
     "\xE5\x85\x85\xE9\x9B\xBB\xE3\x81\x97\xE3\x81\xAA\xE3\x81\x8C\xE3\x82\x89\xE5\x86\x8D\xE7\x94"
     "\x9F"},
    {"Run from USB power",
     "\xC3\x9C"
     "ber USB-Strom betreiben",
     "USB\xE7\xB5\xA6\xE9\x9B\xBB\xE3\x81\xA7\xE5\x8B\x95\xE4\xBD\x9C"}};

static void translate(const char *english, char *text, size_t capacity, int language)
{
    const char *chosen = english;
    for (size_t row = 0; row < sizeof PLUG_WORDS / sizeof PLUG_WORDS[0]; row++) {
        chosen = strcmp(english, PLUG_WORDS[row][0]) == 0 ? PLUG_WORDS[row][language] : chosen;
    }
    size_t length = strlen(chosen) < capacity - 1 ? strlen(chosen) : capacity - 1;
    memcpy(text, chosen, length);
    text[length] = 0;
}

static void german(const char *english, char *text, size_t capacity)
{
    translate(english, text, capacity, 1);
}

static void japanese(const char *english, char *text, size_t capacity)
{
    translate(english, text, capacity, 2);
}

static void japanese_widths(const char *english, char *text, size_t capacity)
{
    const char *chosen = english;
    chosen = strcmp(english, PLUG_WORDS[0][0]) == 0 ? "MMMMMMMMMMMMMM" : chosen;
    chosen = strcmp(english, PLUG_WORDS[1][0]) == 0 ? "MMMM MMMM MMM" : chosen;
    size_t length = strlen(chosen) < capacity - 1 ? strlen(chosen) : capacity - 1;
    memcpy(text, chosen, length);
    text[length] = 0;
}

static bool drawn_in_the_body(const char *text)
{
    char shown[TEXT_SPY_TEXT * 4] = "";
    char wanted[TEXT_SPY_TEXT] = "";
    size_t used = 0;
    for (int index = 0; index < text_spy_count() && used + TEXT_SPY_TEXT < sizeof shown; index++) {
        for (const char *at = text_spy_entry(index)->shown; *at != 0; at++) {
            shown[used] = *at;
            used += *at != ' ' ? 1 : 0;
        }
    }
    shown[used] = 0;
    used = 0;
    for (const char *at = text; *at != 0 && used + 1 < sizeof wanted; at++) {
        wanted[used] = *at;
        used += *at != ' ' ? 1 : 0;
    }
    wanted[used] = 0;
    return strstr(shown, wanted) != NULL;
}

static void compact_landscape_shows_the_auto_charge_destination_under_the_figure(void)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return;
    }
    start(ON_A_CABLE);
    use_theme(0, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    Screen *screen = open_at(PLUG_PLACE_PROMPT);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    screen->update(screen->context, 1000);
    text_spy_reset();
    screen->draw(screen->context, &canvas);
    CHECK(drawn_in_the_body("Charging in 14 s"));
    press(screen, KEY_VOLUME_UP, 1200);
    text_spy_reset();
    screen->draw(screen->context, &canvas);
    CHECK(!drawn_in_the_body("Charging in 14 s"));
}

static int paused_prompt_shows_it(int orientation, int size)
{
    use_theme(0, orientation, size);
    Screen *screen = open_at(PLUG_PLACE_PROMPT);
    press(screen, KEY_VOLUME_UP, 100);
    CHECK(screens.usb.paused);
    const char *paused = i18n_text(STR_PLUG_PAUSED);
    if (screen->header_status != NULL) {
        CHECK(strcmp(paused, screen->header_status) == 0);
        the_header_status_is_laid_out(&screens.usb, paused);
        return 0;
    }
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    screen->draw(screen->context, &canvas);
    CHECK(drawn_in_the_body(paused));
    static int shot;
    screen_snapshot_write(&canvas, "plug-paused-body", shot++);
    return 1;
}

static void the_paused_prompt_says_so_in_every_language_and_layout(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    static const TestPackLanguage LANGUAGES[] = {{"en", "English", NULL},
                                                 {"de", "Deutsch", german},
                                                 {"ja", "Japanese", japanese},
                                                 {"jw", "Japanese widths", japanese_widths}};
    int landscape_body = 0;
    for (size_t language = 0; language < sizeof LANGUAGES / sizeof LANGUAGES[0]; language++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                bool english = LANGUAGES[language].translate == NULL;
                uint32_t bytes = english ? 0 : test_pack_build(pack, LANGUAGES[language]);
                start_in(ON_A_CABLE, english ? NULL : pack, bytes);
                int body = paused_prompt_shows_it(orientation, size);
                CHECK(!orientation_is_portrait((Orientation)orientation) || body == 1);
                landscape_body += !orientation_is_portrait((Orientation)orientation) ? body : 0;
            }
        }
    }
    i18n_detach();
    CHECK(landscape_body > 0);
}

static void the_saved_answer_shows_under_the_art_at_every_size(void)
{
    for (int turn = 0; turn < 2; turn++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start(ON_A_CABLE);
            use_theme(0, turn == 0 ? ORIENTATION_LANDSCAPE : ORIENTATION_PORTRAIT, size);
            always_from_the_prompt(PLUG_MODE_DAC);
            Screen *screen = settings_screens_usb_modes(&screens, false);
            screen->enter(screen->context, 0);
            PlugLine scratch;
            const char *note = plug_chooser_note(&screens.usb, &scratch);
            CHECK(note != NULL && strcmp("Always: USB audio (DAC)", note) == 0);
            Rect art = plug_chooser_layout(&screens.usb).art;
            int height =
                label_wrap_count(theme.fonts.small, note, art.width + theme.metrics.padding) *
                font_line_height(theme.fonts.small);
            int left = art.height - height - theme.metrics.padding / 2;
            int least = turn == 0 ? font_line_height(theme.fonts.small) : theme.metrics.row_height;
            if (BOARD_COMPACT_DISPLAY && turn == 1) {
                int words = art.width - art.width * 3 / 10 - theme.metrics.padding;
                CHECK(words >= art.width / 2);
                left = art.height - label_wrap_count(theme.fonts.small, note, words) *
                                        font_line_height(theme.fonts.small);
                least = 0;
            }
            if (left < least) {
                CHECK_EQUAL(turn * 10 + size, left);
            }
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            text_spy_reset();
            screen->draw(screen->context, &canvas);
            CHECK(drawn_in_the_body(note));
            CHECK(plug_chooser_note(&screens.plug, &scratch) == NULL);
        }
    }
    start(ON_A_CABLE);
    settings_screens_usb_modes(&screens, false);
    PlugLine scratch;
    CHECK(plug_chooser_note(&screens.usb, &scratch) == NULL);
}

static bool hint_drawn(Screen *screen)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    screen->draw(screen->context, &canvas);
    return drawn_in_the_body(i18n_text(STR_HINT_ALWAYS));
}

static void save_a_charging_answer(void)
{
    if (player_offers(PLUG_MODE_CHARGE_80)) {
        save_battery_care();
    } else {
        save_always(PLUG_MODE_CHARGE);
    }
}

static void the_hold_hint_shows_only_where_holding_play_saves_the_answer(void)
{
    static const PlugMode SWITCH[] = {PLUG_MODE_COMPUTER,  PLUG_MODE_CHARGE, PLUG_MODE_FULL_ONCE,
                                      PLUG_MODE_USB_POWER, PLUG_MODE_DAC,    PLUG_MODE_ASK};
    start(ON_A_CABLE);
    save_a_charging_answer();
    Screen *screen = settings_screens_usb_modes(&screens, false);
    screen->enter(screen->context, 0);
    for (int row = 0; row < screens.usb.choices.count; row++) {
        list_view_select(&screens.usb.list, row, 0);
        PlugMode mode = plug_chooser_mode(&screens.usb, row);
        bool saves = mode != PLUG_MODE_ASK && mode != PLUG_MODE_FULL_ONCE;
        CHECK_EQUAL(saves, plug_chooser_hold_saves(&screens.usb));
        CHECK_EQUAL(saves, hint_drawn(screen));
    }
    CHECK_EQUAL(offered_among(SWITCH, 6), screens.usb.choices.count);
    Screen *prompt = settings_screens_usb_modes(&screens, true);
    prompt->enter(prompt->context, 0);
    CHECK(plug_chooser_hold_saves(&screens.usb));
    CHECK(hint_drawn(prompt));
    Screen *answer = open_at(PLUG_PLACE_SETTINGS);
    CHECK(!plug_chooser_hold_saves(&screens.plug));
    CHECK(!hint_drawn(answer));
}

static bool fits_in_lines(const Font *font, const char *text, int width, int lines)
{
    char part[TEXT_SPY_TEXT];
    const char *cursor = text;
    for (int line = 0; line < lines; line++) {
        size_t length = label_wrap_line(font, cursor, width);
        length = length < sizeof part - 1 ? length : sizeof part - 1;
        memcpy(part, cursor, length);
        part[length] = '\0';
        if (text_width(font, part) > width) {
            return false;
        }
        cursor += length;
        while (*cursor == ' ' || *cursor == '\n') {
            cursor++;
        }
        if (*cursor == '\0') {
            return true;
        }
    }
    return false;
}

static int label_room(const PlugChooser *chooser)
{
    int pad = theme.metrics.padding;
    int gap = pad - LIST_VIEW_ICON_MIN_GAP;
    return chooser->row_width - 2 * pad - LIST_VIEW_ICON_BOX -
           (gap > LIST_VIEW_ICON_MIN_GAP ? gap : LIST_VIEW_ICON_MIN_GAP);
}

static void report(const char *what, const char *text, bool fits)
{
    if (!fits) {
        printf("  %s cut: \"%s\" (%s, size %d)\n", what, text,
               theme_is_portrait(&theme) ? "portrait" : "landscape", (int)theme.metrics.row_height);
    }
    CHECK(fits);
}

static void the_title_fits_whole(const PlugChooser *chooser)
{
    const char *title = chooser->config.title;
    if (chooser->screen.untitled_header) {
        report("title", title,
               fits_in_lines(theme.fonts.header, title,
                             theme.metrics.screen_width - 2 * theme.metrics.padding, 2));
        return;
    }
    StatusBarState bar = {.battery_known = true,
                          .battery_percent = 100,
                          .usb_power = true,
                          .title_width = text_width(theme.fonts.header, title),
                          .logo = true};
    report("title", title, bar.title_width <= status_bar_title_area(&theme, &bar).width);
}

static bool inside(Rect inner, Rect outer)
{
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.x + inner.width <= outer.x + outer.width &&
           inner.y + inner.height <= outer.y + outer.height;
}

static void the_hint_sits_under_the_explanation(const PlugChooser *chooser)
{
    PlugChooserLayout layout = plug_chooser_layout(chooser);
    Rect body = theme_content_area(&theme);
    int line = font_line_height(theme.fonts.small);
    CHECK_EQUAL(0, layout.footer.height);
    CHECK(plug_chooser_has_footer(chooser) == (layout.hint.height > 0 || chooser->folded));
    if (chooser->folded) {
        PlugLine scratch;
        const char *text = plug_chooser_line(chooser, &scratch);
        const char *verb = i18n_text(STR_HINT_ALWAYS);
        size_t length = strlen(text);
        size_t tail = strlen(verb);
        CHECK_EQUAL(1, chooser->line_rows);
        CHECK(layout.hint.height == 0);
        CHECK(!plug_chooser_hold_saves(chooser) ||
              (length > tail && strcmp(text + length - tail, verb) == 0));
        return;
    }
    if (layout.hint.height == 0) {
        return;
    }
    CHECK(inside(layout.hint, body));
    CHECK(layout.hint.height >= line);
    CHECK(layout.hint.y >= layout.line.y + layout.line.height);
    CHECK(layout.hint.y >= layout.list.y + layout.list.height);
    CHECK(theme_is_portrait(&theme) || layout.hint.x >= layout.column);
    static const FooterHint ALWAYS[] = {{FOOTER_KEY_HOLD_PLAY, STR_HINT_ALWAYS}};
    FooterHints hints = {.items = ALWAYS, .count = 1, .align = FOOTER_ALIGN_END};
    int lines =
        layout.hint.height > 2 * line ? 1 : footer_hints_lines(&theme, hints, layout.hint.width);
    CHECK_EQUAL(1, lines);
    int chip = text_width(theme.fonts.small, footer_hints_key_name(FOOTER_KEY_HOLD_PLAY)) +
               2 * FOOTER_CHIP_PADDING;
    int verb = text_width(theme.fonts.small, i18n_text(STR_HINT_ALWAYS));
    int stacked = chip > verb ? chip : verb;
    CHECK(layout.hint.height > 2 * line ? stacked <= layout.hint.width
                                        : chip + FOOTER_CHIP_GAP + verb <= layout.hint.width);
}

static void every_choice_fits(const PlugChooser *chooser)
{
    the_title_fits_whole(chooser);
    int lines = chooser->beside > 0 ? chooser->beside : chooser->line_rows;
    bool scrolling = BOARD_COMPACT_DISPLAY && lines == 1;
    CHECK(chooser->beside == 0 || plug_chooser_shown_rows(chooser) == chooser->choices.count);
    Rect line = plug_chooser_layout(chooser).line;
    if (BOARD_COMPACT_DISPLAY) {
        the_hint_sits_under_the_explanation(chooser);
    }
    for (int row = 0; row < chooser->choices.count; row++) {
        const char *label = chooser->model.label(chooser->model.context, row);
        report("row", label,
               fits_in_lines(theme.fonts.title, label, label_room(chooser),
                             LIST_VIEW_MAX_WRAPPED_LINES));
        PlugLine scratch;
        const char *text = plug_chooser_row_line(chooser, row, &scratch);
        report("line", text,
               scrolling || fits_in_lines(theme.fonts.small, text, line.width, lines));
    }
    PlugLine scratch;
    const char *note = plug_chooser_note(chooser, &scratch);
    Rect art = plug_chooser_layout(chooser).art;
    if (note != NULL && BOARD_COMPACT_DISPLAY && theme_is_portrait(&theme)) {
        int words = art.width - art.width * 3 / 10 - theme.metrics.padding;
        int shown = art.height / font_line_height(theme.fonts.small);
        report("note", note, fits_in_lines(theme.fonts.small, note, words, shown));
    } else if (note != NULL) {
        report("note", note,
               fits_in_lines(theme.fonts.small, note, art.width + theme.metrics.padding, 4));
    }
}

static const PlugChooser *open_in(int place, PlugMode saved)
{
    if (saved != PLUG_MODE_ASK) {
        save_always(saved);
    }
    open_at(place);
    return chooser_at(place);
}

static void every_choice_fits_in_every_built_in_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    static const PlugMode SAVED[] = {PLUG_MODE_ASK, PLUG_MODE_DAC, PLUG_MODE_CHARGE_80,
                                     PLUG_MODE_ASK};
    static const int PLACE[] = {PLUG_PLACE_PROMPT, PLUG_PLACE_SWITCH, PLUG_PLACE_SWITCH,
                                PLUG_PLACE_SETTINGS};
    char packs[] = ECHO_OFFICIAL_PACKS;
    int languages = 0;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        char *path = strchr(entry, '=') + 1;
        uint32_t size = test_pack_load(path, pack, sizeof pack);
        CHECK(size > 0);
        printf("  %.*s\n", (int)(path - entry - 1), entry);
        char name[24];
        snprintf(name, sizeof name, "plug-lang-%.*s", (int)(path - entry - 1), entry);
        for (int turn = 0; turn < 2; turn++) {
            for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
                for (size_t place = 0; place < sizeof PLACE / sizeof PLACE[0]; place++) {
                    start_in(ON_A_CABLE, pack, size);
                    use_theme(0, turn, text);
                    const PlugChooser *chooser = open_in(PLACE[place], SAVED[place]);
                    every_choice_fits(chooser);
                    Screen *drawn = PLACE[place] == PLUG_PLACE_SETTINGS ? &screens.plug.screen
                                                                        : &screens.usb.screen;
                    draw_variant(drawn, name, turn * 100 + text * 10 + (int)place);
                }
            }
        }
        languages++;
    }
    i18n_detach();
    CHECK_EQUAL(7, languages);
}

static void pausing_in_portrait_relays_out_and_note_never_collides_with_header(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        start(ON_A_CABLE);
        use_theme(0, ORIENTATION_PORTRAIT, size);
        Screen *screen = open_at(PLUG_PLACE_PROMPT);
        int before = plug_chooser_layout(&screens.usb).art.height;
        press(screen, KEY_VOLUME_UP, 100);
        CHECK(screens.usb.paused);
        CHECK(screen->header_status == NULL);
        PlugChooserLayout layout = plug_chooser_layout(&screens.usb);
        CHECK(layout.art.height >= before);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        text_spy_reset();
        screen->draw(screen->context, &canvas);
        for (int index = 0; index < text_spy_count(); index++) {
            const TextSpyEntry *entry = text_spy_entry(index);
            if (entry->font == theme.fonts.small) {
                CHECK(entry->baseline >= theme.metrics.header_height);
            }
        }
    }
}

static bool the_header_title(const TextSpyEntry *drawn, const PlugChooser *chooser)
{
    return drawn->font == theme.fonts.header && strcmp(drawn->shown, chooser->config.title) == 0;
}

static void long_note_in_landscape_stays_below_the_header(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        char *path = strchr(entry, '=') + 1;
        uint32_t size = test_pack_load(path, pack, sizeof pack);
        CHECK(size > 0);
        for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
            for (int mode = PLUG_MODE_COMPUTER; mode < PLUG_SAVED_MODE_COUNT; mode++) {
                start_in(ON_A_CABLE, pack, size);
                use_theme(0, ORIENTATION_LANDSCAPE, text);
                const PlugChooser *chooser = open_in(PLUG_PLACE_SWITCH, (PlugMode)mode);
                PlugChooserLayout layout = plug_chooser_layout(chooser);
                Canvas canvas = canvas_make(
                    pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
                text_spy_reset();
                chooser->screen.draw(chooser->screen.context, &canvas);
                for (int index = 0; index < text_spy_count(); index++) {
                    const TextSpyEntry *drawn = text_spy_entry(index);
                    if (drawn->font == theme.fonts.small && !the_header_title(drawn, chooser)) {
                        CHECK(drawn->baseline >= layout.art.y);
                    }
                }
            }
        }
    }
    i18n_detach();
}

static void compact_status_bar_fits_portrait_titles_in_every_built_in_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        char *path = strchr(entry, '=') + 1;
        uint32_t size = test_pack_load(path, pack, sizeof pack);
        CHECK(size > 0);
        for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
            for (int place = PLUG_PLACE_SWITCH; place <= PLUG_PLACE_SETTINGS; place++) {
                start_in(ON_A_CABLE, pack, size);
                use_theme(0, ORIENTATION_PORTRAIT, text);
                CHECK_EQUAL(status_bar_battery_area(&theme).width,
                            status_bar_battery_width(&theme));
                default_theme_set_status_bar(&theme, true);
                CHECK_EQUAL(status_bar_battery_area(&theme).width,
                            status_bar_battery_width(&theme));
                the_title_fits_whole(open_in(place, PLUG_MODE_ASK));
            }
        }
    }
    i18n_detach();
}

static void data_modes_keep_temporary_charging_choices_until_always_is_saved(void)
{
    if (the_player_lacks(PLUG_MODE_FULL_ONCE) || the_player_lacks(PLUG_MODE_USB_POWER)) {
        return;
    }
    static const PlugMode DATA_MODES[] = {PLUG_MODE_COMPUTER, PLUG_MODE_DAC};
    for (size_t index = 0; index < sizeof DATA_MODES / sizeof DATA_MODES[0]; index++) {
        start(ON_A_CABLE);
        save_battery_care();
        Screen *screen = usb_mode_on(PLUG_MODE_FULL_ONCE);
        CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 300).type);
        CHECK_EQUAL(PLUG_CARE_FULL_ONCE, fake_hal_battery_care_mode());
        screen = usb_mode_on(DATA_MODES[index]);
        CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 400).type);
        CHECK_EQUAL(PLUG_CARE_FULL_ONCE, fake_hal_battery_care_mode());

        start(ON_A_CABLE);
        screen = usb_mode_on(PLUG_MODE_USB_POWER);
        CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 300).type);
        CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
        screen = usb_mode_on(DATA_MODES[index]);
        CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 400).type);
        CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
        screen = usb_mode_on(DATA_MODES[index]);
        CHECK_EQUAL(SCREEN_ACTION_POP, key(screen, KEY_PLAY, KEY_GESTURE_LONG_PRESS, 500).type);
        CHECK_EQUAL(PLUG_CARE_FULL, fake_hal_battery_care_mode());
    }
}

static void ask_every_time_after_full_once_normalizes_care_and_marks_charge(void)
{
    if (the_player_lacks(PLUG_MODE_FULL_ONCE)) {
        return;
    }
    start(ON_A_CABLE);
    save_battery_care();
    Screen *screen = usb_mode_on(PLUG_MODE_FULL_ONCE);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 300).type);
    CHECK_EQUAL(PLUG_CARE_FULL_ONCE, fake_hal_battery_care_mode());
    screen = usb_mode_on_its_last_row();
    CHECK_EQUAL(PLUG_MODE_ASK, plug_chooser_mode(&screens.usb, screens.usb.list.selected));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY, 400).type);
    CHECK_EQUAL(PLUG_CARE_FULL, fake_hal_battery_care_mode());
    settings_screens_usb_modes(&screens, false);
    CHECK(screens.usb.choices.marked != PLUG_NOT_MARKED);
    CHECK_EQUAL(PLUG_MODE_CHARGE, plug_chooser_mode(&screens.usb, screens.usb.choices.marked));
}

static void rtl_scrolled_chooser_keeps_scrollbar_on_left_clear_of_rows(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ar", "Arabic", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    start_in(ON_A_CABLE, pack, size);
    use_theme(0, ORIENTATION_PORTRAIT, TEXT_SIZE_LARGE);
    theme.colors.accent = COLOR_RGB(0, 255, 255);
    theme.colors.scrollbar_thumb = COLOR_RGB(255, 255, 0);
    Screen *screen = open_at(PLUG_PLACE_SWITCH);
    PlugChooser *chooser = &screens.usb;
    if (plug_chooser_shown_rows(chooser) < chooser->choices.count) {
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        screen->draw(screen->context, &canvas);
        Rect area = chooser->list_area;
        int inset = theme.metrics.scrollbar_inset;
        int bar_w = theme.metrics.scrollbar_width;
        bool thumb_on_left = false;
        bool focus_in_bar = false;
        for (int y = area.y + inset; y < area.y + chooser->heights[chooser->list.top]; y++) {
            for (int x = area.x + inset; x < area.x + inset + bar_w; x++) {
                Color c = canvas_pixel_at(&canvas, x, y);
                thumb_on_left |=
                    c == color_between(theme.colors.scrollbar_thumb, theme.colors.text, 1, 3);
                focus_in_bar |= c == theme.colors.accent;
            }
        }
        CHECK(thumb_on_left);
        CHECK(!focus_in_bar);
    }
    i18n_detach();
}

static void right_to_left_choosers_keep_every_part_on_the_screen(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ar", "Arabic", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    for (int turn = 0; turn < 2; turn++) {
        for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
            for (int place = 0; place < PLACES; place++) {
                start_in(ON_A_CABLE, pack, size);
                use_theme(0, turn, text);
                Screen *screen = open_at(place);
                the_layout_stays_on_the_screen(chooser_at(place));
                if (BOARD_COMPACT_DISPLAY) {
                    the_hint_sits_under_the_explanation(chooser_at(place));
                }
                draw_variant(screen, "plug-rtl", turn * 100 + text * 10 + place);
            }
        }
    }
    i18n_detach();
}

static void when_plugged_in_shows_every_choice_in_landscape_at_small_and_medium_text(void)
{
    for (int size = 0; size < TEXT_SIZE_LARGE; size++) {
        start(ON_A_CABLE);
        use_theme(0, ORIENTATION_LANDSCAPE, size);
        open_at(PLUG_PLACE_SETTINGS);
        const PlugChooser *chooser = chooser_at(PLUG_PLACE_SETTINGS);
        CHECK_EQUAL(chooser->choices.count, plug_chooser_shown_rows(chooser));
    }
}

static int whole_rows(const PlugChooser *chooser)
{
    int room = chooser->list_area.height;
    int row = chooser->list.top;
    while (row < chooser->choices.count && chooser->heights[row] <= room) {
        room -= chooser->heights[row];
        row++;
    }
    return row - chooser->list.top;
}

static int fewest_whole_rows(Screen *screen, const PlugChooser *chooser)
{
    int fewest = whole_rows(chooser);
    for (int row = 1; row < chooser->choices.count; row++) {
        press(screen, KEY_VOLUME_DOWN, 100 + (uint32_t)row);
        fewest = whole_rows(chooser) < fewest ? whole_rows(chooser) : fewest;
    }
    return fewest;
}

static int least_rows_wanted(int count, int turn, int size)
{
    int wanted =
        !orientation_is_portrait((Orientation)turn) && size == TEXT_SIZE_MEDIUM ? count : 3;
    return wanted < count ? wanted : count;
}

static void compact_choosers_show_more_whole_rows_at_every_size(void)
{
    static const char *const NAMES[PLACES] = {"prompt", "usb-mode", "settings", "always"};
    for (int turn = 0; turn < 2; turn++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (int place = 0; place < PLACES; place++) {
                start(ON_A_CABLE);
                use_theme(0, turn, size);
                Screen *screen = open_at(place);
                const PlugChooser *chooser = chooser_at(place);
                int opened = whole_rows(chooser);
                int fewest = fewest_whole_rows(screen, chooser);
                printf("  rows %s %s size %d: %d of %d (fewest %d)\n", NAMES[place],
                       turn == 0 ? "landscape" : "portrait", size, opened, chooser->choices.count,
                       fewest);
                if (BOARD_COMPACT_DISPLAY) {
                    CHECK(fewest >= least_rows_wanted(chooser->choices.count, turn, size));
                }
            }
        }
    }
}

static Color earlier[LARGEST_SIDE * LARGEST_SIDE];

static bool line_moves_after(Screen *screen, Rect line, uint32_t later_ms)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    marquee_watch_start();
    screen->draw(screen->context, &canvas);
    CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
    memcpy(earlier, pixels, sizeof pixels);
    screen->update(screen->context, later_ms);
    screen->draw(screen->context, &canvas);
    int changed = 0;
    for (int y = line.y; y < line.y + line.height; y++) {
        for (int x = line.x; x < line.x + line.width; x++) {
            int at = y * theme.metrics.screen_width + x;
            changed += pixels[at] != earlier[at] ? 1 : 0;
        }
    }
    return changed > 0;
}

static void a_one_line_explanation_scrolls_to_show_the_rest(void)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return;
    }
    int scrolled = 0;
    for (int turn = 0; turn < 2; turn++) {
        for (int place = 0; place < PLACES; place++) {
            start(ON_A_CABLE);
            use_theme(0, turn, TEXT_SIZE_LARGE);
            Screen *screen = open_at(place);
            const PlugChooser *chooser = chooser_at(place);
            PlugLine scratch;
            const char *text = plug_chooser_line(chooser, &scratch);
            Rect line = plug_chooser_layout(chooser).line;
            if (chooser->line_rows != 1 || text_width(theme.fonts.small, text) <= line.width) {
                continue;
            }
            CHECK(line_moves_after(screen, line, theme.marquee.pause_ms + 2000));
            scrolled++;
        }
    }
    CHECK(scrolled > 0);
}

static void compact_choosers_draw_no_hint_band(void)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return;
    }
    for (int turn = 0; turn < 2; turn++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (int place = 0; place < PLACES; place++) {
                start(ON_A_CABLE);
                use_theme(0, turn, size);
                open_at(place);
                the_hint_sits_under_the_explanation(chooser_at(place));
            }
        }
    }
}

static const MenuItem *power_battery_care_row(void)
{
    MenuItem *group = &screens.groups[SETTINGS_GROUP_POWER];
    (void)group->select(group->context);
    for (int index = 0; index < screens.group_menu.config.item_count; index++) {
        const MenuItem *item = &screens.group_menu.config.items[index];
        if (item->label == i18n_text(STR_PLUG_CARE_80)) {
            return item;
        }
    }
    return NULL;
}

static void power_menu_links_battery_care_and_syncs_with_when_plugged_in(void)
{
    start(ON_A_CABLE);
    const MenuItem *row = power_battery_care_row();
    if (!BOARD_POWER_HAS_USB_SUPPLY_CONTROL) {
        CHECK(row == NULL);
        return;
    }
    CHECK(row != NULL && !row->opens);
    CHECK(strcmp(i18n_text(STR_OFF), row->value(row->context)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK_EQUAL(PLUG_CARE_80, store.settings.battery_care);
    CHECK_EQUAL(PLUG_CARE_80, fake_hal_battery_care_mode());
    CHECK_EQUAL(PLUG_MODE_CHARGE_80, plug_mode_saved(&store.settings));
    CHECK_EQUAL(PLUG_MODE_CHARGE_80, saved_after_a_restart());
    CHECK(strcmp(i18n_text(STR_ON), row->value(row->context)) == 0);
    Screen *plugged = when_plugged_in();
    CHECK_EQUAL(PLUG_MODE_CHARGE_80, plug_chooser_mode(&screens.plug, screens.plug.choices.marked));
    press(plugged, KEY_VOLUME_UP, 10);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(plugged, KEY_PLAY, 20).type);
    CHECK_EQUAL(PLUG_MODE_ASK, plug_mode_saved(&store.settings));
    CHECK(strcmp(i18n_text(STR_OFF), row->value(row->context)) == 0);
    save_battery_care();
    CHECK(strcmp(i18n_text(STR_ON), row->value(row->context)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK_EQUAL(PLUG_CARE_FULL, store.settings.battery_care);
    CHECK_EQUAL(PLUG_CARE_FULL, fake_hal_battery_care_mode());
    CHECK_EQUAL(PLUG_MODE_CHARGE, plug_mode_saved(&store.settings));
    CHECK(strcmp(i18n_text(STR_OFF), row->value(row->context)) == 0);
}

static void hiding_hints_reclaims_the_plug_chooser_hint_space(void)
{
    for (int turn = 0; turn < 2; turn++) {
        start(ON_A_CABLE);
        use_theme(0, turn, TEXT_SIZE_MEDIUM);
        open_at(PLUG_PLACE_PROMPT);
        PlugChooserLayout shown = plug_chooser_layout(&screens.usb);
        int shown_bottom = BOARD_COMPACT_DISPLAY ? shown.hint.height : shown.footer.height;
        CHECK(shown_bottom > 0);
        theme.hide_hints = true;
        open_at(PLUG_PLACE_PROMPT);
        PlugChooserLayout hidden = plug_chooser_layout(&screens.usb);
        CHECK_EQUAL(0, hidden.footer.height);
        CHECK_EQUAL(0, hidden.hint.height);
        CHECK(!screens.usb.folded);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(power_menu_links_battery_care_and_syncs_with_when_plugged_in),
        TEST_CASE(hiding_hints_reclaims_the_plug_chooser_hint_space),
        TEST_CASE(compact_choosers_show_more_whole_rows_at_every_size),
        TEST_CASE(compact_choosers_draw_no_hint_band),
        TEST_CASE(a_one_line_explanation_scrolls_to_show_the_rest),
        TEST_CASE(rtl_scrolled_chooser_keeps_scrollbar_on_left_clear_of_rows),
        TEST_CASE(right_to_left_choosers_keep_every_part_on_the_screen),
        TEST_CASE(data_modes_keep_temporary_charging_choices_until_always_is_saved),
        TEST_CASE(pausing_in_portrait_relays_out_and_note_never_collides_with_header),
        TEST_CASE(long_note_in_landscape_stays_below_the_header),
        TEST_CASE(compact_status_bar_fits_portrait_titles_in_every_built_in_language),
        TEST_CASE(ask_every_time_after_full_once_normalizes_care_and_marks_charge),
        TEST_CASE(the_prompt_offers_connect_to_computer_first_then_charge_usb_power_and_the_dac),
        TEST_CASE(the_highlighted_mode_explains_what_happens_to_the_music),
        TEST_CASE(every_choice_keeps_its_full_name_in_both_orientations),
        TEST_CASE(medium_landscape_shows_all_four_choices_and_the_explanation),
        TEST_CASE(when_plugged_in_shows_every_choice_in_landscape_at_small_and_medium_text),
        TEST_CASE(the_portrait_prompt_moves_its_title_into_the_body),
        TEST_CASE(the_portrait_prompt_says_paused_in_the_body),
        TEST_CASE(the_paused_prompt_says_so_in_every_language_and_layout),
        TEST_CASE(the_prompt_counts_down_to_charging),
        TEST_CASE(compact_landscape_shows_the_auto_charge_destination_under_the_figure),
        TEST_CASE(the_prompt_lapses_after_fifteen_quiet_seconds),
        TEST_CASE(the_countdown_shows_in_the_header_without_the_charging_bolt),
        TEST_CASE(the_first_volume_press_pauses_auto_charge),
        TEST_CASE(other_keys_leave_the_countdown_running),
        TEST_CASE(one_press_of_play_connects_to_the_computer),
        TEST_CASE(play_on_usb_power_holds_charging_off_without_changing_the_saved_answer),
        TEST_CASE(holding_play_always_does_this_and_says_so),
        TEST_CASE(back_leaves_the_prompt_in_charge_mode),
        TEST_CASE(usb_mode_opened_by_hand_neither_counts_down_nor_lapses),
        TEST_CASE(usb_mode_marks_play_on_usb_power_while_charging_is_held_off),
        TEST_CASE(a_low_battery_shows_why_usb_power_charges_first),
        TEST_CASE(every_chooser_fits_every_size_and_orientation),
        TEST_CASE(every_chooser_draws_at_every_theme_size_and_orientation),
        TEST_CASE(each_mode_has_its_own_figure),
        TEST_CASE(battery_care_can_be_selected_and_persists_at_every_size),
        TEST_CASE(usb_mode_offers_ask_every_time_after_an_always_answer),
        TEST_CASE(asking_again_keeps_this_plug_in_on_usb_power),
        TEST_CASE(when_plugged_in_ask_undoes_an_always_answer),
        TEST_CASE(ask_every_time_names_a_saved_battery_care),
        TEST_CASE(battery_care_keeps_its_limit_when_usb_mode_chooses_charge_and_play),
        TEST_CASE(charge_to_100_this_time_lifts_the_limit_until_the_next_plug_in),
        TEST_CASE(charge_and_play_puts_the_limit_back_after_a_full_charge_this_time),
        TEST_CASE(the_saved_answer_shows_under_the_art_at_every_size),
        TEST_CASE(the_hold_hint_shows_only_where_holding_play_saves_the_answer),
        TEST_CASE(every_choice_fits_in_every_built_in_language),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
