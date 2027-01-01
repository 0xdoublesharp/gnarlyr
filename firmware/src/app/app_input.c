#include "app_state.h"

#include "ab_repeat.h"
#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "debug_loop_internal.h"
#include "debug_runner.h"
#include "extension_entry.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"
#include "settings/rocker.h"
#include "volume_gestures.h"
#include "wheel_control.h"

AppInputState app_input_state;

enum {
    LOADER_KEYS = 1u << KEY_POWER | 1u << KEY_VOLUME_UP
};

static const KeyConfig KEY_CONFIG = {
    .timing = {.long_press_ms = 600, .repeat_delay_ms = 400, .repeat_interval_ms = 120},
    .behaviors =
        {
            [KEY_VOLUME_UP] = KEY_BEHAVIOR_REPEAT,
            [KEY_VOLUME_DOWN] = KEY_BEHAVIOR_REPEAT,
            [KEY_PLAY] = KEY_BEHAVIOR_TAP_OR_HOLD,
            [KEY_MENU] = KEY_BEHAVIOR_TAP_OR_HOLD,
            [KEY_BACK] = KEY_BEHAVIOR_TAP_OR_HOLD,
            [KEY_POWER] = KEY_BEHAVIOR_TAP_OR_HOLD,
        },
    .long_press_ms = {[KEY_POWER] = 2000},
};

static const NowPlayingCommand HEADSET_COMMANDS[] = {
    [HAL_HEADSET_TOGGLE_PAUSE] = NOW_PLAYING_TOGGLE_PAUSE,
    [HAL_HEADSET_NEXT] = NOW_PLAYING_NEXT,
    [HAL_HEADSET_PREVIOUS] = NOW_PLAYING_PREVIOUS,
    [HAL_HEADSET_VOLUME_UP] = NOW_PLAYING_VOLUME_UP,
    [HAL_HEADSET_VOLUME_DOWN] = NOW_PLAYING_VOLUME_DOWN,
};

static const uint8_t ACTION_COMMANDS[BUTTON_ACTION_COUNT] = {
    [BUTTON_ACTION_PLAY_PAUSE] = NOW_PLAYING_TOGGLE_PAUSE,
    [BUTTON_ACTION_NEXT] = NOW_PLAYING_NEXT,
    [BUTTON_ACTION_PREVIOUS] = NOW_PLAYING_PREVIOUS,
    [BUTTON_ACTION_VOLUME_UP] = NOW_PLAYING_VOLUME_UP,
    [BUTTON_ACTION_VOLUME_DOWN] = NOW_PLAYING_VOLUME_DOWN,
    [BUTTON_ACTION_SEEK_FORWARD] = NOW_PLAYING_SEEK_FORWARD,
    [BUTTON_ACTION_REWIND] = NOW_PLAYING_SEEK_BACK,
    [BUTTON_ACTION_NEXT_ALBUM] = NOW_PLAYING_NEXT_ALBUM,
    [BUTTON_ACTION_PREVIOUS_ALBUM] = NOW_PLAYING_PREVIOUS_ALBUM,
};

void app_init_key_tracker(void)
{
    app_input_state.power_pending = false;
    volume_gestures_clear();
    key_tracker_init(&app_input_state.keys, &KEY_CONFIG);
}

void app_update_key_repeat_timing(void)
{
    KeyTiming *timing = &app_input_state.keys.config.timing;
    bool fast_list =
        !BOARD_INPUT_HAS_WHEEL && app_power_state.display_on && app_top_screen()->fast_list;
    timing->repeat_delay_ms = fast_list ? LIST_REPEAT_DELAY_MS : KEY_CONFIG.timing.repeat_delay_ms;
    timing->repeat_interval_ms =
        fast_list ? LIST_REPEAT_INTERVAL_MS : KEY_CONFIG.timing.repeat_interval_ms;
}

static Key oriented_key(HalKeyTransition transition)
{
    bool *swapped = &app_input_state.rocker_swapped[transition.key];
    if (transition.pressed) {
        const Screen *screen = app_top_screen();
        Orientation orientation = app_settings.settings.orientation;
        uint8_t quick = app_screens.now_playing.quick.action;
        bool list = quick >= QUICK_SEEK && quick <= QUICK_FAVORITE;
        bool volume = !app_power_state.display_on || (screen->hold_volume_keys && !list);
        *swapped = screen->keys != SCREEN_KEYS_TEST &&
                   (BOARD_INPUT_HAS_WHEEL || volume ? rocker_volume_swapped_in(orientation)
                                                    : rocker_swapped_in(orientation));
    }
    return rocker_key(transition.key, *swapped);
}

static Key scrub_key(const NowPlayingScrub *scrub)
{
    return scrub->back ? KEY_VOLUME_DOWN : KEY_VOLUME_UP;
}

