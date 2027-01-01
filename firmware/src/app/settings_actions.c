#include "settings_actions.h"
#include "settings_screens.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/board_caps.h"
#include "hal/clock.h"

enum {
    MILLISECONDS_PER_MINUTE = 60000
};

const StringId SETTINGS_ACTION_SLEEP_LABELS[SLEEP_TIMER_OPTION_COUNT] = {
    STR_OFF,        STR_MINUTES_15,  STR_MINUTES_30,      STR_MINUTES_45,       STR_MINUTES_60,
    STR_MINUTES_90, STR_MINUTES_120, STR_SLEEP_END_TRACK, STR_SLEEP_END_CHAPTER};
const StringId SETTINGS_ACTION_SHUFFLE_LABELS[SHUFFLE_MODE_COUNT] = {STR_OFF, STR_SHUFFLE_SONGS,
                                                                     STR_SHUFFLE_ALBUMS};
const StringId SETTINGS_ACTION_REPEAT_LABELS[REPEAT_MODE_COUNT] = {STR_OFF, STR_REPEAT_MODE_ONE,
                                                                   STR_REPEAT_MODE_ALL};
const StringId SETTINGS_ACTION_NOW_PLAYING_LABELS[NOW_PLAYING_STYLE_COUNT] = {
    STR_NOW_PLAYING_COVER,
    STR_NOW_PLAYING_EDGE_TO_EDGE,
    BOARD_OPEN_REEL ? STR_NOW_PLAYING_REELS : STR_NOW_PLAYING_CASSETTE,
    STR_NOW_PLAYING_VU,
    STR_NOW_PLAYING_SPECTRUM,
    STR_NOW_PLAYING_SCOPE,
    STR_NOW_PLAYING_STEREO_WAVE};
static const uint8_t NOW_PLAYING_ROWS[NOW_PLAYING_STYLE_COUNT] = {0, 2, 3, 4, 1, 5, 6};
static const uint8_t NOW_PLAYING_STYLES[NOW_PLAYING_STYLE_COUNT] = {
    NOW_PLAYING_COVER,    NOW_PLAYING_EDGE_TO_EDGE, NOW_PLAYING_CASSETTE,   NOW_PLAYING_VU,
    NOW_PLAYING_SPECTRUM, NOW_PLAYING_SCOPE,        NOW_PLAYING_STEREO_WAVE};
const char *const SETTINGS_ACTION_BRIGHTNESS_LABELS[SETTINGS_BRIGHTNESS_OPTIONS] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};

static const Settings *settings_of(const void *context)
{
    const SettingsContext *settings = context;
    return &settings->store->settings;
}

void settings_action_candidate(SettingsContext *context, Settings *next)
{
    *next = context->store->settings;
    settings_capture(next, context->player);
}

bool settings_action_publish(SettingsContext *context, const Settings *next)
{
    if (settings_store_publish(context->store, next)) {
        return true;
    }
    toast_show(context->toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
    return false;
}

int settings_action_current_shuffle(const void *context)
{
    const SettingsContext *settings = context;
    return (int)player_status(settings->player).shuffle;
}

void settings_action_choose_shuffle(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.shuffle = (ShuffleMode)index;
    if (settings_action_publish(settings, &next)) {
        player_set_shuffle(settings->player, (ShuffleMode)index, hal_clock_microseconds());
    }
}

int settings_action_current_repeat(const void *context)
{
    const SettingsContext *settings = context;
    return (int)player_status(settings->player).repeat;
}

void settings_action_choose_repeat(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.repeat = (RepeatMode)index;
    if (settings_action_publish(settings, &next)) {
        player_set_repeat(settings->player, (RepeatMode)index);
    }
}

int settings_action_current_sleep(const void *context)
{
    const SettingsContext *settings = context;
    return settings->power->sleep_timer_active ? settings->power->sleep_option : 0;
}

void settings_action_choose_sleep(void *context, int index)
{
    SettingsContext *settings = context;
    uint32_t now_ms = hal_clock_milliseconds();
    uint32_t minutes = settings_sleep_option_minutes(index);
    settings->power->sleep_option = (uint8_t)index;
    if (index == 0) {
        power_policy_cancel_sleep_timer(settings->power);
    } else {
        power_policy_start_sleep_timer(settings->power, minutes * MILLISECONDS_PER_MINUTE, now_ms);
    }
    settings->power->sleep_track_end = index >= SLEEP_END_TRACK;
    player_set_stop_after_track(settings->player, index >= SLEEP_END_TRACK);
    StringBuilder message = string_builder_make(settings->message, sizeof settings->message);
    if (index == 0) {
        string_builder_append(&message, i18n_text(STR_SLEEP_OFF));
    } else {
        i18n_format_text(&message, index >= SLEEP_END_TRACK ? STR_SLEEP_AT : STR_SLEEP_IN,
                         i18n_text(SETTINGS_ACTION_SLEEP_LABELS[index]));
    }
    toast_show(settings->toast, settings->message, now_ms);
}

int settings_action_current_replay_gain(const void *context)
{
    return settings_of(context)->replay_gain.mode;
}

void settings_action_choose_replay_gain(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.replay_gain.mode = (uint8_t)index;
    if (settings_action_publish(settings, &next)) {
        player_set_replay_gain(settings->player, next.replay_gain);
    }
}

int settings_action_current_now_playing(const void *context)
{
    return NOW_PLAYING_ROWS[settings_now_playing_style(settings_of(context))];
}

void settings_action_choose_now_playing(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    bool known = index >= 0 && index < NOW_PLAYING_STYLE_COUNT;
    settings_set_now_playing_style(&next, (NowPlayingStyle)(known ? NOW_PLAYING_STYLES[index] : 0));
    settings_action_publish(context, &next);
}

int settings_action_current_transition(const void *context)
{
    return settings_of(context)->track_transition != TRACK_TRANSITION_OFF ? 1 : 0;
}

void settings_action_choose_transition(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.track_transition = index != 0 ? TRACK_TRANSITION_FADE : TRACK_TRANSITION_OFF;
    if (!settings_action_publish(settings, &next)) {
        return;
    }
    player_set_transitions(settings->player, index != 0, next.transition_tenths);
    if (index != 0) {
        toast_show(settings->toast, i18n_text(STR_TRANSITIONS_IN_SHUFFLE),
                   hal_clock_milliseconds());
    }
}

int settings_action_current_speed(const void *context)
{
    uint8_t speed = settings_of(context)->playback_speed;
    return speed < SETTINGS_SPEED_COUNT ? speed : SETTINGS_SPEED_NORMAL;
}

void settings_action_choose_speed(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.playback_speed = (uint8_t)index;
    if (settings_action_publish(settings, &next)) {
        player_set_speed(settings->player, settings_speed_percent(index));
    }
}

bool settings_action_speed_available(const void *context)
{
    const SettingsContext *settings = context;
    return settings->store != NULL && settings->player != NULL;
}
