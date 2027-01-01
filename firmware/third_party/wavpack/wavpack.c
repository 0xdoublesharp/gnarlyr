#include "wavpack.h"
static const unsigned char log2_table[] = {
    0x00, 0x01, 0x03, 0x04, 0x06, 0x07, 0x09, 0x0a, 0x0b, 0x0d, 0x0e, 0x10, 0x11, 0x12, 0x14, 0x15,
    0x16, 0x18, 0x19, 0x1a, 0x1c, 0x1d, 0x1e, 0x20, 0x21, 0x22, 0x24, 0x25, 0x26, 0x28, 0x29, 0x2a,
    0x2c, 0x2d, 0x2e, 0x2f, 0x31, 0x32, 0x33, 0x34, 0x36, 0x37, 0x38, 0x39, 0x3b, 0x3c, 0x3d, 0x3e,
    0x3f, 0x41, 0x42, 0x43, 0x44, 0x45, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4d, 0x4e, 0x4f, 0x50, 0x51,
    0x52, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5c, 0x5d, 0x5e, 0x5f, 0x60, 0x61, 0x62, 0x63,
    0x64, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x74, 0x75,
    0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85,
    0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95,
    0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4,
    0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb2,
    0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0, 0xc0,
    0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcb, 0xcc, 0xcd, 0xce,
    0xcf, 0xd0, 0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd8, 0xd9, 0xda, 0xdb,
    0xdc, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe4, 0xe5, 0xe6, 0xe7, 0xe7,
    0xe8, 0xe9, 0xea, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xee, 0xef, 0xf0, 0xf1, 0xf1, 0xf2, 0xf3, 0xf4,
    0xf4, 0xf5, 0xf6, 0xf7, 0xf7, 0xf8, 0xf9, 0xf9, 0xfa, 0xfb, 0xfc, 0xfc, 0xfd, 0xfe, 0xff, 0xff};
static const unsigned char exp2_table[] = {
    0x00, 0x01, 0x01, 0x02, 0x03, 0x03, 0x04, 0x05, 0x06, 0x06, 0x07, 0x08, 0x08, 0x09, 0x0a, 0x0b,
    0x0b, 0x0c, 0x0d, 0x0e, 0x0e, 0x0f, 0x10, 0x10, 0x11, 0x12, 0x13, 0x13, 0x14, 0x15, 0x16, 0x16,
    0x17, 0x18, 0x19, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1d, 0x1e, 0x1f, 0x20, 0x20, 0x21, 0x22, 0x23,
    0x24, 0x24, 0x25, 0x26, 0x27, 0x28, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2c, 0x2d, 0x2e, 0x2f, 0x30,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3a, 0x3b, 0x3c, 0x3d,
    0x3e, 0x3f, 0x40, 0x41, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x48, 0x49, 0x4a, 0x4b,
    0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a,
    0x5b, 0x5c, 0x5d, 0x5e, 0x5e, 0x5f, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x87, 0x88, 0x89, 0x8a,
    0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b,
    0x9c, 0x9d, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad,
    0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0,
    0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc8, 0xc9, 0xca, 0xcb, 0xcd, 0xce, 0xcf, 0xd0, 0xd2, 0xd3, 0xd4,
    0xd6, 0xd7, 0xd8, 0xd9, 0xdb, 0xdc, 0xdd, 0xde, 0xe0, 0xe1, 0xe2, 0xe4, 0xe5, 0xe6, 0xe8, 0xe9,
    0xea, 0xec, 0xed, 0xee, 0xf0, 0xf1, 0xf2, 0xf4, 0xf5, 0xf6, 0xf8, 0xf9, 0xfa, 0xfc, 0xfd, 0xff};

static unsigned width(uint32_t v)
{
    return v ? 32u - (unsigned)__builtin_clz(v) : 0;
}

static uint32_t logarithm(uint32_t v)
{
    v += v >> 9;
    unsigned n = width(v);
    unsigned i = n < 9 ? v << (9 - n) : v >> (n - 9);
    return n * 256 + log2_table[i & 255];
}

static uint32_t expand(int log)
{
    unsigned n = (unsigned)(log < 0 ? -log : log);
    uint32_t v = 256u | exp2_table[n & 255];
    n >>= 8;
    v = n <= 9 ? v >> (9 - n) : v << ((n - 9) & 31);
    return log < 0 ? 0u - v : v;
}