#if BOARD_INPUT_HAS_WHEEL
static void commit_turn(void)
{
    NowPlayingScreen *now_playing = &app_screens.now_playing;
    now_playing->scrub.shown_ms = now_playing->scrub.target_ms;
    now_playing_scrub_commit(now_playing);
}

static bool playing_shown(void)
{
    return app_power_state.display_on && app_top_screen() == &app_screens.now_playing.screen;
}

typedef enum CenterTap {
    TAP_NONE,
    TAP_SETTLED,
    TAP_WAITING,
    TAP_JUMPED
} CenterTap;

typedef struct WheelInput {
    uint8_t steps;
    bool origin;
    uint8_t tap;
    uint32_t tapped_ms;
} WheelInput;

static WheelInput wheel_input;

CORE_COLD static void drain_wheel(void)
{
    wheel_input.steps = 0;
    app_input_state.wheel_turn = (WheelTurn){0};
    key_tracker_drop_wheel(&app_input_state.keys);
    hal_input_drop_wheel();
}

static bool follow_turned_scrub(uint32_t now_ms)
{
    NowPlayingScrub *scrub = &app_screens.now_playing.scrub;
    if (!scrub->active || !scrub->wheel) {
        return false;
    }
    scrub->active = playing_shown() && !app_render_state.saying_goodbye;
    if (scrub->active && deadline_elapsed(now_ms, scrub->release_ms, NOW_PLAYING_TURN_REST_MS)) {
        commit_turn();
    }
    return true;
}
#endif

static bool scrub_swallows(Key key, bool pressed, uint32_t time_ms)
{
    NowPlayingScreen *now_playing = &app_screens.now_playing;
    NowPlayingScrub *scrub = &now_playing->scrub;
#if BOARD_INPUT_HAS_WHEEL
    if (scrub->active && scrub->wheel) {
        if (pressed && key == KEY_PLAY) {
            commit_turn();
            app_input_state.scrub_swallow = true;
            wheel_input.tap = TAP_JUMPED;
            wheel_input.tapped_ms = time_ms;
        }
        return app_input_state.scrub_swallow && pressed && key != KEY_POWER;
    }
#endif
    if (scrub->active && pressed) {
        if (key == KEY_POWER) {
            scrub->active = false;
        } else if (key >= KEY_PLAY) {
            app_input_state.scrub_swallow = true;
        } else if (scrub->releasing) {
            now_playing_scrub_commit(now_playing);
        }
    } else if (scrub->active && key == scrub_key(scrub)) {
        scrub->releasing = true;
        scrub->release_ms = time_ms;
    }
    return app_input_state.scrub_swallow && pressed && key != KEY_POWER;
}

_Static_assert((int)KEY_CHORD_PLAY == (int)BUTTON_CHORD_SKIP &&
                   (int)KEY_CHORD_MENU == (int)BUTTON_CHORD_SEEK &&
                   (int)KEY_CHORD_VOLUME == (int)BUTTON_CHORD_VOLUME &&
                   (int)KEY_CHORD_OFF == (int)BUTTON_CHORD_OFF,
               "chord actions match playback chord events");

static uint8_t playback_chord(uint8_t chord)
{
    uint8_t action = app_settings.settings.volume_chords[chord - KEY_CHORD_PLAY];
    if (app_top_screen()->keys == SCREEN_KEYS_TEST) {
        return chord;
    }
    if (action == BUTTON_CHORD_DEFAULT) {
        action = chord;
    }
    return action == BUTTON_CHORD_SEEK && !app_power_state.display_on ? KEY_CHORD_BACKGROUND_SEEK
                                                                      : action;
}

static bool playback_keys(void)
{
    return !app_power_state.display_on || app_top_screen() == &app_screens.now_playing.screen;
}

static bool side_key(Key key)
{
    return BOARD_INPUT_HAS_WHEEL && key <= KEY_VOLUME_DOWN;
}

__attribute__((noinline)) static void pass_key(Key key, bool pressed, uint32_t time_ms,
                                               uint8_t chord)
{
    AppInputState *in = &app_input_state;
    if (scrub_swallows(key, pressed, time_ms)) {
        return;
    }
    if (!pressed) {
        volume_gestures_release(key, time_ms);
        key_tracker_key_up(&in->keys, key, time_ms);
        return;
    }
    uint8_t tap_chord = volume_gestures_press(key, time_ms, chord);
    uint8_t active = chord != KEY_CHORD_NONE ? playback_chord(chord) : tap_chord;
    key_tracker_chord_down(&in->keys, key, time_ms, active);
}

static bool chord_screen(void)
{
    return playback_keys() || app_top_screen()->keys == SCREEN_KEYS_TEST;
}

