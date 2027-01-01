#pragma once

#include <stdbool.h>

#include "core/i18n.h"
#include "settings/settings.h"

struct SettingsContext;

enum {
    SETTINGS_BRIGHTNESS_OPTIONS = SETTINGS_BRIGHTNESS_MAX - SETTINGS_BRIGHTNESS_MIN + 1
};

extern const StringId SETTINGS_ACTION_SLEEP_LABELS[SLEEP_TIMER_OPTION_COUNT];
extern const StringId SETTINGS_ACTION_SHUFFLE_LABELS[SHUFFLE_MODE_COUNT];
extern const StringId SETTINGS_ACTION_REPEAT_LABELS[REPEAT_MODE_COUNT];
extern const StringId SETTINGS_ACTION_NOW_PLAYING_LABELS[NOW_PLAYING_STYLE_COUNT];
extern const char *const SETTINGS_ACTION_BRIGHTNESS_LABELS[SETTINGS_BRIGHTNESS_OPTIONS];

void settings_action_candidate(struct SettingsContext *context, Settings *next);
bool settings_action_publish(struct SettingsContext *context, const Settings *next);
int settings_action_current_shuffle(const void *context);
void settings_action_choose_shuffle(void *context, int index);
int settings_action_current_repeat(const void *context);
void settings_action_choose_repeat(void *context, int index);
int settings_action_current_sleep(const void *context);
void settings_action_choose_sleep(void *context, int index);
int settings_action_current_replay_gain(const void *context);
void settings_action_choose_replay_gain(void *context, int index);
int settings_action_current_transition(const void *context);
void settings_action_choose_transition(void *context, int index);
int settings_action_current_speed(const void *context);
void settings_action_choose_speed(void *context, int index);
bool settings_action_speed_available(const void *context);
int settings_action_current_now_playing(const void *context);
void settings_action_choose_now_playing(void *context, int index);
