#include "player.h"
#include "player_private.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/library_gain.h"
#include "playback/mix_identity.h"
#include "playback/resume_state.h"
#include "playback/spoken.h"

typedef struct TrackAudio {
    char path[PLAYER_PATH_CAPACITY];
    HalAudioTrack track;
} TrackAudio;

CORE_COLD bool player_disc_continue(Player *player)
{
    if ((player->disc.flags & DISC_PLAY_INTRO) == 0 || player->state != PLAYER_PLAYING) {
        return false;
    }
    player_catch_up(player);
    player->disc.flags &= (uint8_t)~DISC_PLAY_INTRO;
    player_requeue(player);
    (void)player_save(player);
    return true;
}

typedef struct TimedTrack {
    uint32_t duration_ms;
    uint16_t track;
} TimedTrack;

static TimedTrack timed;

static void refresh_gain(Player *player);

static bool track_audio(const Player *player, uint16_t track, TrackAudio *audio)
{
    LibraryTrack record;
    char relative[PLAYER_PATH_CAPACITY];
    if (library_hidden(player->library, track) ||
        !library_read_track(player->library, track, &record) ||
        !library_read_string(player->library, record.path, relative, sizeof relative)) {
        return false;
    }
    StringBuilder builder = string_builder_make(audio->path, sizeof audio->path);
    string_builder_append_char(&builder, '/');
    string_builder_append(&builder, relative);
    audio->track = (HalAudioTrack){.path = audio->path,
                                   .start_ms = record.start_ms,
                                   .end_ms = record.end_ms,
                                   .token = 0,
                                   .replay_gain = player_policy_gain(player, track)};
    return !builder.overflowed;
}

static uint32_t new_token(Player *player)
{
    return ++player->token_counter;
}

__attribute__((noinline)) static void become_idle(Player *player)
{
    player->state = PLAYER_IDLE;
    player->loaded = false;
    player->pending.active = false;
    player->paused_position_ms = 0;
}

static bool store_up_next(Player *player, const UpNext *up_next)
{
    SessionState state = player_session_state(player, up_next);
    return player_store_session(player, &state);
}

static bool current_track(const Player *player, uint16_t *track)
{
    if (player->from_up_next) {
        *track = player->track;
        return true;
    }
    return play_queue_current(&player->queue, track);
}

static uint32_t saved_place(const Player *player, uint16_t track, uint16_t after)
{
    return player->resume.position_for != NULL
               ? player->resume.position_for(player->resume.context, track, after)
               : 0;
}

static bool find_playable_next(Player *player, uint16_t *track, TrackAudio *audio)
{
    PlayQueueCursor upcoming = player->queue.cursor;
    PlayerNextSource source = PLAYER_NEXT_FROM_QUEUE;
    bool found = !player->stop_after_track && player->ab_repeat != 2 &&
                 player_policy_upcoming(player, &upcoming, track, &source);
    player->pending.cursor = upcoming;
    player->pending.source = source;
    for (int tries = 0; found && !track_audio(player, *track, audio); tries++) {
        found =
            tries < LIBRARY_HIDDEN_CAPACITY && player_policy_track_after(player, &upcoming, track);
        player->pending.cursor = upcoming;
    }
    return found;
}

static bool prepare_next(Player *player, TrackAudio *audio)
{
    uint16_t track = 0;
    player->pending.active = find_playable_next(player, &track, audio);
    if (!player->pending.active) {
        return false;
    }
    player->pending.track = track;
    player->pending.token = new_token(player);
    player->pending.start_ms = audio->track.start_ms;
    if (!player->cassette.active && player->disc.minutes == 0 &&
        spoken_kind_of(audio->path) != SPOKEN_NONE) {
        audio->track.start_ms += saved_place(player, track, player->track);
    }
    audio->track.token = player->pending.token;
    audio->track.fade_ms = player_policy_transition_ms(player, track, audio->path);
    audio->track.pregap =
        (player->disc.flags & (DISC_PLAY_PREGAP | DISC_PLAY_INTRO)) == DISC_PLAY_PREGAP &&
        player->pending.cursor.position != player->queue.cursor.position;
    return true;
}

void player_requeue(Player *player)
{
    if (!player->loaded) {
        return;
    }
    TrackAudio audio;
    hal_audio_queue_next(prepare_next(player, &audio) ? &audio.track : NULL);
    refresh_gain(player);
}

