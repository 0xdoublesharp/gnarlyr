#include "hidden_scan.h"

#include "hal/storage.h"
#include "hidden_tracks_io.h"
#include "library_store.h"
#include "playback/mix_identity.h"

static bool hidden_identity(HalFile file, uint16_t record, MixIdentity *identity)
{
    uint8_t bytes[HIDDEN_TRACKS_RECORD_BYTES];
    return hal_file_read(file, hidden_offset(record), bytes, sizeof bytes) &&
           mix_identity_decode(bytes, sizeof bytes, identity) != 0;
}

static bool load_keys(HiddenScan *scan, HalFile file)
{
    HiddenTracksHead head;
    if (!hidden_header(file, &head)) {
        return false;
    }
    for (; scan->records < head.records; scan->records++) {
        MixIdentity identity;
        if (!hidden_identity(file, scan->records, &identity)) {
            return false;
        }
        scan->keys[scan->records] = mix_identity_hash(&identity);
    }
    return true;
}

bool hidden_scan_load(HiddenScan *scan)
{
    HalFile file;
    scan->records = 0;
    scan->failed = false;
    if (!hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        return hal_file_reserve(HIDDEN_TRACKS_PATH, HIDDEN_TRACKS_FILE_BYTES) ==
               HAL_RESERVE_CREATED;
    }
    bool loaded = load_keys(scan, file);
    hal_file_close(&file);
    return loaded;
}

static bool matches(HiddenScan *scan, uint16_t record, const MixIdentity *identity)
{
    HalFile file;
    MixIdentity listed;
    if (hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        bool read = hidden_identity(file, record, &listed);
        hal_file_close(&file);
        if (read) {
            return mix_identity_equal(&listed, identity);
        }
    }
    scan->failed = true;
    return true;
}

bool hidden_scan_skips(void *context, const BuilderTrack *track)
{
    HiddenScan *scan = context;
    MixIdentity identity = {.start_ms = track->start_ms, .end_ms = track->end_ms};
    if (scan->records == 0) {
        return false;
    }
    for (uint32_t index = 0; index < MIX_PATH_BYTES - 1 && track->path[index] != 0; index++) {
        identity.path[index] = track->path[index];
    }
    uint32_t key = mix_identity_hash(&identity);
    for (uint16_t record = 0; key != 0 && record < scan->records; record++) {
        if (scan->keys[record] == key && matches(scan, record, &identity)) {
            return true;
        }
    }
    return false;
}

void hidden_scan_forget_runtime(void)
{
    uint32_t stale = 0;
    (void)hal_file_write_at(HIDDEN_TRACKS_PATH, sizeof(uint32_t), &stale, sizeof stale);
}
