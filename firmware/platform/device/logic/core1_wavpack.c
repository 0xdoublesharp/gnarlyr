#include "device/core1_wavpack.h"
#include "core/bytes.h"
#include "device/core1_source_private.h"

static void start(void *context, FlacInput input, FlacInfo info, uint32_t first,
                  const bool *starved)
{
    Core1Wavpack *s = context;
    *s = (Core1Wavpack){
        .region = s->region, .input = input, .info = info, .next = first, .starved = starved};
}

/* Compact unread bytes down to index 0 in 32-bit words; cursor > 0 guarantees
 * forward word loads never read bytes overwritten by earlier iterations. */
static void compact(uint8_t *buffer, uint32_t cursor, uint32_t keep)
{
    const uint8_t *from = buffer + cursor;
    uint32_t i = 0;
    while (i + 4u <= keep) {
        uint32_t word;
        __builtin_memcpy(&word, from + i, sizeof word);
        __builtin_memcpy(buffer + i, &word, sizeof word);
        i += 4u;
    }
    while (i < keep) {
        buffer[i] = from[i];
        i++;
    }
}

static bool fill(Core1Wavpack *s)
{
    uint32_t keep = s->valid - s->cursor;
    if (keep >= sizeof s->buffer / 2 || s->position == s->input.size) {
        return true;
    }
    if (keep != 0 && s->cursor != 0) {
        compact(s->buffer, s->cursor, keep);
    }
    s->cursor = 0;
    s->valid = keep;
    uint32_t n = core1_smaller((uint32_t)sizeof s->buffer - keep, s->input.size - s->position);
    if (!s->input.read(s->input.context, s->position, s->buffer + keep, n)) {
        return false;
    }
    s->position += n;
    s->valid += n;
    return true;
}

static uint32_t offset(const Core1Wavpack *s)
{
    return s->position - (s->valid - s->cursor);
}

static void consume(Core1Wavpack *s, unsigned count)
{
    const uint8_t *p = s->buffer + s->cursor;
    bool high = (offset(s) & 1) != 0;
    s->cursor += count;
    if (!s->needs_checksum || !count) {
        return;
    }
    uint32_t sum = s->checksum;
    if (high) {
        sum += (uint32_t)*p++ << 8;
        count--;
    }
    for (; count >= 4; count -= 4, p += 4) {
        uint32_t w = bytes_le32(p);
        sum = (sum * 3u + (w & 0xFFFFu)) * 3u + (w >> 16);
    }
    if (count >= 2) {
        sum = sum * 3u + bytes_le16(p);
        p += 2;
        count -= 2;
    }
    s->checksum = count ? sum * 3u + *p : sum;
}

static bool checksum(Core1Wavpack *s, WavpackMeta m)
{
    const uint8_t *p = s->buffer + s->cursor + m.prefix;
    uint32_t sum = s->checksum;
    if (m.prefix != 2 || (m.bytes != 2 && m.bytes != 4) || m.bytes != m.size ||
        m.bytes != s->end - offset(s) - 2) {
        return false;
    }
    s->needs_checksum = false;
    s->cursor += m.prefix + m.bytes;
    return m.bytes == 4 ? sum == bytes_le32(p)
                        : m.bytes == 2 && (uint16_t)(sum ^ (sum >> 16)) == bytes_le16(p);
}

static bool begin(Core1Wavpack *s)
{
    WavpackHeader *h = &s->header;
    uint32_t at = offset(s);
    if (!wavpack_header(s->buffer + s->cursor, s->input.size - at, h)) {
        return false;
    }
    s->end = at + h->bytes;
    s->checksum = UINT32_MAX;
    s->needs_checksum = (h->flags & 0x10000000) != 0;
    consume(s, WAVPACK_HEADER);
    if (!h->rate) {
        h->rate = s->info.sample_rate;
    }
    s->decoder = (WvDecoder){.flags = h->flags,
                             .crc = UINT32_MAX,
                             .channels = (h->flags & (WV_MONO | WV_FALSE_STEREO)) ? 1u : 2u};
    s->remaining = h->frames;
    return !h->frames || (h->first == s->next && h->channels == s->info.channels &&
                          h->bits == s->info.bits_per_sample && h->rate == s->info.sample_rate &&
                          h->frames <= s->info.total_samples - s->next);
}