void player_note_spoken(Player *player, uint16_t track)
{
    TrackAudio audio;
    player->spoken = player->disc.minutes == 0 && track_audio(player, track, &audio) &&
                     spoken_kind_of(audio.path) != SPOKEN_NONE;
}

static uint32_t resume_point(const Player *player, uint16_t track, uint32_t start_ms)
{
    return start_ms == 0 && player->spoken ? saved_place(player, track, LIBRARY_NONE) : start_ms;
}

typedef enum StartOutcome {
    START_PLAYING,
    START_SKIP,
    START_STOP
} StartOutcome;

static StartOutcome try_track(Player *player, uint32_t start_ms, bool from_bookmark)
{
    TrackAudio audio;
    uint16_t track = 0;
    player->rewind_pause = RESUME_REWIND_NONE;
    if (!current_track(player, &track)) {
        become_idle(player);
        return START_STOP;
    }
    if (!track_audio(player, track, &audio)) {
        become_idle(player);
        return library_hidden(player->library, track) ? START_SKIP : START_STOP;
    }
    player->spoken = player->disc.minutes == 0 && spoken_kind_of(audio.path) != SPOKEN_NONE;
    start_ms = from_bookmark ? resume_point(player, track, start_ms) : start_ms;
    player->ab_repeat = 0;
    player->previous_track = player->has_track ? player->track : LIBRARY_NONE;
    player->track = track;
    player->has_track = true;
    player->current_token = new_token(player);
    player->up_next_revision++;
    audio.track.token = player->current_token;
    player->start_ms = audio.track.start_ms;
    TrackAudio next;
    bool queued = prepare_next(player, &next);
    player->loaded =
        hal_audio_play(&audio.track, start_ms, queued ? &next.track : NULL, player->hold_pause);
    if (!player->loaded) {
        player->refusal = hal_audio_refusal();
        player->refused_track = track;
        player->refusal_count++;
        become_idle(player);
        return START_SKIP;
    }
    player->state = player->hold_pause ? PLAYER_PAUSED : PLAYER_PLAYING;
    return START_PLAYING;
}

static bool start_track(Player *player, uint32_t start_ms, bool from_bookmark)
{
    return try_track(player, start_ms, from_bookmark) == START_PLAYING;
}

static bool start_current(Player *player, uint32_t start_ms)
{
    return start_track(player, start_ms, true);
}

static void note_pause(Player *player)
{
    player->rewind_pause = player->disc.minutes == 0 ? RESUME_REWIND_TIMED : RESUME_REWIND_NONE;
    player->paused_at_ms = hal_clock_milliseconds();
}

static uint32_t rewind_due(const Player *player)
{
    ResumeRewind rewind = {.pause = player->rewind_pause,
                           .paused_ms = hal_clock_milliseconds() - player->paused_at_ms,
                           .spoken = player->spoken};
    return player->rewind_on_resume ? resume_rewind_ms(rewind) : 0;
}

static uint32_t resume_position(const Player *player)
{
    uint32_t back = player->state == PLAYER_PAUSED ? rewind_due(player) : 0;
    return resume_rewind_position(player_current_position(player), back);
}

static void resume_paused(Player *player)
{
    uint32_t position = player_current_position(player);
    uint32_t target = resume_position(player);
    player->rewind_pause = RESUME_REWIND_NONE;
    if (!player->loaded) {
        start_track(player, target, false);
        return;
    }
    if (target != position) {
        hal_audio_seek(player->start_ms + target);
    }
    hal_audio_resume();
    player->state = PLAYER_PLAYING;
}

static void restart_track(Player *player)
{
    player->rewind_pause = RESUME_REWIND_NONE;
    if (player->loaded) {
        hal_audio_seek(player->start_ms);
    } else {
        player->paused_position_ms = 0;
    }
}

__attribute__((noinline)) static bool keep_skipping(StartOutcome outcome, uint32_t started_ms)
{
    return outcome == START_SKIP &&
           !deadline_elapsed(hal_clock_milliseconds(), started_ms, PLAYER_START_BUDGET_MS);
}

bool player_start_playable(Player *player, uint32_t start_ms, int direction, bool wrap)
{
    uint32_t started_ms = hal_clock_milliseconds();
    StartOutcome outcome = try_track(player, start_ms, true);
    for (uint16_t tries = 1; tries < player->queue.count && keep_skipping(outcome, started_ms);
         tries++) {
        hal_system_keep_alive();
        PlayQueueCursor target;
        if (!play_queue_neighbor(&player->queue, direction, wrap && !player->cassette.active,
                                 &target) ||
            !cassette_contains(&player->cassette, target.position)) {
            break;
        }
        play_queue_move_to(&player->queue, target);
        outcome = try_track(player, 0, true);
    }
    if (outcome != START_PLAYING) {
        become_idle(player);
    }
    return outcome == START_PLAYING;
}