void app_follow_scrub(uint32_t now_ms)
{
    AppInputState *in = &app_input_state;
    NowPlayingScreen *now_playing = &app_screens.now_playing;
    NowPlayingScrub *scrub = &now_playing->scrub;
#if BOARD_INPUT_HAS_WHEEL
    if (follow_turned_scrub(now_ms)) {
        return;
    }
#endif
    if (!scrub->active && !in->scrub_swallow) {
        return;
    }
    bool shown = app_power_state.display_on && app_top_screen() == &now_playing->screen &&
                 !app_render_state.saying_goodbye && hal_power_cable() == scrub->cable;
    unsigned cancel_keys = 1u << KEY_BACK;
    if (in->chord.held != KEY_CHORD_PLAY) {
        cancel_keys |= 1u << KEY_PLAY;
    }
    bool cancelling = (in->raw_held & cancel_keys) != 0;
    if (scrub->active && scrub->releasing && shown && !cancelling) {
        now_playing_scrub_commit(now_playing);
    }
    bool waiting = scrub->releasing
                       ? !deadline_elapsed(now_ms, scrub->release_ms, NOW_PLAYING_SCRUB_CANCEL_MS)
                       : in->keys.states[scrub_key(scrub)].held;
    scrub->active = scrub->active && shown && waiting;
    in->scrub_swallow = in->scrub_swallow && (in->raw_held & ~(1u << KEY_POWER)) != 0;
}

static uint8_t pass_through_chord(KeyStep step)
{
    AppInputState *in = &app_input_state;
    if (step.key == KEY_PLAY || step.key == KEY_MENU) {
        in->chord.allowed = !app_power_state.charging && chord_screen();
    }
    KeyChordAction action = key_chord_take(&in->chord, step.key, step.pressed, step.time_ms);
    uint8_t chord = action == KEY_CHORD_START ? in->chord.held : KEY_CHORD_NONE;
    if (chord != KEY_CHORD_NONE) {
        key_tracker_forget(&in->keys, chord == KEY_CHORD_MENU ? KEY_MENU : KEY_PLAY);
    }
    if (action != KEY_CHORD_DROP) {
        pass_key(step.key, step.pressed, step.time_ms, chord);
    }
    return chord;
}

__attribute__((noinline)) static uint8_t pass_steps(const KeyCrossingOut *out)
{
    uint8_t chord = KEY_CHORD_NONE;
    for (int index = 0; index < out->count; index++) {
        uint8_t started = pass_through_chord(out->steps[index]);
        chord = started != KEY_CHORD_NONE ? started : chord;
    }
    return chord;
}

static uint8_t pass_through_crossing(Key key, HalKeyTransition transition)
{
    uint8_t held = app_input_state.chord.held;
    uint8_t chord = held != KEY_CHORD_NONE ? playback_chord(held) : KEY_CHORD_NONE;
    KeyCrossingRules rules = {.menu = !app_power_state.charging && chord_screen(),
                              .volume =
                                  chord == KEY_CHORD_MENU || chord == KEY_CHORD_BACKGROUND_SEEK};
    KeyCrossingOut out = {0};
    key_crossing_take(&app_input_state.crossing,
                      (KeyStep){key, transition.pressed, transition.time_ms}, rules, &out);
    return pass_steps(&out);
}

static void settle_crossing(uint32_t now_ms)
{
    KeyCrossingOut out = {0};
    key_crossing_settle(&app_input_state.crossing, now_ms, &out);
    pass_steps(&out);
}

static CORE_COLD void drop_seed_gestures(void)
{
    volume_gestures_clear();
    key_crossing_reset(&app_input_state.crossing);
    key_tracker_cancel(&app_input_state.keys, KEY_VOLUME_UP);
    key_tracker_cancel(&app_input_state.keys, KEY_VOLUME_DOWN);
    key_tracker_forget(&app_input_state.keys, KEY_MENU);
    key_tracker_forget(&app_input_state.keys, KEY_PLAY);
}

static void run_player_command(NowPlayingCommand command)
{
    if (command != NOW_PLAYING_VOLUME_UP && command != NOW_PLAYING_VOLUME_DOWN &&
        app_mixtape_busy()) {
        app_cancel_edits();
    }
    now_playing_player_command(&app_screens.now_playing, command, app.now_ms);
}

