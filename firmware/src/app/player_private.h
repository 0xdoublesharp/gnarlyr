#pragma once

#include "player.h"

enum {
    /* `handoff_save` when the player has moved to a new song since its last update. */
    PLAYER_HANDOFF_NEW = 2
};

static inline uint32_t player_position_in_track(const Player *player, const HalAudioStatus *status)
{
    bool upcoming = player->pending.active && status->token == player->pending.token;
    uint32_t start = upcoming ? player->pending.start_ms : player->start_ms;
    return status->position_ms > start ? status->position_ms - start : 0;
}

static inline uint32_t player_current_position(const Player *player)
{
    if (!player->loaded) {
        return player->paused_position_ms;
    }
    HalAudioStatus status = hal_audio_status();
    return player_position_in_track(player, &status);
}

SessionState player_session_state(const Player *player, const UpNext *up_next);
bool player_store_session(Player *player, const SessionState *state);
void player_requeue(Player *player);
void player_note_spoken(Player *player, uint16_t track);
void player_queue_step(Player *player);
PlayerUpNextResult player_queue_insert(Player *player, uint16_t track, bool next);
bool player_queue_is_current(const Player *player);
PlayerQueueEditResult player_commit_up_next(Player *player, const UpNext *candidate);
PlayerQueueEditResult player_queue_begin(Player *player);
bool player_start_playable(Player *player, uint32_t start_ms, int direction, bool wrap);
bool player_start_up_next(Player *player);
ReplayGainMode player_policy_gain_mode(const Player *player, uint16_t track);
uint32_t player_policy_gain(const Player *player, uint16_t track);
bool player_policy_album(const Player *player, int direction, bool begun, PlayQueueCursor *target);
bool player_policy_upcoming(const Player *player, PlayQueueCursor *cursor, uint16_t *track,
                            PlayerNextSource *source);
uint32_t player_policy_transition_ms(const Player *player, uint16_t next, const char *next_path);
bool player_policy_track_after(const Player *player, PlayQueueCursor *cursor, uint16_t *track);
void player_take_next(Player *player);
bool player_start_overdue(Player *player);

static inline bool player_disc_timing(const DiscState *disc, const PlayQueue *queue, uint32_t *ends)
{
    if (disc->minutes == 0) {
        return true;
    }
    if (disc->count != queue->count || disc->count > DISC_TRACK_CAPACITY) {
        return false;
    }
    uint32_t limit = (uint32_t)disc->minutes * 60000;
    uint32_t elapsed = 0;
    for (uint16_t position = 0; position < disc->count; position++) {
        LibraryTrack record;
        uint16_t track;
        if (!play_queue_track_at(queue, (PlayQueueCursor){.position = position}, &track) ||
            !library_read_track(queue->library, track, &record) || record.duration_ms == 0 ||
            record.duration_ms > limit) {
            return false;
        }
        if (position != 0 && (disc->flags & DISC_PLAY_PREGAP) != 0) {
            elapsed += DISC_PREGAP_MS;
        }
        if (elapsed > limit - record.duration_ms) {
            return false;
        }
        elapsed += record.duration_ms;
        ends[position] = elapsed;
    }
    return true;
}
