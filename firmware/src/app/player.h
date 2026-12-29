#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/replay_gain.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "library/library.h"
#include "library/library_browse.h"
#include "playback/mix_catalog.h"
#include "playback/play_queue.h"
#include "playback/resume_rewind.h"
#include "playback/up_next.h"
#include "player_storage.h"
#include "queue_edits.h"

enum {
    PLAYER_DEFAULT_VOLUME = 13,
    PLAYER_DEFAULT_BLUETOOTH_VOLUME = 24,
    PLAYER_NORMAL_SPEED = 100,
    PLAYER_RESTART_THRESHOLD_MS = 3000,
    PLAYER_START_BUDGET_MS = 3000,
    PLAYER_SAVE_INTERVAL_MS = 15000,
    PLAYER_PAUSE_RELEASE_MS = 30000,
    PLAYER_PATH_CAPACITY = 260
};

typedef enum PlayerMark {
    PLAYER_MARK_NO_TRACK,
    PLAYER_MARK_A,
    PLAYER_MARK_B,
    PLAYER_MARK_REFUSED,
    PLAYER_MARK_CLEARED
} PlayerMark;

typedef enum PlayerState {
    PLAYER_IDLE,
    PLAYER_PLAYING,
    PLAYER_PAUSED
} PlayerState;

typedef enum PlayerUpNextResult {
    PLAYER_UP_NEXT_ADDED,
    PLAYER_UP_NEXT_STARTED,
    PLAYER_UP_NEXT_FULL,
    PLAYER_UP_NEXT_SAVE_FAILED,
    PLAYER_UP_NEXT_CHANGED,
    PLAYER_UP_NEXT_TAPE,
    PLAYER_UP_NEXT_DISC,
    PLAYER_UP_NEXT_FAILED,
    PLAYER_UP_NEXT_WORKING
} PlayerUpNextResult;

typedef enum PlayerQueueEditResult {
    PLAYER_QUEUE_EDITED,
    PLAYER_QUEUE_EDIT_INVALID,
    PLAYER_QUEUE_EDIT_STALE,
    PLAYER_QUEUE_EDIT_TAPE,
    PLAYER_QUEUE_EDIT_DISC,
    PLAYER_QUEUE_EDIT_SAVE_FAILED,
    PLAYER_QUEUE_EDIT_WORKING,
    PLAYER_QUEUE_EDIT_CANCELLED
} PlayerQueueEditResult;

typedef enum PlayerNextSource {
    PLAYER_NEXT_FROM_QUEUE,
    PLAYER_NEXT_FROM_UP_NEXT,
    PLAYER_NEXT_SAME_SONG
} PlayerNextSource;

typedef enum PlayerOutput {
    PLAYER_OUTPUT_WIRED,
    PLAYER_OUTPUT_BLUETOOTH
} PlayerOutput;

typedef struct PlayerStatus {
    PlayerState state;
    bool has_track;
    uint16_t track;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint8_t volume;
    uint8_t volume_steps;
    uint8_t wired_volume;
    uint8_t bluetooth_volume;
    ShuffleMode shuffle;
    RepeatMode repeat;
    PlayQueuePlace place;
    HalAudioFormat format;
    uint8_t ab_repeat;
    bool spoken;
    uint16_t speed;
} PlayerStatus;

typedef struct PlayerResume {
    uint32_t (*position_for)(void *context, uint16_t track, uint16_t after);
    void *context;
} PlayerResume;

typedef struct PlayerListStart {
    BrowseQuery source;
    uint32_t position;
    uint32_t seed;
    bool in_order;
    bool exact_position;
    uint32_t position_ms;
} PlayerListStart;

typedef struct PlayerQueueJob {
    PlayQueueStream stream;
    TrackOrder pending;
    TrackOrderJob writer;
    SessionState session;
    TrackOrderEdit edit;
    PlayerQueueEditResult result;
    uint32_t serial;
    uint16_t row;
    uint16_t current;
    uint16_t count;
    uint8_t stage;
    UpNextEdit action;
    bool snapshot;
    bool insert;
    bool next;
    bool resume;
} PlayerQueueJob;

typedef struct PendingTrack {
    bool active;
    uint16_t track;
    uint32_t token;
    uint32_t start_ms;
    PlayQueueCursor cursor;
    PlayerNextSource source;
} PendingTrack;