bool player_start_up_next(Player *player)
{
    uint32_t started_ms = hal_clock_milliseconds();
    uint16_t track = 0;
    StartOutcome outcome = START_SKIP;
    while (keep_skipping(outcome, started_ms) && up_next_first(&player->up_next, &track)) {
        hal_system_keep_alive();
        up_next_drop(&player->up_next, 1);
        player->from_up_next = true;
        player->track = track;
        outcome = try_track(player, 0, true);
    }
    bool started = outcome == START_PLAYING;
    if (!started) {
        player->from_up_next = false;
    }
    player->up_next_revision++;
    (void)store_up_next(player, &player->up_next);
    return started;
}

static bool move_and_start(Player *player, int direction, bool wrap);

static bool skip_holding_pause(Player *player, int direction, bool wrap)
{
    player->hold_pause = player->state == PLAYER_PAUSED;
    bool moved = move_and_start(player, direction, wrap);
    player->hold_pause = false;
    return moved;
}

static bool move_and_start(Player *player, int direction, bool wrap)
{
    if (!player->cassette.active && direction > 0 && player->up_next.count > 0 &&
        player_start_up_next(player)) {
        return true;
    }
    if (direction < 0 && player->from_up_next) {
        player->from_up_next = false;
        return player_start_playable(player, 0, direction, wrap);
    }
    PlayQueueCursor target;
    if (!play_queue_neighbor(&player->queue, direction, wrap && !player->cassette.active,
                             &target) ||
        !cassette_contains(&player->cassette, target.position)) {
        return false;
    }
    player->from_up_next = false;
    play_queue_move_to(&player->queue, target);
    return player_start_playable(player, 0, direction, wrap);
}

void player_init(Player *player, const Library *library)
{
    *player = (Player){0};
    player_storage_init(&player->storage);
    timed.track = LIBRARY_NONE;
    player->library = library;
    player->fingerprint = library_fingerprint(library);
    player->queue.library = library;
    player->wired_steps = 2 * PLAYER_DEFAULT_VOLUME;
    player->bluetooth_volume = PLAYER_DEFAULT_BLUETOOTH_VOLUME;
    player->replay_gain.prevent_clipping = true;
    player->speed = PLAYER_NORMAL_SPEED;
    player->previous_track = LIBRARY_NONE;
    player->jack = hal_audio_jack();
    hal_audio_set_volume(PLAYER_DEFAULT_VOLUME);
    hal_audio_set_bluetooth_volume(player->bluetooth_volume);
}

void player_set_resume(Player *player, PlayerResume resume)
{
    player->resume = resume;
}

void player_set_rewind(Player *player, bool on)
{
    player->rewind_on_resume = on;
}

bool player_play_list(Player *player, BrowseQuery source, uint32_t position, uint32_t seed)
{
    PlayerListStart start = {
        .source = source, .position = position, .seed = seed, .in_order = false};
    return player_play_from(player, start);
}

bool player_play_from(Player *player, PlayerListStart start)
{
    BrowseItem item;
    if (!browse_item(player->library, start.source, start.position, &item) ||
        item.kind != BROWSE_ITEM_TRACK) {
        return false;
    }
    player_queue_cancel(player);
    player->cassette = (CassetteState){0};
    player->disc = (DiscState){0};
    player->from_up_next = false;
    player_note_spoken(player, item.index);
    bool in_order = start.in_order || player->spoken;
    PlayQueuePlan plan = {.source = start.source,
                          .anchor_track = item.index,
                          .shuffle = in_order ? SHUFFLE_OFF : player->shuffle,
                          .seed = start.seed};
    if (!play_queue_build(&player->queue, player->library, plan)) {
        return false;
    }
    if (plan.shuffle == SHUFFLE_OFF && start.source.kind == BROWSE_PLAYLIST_TRACKS) {
        player->queue.cursor.position = (uint16_t)start.position;
    }
    if (!(start.exact_position ? start_track(player, start.position_ms, false)
                               : player_start_playable(player, start.position_ms, 1,
                                                       player->repeat == REPEAT_ALL))) {
        return false;
    }
    player_save(player);
    return true;
}

