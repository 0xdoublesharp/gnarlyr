#include "library/library_gain.h"

#include "core/hash.h"
#include "library_gain_format.h"

enum {
    STEP_UP = 92572,
    STEP_DOWN = 46396
};

static uint32_t extension_offset(const Library *library)
{
    uint32_t end = LIBRARY_HEADER_SIZE;
    for (uint32_t section = 0; section < LIBRARY_SECTION_COUNT; section++) {
        LibrarySectionInfo info = library->sections[section];
        uint32_t next = info.offset + info.count * info.record_size;
        end = next > end ? next : end;
    }
    return end;
}

static bool read_bytes(const Library *library, uint32_t offset, uint8_t *out, uint32_t size)
{
    return offset <= library->size && size <= library->size - offset &&
           library->source.read(library->source.context, offset, out, size);
}

static bool valid_header(const Library *library, const uint8_t *header, uint32_t offset)
{
    uint32_t count = library_count(library, LIBRARY_TRACKS);
    uint64_t length = LIBRARY_GAIN_HEADER_SIZE + (uint64_t)count * LIBRARY_GAIN_RECORD_SIZE;
    return header[4] == LIBRARY_GAIN_VERSION && header[5] == 0 &&
           header[6] == LIBRARY_GAIN_RECORD_SIZE && header[7] == 0 &&
           hash_load(header + 8) == count &&
           hash_load(header + 12) == library_fingerprint(library) &&
           hash_load(header + 16) == hash_update(HASH_START, header, 16) &&
           length <= library->size - offset;
}

static bool read_gain_record(const Library *library, uint32_t offset, uint32_t index,
                             ReplayGain *gain)
{
    uint8_t record[LIBRARY_GAIN_RECORD_SIZE];
    offset += LIBRARY_GAIN_HEADER_SIZE + index * LIBRARY_GAIN_RECORD_SIZE;
    if (!read_bytes(library, offset, record, sizeof record) ||
        hash_load(record + 16) !=
            library_gain_record_hash(library_fingerprint(library), index, record)) {
        return false;
    }
    ReplayGain decoded = {hash_load(record), hash_load(record + 4), hash_load(record + 8),
                          hash_load(record + 12)};
    if (decoded.track_safe > decoded.track || decoded.album_safe > decoded.album ||
        (decoded.track != 0 && decoded.track_safe == 0) ||
        (decoded.album != 0 && decoded.album_safe == 0)) {
        return false;
    }
    *gain = decoded;
    return true;
}

bool library_read_replay_gain(const Library *library, uint32_t index, ReplayGain *gain)
{
    *gain = (ReplayGain){0};
    if (!library->content_known || index >= library_count(library, LIBRARY_TRACKS)) {
        return false;
    }
    uint32_t offset = extension_offset(library);
    if (offset > library->size || library->size - offset < 4) {
        return true;
    }
    uint8_t header[LIBRARY_GAIN_HEADER_SIZE];
    if (!read_bytes(library, offset, header, 4)) {
        return false;
    }
    if (hash_load(header) != LIBRARY_GAIN_MAGIC) {
        return true;
    }
    return read_bytes(library, offset, header, sizeof header) &&
           valid_header(library, header, offset) && read_gain_record(library, offset, index, gain);
}

static uint32_t scaled(uint32_t gain, int steps)
{
    uint32_t ratio = steps < 0 ? STEP_DOWN : STEP_UP;
    for (int left = steps < 0 ? -steps : steps; left > 0; left--) {
        uint64_t next = ((uint64_t)gain * ratio + REPLAY_GAIN_UNITY / 2) / REPLAY_GAIN_UNITY;
        gain = next < UINT32_MAX ? (uint32_t)next : UINT32_MAX;
    }
    return gain;
}

static uint32_t tagged_gain(uint32_t gain, uint32_t safe, ReplayGainChoice choice)
{
    uint32_t wanted = scaled(gain, choice.preamp);
    if (!choice.prevent_clipping) {
        return wanted;
    }
    uint32_t limit = safe < gain || gain > REPLAY_GAIN_UNITY ? safe : REPLAY_GAIN_UNITY;
    return wanted < limit ? wanted : limit;
}

uint32_t library_replay_gain_for(const Library *library, uint32_t index, ReplayGainChoice choice)
{
    ReplayGain gain;
    if (choice.mode <= REPLAY_GAIN_OFF || choice.mode >= REPLAY_GAIN_MODE_COUNT ||
        !library_read_replay_gain(library, index, &gain)) {
        return REPLAY_GAIN_UNITY;
    }
    bool album = gain.track == 0 || (choice.mode == REPLAY_GAIN_ALBUM && gain.album != 0);
    uint32_t tag = album ? gain.album : gain.track;
    return tag == 0 ? scaled(REPLAY_GAIN_UNITY, -choice.untagged)
                    : tagged_gain(tag, album ? gain.album_safe : gain.track_safe, choice);
}
