#include "wheel_control.h"

#include "core/deadline.h"
#include "core/i18n.h"
#include "gfx/text.h"
#include "settings/rocker.h"
#include "ui/list_view.h"
#include "ui/wheel_header.h"

#if BOARD_INPUT_HAS_WHEEL
enum {
    WHEEL_MAX_STEPS = 16
};

typedef enum WheelPace {
    WHEEL_PACE_SINGLE,
    WHEEL_PACE_ROWS,
    WHEEL_PACE_FAST,
    WHEEL_PACE_PAGES
} WheelPace;

static bool ignored(const AppState *state, const HalWheelEvent *wheel)
{
    return !(state->display_on || state->charging) || state->lock.locked || state->lock.combo ||
           state->loader_keys || wheel->detents == 0 || (wheel->held & (1u << KEY_PLAY)) != 0 ||
           (wheel->held & (wheel->held - 1u)) != 0;
}

static bool take_nav_key(AppState *state)
{
    Key key = rocker_key(KEY_VOLUME_DOWN, state->rocker_swapped[KEY_VOLUME_DOWN]);
    const KeyState *side = &state->keys.states[key];
    if (!side->held || side->long_press_sent || side->chord != KEY_CHORD_NONE) {
        return false;
    }
    key_tracker_cancel(&state->keys, key);
    return true;
}

static void turn_dial(AppState *state, const HalWheelEvent *wheel)
{
    if (!state->settings.settings.hide_wheel_feedback) {
        state->dial_ms = wheel->time_ms;
        state->dial_tick = (uint8_t)((state->dial_tick + wheel->detents) & 15);
        state->dial_direction = wheel->detents > 0 ? 1 : -1;
    }
}

static WheelPace power_pace(AppState *state, KeyEvent *event)
{
    key_tracker_cancel(&state->keys, KEY_POWER);
    if (screen_stack_top(&state->stack) == &state->screens.now_playing.screen) {
        event->chord = KEY_CHORD_BACKGROUND_SEEK;
        return WHEEL_PACE_FAST;
    }
    event->key = KEY_BACK;
    event->gesture = KEY_GESTURE_LONG_PRESS;
    return WHEEL_PACE_SINGLE;
}

static WheelPace pace_of(AppState *state, uint8_t held, KeyEvent *event)
{
    if (held == HAL_WHEEL_NAV) {
        event->key = event->key == KEY_VOLUME_UP ? KEY_MENU : KEY_BACK;
        return WHEEL_PACE_SINGLE;
    }
    if (held != 0 && !state->charging) {
        return power_pace(state, event);
    }
    const Screen *top = screen_stack_top(&state->stack);
    if (top->wheel_pages) {
        return WHEEL_PACE_PAGES;
    }
    return top->fast_list && !state->settings.settings.slow_wheel ? WHEEL_PACE_FAST
                                                                  : WHEEL_PACE_ROWS;
}

static int steps_of(WheelTurn *turn, const HalWheelEvent *wheel, WheelPace pace)
{
    bool stale = deadline_elapsed(hal_clock_milliseconds(), wheel->time_ms, WHEEL_STALE_MS);
    if (pace == WHEEL_PACE_PAGES) {
        return !stale && wheel_turn_page(turn, wheel->detents, wheel->dt_ms);
    }
    if (stale || pace == WHEEL_PACE_SINGLE) {
        *turn = (WheelTurn){0};
        return 1;
    }
    if (pace == WHEEL_PACE_FAST) {
        return wheel_turn_rows(turn, wheel->detents, wheel->dt_ms);
    }
    return wheel->detents < 0 ? -wheel->detents : wheel->detents;
}

bool wheel_control_event(AppState *state, HalWheelEvent wheel, KeyEvent *event)
{
    if (ignored(state, &wheel)) {
        return false;
    }
    *event = (KeyEvent){.key = wheel.detents > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN,
                        .gesture = KEY_GESTURE_PRESS};
    if (screen_stack_top(&state->stack)->keys == SCREEN_KEYS_TEST) {
        wheel.held = 0;
    } else {
        if (wheel.held == HAL_WHEEL_NAV && !take_nav_key(state)) {
            return false;
        }
        turn_dial(state, &wheel);
    }
    int steps = steps_of(&state->wheel_turn, &wheel, pace_of(state, wheel.held, event));
    event->repeats = (uint8_t)(steps > WHEEL_MAX_STEPS ? WHEEL_MAX_STEPS : steps);
    return steps > 0;
}