static void dispatch_transition(HalKeyTransition transition, Key key, bool scripted)
{
    app_input_state.power_pending &= key == KEY_POWER || !transition.pressed;
    KeyLockVerdict verdict =
        key_lock_transition(&app_input_state.lock, key, transition.pressed, transition.time_ms);
    uint8_t chord =
        verdict == KEY_LOCK_PASS ? pass_through_crossing(key, transition) : KEY_CHORD_NONE;
    if (!scripted && app_top_screen()->keys == SCREEN_KEYS_TEST) {
        debug_loop_ladder(transition, chord != KEY_CHORD_NONE);
    }
    if (verdict == KEY_LOCK_REFUSED) {
        toast_show(&app.toast, i18n_text(STR_LOCKED_HINT), transition.time_ms);
    } else if (verdict == KEY_LOCK_COMBO_STARTED || verdict == KEY_LOCK_SHORTCUT) {
        drop_seed_gestures();
        key_tracker_cancel(&app_input_state.keys, KEY_POWER);
        if (verdict == KEY_LOCK_SHORTCUT) {
            key_tracker_cancel(&app_input_state.keys, key);
            if (!app_power_state.charging && !app_fade_running()) {
                if (key == KEY_MENU) {
                    app_combo_screenshot();
                } else {
                    run_player_command(key == KEY_VOLUME_UP ? NOW_PLAYING_NEXT
                                                            : NOW_PLAYING_PREVIOUS);
                }
            }
        }
    }
}

static CORE_COLD void start_loader_keys(void)
{
    volume_gestures_clear();
    key_tracker_cancel(&app_input_state.keys, KEY_POWER);
    key_tracker_cancel(&app_input_state.keys, KEY_VOLUME_UP);
    key_tracker_cancel(&app_input_state.keys, KEY_VOLUME_DOWN);
    app_input_state.power_pending = false;
    key_lock_interrupt(&app_input_state.lock);
}

static bool follow_loader_keys(uint32_t time_ms)
{
    AppInputState *in = &app_input_state;
    bool was = in->loader_keys;
    in->loader_keys = (in->raw_held & ~LOADER_KEYS) == 0 && hal_input_loader_keys_held();
    if (in->loader_keys && !was) {
        start_loader_keys();
    } else if (was && !in->loader_keys && (in->raw_held & 1u << KEY_POWER) != 0 &&
               key_lock_transition(&in->lock, KEY_POWER, true, time_ms) == KEY_LOCK_PASS) {
        key_tracker_resume(&in->keys, KEY_POWER, time_ms);
    }
    return was || in->loader_keys;
}

static bool loader_keys_take(HalKeyTransition transition, Key key)
{
    uint8_t bit = (uint8_t)(1u << transition.key);
    uint8_t held = app_input_state.raw_held;
    app_input_state.raw_held = transition.pressed ? held | bit : held & (uint8_t)~bit;
    return follow_loader_keys(transition.time_ms) && (key <= KEY_VOLUME_DOWN || key == KEY_POWER);
}

static CORE_COLD bool dismiss_boot_splash(void)
{
    if (!app_power_state.display_on || app_power_state.charging ||
        app_render_state.saying_goodbye || app_input_state.lock.locked ||
        fade_finished(&app_render_state.splash, app.now_ms)) {
        return false;
    }
    app_render_state.splash.active = false;
    app_power_state.power.last_activity_ms = app.now_ms;
    key_tracker_release_all(&app_input_state.keys);
#if BOARD_INPUT_HAS_WHEEL
    drain_wheel();
#endif
    return true;
}

static void take_transition(HalKeyTransition transition, bool scripted)
{
    hal_system_coast(false);
    app_render_state.render_urgent = true;
    Key key = oriented_key(transition);
    if (!scripted && loader_keys_take(transition, key)) {
        debug_loop_ladder(transition, false);
        return;
    }
    if (transition.pressed && key != KEY_POWER && dismiss_boot_splash()) {
        return;
    }
    dispatch_transition(transition, key, scripted);
}

bool app_read_input(void)
{
    HalInputEvent input;
    HalKeyTransition transition;
    if (!app_input_state.loader_keys) {
        follow_loader_keys(hal_clock_milliseconds());
    }
    while (key_tracker_has_space(&app_input_state.keys, KEY_CROSSING_OUT_CAPACITY) &&
           hal_input_next_event(&input) != HAL_INPUT_NONE) {
#if BOARD_INPUT_HAS_WHEEL
        if (input.kind == HAL_INPUT_WHEEL) {
            app_take_wheel(input.wheel);
            continue;
        }
#endif
        if (input.key.pressed) {
            debug_runner_key_pressed();
        }
        take_transition(input.key, false);
    }
    while (key_tracker_has_space(&app_input_state.keys, KEY_CROSSING_OUT_CAPACITY) &&
           debug_runner_next_key(&transition)) {
        take_transition(transition, true);
    }
    if (key_tracker_has_space(&app_input_state.keys, KEY_CROSSING_OUT_CAPACITY)) {
        settle_crossing(hal_clock_milliseconds());
    }
    // A pending ladder crossing can still cancel a hold with an earlier release.
    return !app_input_state.crossing.state &&
           key_tracker_has_space(&app_input_state.keys, KEY_CROSSING_OUT_CAPACITY);
}

