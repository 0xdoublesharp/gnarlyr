#include "listening_store.h"

#include <stddef.h>

#include "core/seam.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"

#include "listening_snapshot.h"

enum {
    RETRY_MS = 1000,
    FINISH_TOLERANCE_MS = 2000,
    SECOND_MS = 1000
};

static bool read_file(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    bool read = path_file_read(context, offset, bytes, length);
    hal_system_keep_alive();
    return read;
}

static bool write_file(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    bool written = path_file_write(context, offset, bytes, length);
    hal_system_keep_alive();
    return written;
}

StoreFile listening_store_file(PathFile *file, const char *path, uint32_t bytes)
{
    *file = (PathFile){path, bytes};
    return (StoreFile){.source = {read_file, file}, .write = write_file, .size = bytes};
}

void listening_store_attach(ListeningStore *store, const Library *library, StoreFile file)
{
    *store = (ListeningStore){.library = library};
    StoreLoad load = listening_log_open(&store->log, (ListeningLogConfig){file, true});
    store->failed = store_blocking(load);
}

void listening_store_detach(ListeningStore *store)
{
    store->waiting = false;
    store->deferred = false;
    store->failed = false;
    store->following = false;
}

static bool note_boot(ListeningStore *store)
{
    ListeningBoot *boot = &store->boot;
    uint32_t boots = store->log.root.counters.boots;
    if (boot->pending && (!boot->uncertain || boots != boot->expected)) {
        boot->expected = boots + 1;
        StoreResult result = listening_log_note(&store->log, LISTENING_BOOT);
        boot->uncertain = result == STORE_UNCERTAIN;
        boot->pending = result != STORE_DONE && result != STORE_IDLE;
    } else {
        boot->pending = false;
    }
    return !boot->pending;
}

CORE_COLD void listening_store_load(ListeningStore *store, const Library *library)
{
    *store = (ListeningStore){.library = library, .boot = store->boot};
    StoreFile file =
        listening_store_file(&store->file, LISTENING_LOG_PATH, LISTENING_LOG_FILE_BYTES);
    StoreLoad load = listening_log_open(&store->log, (ListeningLogConfig){file, true});
    store->failed = store_blocking(load) || !note_boot(store);
}

static bool reload_pending(ListeningStore *store)
{
    ListeningTotals session = store->log.session;
    ListeningLogConfig config = {store->log.file, store->log.enabled};
    StoreLoad load = listening_log_open(&store->log, config);
    store->log.session = session;
    if (store_blocking(load)) {
        return false;
    }
    if (store->log.root.next == store->pending_sequence + 1) {
        listening_totals_add(&store->log.session, &store->pending);
        store->waiting = false;
    }
    return store->log.root.next == store->pending_sequence || !store->waiting;
}

static bool snapshot_name(const Library *library, uint32_t offset, char *name)
{
    if (!library_read_string(library, offset, name, LISTENING_TEXT_BYTES)) {
        return false;
    }
    for (size_t i = 1; i < LISTENING_TEXT_BYTES; i++) {
        if (name[i - 1] == '\0') {
            name[i] = '\0';
        }
    }
    return true;
}

static bool capture_names(const ListeningStore *store, ListeningSnapshot *names, uint16_t *number)
{
    const Library *library = store->library;
    const ListeningTrack *track = &store->pending.track;
    LibraryTrack record;
    LibraryAlbum album;
    LibraryGroup artist;
    uint32_t key;
    if (!library_read_track(library, track->index, &record) ||
        !listening_key(library, &record, &key) || key != track->key ||
        !library_read_album(library, record.album, &album) ||
        !library_read_group(library, LIBRARY_ARTISTS, record.artist, &artist) ||
        !snapshot_name(library, record.title, names->title) ||
        !snapshot_name(library, artist.name, names->artist) ||
        !snapshot_name(library, album.title, names->album)) {
        return false;
    }
    *number = record.number;
    return true;
}

