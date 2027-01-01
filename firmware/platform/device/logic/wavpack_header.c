#include "core/bytes.h"
#include "device/wavpack_track.h"

static bool valid(const WavpackHeader *h, uint32_t available)
{
    return h->bytes >= 32 && h->bytes <= available && !(h->bytes & 1) && h->frames <= 131072 &&
           h->frames <= UINT32_MAX - h->first &&
           (!h->frames ||
            ((h->flags & 0x80001880u) == 0x1800 && h->bits <= 24 &&
             ((h->flags >> 13) & 31) < h->bits && (h->flags & 0x40000004) != 0x40000004));
}

bool wavpack_header(const uint8_t *p, uint32_t available, WavpackHeader *h)
{
    static const uint32_t RATES[] = {6000,  8000,  9600,  11025, 12000, 16000, 22050,  24000,
                                     32000, 44100, 48000, 64000, 88200, 96000, 192000, 0};
    if (available < 32 || bytes_le32(p) != 0x6b707677 || bytes_le16(p + 8) < 0x402 ||
        bytes_le16(p + 8) > 0x410 || p[10] || (p[11] && bytes_le32(p + 12) != UINT32_MAX)) {
        return false;
    }
    h->mode_terms = 0;
    h->version = (uint16_t)bytes_le16(p + 8);
    h->bytes = bytes_le32(p + 4) + 8;
    h->total = bytes_le32(p + 12);
    h->first = bytes_le32(p + 16);
    h->frames = bytes_le32(p + 20);
    h->flags = bytes_le32(p + 24);
    h->crc = bytes_le32(p + 28);
    h->rate = RATES[(h->flags >> 23) & 15];
    h->channels = (h->flags & 4) ? 1 : 2;
    h->bits = (uint8_t)(((h->flags & 3) + 1) * 8);
    return valid(h, available);
}

bool wavpack_meta(const uint8_t *p, uint32_t available, WavpackMeta *m)
{
    if (available < 2) {
        return false;
    }
    m->prefix = (p[0] & 128) ? 4 : 2;
    if (m->prefix > available) {
        return false;
    }
    m->id = p[0] & 63;
    m->bytes = (unsigned)p[1] * 2;
    if (m->prefix == 4) {
        m->bytes += bytes_le16(p + 2) * 512u;
    }
    m->size = m->bytes - ((p[0] >> 6) & 1u);
    return m->size <= m->bytes && m->bytes <= available - m->prefix;
}

uint32_t wavpack_clock(const WavpackHeader *h, unsigned terms)
{
    uint32_t cost = h->channels * (210u + terms * 23u + ((h->flags & 8) ? 150u : 0u));
    if (h->rate < 8000 || h->rate > 192000 || terms > 16) {
        return 0;
    }
    uint32_t load = cost * h->rate;
    return load <= 62500000 ? 100 : load <= 125000000 ? 200 : 0;
}