static bool audio(Core1Wavpack *s, WavpackMeta m)
{
    WvDecoder *d = &s->decoder;
    unsigned required = 1u << 5;
    if (d->flags & WV_HYBRID) {
        required |= 1u << 6;
    }
    if (d->flags & WV_EXTENDED) {
        required |= 1u << 9;
    }
    if (!s->remaining || !m.size || m.size != m.bytes || (d->seen & required) != required) {
        return false;
    }
    uint32_t mhz = wavpack_clock(&s->header, d->terms);
    if (!mhz) {
        return false;
    }
    core1_stream_clock(s->region, mhz);
    s->payload = m.size;
    d->seen |= 1u << 10;
    return true;
}

static bool parameters(Core1Wavpack *s, WavpackMeta m)
{
    if (m.id == 4 && s->header.version == 0x402 && (s->header.flags & WV_HYBRID)) {
        unsigned prefix = s->decoder.channels * 2;
        if (prefix > m.size) {
            return false;
        }
        consume(s, prefix);
        m.size -= prefix;
        m.bytes -= prefix;
    }
    if (!s->remaining || m.size > 512 ||
        !wv_metadata(&s->decoder, m.id, s->buffer + s->cursor, m.size)) {
        return false;
    }
    consume(s, m.bytes);
    return true;
}

static bool item(Core1Wavpack *s, WavpackMeta m)
{
    if (m.id == 13 && (!m.size || s->buffer[s->cursor] > 2)) {
        return false;
    }
    if (m.id >= 32 || m.id == 13 || m.id <= 1 || m.id == 7) {
        s->skip = m.bytes;
        return true;
    }
    return parameters(s, m);
}

static bool metadata(Core1Wavpack *s)
{
    WavpackMeta m;
    if (!wavpack_meta(s->buffer + s->cursor, s->end - offset(s), &m)) {
        return false;
    }
    if (m.id == 47) {
        return checksum(s, m);
    }
    consume(s, m.prefix);
    if (m.id == 10) {
        return audio(s, m);
    }
    return item(s, m);
}

static bool unpack(Core1Wavpack *s, Core1Block *block)
{
    WvDecoder *d = &s->decoder;
    uint32_t n = core1_smaller(s->remaining, WV_CHUNK);
    d->bits.next = s->buffer + s->cursor;
    d->bits.end = d->bits.next + core1_smaller(s->payload, s->valid - s->cursor);
    if (!wv_unpack(d, n)) {
        return false;
    }
    uint32_t used = (uint32_t)(d->bits.next - (s->buffer + s->cursor));
    consume(s, used);
    s->payload -= used;
    s->remaining -= n;
    block->channels[0] = d->pcm[0];
    block->channels[1] = d->pcm[d->channels - 1];
    block->first_sample = s->next;
    block->samples = n;
    s->next += n;
    return s->remaining || (d->crc == s->header.crc && s->payload <= 1);
}

static bool process(Core1Wavpack *s, Core1Block *block)
{
    if (s->skip) {
        unsigned n = core1_smaller(s->skip, s->valid - s->cursor);
        consume(s, n);
        s->skip -= n;
        return n != 0;
    }
    if (s->remaining && (s->decoder.seen & (1u << 10))) {
        if (!unpack(s, block)) {
            return false;
        }
        if (!s->remaining) {
            consume(s, s->payload);
        }
        return true;
    }
    if (offset(s) == s->end) {
        return !s->remaining && begin(s);
    }
    return metadata(s);
}

static Core1DecodeResult decode(void *context, Core1Block *block)
{
    Core1Wavpack *s = context;
    block->samples = 0;
    if (s->failed || (offset(s) == s->end && s->needs_checksum)) {
        return CORE1_FAILED;
    }
    if (!s->remaining && s->next == s->info.total_samples && offset(s) == s->end) {
        return CORE1_FINISHED;
    }
    if (!fill(s)) {
        return *s->starved ? CORE1_STARVED : CORE1_FAILED;
    }
    block->position = s->position;
    s->failed = !process(s, block);
    return s->failed ? CORE1_FAILED : CORE1_DECODED;
}

Core1Decoder core1_wavpack_decoder(Core1Wavpack *s, StreamRegion region)
{
    s->region = region;
    return (Core1Decoder){start, decode, s, false};
}