static unsigned read16(const uint8_t *p)
{
    return p[0] + (unsigned)p[1] * 256;
}

static bool terms(WvDecoder *d, const uint8_t *p, unsigned n)
{
    if (n > WV_MAX_TERMS || d->seen != 4) {
        return false;
    }
    d->terms = n;
    for (unsigned i = 0; i < n; i++) {
        WvPass *pass = &d->pass[n - i - 1];
        int t = (p[i] & 31) - 5;
        if (t == 0 || t < -3 || t > 18 || (t > 8 && t < 17) || (t < 0 && d->channels == 1)) {
            return false;
        }
        pass->term = t;
        pass->delta = p[i] >> 5;
    }
    return true;
}

static bool weights(WvDecoder *d, const uint8_t *p, unsigned n)
{
    if (n > d->terms * d->channels || n % d->channels) {
        return false;
    }
    for (unsigned i = 0; i < n; i++) {
        int w = (int8_t)p[i] * 8;
        d->pass[d->terms - 1 - i / d->channels].weight[i % d->channels] =
            w > 0 ? w + ((w + 64) >> 7) : w;
    }
    return true;
}

static bool history(WvDecoder *d, const uint8_t *p, unsigned n)
{
    for (unsigned i = d->terms; n && i; i--) {
        WvPass *pass = &d->pass[i - 1];
        int t = pass->term;
        unsigned len = t > 8 ? 2 : t < 0 ? 1 : (unsigned)t;
        unsigned bytes = 2 * len * d->channels;
        if (n < bytes) {
            return false;
        }
        for (unsigned j = 0; j < bytes / 2; j++) {
            unsigned ch = t > 8 ? j / 2 : j % d->channels;
            unsigned k = t > 8 ? j % 2 : j / d->channels;
            pass->history[ch][k] = (int32_t)expand((int16_t)read16(p));
            p += 2;
        }
        n -= bytes;
    }
    return n == 0;
}

static bool profile(WvDecoder *d, const uint8_t *p, unsigned n)
{
    unsigned stride = 2 * d->channels;
    bool bitrate = (d->flags & WV_BITRATE) != 0;
    unsigned needed = bitrate ? stride * 2 : stride;
    if (n != needed && n != needed + stride) {
        return false;
    }
    for (unsigned i = 0; i < d->channels; i++, p += 2) {
        WvEntropy *c = &d->channel[i];
        if (bitrate) {
            c->slow = expand((int)read16(p));
        }
        c->rate = read16(p + needed - stride) << 16;
        if (n > needed) {
            c->delta = expand((int16_t)read16(p + needed));
        }
    }
    return true;
}

static bool extension(WvDecoder *d, const uint8_t *p, unsigned n)
{
    if (n != 4 || p[0] || !(d->flags & WV_EXTENDED)) {
        return false;
    }
    d->extra = (unsigned)p[1] + p[2] + p[3];
    d->fill = p[2] ? 1 : p[3] ? 2 : 0;
    unsigned bits = ((d->flags & 3) + 1) * 8;
    return d->extra + ((d->flags >> 13) & 31) < bits &&
           (unsigned)(p[1] != 0) + (unsigned)(p[2] != 0) + (unsigned)(p[3] != 0) <= 1;
}

static bool entropy(WvDecoder *d, const uint8_t *p, unsigned n)
{
    if (n != d->channels * 6) {
        return false;
    }
    for (unsigned i = 0; i < n / 2; i++) {
        d->channel[i / 3].median[i % 3] = expand((int)read16(p + i * 2));
    }
    return true;
}

bool wv_metadata(WvDecoder *d, unsigned id, const uint8_t *p, unsigned n)
{
    if (id > 9 || (d->seen & (1u << id))) {
        return false;
    }
    d->seen |= 1u << id;
    switch (id) {
    case 2:
        return terms(d, p, n);
    case 3:
        return weights(d, p, n);
    case 4:
        return history(d, p, n);
    case 5:
        return entropy(d, p, n);
    case 6:
        return profile(d, p, n);
    case 9:
        return extension(d, p, n);
    default:
        return false;
    }
}

static inline uint32_t load_le32(const uint8_t *p)
{
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) &&                                 \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint32_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
#else
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
#endif
}

/* Fill the bit reservoir to 25..32 bits from a single unaligned 32-bit load.
 * Caller guarantees b->count <= 24 and b->end - b->next >= 4. */