static bool leaves_by_center(AppState *state, KeyEvent *event)
{
    const Screen *screen = screen_stack_top(&state->stack);
    if (screen->hold_back && event->gesture == KEY_GESTURE_LONG_PRESS) {
        event->key = KEY_BACK;
        event->gesture = KEY_GESTURE_PRESS;
    }
    if (state->back_side == 0 && !screen->center_back) {
        return true;
    }
    state->back_side = 0;
    event->key = KEY_BACK;
    return event->gesture == KEY_GESTURE_PRESS;
}

static bool turns_wheel(KeyEvent event)
{
    return event.wheel && event.key <= KEY_VOLUME_DOWN && event.chord == KEY_CHORD_NONE;
}

static int side_of(KeyEvent event)
{
    return event.key == KEY_VOLUME_UP ? 1 : -1;
}

bool wheel_control_before(AppState *state, KeyEvent *event, uint32_t now_ms)
{
    if (!turns_wheel(*event)) {
        return event->key != KEY_PLAY || leaves_by_center(state, event);
    }
    state->wheel_quick = !deadline_elapsed(now_ms, state->turned_ms, WHEEL_SETTLE_MS);
    state->turned_ms = now_ms;
    list_view_at_edge = screen_stack_top(&state->stack)->wheel_back;
    if (state->back_side == 0) {
        event->wheel = state->wheel_quick || screen_stack_depth(&state->stack) > 1;
        return true;
    }
    bool onward = state->back_side == side_of(*event);
    if (!onward || !state->wheel_quick) {
        state->back_side = 0;
        event->wheel = false;
        return onward;
    }
    return false;
}

bool wheel_control_after(AppState *state, KeyEvent event)
{
    if (!list_view_at_edge || !turns_wheel(event) || screen_stack_depth(&state->stack) < 2 ||
        (event.key == KEY_VOLUME_UP && state->wheel_quick)) {
        return false;
    }
    state->back_side = (int8_t)side_of(event);
    return true;
}

void wheel_control_header(AppState *state, StatusBarState *bar)
{
    const Screen *screen = screen_stack_top(&state->stack);
    const Theme *theme = &state->theme;
    const Settings *settings = &state->settings.settings;
    bool below_home = screen_stack_depth(&state->stack) > 1 && screen->keys != SCREEN_KEYS_TEST;
    state->theme.back_selected = below_home && (state->back_side != 0 || screen->center_back);
    if (!below_home) {
        return;
    }
    bool playing = screen == &state->screens.now_playing.screen && !screen->center_back;
    bool remapped =
        playing && settings->button_actions[PLAYBACK_PLAY_HOLD] != BUTTON_ACTION_DEFAULT;
    bar->back = "";
    bar->back_width = (int16_t)(WHEEL_HEADER_ARROW_END - theme->metrics.padding);
    uint8_t twice = settings->wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER];
    bool tapped = twice != BUTTON_ACTION_NONE && !state->theme.back_selected && !screen->typing &&
                  (!playing || twice == BUTTON_ACTION_DEFAULT);
    bool crowded =
        theme_is_portrait(theme) && screen->header_status != NULL && !screen->status_in_body;
    if (settings->button_hints && !settings->hide_back_hint && !crowded && (tapped || !remapped)) {
        bar->back = i18n_text(tapped                         ? STR_CHIP_BACK_TWICE
                              : screen->hold_back || playing ? STR_CHIP_HOLD_CENTER
                                                             : STR_CHIP_BACK);
        bar->back_width = (int16_t)(WHEEL_HEADER_TEXT_X - theme->metrics.padding +
                                    text_width(theme->fonts.small, bar->back));
    }
}
#endif
