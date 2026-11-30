#pragma once

#include "player.h"

SessionState player_session_state(const Player *player, const UpNext *up_next);
bool player_store_session(Player *player, const SessionState *state);
void player_requeue(Player *player);
void player_note_spoken(Player *player, uint16_t track);
void player_queue_step(Player *player);
PlayerUpNextResult player_queue_insert(Player *player, uint16_t track, bool next);
bool player_queue_is_current(const Player *player);
PlayerQueueEditResult player_commit_up_next(Player *player, const UpNext *candidate);
PlayerQueueEditResult player_queue_begin(Player *player);
void player_save_up_next(Player *player);
bool player_start_playable(Player *player, uint32_t start_ms, int direction, bool wrap);
bool player_start_up_next(Player *player);
ReplayGainMode player_policy_gain_mode(const Player *player, uint16_t track);
bool player_policy_upcoming(const Player *player, PlayQueueCursor *cursor, uint16_t *track,
                            PlayerNextSource *source);
uint32_t player_policy_transition_ms(const Player *player, uint16_t next, const char *next_path);