static inline void refill_word(WvBits *b)
{
    uint32_t kept = (32u - b->count) & ~7u;
    uint32_t drop = 32u - kept;
    uint32_t w = load_le32(b->next);
    b->value |= (w << drop) >> (drop - b->count);
    b->next += kept >> 3;
    b->count += kept;
}

static inline void refill_byte(WvBits *b)
{
    if (b->next == b->end) {
        b->failed = true;
    } else {
        b->value |= (uint32_t)*b->next++ << b->count;
    }
    b->count += 8;
}

static __attribute__((noinline)) void refill_tail(WvBits *b, unsigned n)
{
    while (b->count < n) {
        refill_byte(b);
    }
}

static inline uint32_t take_bits(WvBits *b, unsigned n)
{
    if (b->count < n) {
        if (b->end - b->next >= 4) {
            refill_word(b);
        } else {
            refill_tail(b, n);
        }
    }
    uint32_t v = b->value & ((1u << n) - 1u);
    b->value >>= n;
    b->count -= n;
    return v;
}

static __attribute__((noinline)) uint32_t extended_count(WvBits *b)
{
    unsigned n = 0;
    while (take_bits(b, 1)) {
        if (++n > 32) {
            b->failed = true;
            return 0;
        }
    }
    if (n < 2) {
        return n;
    }
    unsigned first = n > 17 ? 16 : n - 1;
    uint32_t low = take_bits(b, first);
    return (1u << (n - 1)) | low | (take_bits(b, n - 1 - first) << first);
}

static inline unsigned run(WvDecoder *d)
{
    if (d->zero) {
        d->zero = 0;
        return 0;
    }
    WvBits *b = &d->bits;
    if (b->count < 17) {
        if (b->end - b->next >= 4) {
            refill_word(b);
        } else {
            while (b->count < 17 && b->next != b->end) {
                refill_byte(b);
            }
        }
    }
    /* Set bit 17 so __builtin_ctz never receives 0 when b->value == UINT32_MAX. */
    unsigned n = (unsigned)__builtin_ctz(~b->value | (1u << 17));
    if (n > 16 || n >= b->count) {
        b->failed = true;
        return 0;
    }
    b->value >>= n + 1;
    b->count -= n + 1;
    if (n == 16) {
        n += extended_count(b);
    }
    unsigned value = (n >> 1) + d->one;
    d->one = n & 1u;
    d->zero = 1u - d->one;
    return value;
}

static inline uint32_t median(uint32_t *m, unsigned div, bool up)
{
    uint32_t v = *m;
    *m = up ? v + (v + div) / div * 5 : v - (v + div - 2) / div * 2;
    return (v >> 4) + 1;
}

static inline uint32_t interval(WvEntropy *c, unsigned n, uint32_t *low)
{
    if (!n) {
        *low = 0;
        return median(c->median, 128, false);
    }
    uint32_t base = median(c->median, 128, true);
    if (n == 1) {
        *low = base;
        return median(c->median + 1, 64, false);
    }
    base += median(c->median + 1, 64, true);
    uint32_t m = median(c->median + 2, 32, n > 2);
    *low = base + (n - 2) * m;
    return m;
}

static inline unsigned slow(const WvEntropy *c)
{
    return (c->slow + 128) >> 8;
}

static void limits(WvDecoder *d)
{
    WvEntropy *a = d->channel, *b = a + 1;
    int x = (int)((a->rate += a->delta) >> 16);
    int y = (int)((b->rate += b->delta) >> 16);
    if (d->flags & WV_BITRATE) {
        if ((d->flags & WV_BALANCE) && d->channels == 2) {
            int balance = ((int)slow(b) - (int)slow(a) + y + 1) >> 1;
            balance = balance > x ? x : balance < -x ? -x : balance;
            y = x + balance;
            x -= balance;
        }
        x = (int)slow(a) - x + 256;
        y = (int)slow(b) - y + 256;
    }
    a->limit = x > 0 ? expand(x) : 0;
    b->limit = y > 0 ? expand(y) : 0;
}

static inline uint32_t code(WvBits *b, uint32_t size)
{
    if (size <= 1) {
        return 0;
    }
    unsigned n = width(size - 1);
    uint32_t extra = (1u << n) - size;
    uint32_t value;
    if (n <= 17) {
        value = take_bits(b, n - 1);
    } else {
        uint32_t low = take_bits(b, 16);
        value = low | (take_bits(b, n - 17) << 16);
    }
    return value < extra ? value : value * 2u - extra + take_bits(b, 1);
}

