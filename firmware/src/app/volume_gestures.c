#include "volume_gestures.h"

#include "app_state.h"
#include "core/deadline.h"
#include "core/seam.h"

CORE_COLD void volume_gestures_clear(void)
{
    app_input_state.volume_tap_key = 0;
    app_input_state.volume_tap_output = 0;
}

CORE_COLD bool volume_gestures_active(Key key)
{
    const Screen *top = app_top_screen();
    if ((!BOARD_INPUT_HAS_WHEEL && app_screens.now_playing.quick.action != QUICK_CLOSED) ||
        key > KEY_VOLUME_DOWN || top->keys == SCREEN_KEYS_TEST || app_power_state.charging ||
        app_power_state.usb_chooser_charging) {
        return false;
    }
    const uint8_t *actions = app_settings.settings.button_actions;
    return (BOARD_INPUT_HAS_WHEEL || !app_power_state.display_on ||
            top == &app_screens.now_playing.screen) &&
           (actions[2 * (int)key] | actions[2 * (int)key + 1]) == BUTTON_ACTION_DEFAULT;
}

CORE_COLD void volume_gestures_release(Key key, uint32_t time_ms)
{
    AppInputState *in = &app_input_state;
    KeyState *state = &in->keys.states[key];
    if (state->held && state->chord == KEY_CHORD_TAP_HOLD && !state->long_press_sent &&
        !deadline_elapsed(time_ms, state->pressed_at_ms, VOLUME_SHORT_HOLD_MS)) {
        state->chord = KEY_CHORD_VOLUME;
    }
    bool tap = (state->chord == KEY_CHORD_NONE || state->chord == KEY_CHORD_VOLUME) &&
               !state->long_press_sent && !state->hold_only && state->repeats == 0 &&
               !deadline_elapsed(time_ms, state->pressed_at_ms, VOLUME_SHORT_HOLD_MS);
    if (state->held && in->chord.held == KEY_CHORD_NONE && volume_gestures_active(key) && tap) {
        in->volume_tap_key = (uint8_t)(key + 1);
        in->volume_tap_ms = time_ms;
    }
}

CORE_COLD uint8_t volume_gestures_press(Key key, uint32_t time_ms, uint8_t chord)
{
    AppInputState *in = &app_input_state;
    bool tap_hold = chord == KEY_CHORD_NONE && app_player.has_track &&
                    volume_gestures_active(key) && in->volume_tap_key == (uint8_t)(key + 1) &&
                    !deadline_elapsed(time_ms, in->volume_tap_ms, VOLUME_TAP_HOLD_MS);
    in->volume_tap_key = 0;
    if (!tap_hold) {
        in->volume_tap_output = 0;
    }
    return tap_hold ? KEY_CHORD_TAP_HOLD : KEY_CHORD_NONE;
}

CORE_COLD static void undo_volume_tap(void)
{
    AppInputState *in = &app_input_state;
    if (in->volume_tap_output == 0) {
        return;
    }
    PlayerOutput saved = (PlayerOutput)(in->volume_tap_output - 1);
    in->volume_tap_output = 0;
    if (player_output(&app_player) != saved) {
        return;
    }
    if (saved == PLAYER_OUTPUT_BLUETOOTH) {
        player_set_volume(&app_player, PLAYER_OUTPUT_BLUETOOTH,
                          (uint8_t)(in->volume_tap_before / 2));
    } else {
        player_set_wired_steps(&app_player, in->volume_tap_before);
    }
    if (app_screens.now_playing.feedback == NOW_PLAYING_FEEDBACK_VOLUME) {
        app_screens.now_playing.feedback = NOW_PLAYING_FEEDBACK_NONE;
    }
}

CORE_COLD void volume_gestures_resolve(KeyEvent *event, bool from_wheel)
{
    if (event->chord == KEY_CHORD_TAP_HOLD) {
        if (event->gesture != KEY_GESTURE_REPEAT) {
            undo_volume_tap();
        }
        bool visual =
            app_power_state.display_on && app_top_screen() == &app_screens.now_playing.screen;
        event->chord = event->gesture == KEY_GESTURE_PRESS ? KEY_CHORD_PLAY
                       : visual                            ? KEY_CHORD_MENU
                                                           : KEY_CHORD_BACKGROUND_SEEK;
        return;
    }
    if (!from_wheel && event->gesture == KEY_GESTURE_PRESS &&
        (event->chord == KEY_CHORD_NONE || event->chord == KEY_CHORD_VOLUME) &&
        volume_gestures_active(event->key)) {
        PlayerOutput out = player_output(&app_player);
        app_input_state.volume_tap_output = (uint8_t)(out + 1);
        app_input_state.volume_tap_before = player_volume_steps(&app_player, out);
    }
}
