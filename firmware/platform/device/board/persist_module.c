#include "persist_module.h"

#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "core/seam.h"
#include "device/audio_dsp.h"
#include "overlay.h"

static CORE_COLD const PersistModuleEntry *enter_persist(uint8_t *previous)
{
    *previous = board_overlay_dsp_module();
    if (!board_audio_dsp_load(PERSIST_MODULE_NUMBER)) {
        return NULL;
    }
    const PersistModuleEntry *entry =
        (const PersistModuleEntry *)(uintptr_t)(AUDIO_DSP_BASE + OVERLAY_HEADER_BYTES);
    return entry->magic == PERSIST_MODULE_MAGIC ? entry : NULL;
}

static CORE_COLD void leave_persist(uint8_t previous)
{
    if (previous != 0 && previous != PERSIST_MODULE_NUMBER) {
        (void)board_audio_dsp_load(previous);
    }
}

CORE_COLD void settings_encode_preserving(const Settings *settings, const uint8_t *base,
                                          uint8_t *bytes)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    if (entry != NULL) {
        entry->encode_settings(settings, base, bytes);
    }
    leave_persist(previous);
}

CORE_COLD StoreLoad session_journal_open(SessionJournal *journal, SessionJournalConfig config,
                                         SessionState *state)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->journal_open(journal, config, state);
    } else {
        *journal = (SessionJournal){.config = config, .needs_reload = true};
    }
    leave_persist(previous);
    return result;
}

CORE_COLD StoreLoad session_journal_previous(SessionJournal *journal, SessionState *state)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = entry != NULL ? entry->journal_previous(journal, state) : STORE_UNREADABLE;
    leave_persist(previous);
    return result;
}

CORE_COLD StoreResult session_journal_save(SessionJournal *journal, const SessionState *state)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreResult result = entry != NULL ? entry->journal_save(journal, state) : STORE_FAILED;
    leave_persist(previous);
    return result;
}

CORE_COLD StoreLoad track_order_open(TrackOrder *order, TrackOrderConfig config)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->order_open(order, config);
    } else {
        *order = (TrackOrder){.config = config, .needs_reload = true};
    }
    leave_persist(previous);
    return result;
}

CORE_COLD StoreLoad track_order_open_at(TrackOrder *order, TrackOrderConfig config,
                                        uint32_t generation)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreLoad result = STORE_UNREADABLE;
    if (entry != NULL) {
        result = entry->order_open_at(order, config, generation);
    } else {
        *order = (TrackOrder){.config = config, .needs_reload = true};
    }
    leave_persist(previous);
    return result;
}

CORE_COLD bool track_order_read(const TrackOrder *order, uint16_t first, uint16_t count,
                                uint16_t *tracks)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->order_read(order, first, count, tracks);
    leave_persist(previous);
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
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    bool ok = entry != NULL && entry->order_job_begin(job, order, source, edit);
    leave_persist(previous);
    return ok;
}

CORE_COLD StoreResult track_order_job_step(TrackOrderJob *job)
{
    uint8_t previous = 0;
    const PersistModuleEntry *entry = enter_persist(&previous);
    StoreResult result = entry != NULL ? entry->order_job_step(job) : STORE_FAILED;
    leave_persist(previous);
    return result;
}

CORE_COLD void track_order_job_abort(TrackOrderJob *job)
{
    if (job->write.result == STORE_WORKING) {
        store_write_abort(&job->write);
        job->order->busy = false;
    }
}
