#include "device/ape_track.h"

#include <stddef.h>

#include "core/bytes.h"
#include "device/audio_prefix.h"

static bool modern(FlacInput input, uint32_t mac_offset, const uint8_t *head, ApeTrack *track)
{
    uint32_t descriptor = bytes_le32(head + 8);
    uint32_t header = bytes_le32(head + 12);
    uint32_t seeks = bytes_le32(head + 16);
    uint64_t format_at = (uint64_t)mac_offset + descriptor;
    uint64_t seek_at = format_at + header;
    uint64_t start = seek_at + seeks + bytes_le32(head + 20);
    uint64_t end = start + bytes_le32(head + 24);
    uint8_t format[24];
    if (descriptor < 52 || header < sizeof format || start >= input.size || end > input.size ||
        bytes_le32(head + 28) != 0 ||
        !input.read(input.context, (uint32_t)format_at, format, sizeof format)) {
        return false;
    }
    track->seek_offset = (uint32_t)seek_at;
    track->audio_start = (uint32_t)start;
    track->audio_end = (uint32_t)end;
    track->level = (uint16_t)bytes_le16(format);
    track->frame_samples = bytes_le32(format + 4);
    track->final_samples = bytes_le32(format + 8);
    track->frames = bytes_le32(format + 12);
    track->bits = (uint16_t)bytes_le16(format + 16);
    track->channels = (uint16_t)bytes_le16(format + 18);
    track->rate = bytes_le32(format + 20);
    return (uint64_t)track->frames * 4 <= seeks;
}

static bool legacy(FlacInput input, uint32_t mac_offset, const uint8_t *head, ApeTrack *track)
{
    uint32_t flags = bytes_le16(head + 8);
    uint32_t header = 32 + ((flags & 4) != 0 ? 4u : 0u);
    uint32_t seeks = bytes_le32(head + header);
    track->level = (uint16_t)bytes_le16(head + 6);
    track->channels = (uint16_t)bytes_le16(head + 10);
    track->rate = bytes_le32(head + 12);
    track->frames = bytes_le32(head + 24);
    track->final_samples = bytes_le32(head + 28);
    track->frame_samples = 73728 * 4;
    track->bits = (flags & 8) != 0 ? 24 : 16;
    if ((flags & 1) != 0 || ((flags & 16) != 0 && seeks < track->frames)) {
        return false;
    }
    header += (flags & 16) != 0 ? 4u : 0u;
    uint64_t seek = (uint64_t)mac_offset + header + bytes_le32(head + 16);
    uint64_t start = seek + (uint64_t)((flags & 16) != 0 ? seeks : track->frames) * 4;
    if (start >= input.size || bytes_le32(head + 20) >= input.size - start) {
        return false;
    }
    track->seek_offset = (uint32_t)seek;
    track->audio_start = (uint32_t)start;
    track->audio_end = input.size - bytes_le32(head + 20);
    return true;
}

enum {
    SEEK_BATCH = 64
};

static bool read_seek_bytes(FlacInput input, uint64_t at, uint8_t *out, uint32_t bytes)
{
    return at <= input.size && bytes <= input.size - at &&
           input.read(input.context, (uint32_t)at, out, bytes);
}

static bool decode_seek(const ApeTrack *track, const uint8_t *entry, uint32_t *offset)
{
    uint32_t raw = bytes_le32(entry);
    if (raw > UINT32_MAX - track->seek_base) {
        return false;
    }
    *offset = raw + track->seek_base;
    return *offset >= track->audio_start && *offset < track->audio_end;
}

static bool set_seek_base(ApeTrack *track, uint32_t mac_offset, const uint8_t *entry)
{
    uint32_t first = bytes_le32(entry);
    if (first == track->audio_start) {
        track->seek_base = 0;
        return true;
    }
    if (first == track->audio_start - mac_offset) {
        track->seek_base = mac_offset;
        return true;
    }
    return false;
}

static bool validate_chunk(const ApeTrack *track, const uint8_t *chunk, uint32_t count,
                           uint32_t *previous)
{
    for (uint32_t index = 0; index < count; index++) {
        uint32_t offset;
        if (!decode_seek(track, chunk + index * 4, &offset) || offset <= *previous) {
            return false;
        }
        *previous = offset;
    }
    return true;
}