void app_read_headset(void)
{
    const AppPowerState *pw = &app_power_state;
    HalHeadsetCommand command;
    while (hal_input_next_headset_command(&command)) {
        if (!pw->powered_off && !pw->charging && !pw->usb_chooser_charging &&
            !pw->power.standby_active && !app_fade_running()) {
            run_player_command(HEADSET_COMMANDS[command]);
        }
    }
}

void app_drain_key_events(void)
{
    KeyEvent event;
    volume_gestures_clear();
    while (key_tracker_next_event(&app_input_state.keys, &event)) {
    }
#if BOARD_INPUT_HAS_WHEEL
    drain_wheel();
#endif
}

_Static_assert(2 * KEY_VOLUME_UP == PLAYBACK_VOLUME_UP_TAP &&
                   2 * KEY_VOLUME_DOWN == PLAYBACK_VOLUME_DOWN_TAP &&
                   2 * KEY_PLAY == PLAYBACK_PLAY_TAP && 2 * KEY_MENU == PLAYBACK_MENU_TAP,
               "playback actions are ordered by key and gesture");
_Static_assert(BUTTON_ACTION_REWIND == BUTTON_ACTION_SEEK_FORWARD + 1 &&
                   BUTTON_ACTION_VOLUME_DOWN == BUTTON_ACTION_VOLUME_UP + 1,
               "paired playback actions are adjacent");

static bool seek_action(ButtonAction action)
{
    return (unsigned)action - BUTTON_ACTION_SEEK_FORWARD <= 1;
}

void app_use_screen_key_behaviors(void)
{
    AppInputState *in = &app_input_state;
    const Screen *screen = app_top_screen();
    bool chords = chord_screen();
    in->chord.allowed = !app_power_state.charging && chords;
    bool test = screen->keys == SCREEN_KEYS_TEST;
    bool playback = !app_power_state.display_on || screen->hold_volume_keys;
    bool controls = !test && !app_power_state.charging && !app_power_state.usb_chooser_charging;
    const uint8_t *actions = app_settings.settings.button_actions;
    if (app_power_state.charging) {
        in->power_pending = false;
        volume_gestures_clear();
    }
    for (Key key = KEY_VOLUME_UP; key <= KEY_MENU; key++) {
        bool rocker = key < KEY_PLAY;
        bool side = controls && side_key(key);
        bool playback_controls = side || (controls && chords && playback);
        int tap = 2 * (int)key;
        bool custom = (actions[tap] | actions[tap + 1]) != 0;
        bool assigned = (playback_controls && actions[tap + 1] != BUTTON_ACTION_DEFAULT) ||
                        (key == KEY_MENU && !test && app_settings.settings.long_press_action);
        bool defer = !assigned && (chords || (BOARD_INPUT_HAS_WHEEL && key == KEY_PLAY));
        KeyBehavior behavior = rocker  ? KEY_BEHAVIOR_REPEAT
                               : defer ? KEY_BEHAVIOR_HOLD_AT_RELEASE
                                       : KEY_BEHAVIOR_TAP_OR_HOLD;
        bool repeats = rocker ? playback_controls && custom
                              : playback && seek_action((ButtonAction)actions[tap + 1]);
        in->keys.config.long_press_ms[key] = 0;
#if BOARD_INPUT_HAS_WHEEL
        if (app_power_state.display_on && !test &&
            key == rocker_key(KEY_VOLUME_DOWN,
                              rocker_volume_swapped_in(app_settings.settings.orientation))) {
            behavior = KEY_BEHAVIOR_TAP_HOLD_REPEAT;
            if (!custom && playback_controls) {
                in->keys.config.long_press_ms[key] = KEY_CONFIG.timing.repeat_delay_ms;
            }
        }
#endif
        key_tracker_set_behavior(&in->keys, key, repeats ? KEY_BEHAVIOR_TAP_HOLD_REPEAT : behavior);
    }
    key_tracker_follow_behavior(&in->keys, KEY_PLAY);
    key_tracker_follow_behavior(&in->keys, KEY_MENU);
#if BOARD_INPUT_HAS_WHEEL
    drain_wheel();
#endif
}

static bool opens_now_playing(const Screen *screen, KeyEvent event)
{
    if (event.gesture != KEY_GESTURE_PRESS) {
        return false;
    }
    if (event.key == KEY_BACK) {
        return screen == &app_screens.home.screen && app_player.state == PLAYER_PLAYING;
    }
    return event.key == KEY_MENU && app_player.has_track &&
           screen != &app_screens.now_playing.screen && screen->keys == SCREEN_KEYS_SHARED;
}

static ScreenAction now_playing_action(void)
{
    return screen_stack_below_top(&app.stack) == &app_screens.now_playing.screen
               ? screen_action_pop()
               : screen_action_push(&app_screens.now_playing.screen);
}