typedef struct Player {
    const Library *library;
    uint32_t fingerprint;
    PlayQueue queue;
    PlayerStorage storage;
    CassetteState cassette;
    DiscState disc;
    uint32_t disc_ends[DISC_TRACK_CAPACITY];
    PlayerQueueJob editing;
    UpNext up_next;
    uint32_t up_next_revision;
    bool from_up_next;
    RepeatMode repeat;
    ShuffleMode shuffle;
    uint8_t wired_steps;
    uint8_t bluetooth_volume;
    ReplayGainChoice replay_gain;
    uint16_t speed;
    bool fade_transitions;
    bool stop_after_track;
    uint8_t transition_tenths;
    PlayerState state;
    bool has_track;
    bool loaded;
    uint16_t track;
    uint16_t previous_track;
    uint32_t paused_position_ms;
    uint32_t start_ms;
    uint32_t token_counter;
    uint32_t current_token;
    PendingTrack pending;
    uint32_t last_save_ms;
    uint8_t handoff_save;
    bool pause_timing;
    bool standby_held;
    uint32_t paused_since_ms;
    bool rewind_on_resume;
    ResumeRewindPause rewind_pause;
    uint32_t paused_at_ms;
    HalAudioJack jack;
    uint32_t refusal_count;
    HalAudioRefusal refusal;
    uint16_t refused_track;
    bool hold_pause;
    bool newly_adopted;
    bool resumed_from_pause;
    uint8_t ab_repeat;
    bool spoken;
    bool prefer_bluetooth;
    uint32_t failures;
    PlayerResume resume;
} Player;

void player_init(Player *player, const Library *library);
bool player_play_list(Player *player, BrowseQuery source, uint32_t position, uint32_t seed);
bool player_play_from(Player *player, PlayerListStart start);
bool player_use_order(Player *player, const TrackOrder *order, uint16_t position);
bool player_use_tape(Player *player, const TrackOrder *order, uint16_t position,
                     const CassetteState *cassette);
bool player_use_disc(Player *player, const TrackOrder *order, const MixEntry *entry, uint16_t slot,
                     bool shuffle, bool intro);
DiscPlayback player_disc_status(const Player *player);
void player_disc_cycle_time(Player *player);
bool player_disc_continue(Player *player);
void player_set_resume(Player *player, PlayerResume resume);
void player_set_rewind(Player *player, bool on);
void player_jump(Player *player, int32_t delta_ms);
void player_toggle_pause(Player *player);
void player_skip(Player *player, int direction);
void player_skip_album(Player *player, int direction);
void player_seek(Player *player, uint32_t position_ms);
bool player_seek_on(Player *player, uint32_t token, uint32_t position_ms);
uint32_t player_token(const Player *player);
PlayerOutput player_output(const Player *player);
uint8_t player_volume_steps(const Player *player, PlayerOutput output);
uint8_t player_volume(const Player *player, PlayerOutput output);
void player_append_volume(StringBuilder *text, uint8_t steps);
void player_set_wired_steps(Player *player, int half_steps);
void player_set_volume(Player *player, PlayerOutput output, uint8_t level);
void player_change_volume(Player *player, int delta);
void player_step_volume(Player *player, int delta, bool fine);
void player_set_shuffle(Player *player, ShuffleMode shuffle, uint32_t seed);
void player_set_repeat(Player *player, RepeatMode repeat);
PlayerUpNextResult player_play_next(Player *player, uint16_t track);
PlayerUpNextResult player_add_to_up_next(Player *player, uint16_t track);
PlayerQueueEditResult player_edit_up_next(Player *player, uint32_t revision, uint16_t index,
                                          UpNextEdit edit);
bool player_jump_to_up_next(Player *player, uint16_t index);
bool player_jump_to_queue(Player *player, PlayQueueCursor cursor);
PlayerQueueEditResult player_edit_queue(Player *player, uint32_t revision, uint16_t row,
                                        UpNextEdit edit);
PlayerQueueEditResult player_snapshot_queue(Player *player);
bool player_queue_busy(const Player *player);
void player_queue_cancel(Player *player);
void player_update(Player *player, uint32_t now_ms);
void player_catch_up(Player *player);
void player_refusal_text(HalAudioRefusal refusal, char *text, size_t capacity);
bool player_save(Player *player);
void player_release_output(Player *player);
void player_hold_standby(Player *player, bool held);
bool player_in_standby(const Player *player);
bool player_restore(Player *player, bool cold_start);
PlayerStatus player_status(const Player *player);
PlayerStatus player_playback_status(const Player *player);

void player_set_replay_gain(Player *player, ReplayGainChoice choice);
void player_set_speed(Player *player, uint16_t speed);
void player_set_transitions(Player *player, bool fade, uint8_t tenths);

void player_set_stop_after_track(Player *player, bool stop);

PlayerMark player_repeat_mark(Player *player);
