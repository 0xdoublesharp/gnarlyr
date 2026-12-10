#include "listening_store.h"

#include <stddef.h>

#include "hal/clock.h"

enum {
    RETRY_MS = 1000,
    SECOND_MS = 1000
};

static bool lossless(HalAudioCodec codec)
{
    return codec == HAL_AUDIO_CODEC_FLAC || codec == HAL_AUDIO_CODEC_WAV ||
           codec == HAL_AUDIO_CODEC_ALAC;
}

void listening_store_begin(ListeningStore *store, ListeningObservation observation, uint32_t now_ms)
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

void listening_store_attach(ListeningStore *store, const Library *library, StoreFile file)
{
    *store = (ListeningStore){.library = library};
    StoreLoad load = listening_log_open(&store->log, (ListeningLogConfig){file, true});
    store->failed = store_blocking(load);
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

void listening_store_load(ListeningStore *store, const Library *library)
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

void listening_store_save_pending(ListeningStore *store, uint32_t now_ms)
{
    store->retry_ms = now_ms + RETRY_MS;
    if (store->log.needs_reload && !reload_pending(store)) {
        store->failed = true;
        return;
    }
    if (!store->waiting) {
        store->failed = false;
        return;
    }
    if (!note_boot(store)) {
        store->failed = true;
        return;
    }
    StoreResult result = listening_log_append(&store->log, &store->pending);
    store->waiting = result != STORE_DONE && result != STORE_IDLE;
    store->failed = store->waiting;
}