static bool validate_seeks(FlacInput input, uint32_t mac_offset, ApeTrack *track)
{
    uint8_t chunk[SEEK_BATCH * 4];
    if (track->audio_start >= track->audio_end) {
        return false;
    }
    uint32_t previous = track->audio_start;
    for (uint32_t frame = 0; frame < track->frames;) {
        uint32_t count = track->frames - frame;
        count = count < (uint32_t)SEEK_BATCH ? count : (uint32_t)SEEK_BATCH;
        uint64_t at = (uint64_t)track->seek_offset + (uint64_t)frame * 4;
        if (!read_seek_bytes(input, at, chunk, count * 4)) {
            return false;
        }
        uint32_t start = frame == 0 ? 1u : 0u;
        if (frame == 0 && !set_seek_base(track, mac_offset, chunk)) {
            return false;
        }
        if (!validate_chunk(track, chunk + start * 4, count - start, &previous)) {
            return false;
        }
        frame += count;
    }
    return true;
}

bool ape_track_probe(FlacInput input, ApeTrack *track)
{
    uint8_t head[52];
    ApeTrack candidate = {0};
    if (track == NULL) {
        return false;
    }
    track->unsupported = false;
    if (input.read == NULL || input.size < sizeof head) {
        return false;
    }
    uint32_t mac_offset = audio_prefix_offset(input);
    if (mac_offset > input.size || input.size - mac_offset < sizeof head ||
        !input.read(input.context, mac_offset, head, sizeof head) ||
        bytes_le32(head) != 0x2043414Du) {
        return false;
    }
    candidate.version = (uint16_t)bytes_le16(head + 4);
    if (candidate.version < 3970 || candidate.version > 3990) {
        track->unsupported = true;
        return false;
    }
    if (!(candidate.version >= 3980 ? modern(input, mac_offset, head, &candidate)
                                    : legacy(input, mac_offset, head, &candidate)) ||
        !ape_track_allowed(&candidate) || candidate.frames == 0 || candidate.frame_samples == 0 ||
        candidate.frame_samples > 73728 * 16 || candidate.final_samples == 0 ||
        candidate.final_samples > candidate.frame_samples) {
        return false;
    }
    uint64_t samples =
        (uint64_t)(candidate.frames - 1) * candidate.frame_samples + candidate.final_samples;
    if (samples > UINT32_MAX || !validate_seeks(input, mac_offset, &candidate)) {
        return false;
    }
    candidate.samples = (uint32_t)samples;
    *track = candidate;
    return true;
}

bool ape_track_frame(FlacInput input, const ApeTrack *track, uint32_t frame, ApeFrame *out)
{
    uint8_t entries[8];
    uint32_t start;
    uint32_t end = track->audio_end;
    bool has_next = frame < track->frames && frame + 1 < track->frames;
    uint64_t at = (uint64_t)track->seek_offset + (uint64_t)frame * 4;
    if (out == NULL || frame >= track->frames ||
        !read_seek_bytes(input, at, entries, has_next ? 8u : 4u) ||
        !decode_seek(track, entries, &start) ||
        (has_next && !decode_seek(track, entries + 4, &end)) || end <= start) {
        return false;
    }
    uint32_t skip = (start - track->audio_start) & 3u;
    uint32_t bytes = end - start + skip;
    uint32_t rounded = ((bytes + 3u) & ~3u) + 4u;
    uint32_t available = input.size - (start - skip);
    if (rounded < bytes || bytes > available) {
        return false;
    }
    *out = (ApeFrame){.offset = start - skip,
                      .bytes = rounded,
                      .skip = skip,
                      .samples =
                          frame + 1 == track->frames ? track->final_samples : track->frame_samples};
    return true;
}

bool ape_track_realtime(const ApeTrack *track, uint32_t clock_mhz)
{
    static const uint32_t SAMPLES_PER_SECOND[] = {192000, 192000, 96000};
    if (clock_mhz < APE_CLOCK_MHZ || !ape_track_allowed(track)) {
        return false;
    }
    uint32_t level = track->level / 1000u - 1u;
    return level < sizeof SAMPLES_PER_SECOND / sizeof SAMPLES_PER_SECOND[0] &&
           track->rate * track->channels <= SAMPLES_PER_SECOND[level];
}
