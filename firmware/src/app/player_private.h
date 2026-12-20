#pragma once

#include "player.h"

SessionState player_session_state(const Player *player, const UpNext *up_next);
bool player_store_session(Player *player, const SessionState *state);
void player_requeue(Player *player);
void player_note_spoken(Player *player, uint16_t track);
void player_queue_step(Player *player);
PlayerUpNextResult player_queue_insert(Player *player, uint16_t track, bool next);
uint32_t player_current_position(const Player *player);
bool player_queue_is_current(const Player *player);
PlayerQueueEditResult player_commit_up_next(Player *player, const UpNext *candidate);
PlayerQueueEditResult player_queue_begin(Player *player);
bool player_start_playable(Player *player, uint32_t start_ms, int direction, bool wrap);
bool player_start_up_next(Player *player);