void player_toggle_pause(Player *player)
{
    player_queue_cancel(player);
    if (player->cassette.active && player->cassette.flip) {
        player->cassette.side = (uint8_t)(1 - player->cassette.side);
        player->cassette.flip = false;
        PlayQueueCursor cursor = {.position =
                                      player->cassette.side == 0 ? 0 : player->cassette.split};
        play_queue_move_to(&player->queue, cursor);
        player->rewind_pause = RESUME_REWIND_NONE;
        (void)(start_track(player, 0, false) || player_start_playable(player, 0, 1, false));
        (void)player_save(player);
        return;
    }
    switch (player->state) {
    case PLAYER_PLAYING:
        hal_audio_pause();
        player->state = PLAYER_PAUSED;
        note_pause(player);
        player_save(player);
        return;
    case PLAYER_PAUSED:
        resume_paused(player);
        return;
    case PLAYER_IDLE:
        if (player->has_track) {
            start_current(player, 0);
        }
        return;
    }
}

__attribute__((noinline)) static uint32_t track_duration(const Player *player)
{
    LibraryTrack record;
    if (timed.track != player->track &&
        library_read_track(player->library, player->track, &record)) {
        timed = (TimedTrack){record.duration_ms, player->track};
    }
    return timed.track == player->track ? timed.duration_ms : 0;
}

void player_jump(Player *player, int32_t delta_ms)
{
    player_queue_cancel(player);
    player_catch_up(player);
    if (!player->has_track) {
        return;
    }
    uint32_t position = resume_position(player);
    uint32_t duration = track_duration(player);
    if (delta_ms < 0) {
        uint32_t back = (uint32_t)-delta_ms;
        player_seek(player, position > back ? position - back : 0);
        return;
    }
    uint32_t target = position + (uint32_t)delta_ms;
    if (duration > 0 && target >= duration) {
        skip_holding_pause(player, 1, player->repeat != REPEAT_OFF);
        return;
    }
    player_seek(player, target);
}

CORE_SEAM void player_skip(Player *player, int direction)
{
    player_queue_cancel(player);
    player_catch_up(player);
    if (!player->has_track) {
        return;
    }
    if (player->spoken) {
        player_jump(player, direction > 0 ? SPOKEN_JUMP_FORWARD_MS : -SPOKEN_JUMP_BACK_MS);
        return;
    }
    if (player->disc.minutes == 0 && direction < 0 &&
        resume_position(player) > PLAYER_RESTART_THRESHOLD_MS) {
        restart_track(player);
        return;
    }
    bool wrap = direction > 0 ? player->repeat != REPEAT_OFF : player->repeat == REPEAT_ALL;
    if (!skip_holding_pause(player, direction, wrap) && direction < 0) {
        restart_track(player);
    }
}

CORE_COLD void player_skip_album(Player *player, int direction)
{
    player_queue_cancel(player);
    player_catch_up(player);
    if (!player->has_track || player->spoken || player->disc.minutes != 0 ||
        player->cassette.active) {
        player_skip(player, direction);
        return;
    }
    bool begun = direction < 0 && resume_position(player) > PLAYER_RESTART_THRESHOLD_MS;
    PlayQueueCursor target;
    if (!player_policy_album(player, direction, begun, &target)) {
        if (direction < 0) {
            restart_track(player);
        }
        return;
    }
    player->from_up_next = false;
    play_queue_move_to(&player->queue, target);
    player->hold_pause = player->state == PLAYER_PAUSED;
    (void)player_start_playable(player, 0, 1, false);
    player->hold_pause = false;
}

uint32_t player_token(const Player *player)
{
    return player->current_token;
}

static void seek_current(Player *player, uint32_t position_ms)
{
    player->rewind_pause = RESUME_REWIND_NONE;
    if (player->loaded) {
        hal_audio_seek(player->start_ms + position_ms);
    } else {
        player->paused_position_ms = position_ms;
    }
}

bool player_seek_on(Player *player, uint32_t token, uint32_t position_ms)
{
    player_queue_cancel(player);
    player_catch_up(player);
    if (!player->has_track || player->current_token != token) {
        return false;
    }
    seek_current(player, position_ms);
    return true;
}

void player_seek(Player *player, uint32_t position_ms)
{
    player_queue_cancel(player);
    player_catch_up(player);
    if (player->has_track) {
        seek_current(player, position_ms);
    }
}