__attribute__((noinline)) static bool dispatch_owned_screen(Screen *screen, KeyEvent event,
                                                            uint32_t now_ms)
{
    int depth_before = screen_stack_depth(&app.stack);
#if BOARD_INPUT_HAS_WHEEL
    if (screen == &app_screens.now_playing.screen) {
        app_screens.now_playing.below = screen_stack_below_top(&app.stack);
    }
#endif
    ScreenAction action = opens_now_playing(screen, event)
                              ? now_playing_action()
                              : screen->handle_key(screen->context, event, now_ms);
    if (app_screens.now_playing.quick.action == QUICK_SAVE_FAVORITE) {
        app_screens.now_playing.quick.action = QUICK_CLOSED;
        (void)browse_song_add_to_favorites(&app_screens.browse);
        app_settle_screens(now_ms);
    }
    if (action.type == SCREEN_ACTION_NONE) {
        return false;
    }
    if (app_apply_action(action, now_ms)) {
        app_screen_changed();
        app_start_slide(screen, depth_before, now_ms);
    }
    return true;
}

static void dispatch_to_screen(KeyEvent event, uint32_t now_ms)
{
    app_render_state.slide.active = false;
    if (app_top_owned(now_ms)) {
        (void)dispatch_owned_screen(app_top_screen(), event, now_ms);
    }
}

static CORE_COLD void wake_navigation(void)
{
    app_cancel_edits();
    app_wake();
    if (!app_power_state.display_on) {
        app_set_display(true);
    }
}

CORE_COLD static void mapped_navigation(ButtonAction action, uint32_t now_ms)
{
    key_tracker_release_all(&app_input_state.keys);
    wake_navigation();
    app_render_state.slide.active = false;
    if (action == BUTTON_ACTION_HOME) {
        app_go_home(now_ms);
    } else if (app_player.has_track) {
        Screen *screen = action == BUTTON_ACTION_QUICK_MENU
                             ? &app_screens.now_playing.screen
                             : &app_screens.modules.playing.up_next.screen;
        if (app_top_screen() != screen) {
            app_push_destination(screen, now_ms);
        }
        if (action == BUTTON_ACTION_QUICK_MENU && app_top_screen() == screen) {
            dispatch_to_screen((KeyEvent){.key = KEY_PLAY, .chord = KEY_CHORD_QUICK_MENU}, now_ms);
        }
    }
}

CORE_COLD static bool run_button(ButtonAction action, KeyGesture gesture, uint32_t now_ms)
{
    if (action == BUTTON_ACTION_DEFAULT) {
        return false;
    }
    if (gesture == KEY_GESTURE_REPEAT && (unsigned)action - BUTTON_ACTION_VOLUME_UP > 1 &&
        !seek_action(action)) {
        return true;
    }
    NowPlayingCommand command = (NowPlayingCommand)ACTION_COMMANDS[action];
    if (action == BUTTON_ACTION_AB_REPEAT) {
        ab_repeat_step(&app_player, &app_power_state.power, &app.toast, now_ms);
        app_screens.now_playing.repeat_feedback_ms = now_ms;
    } else if (command != NOW_PLAYING_NONE) {
        run_player_command(command);
    } else if (action == BUTTON_ACTION_CYCLE_GAIN) {
        app_cycle_gain();
    } else if (action == BUTTON_ACTION_UP_NEXT || action == BUTTON_ACTION_HOME ||
               action == BUTTON_ACTION_QUICK_MENU) {
        mapped_navigation(action, now_ms);
    }
    return true;
}

CORE_COLD static bool mapped_playback(KeyEvent event, uint32_t now_ms)
{
    if ((!playback_keys() && !side_key(event.key)) || (unsigned)event.key > KEY_MENU ||
        (unsigned)event.gesture > KEY_GESTURE_REPEAT) {
        return false;
    }
    PlaybackButton button = (PlaybackButton)(2 * event.key + (event.gesture != KEY_GESTURE_PRESS));
    return run_button(settings_button_action(&app_settings.settings, button), event.gesture,
                      now_ms);
}

CORE_COLD static bool configured_menu_hold(KeyEvent event)
{
    if (app_top_screen()->keys != SCREEN_KEYS_SHARED || !app_menu_hold(&app_screens, event)) {
        return false;
    }
    wake_navigation();
    return true;
}

static bool from_wheel(void)
{
#if BOARD_INPUT_HAS_WHEEL
    return wheel_input.origin;
#else
    return false;
#endif
}

#if BOARD_INPUT_HAS_WHEEL
static uint8_t wheel_button(WheelButton button)
{
    return app_settings.settings.wheel_buttons[button];
}

static bool tap_waits(void)
{
    const Screen *screen = app_top_screen();
    uint8_t action = wheel_button(WHEEL_BUTTON_DOUBLE_CENTER);
    if (action == BUTTON_ACTION_NONE || app_power_state.charging) {
        return false;
    }
    if (!app_power_state.display_on) {
        // A delayed wake tap would select a row after the screen lights up.
        return !app_settings.settings.buttons_wake && action != BUTTON_ACTION_DEFAULT;
    }
    return screen_stack_depth(&app.stack) > 1 && app_input_state.back_side == 0 &&
           !screen->typing && !screen->center_back;
}

