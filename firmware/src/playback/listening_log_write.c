#include "playback/listening_log.h"

#include <stddef.h>

#include "core/hash.h"

#include "listening_record.h"
#include "listening_root.h"

_Static_assert((LISTENING_LOG_CAPACITY & (LISTENING_LOG_CAPACITY - 1)) == 0,
               "sequence numbers stay in step with slots when they wrap");
_Static_assert(LISTENING_LOG_CAPACITY <= 32768, "a position in the ring fits 16 bits");
_Static_assert(LISTENING_LOG_CAPACITY % LISTENING_SECTOR_RECORDS == 0, "the ring ends on a sector");
_Static_assert((int)ROOT_BYTES <= (int)STORE_INLINE_BYTES, "the counters fit their block");

_Static_assert(offsetof(ListeningCounters, output_ms) == ROOT_OUTPUTS - ROOT_LISTENED &&
                   offsetof(ListeningCounters, format_ms) == ROOT_FORMATS - ROOT_LISTENED &&
                   offsetof(ListeningCounters, full_charges) == ROOT_FULL - ROOT_LISTENED,
               "the counters are stored as they are in memory");

typedef struct RecordBlock {
    uint32_t sequence;
    uint32_t track;
    uint32_t album;
    uint32_t artist;
    uint32_t length_ms;
    uint32_t listened_ms;
    uint32_t start_ms;
    uint32_t end_ms;
    uint32_t uptime_s;
    uint32_t clock_s;
    uint32_t boot;
    uint16_t index;
    uint8_t end;
    uint8_t output;
    uint8_t format;
    uint8_t clock_flags;
    int16_t offset_minutes;
    uint32_t unused[2];
    uint32_t check;
} RecordBlock;

_Static_assert(offsetof(RecordBlock, boot) == RECORD_BOOT &&
                   offsetof(RecordBlock, index) == RECORD_INDEX &&
                   offsetof(RecordBlock, clock_flags) == RECORD_CLOCK_FLAGS &&
                   offsetof(RecordBlock, offset_minutes) == RECORD_OFFSET &&
                   offsetof(RecordBlock, check) == RECORD_CHECK &&
                   sizeof(RecordBlock) == LISTENING_RECORD_BYTES,
               "records are stored as they are in memory");

static void encode_root(const ListeningRoot *root, uint8_t *bytes)
{
    const uint8_t *counters = (const uint8_t *)&root->counters;
    store_put32(bytes + ROOT_NEXT, root->next);
    store_put32(bytes + ROOT_KEPT, root->kept);
    for (int index = 0; index < ROOT_BYTES - ROOT_LISTENED; index++) {
        bytes[ROOT_LISTENED + index] = counters[index];
    }
}

static RecordBlock encode_record(const ListeningRecord *record)
{
    const ListeningPlay *play = &record->play;
    bool timed = play->clock_s != 0;
    RecordBlock block = {
        .sequence = record->sequence,
        .track = play->track.key,
        .album = play->track.album,
        .artist = play->track.artist,
        .length_ms = play->length_ms,
        .listened_ms = play->listened_ms,
        .start_ms = play->start_ms,
        .end_ms = play->end_ms,
        .uptime_s = play->uptime_s,
        .clock_s = play->clock_s,
        .boot = record->boot,
        .index = play->track.index,
        .end = (uint8_t)play->end,
        .output = (uint8_t)play->output,
        .format = (uint8_t)play->format,
        .clock_flags = timed ? CLOCK_UTC : 0,
        .offset_minutes = timed ? play->offset_minutes : 0,
    };
    block.check = hash_update(HASH_START, &block, RECORD_CHECK);
    return block;
}

static bool writable(const ListeningLog *log)
{
    return !log->needs_reload && file_valid(&log->file) && log->file.write != NULL;
}

StoreResult listening_log_publish(ListeningLog *log, const ListeningRoot *root)
{
    uint8_t block[STORE_BLOCK_BYTES] = {0};
    uint8_t bank = log->valid ? (uint8_t)(1 - log->bank) : 0;
    StoreHeader header = {.generation = log->valid ? log->generation + 1 : 1, .bytes = ROOT_BYTES};
    StoreSlot slot = slot_of(&log->file, bank);
    encode_root(root, block + STORE_FIELD_BYTES);
    store_encode(&KIND, &header, block);
    StoreResult result = store_publish(&slot, block, log->valid ? &log->generation : NULL);
    log->needs_reload = result == STORE_UNCERTAIN;
    if (result == STORE_DONE) {
        log->root = *root;
        log->generation = header.generation;
        log->bank = bank;
        log->valid = true;
    }
    return result;
}

static bool write_record(const ListeningLog *log, const ListeningRecord *record)
{
    RecordBlock wanted = encode_record(record);
    RecordBlock found;
    const uint8_t *first = (const uint8_t *)&wanted;
    const uint8_t *second = (const uint8_t *)&found;
    uint32_t offset = listening_record_offset(record->sequence);
    (void)store_file_write(&log->file, offset, &wanted, sizeof wanted);
    if (!store_file_read(&log->file, offset, &found, sizeof found)) {
        return false;
    }
    for (size_t index = 0; index < sizeof wanted; index++) {
        if (first[index] != second[index]) {
            return false;
        }
    }
    return true;
}

static void count_play(ListeningRoot *root, const ListeningPlay *play)
{
    root->next++;
    root->kept = (uint16_t)(root->kept < LISTENING_LOG_CAPACITY ? root->kept + 1 : root->kept);
    listening_totals_add(&root->counters.totals, play);
    root->counters.output_ms[play->output] += play->listened_ms;
    root->counters.format_ms[play->format] += play->listened_ms;
}

StoreResult listening_log_append(ListeningLog *log, const ListeningPlay *play)
{
    if (!log->enabled) {
        return STORE_IDLE;
    }
    if (!writable(log) ||
        !listening_kinds_valid((uint8_t)play->end, (uint8_t)play->output, (uint8_t)play->format)) {
        return STORE_FAILED;
    }
    ListeningRoot root = log->root;
    ListeningRecord record = {.play = *play, .sequence = root.next, .boot = root.counters.boots};
    if (!write_record(log, &record)) {
        return STORE_FAILED;
    }
    count_play(&root, play);
    StoreResult result = listening_log_publish(log, &root);
    if (result == STORE_DONE) {
        listening_totals_add(&log->session, play);
    }
    return result;
}

StoreResult listening_log_note(ListeningLog *log, ListeningEvent event)
{
    if (!log->enabled) {
        return STORE_IDLE;
    }
    if (!writable(log)) {
        return STORE_FAILED;
    }
    ListeningRoot root = log->root;
    switch (event) {
    case LISTENING_BOOT:
        root.counters.boots++;
        break;
    case LISTENING_CHARGE_STARTED:
        root.counters.charge_sessions++;
        break;
    case LISTENING_CHARGE_FULL:
        root.counters.full_charges++;
        break;
    }
    return listening_log_publish(log, &root);
}