CORE_COLD static void save_snapshot(const ListeningStore *store)
{
    ListeningSnapshot names = {0};
    StoreHeader header = {.generation = store->pending_sequence,
                          .bytes = SNAPSHOT_BYTES,
                          .binding = snapshot_binding(&store->pending.track)};
    if (!capture_names(store, &names, &header.count)) {
        return;
    }
    store_encode(&SNAPSHOT_KIND, &header, (uint8_t *)&names);
    uint32_t slot = store->pending_sequence % LISTENING_LOG_CAPACITY;
    (void)hal_file_write_at(LISTENING_NAMES_PATH, slot * STORE_BLOCK_BYTES, &names, sizeof names);
}

CORE_COLD static void save_pending(ListeningStore *store, uint32_t now_ms)
{
    if (!store->waiting || (int32_t)(now_ms - store->retry_ms) < 0) {
        return;
    }
    store->retry_ms = now_ms + RETRY_MS;
    if ((!store->log.needs_reload || reload_pending(store)) && store->waiting && note_boot(store)) {
        StoreResult result = listening_log_append(&store->log, &store->pending);
        store->waiting = result != STORE_DONE && result != STORE_IDLE;
    }
    if (!store->waiting && store->file.path != NULL &&
        store->log.root.next == store->pending_sequence + 1) {
        save_snapshot(store);
    }
    store->failed = store->waiting;
}

static void finish(ListeningStore *store, ListeningEnd end, uint32_t now_ms)
{
    if (store->following) {
        store->following = false;
        store->active.end = end;
        store->deferred = store->active.listened_ms != 0;
    }
    if (!store->deferred || store->waiting) {
        return;
    }
    store->deferred = false;
    store->pending = store->active;
    store->pending_sequence = store->log.root.next;
    store->waiting = true;
    store->retry_ms = now_ms;
    save_pending(store, now_ms);
}

static bool lossless(HalAudioCodec codec)
{
    const uint32_t kinds = 1u << HAL_AUDIO_CODEC_FLAC | 1u << HAL_AUDIO_CODEC_WAV |
                           1u << HAL_AUDIO_CODEC_ALAC | 1u << HAL_AUDIO_CODEC_AIFF |
                           1u << HAL_AUDIO_CODEC_APE | 1u << HAL_AUDIO_CODEC_DSD;
    return (kinds >> codec & 1u) != 0;
}

static void begin(ListeningStore *store, ListeningObservation observation, uint32_t now_ms)
{
    const PlayerStatus *status = &observation.status;
    HalWallTime wall = hal_clock_wall();
    ListeningTrack track;
    if (!status->has_track || status->state == PLAYER_IDLE || store->library == NULL ||
        listening_track_read(store->library, status->track, &track) != STORE_READY) {
        return;
    }
    store->active = (ListeningPlay){
        .track = track,
        .length_ms = status->duration_ms,
        .start_ms = status->position_ms,
        .end_ms = status->position_ms,
        .uptime_s = now_ms / SECOND_MS,
        .clock_s = wall.source != HAL_WALL_UNKNOWN ? wall.utc_s : 0,
        .offset_minutes = wall.source != HAL_WALL_UNKNOWN ? wall.offset_minutes : 0,
        .output = observation.output,
        .format = listening_format_class(lossless(status->format.codec), status->format.sample_rate,
                                         status->format.bits_per_sample),
    };
    store->following = true;
}

static void backfill_clock(ListeningPlay *play, uint32_t now_ms)
{
    if (play->clock_s != 0) {
        return;
    }
    HalWallTime wall = hal_clock_wall();
    if (wall.source != HAL_WALL_UNKNOWN && wall.utc_s != 0) {
        uint32_t elapsed = (now_ms - play->uptime_s * SECOND_MS) / SECOND_MS;
        play->clock_s = wall.utc_s > elapsed ? wall.utc_s - elapsed : 1;
        play->offset_minutes = wall.offset_minutes;
    }
}

static bool same_play(ListeningObservation first, ListeningObservation second)
{
    return first.status.has_track && second.status.has_track &&
           second.status.state != PLAYER_IDLE && first.token == second.token &&
           first.status.track == second.status.track;
}