static uint32_t approximate(WvBits *b, uint32_t size, uint32_t limit)
{
    uint32_t low = 0, high = size - 1;
    while (high - low > limit) {
        uint32_t mid = (high + low + 1) >> 1;
        if (take_bits(b, 1)) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    return (high + low + 1) >> 1;
}

static __attribute__((noinline)) bool start_silence(WvDecoder *d)
{
    d->zeros = extended_count(&d->bits);
    if (!d->zeros) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        d->channel[0].median[i] = d->channel[1].median[i] = 0;
    }
    return true;
}

static inline bool silence(WvDecoder *d)
{
    return d->zeros ? --d->zeros != 0 : start_silence(d);
}

static inline int32_t word_lossless(WvDecoder *d, unsigned ch)
{
    WvEntropy *c = &d->channel[ch];
    if ((d->channel[0].median[0] | d->channel[1].median[0]) < 2 && !d->zero && !d->one &&
        silence(d)) {
        return 0;
    }
    unsigned n = run(d);
    uint32_t low;
    uint32_t size = interval(c, n, &low);
    uint32_t v = low + code(&d->bits, size);
    return (int32_t)(take_bits(&d->bits, 1) ? ~v : v);
}

static int32_t word_hybrid(WvDecoder *d, unsigned ch)
{
    WvEntropy *c = &d->channel[ch];
    if ((d->channel[0].median[0] | d->channel[1].median[0]) < 2 && !d->zero && !d->one &&
        silence(d)) {
        c->slow -= slow(c);
        return 0;
    }
    unsigned n = run(d);
    if (!ch && (d->flags & WV_HYBRID)) {
        limits(d);
    }
    uint32_t low;
    uint32_t size = interval(c, n, &low);
    uint32_t v = low + (c->limit ? approximate(&d->bits, size, c->limit) : code(&d->bits, size));
    if (d->flags & WV_BITRATE) {
        c->slow += logarithm(v) - slow(c);
    }
    return (int32_t)(take_bits(&d->bits, 1) ? ~v : v);
}

static inline int32_t restore(int32_t *weight, int delta, int32_t sample, int32_t residual)
{
    int32_t w = *weight;
    int32_t v = (int32_t)(((int64_t)w * sample + 512) >> 10);
    if (sample && residual) {
        *weight = w + ((sample ^ residual) < 0 ? -delta : delta);
    }
    return (int32_t)((uint32_t)v + (uint32_t)residual);
}

static inline int32_t cross_weight(int32_t *weight, int delta, int32_t sample, int32_t residual)
{
    int32_t w = *weight;
    int32_t v = (int32_t)(((int64_t)w * sample + 512) >> 10);
    if (sample && residual) {
        if ((sample ^ residual) < 0) {
            w -= delta;
            if (w < -1024) {
                w = -1024;
            }
        } else {
            w += delta;
            if (w > 1024) {
                w = 1024;
            }
        }
        *weight = w;
    }
    return (int32_t)((uint32_t)v + (uint32_t)residual);
}

static void positive(WvPass *pass, unsigned ch, int32_t *pcm, unsigned count)
{
    int32_t *h = pass->history[ch];
    int32_t w = pass->weight[ch];
    int delta = pass->delta;
    unsigned t = (unsigned)pass->term;
    if (t == 18) {
        int32_t a = h[0], b = h[1];
        for (unsigned i = 0; i < count; i++) {
            int32_t diff = (int32_t)((uint32_t)a - (uint32_t)b);
            int32_t s = (int32_t)((uint32_t)a + (uint32_t)(diff >> 1));
            b = a;
            a = restore(&w, delta, s, pcm[i]);
            pcm[i] = a;
        }
        h[0] = a;
        h[1] = b;
    } else if (t == 17) {
        int32_t a = h[0], b = h[1];
        for (unsigned i = 0; i < count; i++) {
            int32_t s = (int32_t)((uint32_t)a * 2u - (uint32_t)b);
            b = a;
            a = restore(&w, delta, s, pcm[i]);
            pcm[i] = a;
        }
        h[0] = a;
        h[1] = b;
    } else if (t == 1) {
        unsigned cursor = pass->cursor;
        int32_t s = h[cursor];
        for (unsigned i = 0; i < count; i++) {
            s = restore(&w, delta, s, pcm[i]);
            pcm[i] = s;
        }
        h[(cursor + count) & 7] = s;
    } else if (count >= t) {
        /* For i >= t, the ring entry h[(cursor + i) & 7] equals pcm[i - t],
         * avoiding per-sample ring-buffer loads, stores, and modulo-8 indexing. */
        unsigned cursor = pass->cursor;
        for (unsigned i = 0; i < t; i++) {
            pcm[i] = restore(&w, delta, h[(cursor + i) & 7], pcm[i]);
        }
        for (unsigned i = t; i < count; i++) {
            pcm[i] = restore(&w, delta, pcm[i - t], pcm[i]);
        }
        unsigned next = (cursor + count) & 7;
        for (unsigned k = 0; k < t; k++) {
            h[(next + k) & 7] = pcm[count - t + k];
        }
    } else {
        for (unsigned i = 0, j = pass->cursor; i < count; i++, j = (j + 1) & 7) {
            pcm[i] = h[(j + t) & 7] = restore(&w, delta, h[j], pcm[i]);
        }
    }
    pass->weight[ch] = w;
}

