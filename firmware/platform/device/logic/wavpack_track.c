#include "device/wavpack_track.h"
#include "core/bytes.h"
#include "device/audio_prefix.h"

static bool header_at(FlacInput input, uint32_t offset, WavpackHeader *h)
{
    uint8_t p[WAVPACK_HEADER];
    return offset <= input.size && input.size - offset >= sizeof p &&
           input.read(input.context, offset, p, sizeof p) &&
           wavpack_header(p, input.size - offset, h);
}

static bool info_item(FlacInput input, uint32_t at, WavpackMeta m, WavpackHeader *h)
{
    uint8_t p[4];
    if (m.id == 13) {
        return m.size && input.read(input.context, at, p, 1) && p[0] <= 2;
    }
    if (m.id == 37 && m.size >= 3) {
        if (!input.read(input.context, at, p, 1)) {
            return false;
        }
        h->mode_terms = (p[0] & 16) ? 16 : (p[0] & 8) ? 10 : (p[0] & 2) ? 2 : 5;
    }
    if (m.id != 39) {
        return true;
    }
    if ((m.size != 3 && m.size != 4) || !input.read(input.context, at, p, 4)) {
        return false;
    }
    h->rate = bytes_le32(p) & 0xffffff;
    return true;
}

static uint32_t describe(FlacInput input, uint32_t at, WavpackHeader *h)
{
    uint32_t end = at + h->bytes;
    unsigned terms = 0;
    for (at += WAVPACK_HEADER; at < end;) {
        WavpackMeta m;
        uint8_t p[4];
        if (!input.read(input.context, at, p, end - at < 4 ? end - at : 4) ||
            !wavpack_meta(p, end - at, &m)) {
            return 0;
        }
        at += m.prefix;
        terms = m.id == 2 ? m.size : terms;
        if (m.id == 10) {
            return wavpack_clock(h, terms > h->mode_terms ? terms : h->mode_terms);
        }
        if (!info_item(input, at, m, h)) {
            return 0;
        }
        at += m.bytes;
    }
    return 0;
}

static bool same_stream(const WavpackTrack *t, const WavpackHeader *h, uint32_t next)
{
    return h->first == next && h->bits == t->info.bits_per_sample &&
           h->channels == t->info.channels && (!h->rate || h->rate == t->info.sample_rate);
}

static bool finish(FlacInput input, WavpackTrack *t, uint32_t at, uint32_t next)
{
    if (t->info.total_samples != UINT32_MAX) {
        return false;
    }
    uint8_t magic[4];
    if (input.size - at >= 4 &&
        (!input.read(input.context, at, magic, 4) || bytes_le32(magic) == 0x6b707677)) {
        return false;
    }
    t->end = at;
    t->info.total_samples = next;
    return next != 0;
}

static bool locate(FlacInput input, WavpackTrack *t, WavpackHeader h, uint32_t target)
{
    uint32_t at = t->start, next = 0;
    do {
        if (h.frames) {
            if (!same_stream(t, &h, next)) {
                return false;
            }
            if (next <= target) {
                t->offset = at;
                t->first = next;
            }
            next += h.frames;
            if (t->info.total_samples != UINT32_MAX &&
                (next > target || next >= t->info.total_samples)) {
                return next <= t->info.total_samples;
            }
        }
        at += h.bytes;
    } while (header_at(input, at, &h));
    return finish(input, t, at, next);
}

bool wavpack_probe(FlacInput input, uint32_t target, WavpackTrack *t)
{
    if (!input.read || !t) {
        return false;
    }
    uint32_t at = audio_prefix_offset(input);
    WavpackHeader h;
    while (header_at(input, at, &h)) {
        if (h.frames) {
            *t = (WavpackTrack){.start = at, .end = input.size};
            t->clock = describe(input, at, &h);
            t->info = (FlacInfo){.sample_rate = h.rate,
                                 .bits_per_sample = h.bits,
                                 .channels = h.channels,
                                 .min_block = 256,
                                 .max_block = 256,
                                 .total_samples = h.total};
            return t->clock && locate(input, t, h, target);
        }
        at += h.bytes;
    }
    return false;
}
