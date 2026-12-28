#include "persist_module.h"

#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"

enum {
    ORDER_BATCH_STEPS = 8
};

static CORE_COLD const PersistModuleEntry *enter_persist(uint8_t *previous)
{
    return board_audio_dsp_borrow(PERSIST_MODULE_NUMBER, previous);
}

CORE_COLD void settings_encode_preserving(const Settings *settings, const uint8_t *base,
                                          uint8_t *bytes)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    if (entry != NULL) {
        entry->encode_settings(settings, base, bytes);
    }
    board_audio_dsp_return(previous);
}

CORE_COLD StoreLoad session_journal_open(SessionJournal *journal, SessionJournalConfig config,
                                         SessionState *state)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->journal_open(journal, config, state);
    } else {
        *journal = (SessionJournal){.config = config, .needs_reload = true};
    }
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreLoad session_journal_previous(SessionJournal *journal, SessionState *state)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = entry != NULL ? entry->journal_previous(journal, state) : STORE_UNREADABLE;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreResult session_journal_save(SessionJournal *journal, const SessionState *state)
{
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreResult result = entry != NULL ? entry->journal_save(journal, state) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreLoad track_order_open(TrackOrder *order, TrackOrderConfig config)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->order_open(order, config);
    } else {
        *order = (TrackOrder){.config = config, .needs_reload = true};
    }
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreLoad track_order_open_at(TrackOrder *order, TrackOrderConfig config,
                                        uint32_t generation)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->order_open_at(order, config, generation);
    } else {
        *order = (TrackOrder){.config = config, .needs_reload = true};
    }
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD bool track_order_read(const TrackOrder *order, uint16_t first, uint16_t count,
                                uint16_t *tracks)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->order_read(order, first, count, tracks);
    board_audio_dsp_return(previous);
    return ok;
}

static CORE_COLD bool order_source_read(void *context, uint16_t first, uint16_t count,
                                        uint16_t *tracks)
{
    return track_order_read(context, first, count, tracks);
}

CORE_COLD TrackOrderSource track_order_source(TrackOrder *order)
{
    return (TrackOrderSource){.read = order_source_read, .context = order, .count = order->count};
}

CORE_COLD bool track_order_job_begin(TrackOrderJob *job, TrackOrder *order, TrackOrderSource source,
                                     TrackOrderEdit edit)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->order_job_begin(job, order, source, edit);
    board_audio_dsp_return(previous);
    return ok;
}

CORE_COLD StoreResult track_order_job_step(TrackOrderJob *job)
{
    board_audio_top_up();
    uint32_t limit = board_audio_running_low() ? 1u : ORDER_BATCH_STEPS;
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreResult result = STORE_FAILED;
    if (entry != NULL) {
        do {
            result = entry->order_job_step(job);
        } while (result == STORE_WORKING && --limit > 0);
    }
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD bool fat_mount(FatVolume *volume, BlockDevice device)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool mounted = entry != NULL && entry->mount(volume, device);
    board_audio_dsp_return(previous);
    return mounted;
}

CORE_COLD bool fat_mountable(BlockDevice device)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool mountable = entry != NULL && entry->mountable(device, board_scratch);
    board_audio_dsp_return(previous);
    return mountable;
}

CORE_COLD bool play_queue_build(PlayQueue *queue, const Library *library, PlayQueuePlan plan)
{
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool built = entry != NULL && entry->queue_build(queue, library, plan);
    board_audio_dsp_return(previous);
    return built;
}

CORE_COLD bool play_queue_use_order(PlayQueue *queue, const Library *library,
                                    const TrackOrder *order, PlayQueuePlan plan)
{
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->queue_use_order(queue, library, order, plan);
    board_audio_dsp_return(previous);
    return ok;
}

CORE_COLD void play_queue_stream_init(PlayQueueStream *stream, const PlayQueue *queue)
{
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    if (entry != NULL) {
        entry->queue_stream_init(stream, queue);
    } else {
        *stream = (PlayQueueStream){.result = STORE_FAILED};
    }
    board_audio_dsp_return(previous);
}

CORE_COLD StoreResult play_queue_stream_prepare(PlayQueueStream *stream)
{
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreResult result = entry != NULL ? entry->queue_stream_prepare(stream) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}

static CORE_COLD bool stream_source_read(void *context, uint16_t first, uint16_t count,
                                         uint16_t *tracks)
{
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->queue_stream_read(context, first, count, tracks);
    board_audio_dsp_return(previous);
    return ok;
}

CORE_COLD TrackOrderSource play_queue_stream_source(PlayQueueStream *stream)
{
    return (TrackOrderSource){
        .read = stream_source_read, .context = stream, .count = stream->count};
}

CORE_COLD void track_order_job_abort(TrackOrderJob *job)
{
    if (job->write.result == STORE_WORKING) {
        store_write_abort(&job->write);
        job->order->busy = false;
    }
}

CORE_COLD uint32_t library_replay_gain_for(const Library *library, uint32_t index,
                                           ReplayGainChoice choice)
{
    if (choice.mode <= REPLAY_GAIN_OFF || choice.mode >= REPLAY_GAIN_MODE_COUNT) {
        return REPLAY_GAIN_UNITY;
    }
    board_audio_top_up();
    uint8_t previous;
    const PersistModuleEntry *entry = enter_persist(&previous);
    uint32_t gain = entry != NULL ? entry->replay_gain(library, index, choice) : REPLAY_GAIN_UNITY;
    board_audio_dsp_return(previous);
    return gain;
}
