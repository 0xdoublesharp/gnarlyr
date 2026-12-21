#include "device/ape_track.h"

#include <stddef.h>

#include "core/bytes.h"

static uint32_t id3_step(const uint8_t *head, uint32_t available)
{
    uint8_t version = head[3];
    bool footer = (head[5] & 0x10u) != 0;
    if (head[0] != 'I' || head[1] != 'D' || head[2] != '3' || version < 2 || version > 4 ||
        head[4] == 0xFF || (footer && version != 4) ||
        ((head[6] | head[7] | head[8] | head[9]) & 0x80u) != 0) {
        return 0;
    }
    uint32_t step = 10u + bytes_synchsafe(head + 6) + (footer ? 10u : 0u);
    return step <= available ? step : 0;
}

static uint32_t ape_header_offset(FlacInput input)
{
    uint32_t offset = 0;
    uint8_t head[32];
    for (uint32_t count = 0; count < 8 && offset <= input.size && input.size - offset >= 10u &&
                             input.read(input.context, offset, head, 10u);
         count++) {
        uint32_t step = id3_step(head, input.size - offset);
        if (step == 0) {
            break;
        }
        offset += step;
    }
    if (offset <= input.size && input.size - offset >= sizeof head &&
        input.read(input.context, offset, head, sizeof head) && bytes_le32(head) == 0x54455041u &&
        bytes_le32(head + 4) == 0x58454741u && bytes_le32(head + 8) == 2000u &&
        (bytes_le32(head + 20) & 0x20000000u) != 0) {
        uint32_t size = bytes_le32(head + 12);
        offset += size <= input.size - offset - sizeof head ? (uint32_t)sizeof head + size : 0u;
    }
    return offset;
}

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

static bool raw_seek_entry(FlacInput input, const ApeTrack *track, uint32_t frame, uint32_t *raw)
{
    uint8_t entry[4];
    uint64_t at = (uint64_t)track->seek_offset + (uint64_t)frame * 4;
    if (at > input.size || sizeof entry > input.size - at ||
        !input.read(input.context, (uint32_t)at, entry, sizeof entry)) {
        return false;
    }
    *raw = bytes_le32(entry);
    return true;
}

static bool seek_entry(FlacInput input, const ApeTrack *track, uint32_t frame, uint32_t *offset)
{
    uint32_t raw;
    if (!raw_seek_entry(input, track, frame, &raw) || raw > UINT32_MAX - track->seek_base) {
        return false;
    }
    *offset = raw + track->seek_base;
    return *offset >= track->audio_start && *offset < track->audio_end;
}

static bool validate_seeks(FlacInput input, uint32_t mac_offset, ApeTrack *track)
{
    uint32_t first;
    if (track->audio_start >= track->audio_end || !raw_seek_entry(input, track, 0, &first)) {
        return false;
    }
    if (first == track->audio_start) {
        track->seek_base = 0;
    } else if (first == track->audio_start - mac_offset) {
        track->seek_base = mac_offset;
    } else {
        return false;
    }
    uint32_t previous = track->audio_start;
    for (uint32_t frame = 1; frame < track->frames; frame++) {
        uint32_t offset;
        if (!seek_entry(input, track, frame, &offset) || offset <= previous) {
            return false;
        }
        previous = offset;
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
    uint32_t mac_offset = ape_header_offset(input);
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
    uint32_t start;
    uint32_t end = track->audio_end;
    if (out == NULL || frame >= track->frames || !seek_entry(input, track, frame, &start) ||
        (frame + 1 < track->frames && !seek_entry(input, track, frame + 1, &end)) || end <= start) {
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
    uint32_t needed = ape_track_clock(track);
    return needed != 0 && needed <= clock_mhz;
}