static void negative(WvPass *pass, int32_t *a, int32_t *b, unsigned count)
{
    int32_t x = pass->history[0][0];
    int32_t y = pass->history[1][0];
    int32_t w0 = pass->weight[0];
    int32_t w1 = pass->weight[1];
    int delta = pass->delta;
    if (pass->term == -1) {
        for (unsigned i = 0; i < count; i++) {
            int32_t sa = cross_weight(&w0, delta, x, a[i]);
            a[i] = sa;
            x = cross_weight(&w1, delta, sa, b[i]);
            b[i] = x;
        }
        if (count) {
            y = a[count - 1];
        }
    } else if (pass->term == -2) {
        for (unsigned i = 0; i < count; i++) {
            int32_t sb = cross_weight(&w1, delta, y, b[i]);
            b[i] = sb;
            y = cross_weight(&w0, delta, sb, a[i]);
            a[i] = y;
        }
    } else {
        for (unsigned i = 0; i < count; i++) {
            int32_t sa = cross_weight(&w0, delta, x, a[i]);
            a[i] = sa;
            x = cross_weight(&w1, delta, y, b[i]);
            b[i] = x;
            y = sa;
        }
    }
    pass->weight[0] = w0;
    pass->weight[1] = w1;
    pass->history[0][0] = x;
    pass->history[1][0] = y;
}

static inline int32_t clamp_hybrid(int32_t v, int32_t cap)
{
    return v < -cap ? -cap : v >= cap ? cap - 1 : v;
}

static inline int32_t fixup_sample(int32_t v, unsigned extra, unsigned fill, bool hybrid,
                                   int32_t cap, unsigned shift)
{
    if (extra) {
        uint32_t pad = fill == 2 ? (uint32_t)v & 1u : fill;
        v = (int32_t)((((uint32_t)v + pad) << extra) - pad);
    }
    if (hybrid) {
        v = clamp_hybrid(v, cap);
    }
    return (int32_t)((uint32_t)v << shift);
}

