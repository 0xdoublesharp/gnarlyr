#include "player_private.h"

#include <stddef.h>
#include <string.h>

#include "hal/clock.h"
#include "library/spoken_path.h"
#include "playback/mix_identity.h"

bool player_use_order(Player *player, const TrackOrder *order, uint16_t position)
{
    CassetteState cassette = {0};
    return player_use_tape(player, order, position, &cassette);
}

static bool use_media(Player *player, const TrackOrder *order, uint16_t position,
                      const CassetteState *cassette, const DiscState *disc)
{
    uint16_t track;
    MixIdentity identity;
    PlayQueue queue;
    PlayQueuePlan plan = {.source = browse_root_query(BROWSE_ALL_SONGS),
                          .shuffle = player->shuffle};
    if (disc->minutes != 0) {
        plan.shuffle = (disc->flags & DISC_PLAY_SHUFFLE) != 0 ? SHUFFLE_SONGS : SHUFFLE_OFF;
        plan.seed = hal_clock_milliseconds();
    }
    if (order == NULL || position >= order->count ||
        !play_queue_use_order(&queue, player->library, order, plan)) {
        return false;
    }
    if (disc->minutes != 0 && plan.shuffle != SHUFFLE_OFF) {
        play_queue_permute_order(&queue);
    }
    PlayQueueCursor cursor = {.position = position};
    play_queue_move_to(&queue, cursor);
    uint32_t ends[DISC_TRACK_CAPACITY];
    if (!play_queue_current(&queue, &track) ||
        mix_identity_read(player->library, track, &identity) != STORE_READY ||
        !player_disc_timing(disc, &queue, ends)) {
        return false;
    }
    plan.anchor_track = track;
    queue.plan.anchor_track = track;
    SessionState state = player_session_state(player, &player->up_next);
    state.cassette = *cassette;
    state.disc = *disc;
    state.queue_kind = SESSION_QUEUE_STORED;
    state.order_generation = order->generation;
    state.resume.plan = plan;
    state.resume.cursor = cursor;
    state.resume.track = track;
    state.resume.position_ms = 0;
    state.resume.from_up_next = false;
    up_next_clear(&state.up_next);
    if (!player_store_session(player, &state)) {
        return false;
    }
    player_queue_cancel(player);
    hal_audio_release();
    player->cassette = *cassette;
    player->disc = *disc;
    if (disc->minutes != 0) {
        memcpy(player->disc_ends, ends, (size_t)disc->count * sizeof ends[0]);
    }
    player->storage.order = *order;
    queue.stored_order = &player->storage.order;
    player->queue = queue;
    up_next_clear(&player->up_next);
    player->from_up_next = false;
    player->failures = 0;
    player->has_track = true;
    player->loaded = false;
    player->pending.active = false;
    player->pause_timing = false;
    player->track = track;
    player->start_ms = identity.start_ms;
    player->paused_position_ms = 0;
    player->rewind_pause = RESUME_REWIND_NONE;
    player->spoken = disc->minutes == 0 && spoken_kind_of(identity.path) != SPOKEN_NONE;
    player->newly_adopted = true;
    player->state = PLAYER_PAUSED;
    player->up_next_revision++;
    return true;
}

bool player_use_tape(Player *player, const TrackOrder *order, uint16_t position,
                     const CassetteState *cassette)
{
    return use_media(player, order, position, cassette, &(DiscState){0});
}

bool player_use_disc(Player *player, const TrackOrder *order, const MixEntry *entry, uint16_t slot,
                     bool shuffle, bool intro)
{
    if (entry == NULL || !entry->active || entry->count > DISC_TRACK_CAPACITY || slot >= 32 ||
        (entry->side_minutes != 74 && entry->side_minutes != 80)) {
        return false;
    }
    uint8_t flags = (uint8_t)((shuffle ? DISC_PLAY_SHUFFLE : 0) | (intro ? DISC_PLAY_INTRO : 0) |
                              ((entry->flags & MIX_DISC_PREGAP) != 0 ? DISC_PLAY_PREGAP : 0));
    DiscState disc = {.generation = entry->generation,
                      .slot = (uint8_t)slot,
                      .count = (uint8_t)entry->count,
                      .minutes = entry->side_minutes,
                      .flags = flags};
    memcpy(disc.title, entry->name, sizeof disc.title);
    return use_media(player, order, 0, &(CassetteState){0}, &disc);
}