static bool bluetooth_connected(void)
{
    return hal_bluetooth_status()->state == HAL_BLUETOOTH_CONNECTED;
}

PlayerOutput player_output(const Player *player)
{
    bool bluetooth = bluetooth_connected() &&
                     (player->prefer_bluetooth || hal_audio_jack() == HAL_AUDIO_JACK_NONE);
    return bluetooth ? PLAYER_OUTPUT_BLUETOOTH : PLAYER_OUTPUT_WIRED;
}

uint8_t player_volume_steps(const Player *player, PlayerOutput output)
{
    return output == PLAYER_OUTPUT_BLUETOOTH ? (uint8_t)(2 * player->bluetooth_volume)
                                             : player->wired_steps;
}

uint8_t player_volume(const Player *player, PlayerOutput output)
{
    return player_volume_steps(player, output) / 2;
}

void player_append_volume(StringBuilder *text, uint8_t steps)
{
    string_builder_append_unsigned(text, steps / 2);
    if ((steps & 1) != 0) {
        string_builder_append(text, ".5");
    }
}

void player_set_wired_steps(Player *player, int half_steps)
{
    int ceiling = 2 * headphone_audio_limit(hal_audio_headphones(), HAL_AUDIO_VOLUME_MAX);
    int steps = half_steps < 2 ? 0 : half_steps > ceiling ? ceiling : half_steps;
    player->wired_steps = (uint8_t)steps;
    hal_audio_set_wired_level((uint8_t)(steps / 2), (steps & 1) != 0);
}

void player_set_volume(Player *player, PlayerOutput output, uint8_t level)
{
    level = level < HAL_AUDIO_VOLUME_MAX ? level : HAL_AUDIO_VOLUME_MAX;
    if (output == PLAYER_OUTPUT_BLUETOOTH) {
        player->bluetooth_volume = level;
        hal_audio_set_bluetooth_volume(level);
        return;
    }
    player_set_wired_steps(player, 2 * level);
}

void player_change_volume(Player *player, int delta)
{
    player_step_volume(player, delta, false);
}

void player_step_volume(Player *player, int delta, bool fine)
{
    if (player_output(player) == PLAYER_OUTPUT_BLUETOOTH) {
        int level = player->bluetooth_volume + delta;
        level = level < 0 ? 0 : level > HAL_AUDIO_VOLUME_MAX ? HAL_AUDIO_VOLUME_MAX : level;
        player_set_volume(player, PLAYER_OUTPUT_BLUETOOTH, (uint8_t)level);
        return;
    }
    int steps =
        fine ? player->wired_steps + delta : 2 * ((player->wired_steps + (delta < 0)) / 2 + delta);
    player_set_wired_steps(player, steps == 1 && delta > 0 ? 2 : steps);
}

void player_set_shuffle(Player *player, ShuffleMode shuffle, uint32_t seed)
{
    player_queue_cancel(player);
    player->shuffle = shuffle;
    if (!player->has_track || player->disc.minutes != 0) {
        return;
    }
    if (player->queue.stored_order != NULL) {
        player->queue.plan.shuffle = shuffle;
        refresh_gain(player);
        player_save(player);
        return;
    }
    PlayQueuePlan plan = player->queue.plan;
    if (!play_queue_current(&player->queue, &plan.anchor_track)) {
        plan.anchor_track = player->track;
    }
    plan.shuffle = player->spoken ? SHUFFLE_OFF : shuffle;
    plan.seed = seed;
    if (play_queue_build(&player->queue, player->library, plan) && player->loaded) {
        player_requeue(player);
    }
    player_save(player);
}