static void output(WvDecoder *d, unsigned count)
{
    uint32_t crc = d->crc;
    int32_t *p0 = d->pcm[0];
    int32_t *p1 = d->pcm[1];
    unsigned shift = (d->flags >> 13) & 31u;
    unsigned extra = d->extra;
    unsigned fill = d->fill;
    bool hybrid = (d->flags & WV_HYBRID) != 0;
    bool joint = (d->flags & WV_JOINT) != 0;
    bool stereo = d->channels == 2;

    if (!extra && !hybrid && !shift) {
        if (stereo && joint) {
            for (unsigned i = 0; i < count; i++) {
                int32_t a = p0[i];
                int32_t b = (int32_t)((uint32_t)p1[i] - (uint32_t)(a >> 1));
                a = (int32_t)((uint32_t)a + (uint32_t)b);
                crc = (crc * 3u + (uint32_t)a) * 3u + (uint32_t)b;
                p0[i] = a;
                p1[i] = b;
            }
        } else if (stereo) {
            for (unsigned i = 0; i < count; i++) {
                crc = (crc * 3u + (uint32_t)p0[i]) * 3u + (uint32_t)p1[i];
            }
        } else {
            for (unsigned i = 0; i < count; i++) {
                crc = crc * 3u + (uint32_t)p0[i];
            }
        }
        d->crc = crc;
        return;
    }

    int32_t cap = hybrid ? (int32_t)(1u << (((d->flags & 3u) + 1u) * 8u - 1u - shift)) : 0;
    if (!extra && hybrid && !shift) {
        if (stereo && joint) {
            for (unsigned i = 0; i < count; i++) {
                int32_t a = p0[i];
                int32_t b = (int32_t)((uint32_t)p1[i] - (uint32_t)(a >> 1));
                a = (int32_t)((uint32_t)a + (uint32_t)b);
                crc = (crc * 3u + (uint32_t)a) * 3u + (uint32_t)b;
                p0[i] = clamp_hybrid(a, cap);
                p1[i] = clamp_hybrid(b, cap);
            }
        } else if (stereo) {
            for (unsigned i = 0; i < count; i++) {
                int32_t a = p0[i];
                int32_t b = p1[i];
                crc = (crc * 3u + (uint32_t)a) * 3u + (uint32_t)b;
                p0[i] = clamp_hybrid(a, cap);
                p1[i] = clamp_hybrid(b, cap);
            }
        } else {
            for (unsigned i = 0; i < count; i++) {
                int32_t a = p0[i];
                crc = crc * 3u + (uint32_t)a;
                p0[i] = clamp_hybrid(a, cap);
            }
        }
        d->crc = crc;
        return;
    }

    if (stereo && joint) {
        for (unsigned i = 0; i < count; i++) {
            int32_t a = p0[i];
            int32_t b = (int32_t)((uint32_t)p1[i] - (uint32_t)(a >> 1));
            a = (int32_t)((uint32_t)a + (uint32_t)b);
            crc = (crc * 3u + (uint32_t)a) * 3u + (uint32_t)b;
            p0[i] = fixup_sample(a, extra, fill, hybrid, cap, shift);
            p1[i] = fixup_sample(b, extra, fill, hybrid, cap, shift);
        }
    } else if (stereo) {
        for (unsigned i = 0; i < count; i++) {
            int32_t a = p0[i];
            int32_t b = p1[i];
            crc = (crc * 3u + (uint32_t)a) * 3u + (uint32_t)b;
            p0[i] = fixup_sample(a, extra, fill, hybrid, cap, shift);
            p1[i] = fixup_sample(b, extra, fill, hybrid, cap, shift);
        }
    } else {
        for (unsigned i = 0; i < count; i++) {
            int32_t a = p0[i];
            crc = crc * 3u + (uint32_t)a;
            p0[i] = fixup_sample(a, extra, fill, hybrid, cap, shift);
        }
    }
    d->crc = crc;
}

static void decorrelate(WvDecoder *d, unsigned count)
{
    for (unsigned i = 0; i < d->terms; i++) {
        WvPass *pass = &d->pass[i];
        if (pass->term < 0) {
            negative(pass, d->pcm[0], d->pcm[1], count);
        } else {
            for (unsigned ch = 0; ch < d->channels; ch++) {
                positive(pass, ch, d->pcm[ch], count);
            }
            pass->cursor = (pass->cursor + count) & 7;
        }
    }
}

static bool unpack_words(WvDecoder *d, unsigned count)
{
    int32_t *p0 = d->pcm[0];
    int32_t *p1 = d->pcm[1];
    if ((d->flags & (WV_HYBRID | WV_BITRATE)) == 0) {
        if (d->channels == 2) {
            for (unsigned i = 0; i < count; i++) {
                p0[i] = word_lossless(d, 0);
                p1[i] = word_lossless(d, 1);
                if (d->bits.failed) {
                    return false;
                }
            }
        } else {
            for (unsigned i = 0; i < count; i++) {
                p0[i] = word_lossless(d, 0);
                if (d->bits.failed) {
                    return false;
                }
            }
        }
    } else if (d->channels == 2) {
        for (unsigned i = 0; i < count; i++) {
            p0[i] = word_hybrid(d, 0);
            p1[i] = word_hybrid(d, 1);
            if (d->bits.failed) {
                return false;
            }
        }
    } else {
        for (unsigned i = 0; i < count; i++) {
            p0[i] = word_hybrid(d, 0);
            if (d->bits.failed) {
                return false;
            }
        }
    }
    return true;
}

bool wv_unpack(WvDecoder *d, unsigned count)
{
    if (count > WV_CHUNK || !unpack_words(d, count)) {
        return false;
    }
    decorrelate(d, count);
    output(d, count);
    return true;
}
