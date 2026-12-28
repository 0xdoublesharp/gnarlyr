#pragma once

#include <stdint.h>

#include "device/fat.h"
#include "library/library_gain.h"
#include "playback/play_queue.h"
#include "playback/session_journal.h"
#include "playback/track_order.h"
#include "settings/settings.h"

#define PERSIST_MODULE_NUMBER 20u
#define PERSIST_MODULE_MAGIC (0x004D5344u | (PERSIST_MODULE_NUMBER << 24))

typedef struct PersistModuleEntry {
    uint32_t magic;
    void (*encode_settings)(const Settings *settings, const uint8_t *base, uint8_t *bytes);
    StoreLoad (*journal_open)(SessionJournal *journal, SessionJournalConfig config,
                              SessionState *state);
    StoreLoad (*journal_previous)(SessionJournal *journal, SessionState *state);
    StoreResult (*journal_save)(SessionJournal *journal, const SessionState *state);
    StoreLoad (*order_open)(TrackOrder *order, TrackOrderConfig config);
    StoreLoad (*order_open_at)(TrackOrder *order, TrackOrderConfig config, uint32_t generation);
    bool (*order_read)(const TrackOrder *order, uint16_t first, uint16_t count, uint16_t *tracks);
    bool (*order_job_begin)(TrackOrderJob *job, TrackOrder *order, TrackOrderSource source,
                            TrackOrderEdit edit);
    StoreResult (*order_job_step)(TrackOrderJob *job);
    bool (*mount)(FatVolume *volume, BlockDevice device);
    bool (*mountable)(BlockDevice device, uint32_t *sector);
    bool (*queue_build)(PlayQueue *queue, const Library *library, PlayQueuePlan plan);
    bool (*queue_use_order)(PlayQueue *queue, const Library *library, const TrackOrder *order,
                            PlayQueuePlan plan);
    void (*queue_stream_init)(PlayQueueStream *stream, const PlayQueue *queue);
    StoreResult (*queue_stream_prepare)(PlayQueueStream *stream);
    bool (*queue_stream_read)(PlayQueueStream *stream, uint16_t first, uint16_t count,
                              uint16_t *tracks);
    uint32_t (*replay_gain)(const Library *library, uint32_t index, ReplayGainChoice choice);
} PersistModuleEntry;

extern const PersistModuleEntry PERSIST_MODULE_ENTRY;
