#include "device/wavpack_track.h"
#include "core/bytes.h"
#include "device/audio_prefix.h"

enum {
    SCAN_BYTES = 512,
    SCAN_LIMIT = 1 << 20,
    SEARCH_BLOCKS = 8,
    SEARCH_STEPS = 16
};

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

typedef struct Mark {
    uint32_t at, first;
} Mark;

typedef struct Span {
    uint32_t at, end;
} Span;

static bool block_at(FlacInput input, const WavpackTrack *t, uint32_t at, Mark *found)
{
    WavpackHeader h, next;
    if (!header_at(input, at, &h) || !h.frames || h.total != t->info.total_samples ||
        !same_stream(t, &h, h.first)) {
        return false;
    }
    uint32_t following = h.first + h.frames;
    if (following != h.total &&
        (!header_at(input, at + h.bytes, &next) || !same_stream(t, &next, following))) {
        return false;
    }
    *found = (Mark){at, h.first};
    return true;
}

static bool scan(FlacInput input, const WavpackTrack *t, Span span, Mark *found)
{
    uint8_t window[SCAN_BYTES];
    while (span.end - span.at >= WAVPACK_HEADER) {
        uint32_t left = span.end - span.at;
        uint32_t n = left < sizeof window ? left : (uint32_t)sizeof window;
        if (!input.read(input.context, span.at, window, n)) {
            return false;
        }
        for (uint32_t i = 0; i + 4 <= n; i++) {
            if (bytes_le32(window + i) == 0x6b707677 && block_at(input, t, span.at + i, found)) {
                return true;
            }
        }
        span.at += n - 3;
    }
    return false;
}

static Mark approach(FlacInput input, const WavpackTrack *t, const WavpackHeader *h,
                     uint32_t target)
{
    Mark low = {t->start, 0}, high = {t->end, t->info.total_samples};
    for (unsigned i = 0; i < SEARCH_STEPS && (target - low.first) / SEARCH_BLOCKS > h->frames;
         i++) {
        uint32_t ahead = (uint32_t)((uint64_t)(high.at - low.at) * (target - low.first) /
                                    (high.first - low.first));
        if (ahead / 2 <= h->bytes) {
            break;
        }
        uint32_t guess = low.at + ahead - 2 * h->bytes;
        Mark found = high;
        uint32_t end = high.at - guess < SCAN_LIMIT ? high.at : guess + SCAN_LIMIT;
        if (scan(input, t, (Span){guess, end}, &found) && found.first <= target) {
            low = found;
        } else {
            high = (Mark){guess, found.first};
        }
    }
    return low;
}

static bool locate(FlacInput input, WavpackTrack *t, WavpackHeader h, uint32_t target)
{
    Mark low = {t->start, 0};
    if (t->info.total_samples != UINT32_MAX && target < t->info.total_samples) {
        low = approach(input, t, &h, target);
    }
    uint32_t at = low.at, next = low.first;
    while (header_at(input, at, &h)) {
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
    }
    return finish(input, t, at, next);
}

static bool first_block(FlacInput input, WavpackTrack *t, WavpackHeader *h)
{
    if (!input.read || !t) {
        return false;
    }
    uint32_t at = audio_prefix_offset(input);
    while (header_at(input, at, h)) {
        if (h->frames) {
            *t = (WavpackTrack){.start = at, .end = input.size};
            t->clock = describe(input, at, h);
            t->info = (FlacInfo){.sample_rate = h->rate,
                                 .bits_per_sample = h->bits,
                                 .channels = h->channels,
                                 .min_block = 256,
                                 .max_block = 256,
                                 .total_samples = h->total};
            return t->clock != 0 && h->first == 0 && h->frames <= h->total;
        }
        at += h->bytes;
    }
    return false;
}

static bool seek_track(FlacInput input, WavpackTrack *t, WavpackHeader h, uint32_t target)
{
    if (t->info.total_samples != UINT32_MAX && target < h.frames) {
        t->offset = t->start;
        t->first = 0;
        return true;
    }
    return locate(input, t, h, target);
}

bool wavpack_probe(FlacInput input, uint32_t target, WavpackTrack *t)
{
    WavpackHeader h;
    if (!first_block(input, t, &h) || !seek_track(input, t, h, target)) {
        return false;
    }
    t->target = target < t->info.total_samples ? target : t->info.total_samples;
    return true;
}

bool wavpack_probe_ms(FlacInput input, uint32_t start_ms, uint32_t clock_mhz, WavpackTrack *t)
{
    WavpackHeader h;
    if (!first_block(input, t, &h) || t->clock > clock_mhz) {
        return false;
    }
    uint64_t desired = (uint64_t)start_ms * t->info.sample_rate / 1000;
    uint32_t target = desired < h.total ? (uint32_t)desired : h.total;
    if (!seek_track(input, t, h, target)) {
        return false;
    }
    t->target = target < t->info.total_samples ? target : t->info.total_samples;
    return true;
}