static uint32_t playing_speed(const ListeningStore *store)
{
    uint16_t speed = store->previous.status.speed;
    return speed != 0 ? speed : PLAYER_NORMAL_SPEED;
}

static uint32_t elapsed_audio(const ListeningStore *store, ListeningObservation observation,
                              uint32_t now_ms)
{
    if (store->previous.status.state != PLAYER_PLAYING) {
        return 0;
    }
    uint32_t elapsed = now_ms - store->last_ms;
    uint32_t before = store->previous.status.position_ms;
    if (same_play(store->previous, observation)) {
        return observation.status.position_ms != before ? elapsed : 0;
    }
    uint32_t length = store->previous.status.duration_ms;
    uint64_t left = length > before ? length - before : 0;
    uint64_t wall = (left * PLAYER_NORMAL_SPEED + playing_speed(store) - 1) / playing_speed(store);
    return length != 0 && wall < elapsed ? (uint32_t)wall : elapsed;
}

static uint32_t closing_position(const ListeningStore *store, uint32_t elapsed)
{
    uint32_t end = store->previous.status.position_ms +
                   (uint32_t)((uint64_t)elapsed * playing_speed(store) / PLAYER_NORMAL_SPEED);
    uint32_t length = store->previous.status.duration_ms;
    return length != 0 && end > length ? length : end;
}

static uint32_t heard_ms(const ListeningStore *store, uint32_t elapsed, uint32_t position)
{
    uint32_t before = store->previous.status.position_ms;
    uint32_t usual = elapsed * playing_speed(store) / PLAYER_NORMAL_SPEED;
    uint32_t moved = position - before;
    return position > before && moved <= usual + elapsed ? moved : usual;
}

static ListeningEnd changed_end(const ListeningStore *store)
{
    uint32_t duration = store->active.length_ms;
    uint32_t end = store->active.end_ms;
    return duration != 0 && (end >= duration || duration - end <= FINISH_TOLERANCE_MS)
               ? LISTENING_FINISHED
               : LISTENING_SKIPPED;
}

void listening_store_follow(ListeningStore *store, ListeningObservation observation,
                            uint32_t now_ms)
{
    bool same = store->observed && same_play(store->previous, observation);
    if (store->following && !same) {
        store->retry_ms = now_ms;
    }
    save_pending(store, now_ms);
    if (store->deferred) {
        finish(store, store->active.end, now_ms);
    }
    if (store->following) {
        backfill_clock(&store->active, now_ms);
        if (same && observation.status.duration_ms != 0) {
            store->active.length_ms = observation.status.duration_ms;
        }
        if (same && observation.status.format.codec != HAL_AUDIO_CODEC_UNKNOWN) {
            HalAudioFormat format = observation.status.format;
            store->active.format = listening_format_class(
                lossless(format.codec), format.sample_rate, format.bits_per_sample);
        }
        uint32_t elapsed = elapsed_audio(store, observation, now_ms);
        store->active.end_ms =
            same ? observation.status.position_ms : closing_position(store, elapsed);
        uint32_t before = store->previous.status.position_ms;
        uint32_t closed = store->active.end_ms;
        uint32_t heard = same              ? heard_ms(store, elapsed, closed)
                         : closed > before ? closed - before
                                           : 0;
        uint32_t room = UINT32_MAX - store->active.listened_ms;
        store->active.listened_ms += heard < room ? heard : room;
        if (!same) {
            ListeningEnd end = changed_end(store);
            finish(store,
                   (!observation.status.has_track || observation.status.state == PLAYER_IDLE) &&
                           end == LISTENING_SKIPPED
                       ? LISTENING_STOPPED
                       : end,
                   now_ms);
        }
    }
    if (!store->following && !store->deferred && observation.status.has_track) {
        begin(store, observation, now_ms);
    }
    store->previous = observation;
    store->last_ms = now_ms;
    store->observed = true;
}

void listening_store_flush(ListeningStore *store, ListeningObservation observation, uint32_t now_ms)
{
    store->retry_ms = now_ms;
    listening_store_follow(store, observation, now_ms);
    finish(store, LISTENING_STOPPED, now_ms);
    store->observed = false;
}