static bool take_tap(KeyEvent *event, uint32_t now_ms)
{
    if (event->key != KEY_PLAY || event->chord != KEY_CHORD_NONE) {
        return false;
    }
    uint8_t tap = wheel_input.tap;
    wheel_input.tap = TAP_NONE;
    if (event->gesture != KEY_GESTURE_PRESS || tap == TAP_SETTLED || !tap_waits()) {
        return false;
    }
    if (tap == TAP_NONE) {
        app_render_state.slide.active = false;
        wheel_input.tap = TAP_WAITING;
        wheel_input.tapped_ms = now_ms;
        return true;
    }
    if (app_screens.now_playing.quick.action == QUICK_CLOSED &&
        (!app_power_state.display_on || playing_shown()) &&
        run_button((ButtonAction)wheel_button(WHEEL_BUTTON_DOUBLE_CENTER), event->gesture,
                   now_ms)) {
        return true;
    }
    app_input_state.back_side = 0;
    event->key = KEY_BACK;
    return false;
}

static bool tap_settles(void)
{
    const KeyTracker *keys = &app_input_state.keys;
    uint8_t tap = wheel_input.tap;
    if (tap < TAP_WAITING) {
        return false;
    }
    bool over = keys->queue_length > 0
                    ? keys->queue[keys->queue_start].key != KEY_PLAY
                    : !keys->states[KEY_PLAY].held &&
                          deadline_elapsed(hal_clock_milliseconds(), wheel_input.tapped_ms,
                                           CENTER_DOUBLE_MS);
    if (over) {
        wheel_input.tap = tap == TAP_WAITING ? TAP_SETTLED : TAP_NONE;
    }
    return over && tap == TAP_WAITING;
}

CORE_COLD void app_take_wheel(HalWheelEvent wheel)
{
    KeyEvent event;
    if (wheel.detents != 0 && dismiss_boot_splash()) {
        app_render_state.render_urgent = true;
        return;
    }
    Screen *screen = &app_screens.now_playing.screen;
    uint8_t action = wheel_button(WHEEL_BUTTON_TURN);
    if (playing_shown() &&
        (wheel_input.tap >= TAP_WAITING || app_input_state.keys.states[KEY_PLAY].held)) {
        return;
    }
    screen->wheel_pages = action == BUTTON_CHORD_SKIP;
    screen->fast_list = action == BUTTON_CHORD_SEEK;
    if (wheel_control_event(wheel, &event)) {
        volume_gestures_clear();
        key_tracker_push_wheel(&app_input_state.keys, event);
    }
}
#endif

