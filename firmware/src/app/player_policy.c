#include "player_private.h"

#include "core/seam.h"
#include "hal/system.h"
#include "library/library_gain.h"
#include "playback/spoken.h"
#include "playback/track_transition.h"

static bool album_pair(const Player *player, uint16_t from, uint16_t to)
{
    LibraryTrack first;
    LibraryTrack second;
    return from != to && library_read_track(player->library, from, &first) &&
           library_read_track(player->library, to, &second) && first.album != LIBRARY_NONE &&
           track_transition_album_order(&first, &second);
}

static bool album_neighbor(const Player *player, PlayQueueCursor at, uint16_t track, int direction)
{
    PlayQueueCursor neighbor;
    uint16_t other;
    return play_queue_step(&player->queue, at, direction, false, &neighbor) &&
           play_queue_track_at(&player->queue, neighbor, &other) &&
           (direction > 0 ? album_pair(player, track, other) : album_pair(player, other, track));
}

ReplayGainMode player_policy_gain_mode(const Player *player, uint16_t track)
{
    ReplayGainMode mode = (ReplayGainMode)player->replay_gain.mode;
    if (mode != REPLAY_GAIN_AUTO) {
        return mode;
    }
    if ((player->disc.minutes == 0 ? player->shuffle : player->queue.plan.shuffle) ==
        SHUFFLE_SONGS) {
        return REPLAY_GAIN_TRACK;
    }
    uint16_t previous = track == player->track ? player->previous_track : player->track;
    if (player->has_track && album_pair(player, previous, track)) {
        return REPLAY_GAIN_ALBUM;
    }
    PlayQueueCursor at = player->queue.cursor;
    uint16_t queued;
    if (!play_queue_track_at(&player->queue, at, &queued) || queued != track) {
        at = player->pending.cursor;
        if (player->pending.source != PLAYER_NEXT_FROM_QUEUE ||
            !play_queue_track_at(&player->queue, at, &queued) || queued != track) {
            return REPLAY_GAIN_TRACK;
        }
    }
    return album_neighbor(player, at, track, 1) || album_neighbor(player, at, track, -1)
               ? REPLAY_GAIN_ALBUM
               : REPLAY_GAIN_TRACK;
}

uint32_t player_policy_gain(const Player *player, uint16_t track)
{
    ReplayGainChoice choice = player->replay_gain;
    choice.mode = (uint8_t)player_policy_gain_mode(player, track);
    return library_replay_gain_for(player->library, track, choice);
}

static uint16_t album_at(const Player *player, PlayQueueCursor at)
{
    LibraryTrack record;
    uint16_t track;
    return play_queue_track_at(&player->queue, at, &track) &&
                   library_read_track(player->library, track, &record)
               ? record.album
               : (uint16_t)LIBRARY_NONE;
}

static void album_edge(const Player *player, int direction, PlayQueueCursor *at)
{
    uint16_t album = album_at(player, *at);
    PlayQueueCursor next;
    while (album != LIBRARY_NONE && play_queue_step(&player->queue, *at, direction, false, &next) &&
           album_at(player, next) == album) {
        *at = next;
        hal_system_keep_alive();
    }
}

bool player_policy_album(const Player *player, int direction, bool begun, PlayQueueCursor *target)
{
    PlayQueueCursor from = player->queue.cursor;
    *target = from;
    album_edge(player, direction, target);
    if (direction < 0 && (begun || target->position != from.position)) {
        return true;
    }
    bool wrap = direction > 0 ? player->repeat != REPEAT_OFF : player->repeat == REPEAT_ALL;
    if (!play_queue_step(&player->queue, *target, direction, wrap, target)) {
        return false;
    }
    if (direction < 0) {
        album_edge(player, direction, target);
    }
    return true;
}

static RepeatMode queue_repeat(const Player *player)
{
    return (player->disc.flags & DISC_PLAY_INTRO) != 0 ? REPEAT_OFF : player->repeat;
}

bool player_policy_upcoming(const Player *player, PlayQueueCursor *cursor, uint16_t *track,
                            PlayerNextSource *source)
{
    if (player->cassette.active) {
        *source = PLAYER_NEXT_FROM_QUEUE;
        return !player->cassette.flip && play_queue_upcoming(&player->queue, REPEAT_OFF, cursor) &&
               cassette_contains(&player->cassette, cursor->position) &&
               play_queue_track_at(&player->queue, *cursor, track);
    }
    if (player->repeat == REPEAT_ONE && player->from_up_next) {
        *source = PLAYER_NEXT_SAME_SONG;
        *track = player->track;
        return true;
    }
    if (player->repeat != REPEAT_ONE && up_next_first(&player->up_next, track)) {
        *source = PLAYER_NEXT_FROM_UP_NEXT;
        return true;
    }
    *source = PLAYER_NEXT_FROM_QUEUE;
    return play_queue_upcoming(&player->queue, queue_repeat(player), cursor) &&
           play_queue_track_at(&player->queue, *cursor, track);
}

bool player_policy_track_after(const Player *player, PlayQueueCursor *cursor, uint16_t *track)
{
    bool wrap = !player->cassette.active && queue_repeat(player) == REPEAT_ALL;
    return player->pending.source == PLAYER_NEXT_FROM_QUEUE &&
           play_queue_step(&player->queue, *cursor, 1, wrap, cursor) &&
           cassette_contains(&player->cassette, cursor->position) &&
           play_queue_track_at(&player->queue, *cursor, track);
}

uint32_t player_policy_transition_ms(const Player *player, uint16_t next, const char *next_path)
{
    TransitionRequest request = {.fade = player->fade_transitions && player->disc.minutes == 0,
                                 .tenths = player->transition_tenths,
                                 .shuffle = player->shuffle,
                                 .from = {.spoken = player->spoken},
                                 .to = {.spoken = spoken_kind_of(next_path) != SPOKEN_NONE}};
    if (!request.fade ||
        !library_read_track(player->library, player->track, &request.from.record) ||
        !library_read_track(player->library, next, &request.to.record)) {
        return 0;
    }
    return track_transition_fade_ms(&request);
}

static void take_next(Player *player)
{
    switch (player->pending.source) {
    case PLAYER_NEXT_FROM_UP_NEXT:
        up_next_first(&player->up_next, &player->track);
        up_next_drop(&player->up_next, 1);
        player->from_up_next = true;
        return;
    case PLAYER_NEXT_SAME_SONG:
        return;
    case PLAYER_NEXT_FROM_QUEUE:
        break;
    }
    play_queue_move_to(&player->queue, player->pending.cursor);
    play_queue_current(&player->queue, &player->track);
    player->from_up_next = false;
}

void player_take_next(Player *player)
{
    take_next(player);
    player_note_spoken(player, player->track);
}

/* A song that began and ended since the last update leaves the next one waiting: start it. An
   output that stops during a song the player knew of has failed instead. */
CORE_COLD bool player_start_overdue(Player *player)
{
    if (player->handoff_save != PLAYER_HANDOFF_NEW || !player->pending.active) {
        return false;
    }
    player_take_next(player);
    (void)player_start_playable(player, 0, 1, player->repeat != REPEAT_OFF);
    player_save(player);
    return true;
}