void player_set_repeat(Player *player, RepeatMode repeat)
{
    player_queue_cancel(player);
    player->repeat = repeat;
    if (player->loaded) {
        player_requeue(player);
    }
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

static void take_next_and_note(Player *player)
{
    take_next(player);
    player_note_spoken(player, player->track);
}

static void advance_to_next(Player *player)
{
    player->up_next_revision++;
    player->ab_repeat = 0;
    player->previous_track = player->track;
    take_next_and_note(player);
    player->current_token = player->pending.token;
    player->start_ms = player->pending.start_ms;
    player->pending.active = false;
    player_requeue(player);
    player->handoff_save = 2;
}

static bool advance_disc(Player *player)
{
    PlayQueueCursor next;
    RepeatMode repeat = (player->disc.flags & DISC_PLAY_INTRO) != 0 ? REPEAT_OFF : player->repeat;
    if (!play_queue_upcoming(&player->queue, repeat, &next)) {
        return false;
    }
    play_queue_move_to(&player->queue, next);
    (void)start_track(player, 0, false);
    (void)player_save(player);
    return true;
}

CORE_COLD __attribute__((noinline)) static void finish_track(Player *player, bool failed)
{
    player->ab_repeat = 0;
    if (failed && !player->stop_after_track &&
        skip_holding_pause(player, 1, player->repeat != REPEAT_OFF)) {
        return;
    }
    if (!failed && player->disc.minutes != 0 && !player->stop_after_track && advance_disc(player)) {
        return;
    }
    if (player->cassette.active && !player->stop_after_track) {
        player->paused_position_ms = player_current_position(player);
        player->cassette.flip = true;
        player->state = PLAYER_PAUSED;
        player->loaded = false;
        player->pending.active = false;
        player->rewind_pause = RESUME_REWIND_NONE;
    } else {
        become_idle(player);
        if (player->disc.minutes != 0) {
            player->disc.flags &= (uint8_t)~DISC_PLAY_INTRO;
            hal_audio_release();
        }
    }
    player_save(player);
}

bool player_queue_is_current(const Player *player)
{
    if (!player->loaded) {
        return true;
    }
    HalAudioStatus status = hal_audio_status();
    return status.token == player->current_token && status.state != HAL_AUDIO_STOPPED;
}

static PlayerQueueEditResult store_candidate(Player *player, const UpNext *candidate)
{
    if (!player_queue_is_current(player)) {
        return PLAYER_QUEUE_EDIT_STALE;
    }
    if (!store_up_next(player, candidate)) {
        return PLAYER_QUEUE_EDIT_SAVE_FAILED;
    }
    player->up_next = *candidate;
    player->up_next_revision++;
    if (player->loaded) {
        player_requeue(player);
    }
    return PLAYER_QUEUE_EDITED;
}

PlayerQueueEditResult player_commit_up_next(Player *player, const UpNext *candidate)
{
    bool resume = player->loaded && player->state == PLAYER_PLAYING;
    if (resume) {
        hal_audio_pause();
    }
    PlayerQueueEditResult result = store_candidate(player, candidate);
    if (resume) {
        hal_audio_resume();
    }
    return result;
}

static PlayerUpNextResult enqueue(Player *player, uint16_t track, bool next)
{
    if (player_queue_busy(player) || player->disc.minutes != 0) {
        return player->disc.minutes != 0 ? PLAYER_UP_NEXT_DISC : PLAYER_UP_NEXT_CHANGED;
    }
    if (!player->has_track) {
        player->queue = (PlayQueue){.library = player->library};
        player->from_up_next = true;
        player->track = track;
        return start_current(player, 0) ? PLAYER_UP_NEXT_STARTED : PLAYER_UP_NEXT_FAILED;
    }
    if (player->queue.stored_order != NULL) {
        return player_queue_insert(player, track, next);
    }
    if (!player_queue_is_current(player)) {
        return PLAYER_UP_NEXT_CHANGED;
    }
    UpNext candidate = player->up_next;
    bool added = next ? up_next_play_next(&candidate, track) : up_next_add(&candidate, track);
    if (!added) {
        return PLAYER_UP_NEXT_FULL;
    }
    PlayerQueueEditResult result = player_commit_up_next(player, &candidate);
    if (result == PLAYER_QUEUE_EDIT_STALE) {
        return PLAYER_UP_NEXT_CHANGED;
    }
    return result == PLAYER_QUEUE_EDITED ? PLAYER_UP_NEXT_ADDED : PLAYER_UP_NEXT_SAVE_FAILED;
}

PlayerUpNextResult player_play_next(Player *player, uint16_t track)
{
    return enqueue(player, track, true);
}

PlayerUpNextResult player_add_to_up_next(Player *player, uint16_t track)
{
    return enqueue(player, track, false);
}

void player_release_output(Player *player)
{
    player_queue_cancel(player);
    if (!player->loaded) {
        return;
    }
    player->paused_position_ms = player_current_position(player);
    player->ab_repeat = 0;
    player_save(player);
    player->loaded = false;
    player->pending.active = false;
    if (player->state == PLAYER_PLAYING) {
        player->state = PLAYER_PAUSED;
        note_pause(player);
    }
}

static void save_periodically(Player *player, uint32_t now_ms)
{
    uint8_t handoff = player->handoff_save;
    player->handoff_save = handoff > 0 ? handoff - 1 : 0;
    if (handoff == 1 || (handoff == 0 && player->state == PLAYER_PLAYING &&
                         deadline_elapsed(now_ms, player->last_save_ms, PLAYER_SAVE_INTERVAL_MS))) {
        player_save(player);
        player->last_save_ms = now_ms;
    }
}

static void follow_jack(Player *player)
{
    HalAudioJack jack = hal_audio_jack();
    bool unplugged = player->jack != HAL_AUDIO_JACK_NONE && jack == HAL_AUDIO_JACK_NONE;
    player->jack = jack;
    if (unplugged && player->state == PLAYER_PLAYING &&
        !(player->prefer_bluetooth && bluetooth_connected())) {
        player_toggle_pause(player);
    }
}

void player_hold_standby(Player *player, bool held)
{
    player->standby_held = held;
}

bool player_in_standby(const Player *player)
{
    return player->state == PLAYER_PAUSED && player->has_track && !player->loaded;
}

static void release_long_pause(Player *player, uint32_t now_ms)
{
    if (player->state != PLAYER_PAUSED || player->standby_held || player->ab_repeat > 1) {
        player->pause_timing = false;
    } else if (!player->pause_timing) {
        player->pause_timing = true;
        player->paused_since_ms = now_ms;
    } else if (deadline_elapsed(now_ms, player->paused_since_ms, PLAYER_PAUSE_RELEASE_MS)) {
        player_release_output(player);
        hal_audio_release();
        player->pause_timing = false;
    }
}

void player_catch_up(Player *player)
{
    if (player->loaded && player->pending.active && !player_queue_busy(player) &&
        hal_audio_status().token == player->pending.token) {
        advance_to_next(player);
    }
}

void player_update(Player *player, uint32_t now_ms)
{
    follow_jack(player);
    if (player_queue_busy(player)) {
        player_queue_step(player);
        return;
    }
    if (!player->loaded) {
        return;
    }
    player_catch_up(player);
    HalAudioStatus status = hal_audio_status();
    if (status.state == HAL_AUDIO_STOPPED && status.token == player->current_token) {
        finish_track(player, status.failed);
    } else if (player->state == PLAYER_PLAYING && (player->disc.flags & DISC_PLAY_INTRO) != 0 &&
               player->ab_repeat != 2 &&
               player_position_in_track(player, &status) >= DISC_INTRO_MS) {
        finish_track(player, false);
    }
    save_periodically(player, now_ms);
    release_long_pause(player, now_ms);
}

SessionState player_session_state(const Player *player, const UpNext *up_next)
{
    SessionState state = {.resume = {.library_fingerprint = player->fingerprint,
                                     .plan = player->queue.plan,
                                     .repeat = player->repeat,
                                     .volume = player->wired_steps / 2,
                                     .cursor = player->queue.cursor,
                                     .track = player->track,
                                     .position_ms = player->paused_position_ms,
                                     .from_up_next = player->from_up_next},
                          .up_next = *up_next,
                          .cassette = player->cassette,
                          .disc = player->disc};
    if (player->loaded) {
        HalAudioStatus status = hal_audio_status();
        state.resume.position_ms = player_position_in_track(player, &status);
        if (state.disc.minutes != 0 && player->pending.active &&
            status.token == player->pending.token) {
            state.resume.cursor = player->pending.cursor;
            state.resume.track = player->pending.track;
        }
    }
    if (player->queue.stored_order != NULL) {
        state.queue_kind = SESSION_QUEUE_STORED;
        state.order_generation = player->queue.stored_generation;
    } else if (player->queue.count == 0) {
        state.queue_kind = SESSION_QUEUE_EMPTY;
        state.resume.plan.source.group = LIBRARY_ARTISTS;
        state.resume.from_up_next = true;
    }
    return state;
}

bool player_store_session(Player *player, const SessionState *state)
{
    return player_storage_save(&player->storage, library_count(player->library, LIBRARY_TRACKS),
                               state) == STORE_DONE;
}

bool player_save(Player *player)
{
    player_queue_cancel(player);
    if (!player->has_track) {
        return false;
    }
    SessionState state = player_session_state(player, &player->up_next);
    return player_store_session(player, &state);
}

static PlayQueuePlace status_place(const Player *player)
{
    bool queued = player->from_up_next && !player->cassette.active;
    return player->has_track && !queued ? play_queue_place(&player->queue) : (PlayQueuePlace){0, 0};
}

static PlayerStatus status_at(const Player *player, uint32_t position_ms)
{
    uint8_t steps = player_volume_steps(player, player_output(player));
    PlayerStatus status = {
        .state = player->state,
        .has_track = player->has_track,
        .track = player->track,
        .position_ms = position_ms,
        .duration_ms = player->has_track ? track_duration(player) : 0,
        .volume = steps / 2,
        .volume_steps = steps,
        .wired_volume = player->wired_steps / 2,
        .bluetooth_volume = player->bluetooth_volume,
        .shuffle = player->disc.minutes == 0 ? player->shuffle : player->queue.plan.shuffle,
        .repeat = player->repeat,
        .place = status_place(player),
        .ab_repeat = player->ab_repeat,
        .spoken = player->has_track && player->spoken,
        .speed = player->speed,
    };
    if (player->loaded) {
        HalAudioStatus audio = hal_audio_status();
        if (audio.token == player->current_token) {
            status.format = audio.format;
        }
    }
    return status;
}

PlayerStatus player_status(const Player *player)
{
    return status_at(player, resume_position(player));
}

__attribute__((noinline)) PlayerStatus player_playback_status(const Player *player)
{
    return status_at(player, player_current_position(player));
}

void player_refusal_text(HalAudioRefusal refusal, char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    switch (refusal.problem) {
    case HAL_AUDIO_PROBLEM_RATE: {
        char rate[16];
        format_sample_rate(refusal.sample_rate, rate, sizeof rate);
        i18n_format_text(&builder, STR_RATE_UNSUPPORTED, rate);
        return;
    }
    case HAL_AUDIO_PROBLEM_FORMAT:
        string_builder_append(&builder, i18n_text(STR_TYPE_UNSUPPORTED));
        return;
    case HAL_AUDIO_PROBLEM_WMA:
        string_builder_append(&builder, i18n_text(STR_WMA_UNSUPPORTED));
        return;
    case HAL_AUDIO_PROBLEM_APE:
        string_builder_append(&builder, i18n_text(STR_APE_UNSUPPORTED));
        return;
    case HAL_AUDIO_PROBLEM_AAC_ONLY:
        string_builder_append(&builder, i18n_text(STR_M4A_UNSUPPORTED));
        return;
    case HAL_AUDIO_PROBLEM_UNREADABLE:
    case HAL_AUDIO_PROBLEM_NONE:
        break;
    }
    string_builder_append(&builder, i18n_text(STR_TRACK_UNREADABLE));
}

void player_set_replay_gain(Player *player, ReplayGainChoice choice)
{
    player->replay_gain = choice;
    refresh_gain(player);
}

static void refresh_gain(Player *player)
{
    if (!player->loaded) {
        return;
    }
    hal_audio_set_replay_gain(player->current_token, player_policy_gain(player, player->track));
    if (player->pending.active) {
        hal_audio_set_replay_gain(player->pending.token,
                                  player_policy_gain(player, player->pending.track));
    }
}

void player_set_speed(Player *player, uint16_t speed)
{
    player->speed = speed;
    hal_audio_set_speed(speed);
}

void player_set_transitions(Player *player, bool fade, uint8_t tenths)
{
    if (player->fade_transitions == fade && player->transition_tenths == tenths) {
        return;
    }
    player->fade_transitions = fade;
    player->transition_tenths = tenths;
    player_requeue(player);
}

void player_set_stop_after_track(Player *player, bool stop)
{
    if (stop && player->ab_repeat != 0) {
        hal_audio_repeat_mark(true);
        player->ab_repeat = 0;
    }
    if (player->stop_after_track != stop) {
        player->stop_after_track = stop;
        player_requeue(player);
    }
}

PlayerMark player_repeat_mark(Player *player)
{
    uint8_t before = player->ab_repeat;
    player->ab_repeat = player->loaded ? hal_audio_repeat_mark(false) : 0;
    if (before == 1 && player->ab_repeat == 1) {
        return PLAYER_MARK_REFUSED;
    }
    if (before == 0 && player->ab_repeat == 0) {
        return PLAYER_MARK_NO_TRACK;
    }
    player_requeue(player);
    static const uint8_t MARKS[] = {PLAYER_MARK_CLEARED, PLAYER_MARK_A, PLAYER_MARK_B};
    return (PlayerMark)MARKS[player->ab_repeat % 3u];
}