bool app_next_input_event(KeyEvent *event)
{
#if BOARD_INPUT_HAS_WHEEL
    wheel_input.origin = false;
    wheel_input.steps = 1;
    if (tap_settles()) {
        *event = (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
        return true;
    }
    if (!key_tracker_next_event(&app_input_state.keys, event)) {
        return false;
    }
    if (event->wheel) {
        wheel_input.steps = (uint8_t)(event->repeats > 0 ? event->repeats : 1);
        event->repeats = 0;
        wheel_input.origin = true;
    }
    return true;
#else
    return key_tracker_next_event(&app_input_state.keys, event);
#endif
}

#if BOARD_INPUT_HAS_WHEEL
static bool chord_turn(KeyEvent *event, uint8_t *steps, uint32_t now_ms)
{
    if (event->key > KEY_VOLUME_DOWN) {
        WheelButton side =
            event->key == KEY_MENU ? WHEEL_BUTTON_SIDE_RIGHT : WHEEL_BUTTON_SIDE_LEFT;
        return run_button((ButtonAction)wheel_button(side), event->gesture, now_ms);
    }
    uint8_t action = wheel_button(WHEEL_BUTTON_POWER_TURN);
    if (action != BUTTON_CHORD_DEFAULT && action != BUTTON_CHORD_SEEK) {
        event->chord = action;
        *steps = 1;
    }
    return false;
}

static bool turn_playing(KeyEvent *event, uint8_t *steps, uint32_t now_ms)
{
    if (!from_wheel() || !playing_shown() || !app_player.has_track) {
        return false;
    }
    if (event->key > KEY_VOLUME_DOWN || event->chord != KEY_CHORD_NONE) {
        return chord_turn(event, steps, now_ms);
    }
    uint8_t action = wheel_button(WHEEL_BUTTON_TURN);
    if (action == BUTTON_CHORD_DEFAULT || app_screens.now_playing.quick.action != QUICK_CLOSED) {
        event->chord = KEY_CHORD_QUICK_MENU;
        event->repeats = *steps;
        *steps = 1;
        return false;
    }
    if (action == BUTTON_CHORD_VOLUME || action == BUTTON_CHORD_SKIP) {
        event->chord = action == BUTTON_CHORD_SKIP ? KEY_CHORD_PLAY : KEY_CHORD_NONE;
        return false;
    }
    if (action != BUTTON_CHORD_OFF) {
        int direction = event->key == KEY_VOLUME_UP ? 1 : -1;
        now_playing_scrub_turn(&app_screens.now_playing, direction * (int)*steps, now_ms);
    }
    return true;
}

static void dispatch_with_back(KeyEvent event, uint32_t now_ms)
{
    uint8_t steps = wheel_input.steps;
    app_render_state.slide.active = false;
    if (turn_playing(&event, &steps, now_ms) || !app_top_owned(now_ms)) {
        return;
    }
    Screen *screen = app_top_screen();
    while (steps-- > 0) {
        KeyEvent step = event;
        if (!wheel_control_before(&step, now_ms)) {
            if (app_input_state.back_side != 0 && app_input_state.wheel_quick) {
                break;
            }
            continue;
        }
        if (dispatch_owned_screen(screen, step, now_ms) || wheel_control_after(step)) {
            break;
        }
    }
}
#endif

__attribute__((noinline)) void app_dispatch_key_events(uint32_t now_ms)
{
    AppPowerState *pw = &app_power_state;
    KeyEvent event;
    bool wakes = false;
    while (!pw->powered_off && app_next_input_event(&event)) {
        hal_system_coast(false);
        app_render_state.render_urgent |=
            event.gesture != KEY_GESTURE_REPEAT || !app_screens.now_playing.scrub.active;
        debug_loop_key(event);
        if (app_top_screen()->keys == SCREEN_KEYS_TEST &&
            (event.key != KEY_POWER || event.gesture == KEY_GESTURE_PRESS)) {
#if BOARD_INPUT_HAS_WHEEL
            for (uint8_t step = 0; step < wheel_input.steps; step++) {
                dispatch_to_screen(event, now_ms);
            }
#else
            dispatch_to_screen(event, now_ms);
#endif
            continue;
        }
        if ((pw->power.standby_active && event.key != KEY_POWER) ||
            (app.options.ignore_power_taps && event.key == KEY_POWER &&
             event.gesture == KEY_GESTURE_PRESS) ||
            (from_wheel() && (!pw->power.display_on || app_input_state.power_pending) &&
             !pw->charging)) {
            continue;
        }
        if (event.key == KEY_POWER && event.gesture == KEY_GESTURE_PRESS) {
            app_power_tap(now_ms);
            continue;
        }
        wakes |= !pw->display_on && event.key != KEY_POWER;
#if BOARD_INPUT_HAS_WHEEL
        if (!pw->display_on && !pw->power.display_on && app_settings.settings.buttons_wake &&
            app_player.state != PLAYER_PAUSED && event.key == KEY_PLAY &&
            event.gesture == KEY_GESTURE_PRESS && !event.chord) {
            continue;
        }
        if (take_tap(&event, now_ms)) {
            continue;
        }
#endif
        volume_gestures_resolve(&event, from_wheel());
        PowerKeyOutcome outcome = power_policy_key(&pw->power, event, now_ms);
        if (side_key(event.key) && !from_wheel()) {
            if (pw->charging || pw->usb_chooser_charging) {
                continue;
            }
            outcome.background |= app_top_screen() != &app_screens.now_playing.screen;
        }
        if (event.chord && !outcome.background &&
            app_top_screen() != &app_screens.now_playing.screen) {
            continue;
        }
        if (outcome.shutdown) {
            app_input_state.power_pending = false;
            debug_loop_shutdown(DEBUG_REPORT_SHUTDOWN);
            app_shut_down(STR_GOODBYE);
        } else if (event.key == KEY_BACK && event.gesture == KEY_GESTURE_LONG_PRESS) {
            wake_navigation();
            if (from_wheel()) {
                app_go_home(now_ms);
            } else {
                app_hold_back(now_ms);
            }
        } else if (!event.chord && !from_wheel() &&
                   app_screens.now_playing.quick.action == QUICK_CLOSED &&
                   (configured_menu_hold(event) || mapped_playback(event, now_ms))) {
            continue;
        } else if (outcome.background) {
            run_player_command(now_playing_command_for(event));
        } else if (!outcome.consumed) {
#if BOARD_INPUT_HAS_WHEEL
            dispatch_with_back(event, now_ms);
#else
            dispatch_to_screen(event, now_ms);
#endif
        }
    }
    if (wakes && app_settings.settings.buttons_wake && !pw->display_on && !pw->powered_off) {
        app_wake();
    }
}
