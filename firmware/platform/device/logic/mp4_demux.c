#include "device/mp4_demux.h"

#include "codec/alac.h"
#include "core/bytes.h"

#include <stddef.h>

enum {
    BOX_HEADER = 8,
    WIDE_HEADER = 16,
    FULL_BOX = 4,
    FULL_BOX_VERSION_1 = 0x01000000,
    FTYP = 0x66747970,
    MOOV = 0x6D6F6F76,
    MVHD = 0x6D766864,
    MDHD = 0x6D646864,
    EDTS = 0x65647473,
    ELST = 0x656C7374,
    MDAT = 0x6D646174,
    TRAK = 0x7472616B,
    MDIA = 0x6D646961,
    HDLR = 0x68646C72,
    SOUN = 0x736F756E,
    MINF = 0x6D696E66,
    STBL = 0x7374626C,
    STSD = 0x73747364,
    TKHD = 0x746B6864,
    MVEX = 0x6D766578,
    TREX = 0x74726578,
    MOOF = 0x6D6F6F66,
    TRAF = 0x74726166,
    TFHD = 0x74666864,
    TFDT = 0x74666474,
    TRUN = 0x7472756E,
    TFHD_BASE = 0x000001,
    TFHD_DESCRIPTION = 0x000002,
    TFHD_DURATION = 0x000008,
    TFHD_SIZE = 0x000010,
    TFHD_SAMPLE_FLAGS = 0x000020,
    TFHD_MOOF_BASE = 0x020000,
    TRUN_DATA_OFFSET = 0x000001,
    TRUN_FIRST_FLAGS = 0x000004,
    TRUN_DURATION = 0x000100,
    TRUN_SIZE = 0x000200,
    TRUN_SAMPLE_FLAGS = 0x000400,
    FRAGMENT_TABLE_BYTES = 128,
    STTS = 0x73747473,
    STSC = 0x73747363,
    STSZ = 0x7374737A,
    STCO = 0x7374636F,
    CO64 = 0x636F3634,
    MP4A = 0x6D703461,
    ALAC = 0x616C6163,
    ESDS = 0x65736473,
    UDTA = 0x75647461,
    META = 0x6D657461,
    ILST = 0x696C7374,
    FREEFORM = 0x2D2D2D2D,
    NAME = 0x6E616D65,
    DATA = 0x64617461,
    TABLE_COUNT = 5,
    TABLE_SIZES = 2,
    TABLE_RUNS = 3,
    TABLE_CHUNKS = 4,
    ENTRY_FIXED = 28,
    ENTRY_VERSION_AT = 8,
    ENTRY_VERSION_1_EXTRA = 16,
    STSD_ENTRY_AT = 8,
    ESDS_SKIP_ES = 3,
    ESDS_SKIP_DECODER = 13,
    TAG_ES = 3,
    TAG_DECODER = 4,
    TAG_CONFIG = 5,
    AUDIO_STREAM = 0x14,
    STREAM_TYPE_BITS = 0xFC,
    AAC_LC = 2,
    AAC_PLAIN_CONFIG = 2,
    AAC_SBR = 5,
    AAC_PS = 29,
    SBR_SYNC = 0x2B7,
    PS_SYNC = 0x548,
    AAC_EXPLICIT_RATE = 15,
    SAMPLE_RATES = 13,
    ALAC_COOKIE = 24,
    ALAC_COOKIE_RATE_AT = 20,
    STTS_SCAN_LIMIT = 64,
    STSC_ENTRY_BYTES = 12,
    STSC_BATCH = 16,
    GAPLESS_TEXT_BYTES = 96,
    GAPLESS_NAME_BYTES = 8,
    MAX_DEPTH = 2
};

#ifdef ECHO_MP4_FRAGMENT_ONLY
#define MP4_READ_FLAT 0
#else
#define MP4_READ_FLAT 1
#endif

#ifdef ECHO_MP4_FLAT_ONLY
#define MP4_READ_FRAGMENTED 0
#else
#define MP4_READ_FRAGMENTED 1
#endif

static const char GAPLESS_NAME[] = "iTunSMPB";
static const uint32_t MOOV_PATH = MOOV;
static const uint32_t AAC_RATES[SAMPLE_RATES] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                                 22050, 16000, 12000, 11025, 8000,  7350};

typedef struct Mp4Box {
    uint32_t body;
    uint32_t end;
    uint32_t type;
} Mp4Box;

static bool read_bytes(FlacInput input, uint32_t offset, void *buffer, uint32_t length)
{
    return offset <= input.size && length <= input.size - offset &&
           input.read(input.context, offset, buffer, length);
}

static bool read_word(FlacInput input, uint32_t offset, uint32_t *value)
{
    uint8_t bytes[4];
    if (!read_bytes(input, offset, bytes, sizeof bytes)) {
        return false;
    }
    *value = bytes_be32(bytes);
    return true;
}

static bool read_wide_size(FlacInput input, uint32_t at, uint32_t *size)
{
    uint8_t bytes[8];
    if (!read_bytes(input, at, bytes, sizeof bytes) || bytes_be32(bytes) != 0) {
        return false;
    }
    *size = bytes_be32(bytes + 4);
    return true;
}

static bool read_box(FlacInput input, uint32_t at, uint32_t limit, Mp4Box *box)
{
    uint8_t header[BOX_HEADER];
    if (at > limit || limit - at < BOX_HEADER || !read_bytes(input, at, header, BOX_HEADER)) {
        return false;
    }
    uint32_t size = bytes_be32(header);
    uint32_t start = size == 1 ? WIDE_HEADER : BOX_HEADER;
    size = size == 0 ? limit - at : size;
    if ((size == 1 && !read_wide_size(input, at + BOX_HEADER, &size)) || size < start ||
        size > limit - at) {
        return false;
    }
    *box = (Mp4Box){.body = at + start, .end = at + size, .type = bytes_be32(header + 4)};
    return true;
}

static bool find_box(FlacInput input, const Mp4Box *parent, uint32_t skip, uint32_t type,
                     Mp4Box *box)
{
    uint32_t at = parent->body + skip;
    while (at <= parent->end && read_box(input, at, parent->end, box)) {
        if (box->type == type) {
            return true;
        }
        at = box->end;
    }
    return false;
}

static bool is_sound(FlacInput input, const Mp4Box *mdia)
{
    Mp4Box handler;
    uint32_t kind;
    return find_box(input, mdia, 0, HDLR, &handler) && read_word(input, handler.body + 8, &kind) &&
           kind == SOUN;
}

static bool find_sound(FlacInput input, const Mp4Box *moov, Mp4Box *mdia, Mp4Box *selected)
{
    uint32_t at = moov->body;
    Mp4Box trak;
    while (at <= moov->end && read_box(input, at, moov->end, &trak)) {
        if (trak.type == TRAK && find_box(input, &trak, 0, MDIA, mdia) && is_sound(input, mdia)) {
            *selected = trak;
            return true;
        }
        at = trak.end;
    }
    return false;
}

static bool find_path(FlacInput input, Mp4Box *box, const uint32_t *path, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        Mp4Box next;
        if (!find_box(input, box, index > 0 && path[index - 1] == META ? FULL_BOX : 0, path[index],
                      &next)) {
            return false;
        }
        *box = next;
    }
    return true;
}

static bool find_in_entry(FlacInput input, const Mp4Box *entry, uint32_t type, Mp4Box *box)
{
    uint8_t version[2];
    if (!read_bytes(input, entry->body + ENTRY_VERSION_AT, version, sizeof version)) {
        return false;
    }
    uint32_t skip = ENTRY_FIXED + (version[1] == 1 ? ENTRY_VERSION_1_EXTRA : 0);
    return find_box(input, entry, skip, type, box);
}

static bool descriptor_header(FlacInput input, uint32_t *at, uint32_t *tag, uint32_t *length)
{
    uint8_t byte;
    if (!read_bytes(input, *at, &byte, 1)) {
        return false;
    }
    *tag = byte;
    *at += 1;
    uint32_t size = 0;
    for (uint32_t index = 0; index < 4; index++) {
        if (!read_bytes(input, *at, &byte, 1)) {
            return false;
        }
        *at += 1;
        size = size << 7 | (byte & 0x7Fu);
        if ((byte & 0x80u) == 0) {
            *length = size;
            return true;
        }
    }
    return false;
}

static bool read_config(FlacInput input, const Mp4Box *esds, Mp4Track *track)
{
    uint32_t at = esds->body + FULL_BOX;
    uint32_t limit = esds->end;
    uint32_t tag;
    uint32_t length;
    while (at < limit && descriptor_header(input, &at, &tag, &length)) {
        if (at > limit || length > limit - at) {
            return false;
        }
        if (tag == TAG_ES || tag == TAG_DECODER) {
            uint32_t skip = tag == TAG_ES ? ESDS_SKIP_ES : ESDS_SKIP_DECODER;
            if (length < skip) {
                return false;
            }
            if (tag == TAG_DECODER) {
                uint8_t kind[2];
                if (!read_bytes(input, at, kind, sizeof kind) ||
                    (kind[0] != 0x40 && kind[0] != 0x67) ||
                    (kind[1] & STREAM_TYPE_BITS) != AUDIO_STREAM) {
                    return false;
                }
            }
            limit = at + length;
            at += skip;
        } else if (tag == TAG_CONFIG) {
            track->config_size = (uint8_t)(length < MP4_CONFIG_BYTES ? length : MP4_CONFIG_BYTES);
            return read_bytes(input, at, track->config, track->config_size);
        } else {
            return false;
        }
    }
    return false;
}

typedef struct AscBits {
    const uint8_t *bytes;
    uint32_t at;
    uint32_t end;
} AscBits;

static uint32_t asc_read(AscBits *asc, uint32_t count)
{
    if (count > asc->end - asc->at) {
        return UINT32_MAX;
    }
    uint32_t value = 0;
    for (; count != 0; count--, asc->at++) {
        value = value << 1 | ((asc->bytes[asc->at / 8] >> (7 - asc->at % 8)) & 1u);
    }
    return value;
}

typedef struct AacConfig {
    bool sbr;
    bool ps;
    bool promote_ps;
    uint32_t ext_rate;
} AacConfig;

static bool aac_extension_rate(AscBits *asc, uint32_t *out_rate)
{
    uint32_t index = asc_read(asc, 4);
    if (index != AAC_EXPLICIT_RATE) {
        if (index >= SAMPLE_RATES) {
            return false;
        }
        *out_rate = AAC_RATES[index];
        return true;
    }
    uint32_t rate = asc_read(asc, 24);
    if (rate == 0 || rate == UINT32_MAX) {
        return false;
    }
    *out_rate = rate;
    return true;
}

static bool aac_ps_tail(AscBits *asc, AacConfig *info)
{
    uint32_t left = asc->end - asc->at;
    if (left < 11) {
        return true;
    }
    uint32_t sync = asc_read(asc, 11);
    if (sync != PS_SYNC) {
        return true;
    }
    uint32_t present = asc_read(asc, 1);
    if (present > 1) {
        return false;
    }
    if (present == 1) {
        info->ps = true;
    }
    return true;
}

static bool aac_sync_extensions(AscBits *asc, AacConfig *info)
{
    uint32_t left = asc->end - asc->at;
    if (left < 11) {
        return left < 3 || asc_read(asc, left) != (uint32_t)SBR_SYNC >> (11 - left);
    }
    uint32_t sync = asc_read(asc, 11);
    if (sync == SBR_SYNC) {
        uint32_t type = asc_read(asc, 5);
        if (type == UINT32_MAX) {
            return false;
        }
        if (type != AAC_SBR && type != AAC_PS) {
            return true;
        }
        uint32_t present = asc_read(asc, 1);
        if (present > 1) {
            return false;
        }
        if (present == 1) {
            info->sbr = true;
            if (type == AAC_PS) {
                info->ps = true;
            }
            if (!aac_extension_rate(asc, &info->ext_rate)) {
                return false;
            }
            return aac_ps_tail(asc, info);
        }
        return aac_ps_tail(asc, info);
    }
    return sync != PS_SYNC || asc_read(asc, 1) == 0;
}

static bool aac_lc_core(AscBits *asc, uint32_t type, AacConfig *info)
{
    if (type == AAC_SBR || type == AAC_PS) {
        info->sbr = true;
        info->ps = type == AAC_PS;
        if (!aac_extension_rate(asc, &info->ext_rate)) {
            return false;
        }
        type = asc_read(asc, 5);
    }
    uint32_t flags = asc_read(asc, 3);
    if (type != AAC_LC || flags > 1 || (flags == 1 && asc_read(asc, 1) != 0)) {
        return false;
    }
    if (info->sbr) {
        bool had_ps = info->ps;
        if (!aac_ps_tail(asc, info)) {
            return false;
        }
        info->promote_ps = !had_ps && info->ps;
        return true;
    }
    return aac_sync_extensions(asc, info);
}

static bool aac_sbr_rate_valid(uint32_t core_rate, uint32_t ext_rate)
{
    return ext_rate <= 96000 && (ext_rate == core_rate || ext_rate == 2u * core_rate);
}

static bool decode_aac_config(Mp4Track *track)
{
    if (track->config_size < 2) {
        return false;
    }
    uint8_t *config = track->config;
    uint32_t index = (uint32_t)(config[0] & 7) << 1 | config[1] >> 7;
    uint32_t channels = (config[1] >> 3) & 15u;
    AscBits asc = {.bytes = config, .at = 13, .end = track->config_size * 8u};
    AacConfig info = {0};
    bool ok = index < SAMPLE_RATES && channels >= 1 && channels <= 2 &&
              aac_lc_core(&asc, config[0] >> 3, &info) && (!info.ps || channels == 1) &&
              (!info.sbr || aac_sbr_rate_valid(AAC_RATES[index], info.ext_rate));
    track->unsupported = !ok;
    if (track->unsupported) {
        return false;
    }
    uint32_t core_rate = AAC_RATES[index];
    if (info.sbr) {
        if (info.promote_ps) {
            config[0] = (uint8_t)(AAC_PS << 3 | (config[0] & 7u));
        }
        track->sample_rate = info.ext_rate;
        track->frame_samples = info.ext_rate == 2u * core_rate ? 2048 : 1024;
        track->channels = (uint8_t)(info.ps ? 2 : channels);
    } else {
        config[0] = (uint8_t)(AAC_LC << 3 | index >> 1);
        config[1] = (uint8_t)(index << 7 | channels << 3);
        track->config_size = AAC_PLAIN_CONFIG;
        track->sample_rate = core_rate;
        track->frame_samples = 1024;
        track->channels = (uint8_t)channels;
    }
    track->bits = 0;
    return true;
}

static bool read_aac(FlacInput input, const Mp4Box *entry, Mp4Track *track)
{
    Mp4Box esds;
    track->codec = MP4_CODEC_AAC;
    return find_in_entry(input, entry, ESDS, &esds) && read_config(input, &esds, track) &&
           decode_aac_config(track);
}

static bool read_alac(FlacInput input, const Mp4Box *entry, Mp4Track *track)
{
    Mp4Box cookie;
    track->codec = MP4_CODEC_ALAC;
    if (!find_in_entry(input, entry, ALAC, &cookie) ||
        cookie.end - cookie.body != FULL_BOX + ALAC_COOKIE ||
        !read_bytes(input, cookie.body + FULL_BOX, track->config, ALAC_COOKIE)) {
        return false;
    }
    AlacConfig config = {.frame_length = bytes_be32(track->config),
                         .sample_rate = bytes_be32(track->config + ALAC_COOKIE_RATE_AT),
                         .bit_depth = track->config[5],
                         .kb = track->config[8],
                         .channels = track->config[9]};
    track->unsupported = track->config[4] != 0 || !alac_config_supported(&config);
    if (track->unsupported) {
        return false;
    }
    track->config_size = ALAC_COOKIE;
    track->bits = config.bit_depth;
    track->channels = config.channels;
    track->sample_rate = config.sample_rate;
    track->frame_samples = config.frame_length;
    return true;
}

static bool read_codec(FlacInput input, const Mp4Box *stsd, Mp4Track *track)
{
    Mp4Box entry;
    if (!read_box(input, stsd->body + STSD_ENTRY_AT, stsd->end, &entry)) {
        return false;
    }
    if (entry.type == MP4A) {
        return read_aac(input, &entry, track);
    }
    if (MP4_READ_FLAT && entry.type == ALAC) {
        return read_alac(input, &entry, track);
    }
    track->unsupported = true;
    return false;
}

static bool sample_units(uint64_t time, uint32_t scale, uint32_t rate, uint32_t *samples)
{
    if (scale == 0 || rate == 0 || time / scale > UINT32_MAX / rate) {
        return false;
    }
    uint64_t value = time / scale * rate + time % scale * rate / scale;
    if (value > UINT32_MAX) {
        return false;
    }
    *samples = (uint32_t)value;
    return true;
}

static uint32_t time_scale(FlacInput input, const Mp4Box *parent, uint32_t type)
{
    Mp4Box box;
    uint32_t version;
    uint32_t scale;
    if (!find_box(input, parent, 0, type, &box) || box.end - box.body < 4 ||
        !read_word(input, box.body, &version) || (version >> 24) > 1) {
        return 0;
    }
    uint32_t offset = (version >> 24) == 0 ? 12 : 20;
    return box.end - box.body >= offset + 4 && read_word(input, box.body + offset, &scale) ? scale
                                                                                           : 0;
}

typedef struct TimeTable {
    uint32_t at;
    uint32_t entries;
    uint32_t scale;
} TimeTable;

static bool count_frames(FlacInput input, TimeTable table, Mp4Track *track)
{
    uint32_t delta;
    uint32_t last;
    uint64_t samples = (uint64_t)track->sample_count * track->frame_samples;
    if (samples == 0 || samples > UINT32_MAX ||
        !read_word(input, table.at + 8 * table.entries - 4, &delta) || delta == 0 ||
        !sample_units(delta, table.scale, track->sample_rate, &last)) {
        return false;
    }
    uint32_t short_by = last < track->frame_samples ? track->frame_samples - last : 0;
    track->total_samples = (uint32_t)samples - short_by;
    track->frames_counted = true;
    return true;
}

static bool add_up_timing(FlacInput input, TimeTable table, Mp4Track *track)
{
    uint32_t count;
    uint32_t delta;
    uint64_t duration = 0;
    uint32_t samples_left = track->sample_count;
    for (uint32_t index = 0; index < table.entries; index++) {
        if (!read_word(input, table.at + 8 * index, &count) ||
            !read_word(input, table.at + 8 * index + 4, &delta) || delta == 0 ||
            count > samples_left || duration > UINT64_MAX - (uint64_t)count * delta) {
            return false;
        }
        duration += (uint64_t)count * delta;
        samples_left -= count;
    }
    return samples_left == 0 &&
           sample_units(duration, table.scale, track->sample_rate, &track->total_samples);
}

static bool read_timing(FlacInput input, const Mp4Box *stts, Mp4Track *track, uint32_t scale)
{
    uint32_t entries;
    if (stts->end - stts->body < 8 || !read_word(input, stts->body + 4, &entries) || entries == 0 ||
        entries > (stts->end - stts->body - 8) / 8 || track->frame_samples == 0) {
        return false;
    }
    TimeTable table = {
        .at = stts->body + 8, .entries = entries, .scale = scale == 0 ? track->sample_rate : scale};
    if (entries <= STTS_SCAN_LIMIT && !add_up_timing(input, table, track)) {
        return false;
    }
    uint64_t frames_hold = (uint64_t)track->sample_count * track->frame_samples;
    bool short_of_frames = (uint64_t)track->total_samples + track->frame_samples < frames_hold;
    return (entries <= STTS_SCAN_LIMIT && !short_of_frames) || count_frames(input, table, track);
}

typedef struct Mp4Tables {
    Mp4Box box[TABLE_COUNT];
    uint32_t found;
} Mp4Tables;

static bool collect_tables(FlacInput input, const Mp4Box *stbl, Mp4Tables *tables)
{
    static const uint32_t TYPES[TABLE_COUNT] = {STSD, STTS, STSZ, STSC, STCO};
    Mp4Box child;
    uint32_t at = stbl->body;
    *tables = (Mp4Tables){0};
    while (read_box(input, at, stbl->end, &child)) {
        for (uint32_t index = 0; index < TABLE_COUNT; index++) {
            if (child.type == TYPES[index] || (index == TABLE_CHUNKS && child.type == CO64)) {
                tables->box[index] = child;
                tables->found |= 1u << index;
            }
        }
        at = child.end;
    }
    return tables->found == (1u << TABLE_COUNT) - 1;
}

static bool read_tables(FlacInput input, const Mp4Tables *tables, Mp4Track *track)
{
    const Mp4Box *sizes = &tables->box[TABLE_SIZES];
    const Mp4Box *runs = &tables->box[TABLE_RUNS];
    const Mp4Box *chunks = &tables->box[TABLE_CHUNKS];
    if (sizes->end - sizes->body < 12 || runs->end - runs->body < 8 ||
        chunks->end - chunks->body < 8) {
        return false;
    }
    track->wide_offsets = chunks->type == CO64;
    track->sizes_at = sizes->body + 12;
    track->runs_at = runs->body + 8;
    track->chunks_at = chunks->body + 8;
    return read_word(input, sizes->body + 4, &track->fixed_size) &&
           read_word(input, sizes->body + 8, &track->sample_count) &&
           read_word(input, runs->body + 4, &track->run_count) &&
           read_word(input, chunks->body + 4, &track->chunk_count) && track->run_count > 0 &&
           track->chunk_count > 0 &&
           (track->fixed_size != 0 || track->sample_count <= (sizes->end - track->sizes_at) / 4) &&
           track->run_count <= (runs->end - track->runs_at) / 12 &&
           track->chunk_count <= (chunks->end - track->chunks_at) / (track->wide_offsets ? 8 : 4);
}

static bool same_text(const uint8_t *bytes, const char *text)
{
    for (uint32_t index = 0; index < GAPLESS_NAME_BYTES; index++) {
        if (bytes[index] != (uint8_t)text[index]) {
            return false;
        }
    }
    return true;
}

static bool find_gapless_text(FlacInput input, const Mp4Box *moov, Mp4Box *text)
{
    static const uint32_t ILST_PATH[3] = {UDTA, META, ILST};
    Mp4Box ilst = *moov;
    Mp4Box item;
    if (!find_path(input, &ilst, ILST_PATH, 3)) {
        return false;
    }
    uint32_t at = ilst.body;
    while (read_box(input, at, ilst.end, &item)) {
        uint8_t name[GAPLESS_NAME_BYTES];
        Mp4Box label;
        if (item.type == FREEFORM && find_box(input, &item, 0, NAME, &label) &&
            read_bytes(input, label.body + FULL_BOX, name, sizeof name) &&
            same_text(name, GAPLESS_NAME)) {
            return find_box(input, &item, 0, DATA, text);
        }
        at = item.end;
    }
    return false;
}

static bool hex_value(const uint8_t *text, uint32_t length, uint32_t *at, uint32_t *value)
{
    while (*at < length && text[*at] == ' ') {
        (*at)++;
    }
    uint32_t first = *at;
    *value = 0;
    while (*at < length && text[*at] != ' ' && text[*at] != 0) {
        uint32_t byte = text[*at];
        uint32_t lower = byte | 32u;
        uint32_t digit = byte >= '0' && byte <= '9'     ? byte - '0'
                         : lower >= 'a' && lower <= 'f' ? lower - 'a' + 10
                                                        : 16;
        if (digit > 15 || *value > (UINT32_MAX - digit) / 16) {
            return false;
        }
        *value = *value << 4 | digit;
        (*at)++;
    }
    return *at > first;
}

static void read_gapless(FlacInput input, const Mp4Box *moov, Mp4Track *track)
{
    Mp4Box text;
    uint8_t bytes[GAPLESS_TEXT_BYTES];
    if (!find_gapless_text(input, moov, &text) || text.end - text.body <= 8) {
        return;
    }
    uint32_t length = text.end - text.body - 8;
    length = length < sizeof bytes ? length : (uint32_t)sizeof bytes;
    if (!read_bytes(input, text.body + 8, bytes, length)) {
        return;
    }
    uint32_t at = 0;
    uint32_t fields[4];
    for (uint32_t index = 0; index < 4; index++) {
        if (!hex_value(bytes, length, &at, &fields[index])) {
            return;
        }
    }
    uint32_t scale = 1;
    if (track->frame_samples == 2048 &&
        (uint64_t)fields[1] + fields[2] + fields[3] == (uint64_t)track->sample_count * 1024u) {
        scale = 2;
    }
    if (fields[3] != 0 && fields[1] <= track->total_samples / scale &&
        fields[3] <= (track->total_samples - fields[1] * scale) / scale) {
        track->delay = fields[1] * scale;
        track->valid_samples = fields[3] * scale;
    }
}

typedef struct EditRange {
    uint64_t duration;
    uint64_t media_time;
} EditRange;

static uint64_t big_wide(const uint8_t *bytes)
{
    return (uint64_t)bytes_be32(bytes) << 32 | bytes_be32(bytes + 4);
}

static bool read_edit(FlacInput input, const Mp4Box *trak, EditRange *edit)
{
    Mp4Box box;
    Mp4Box container;
    uint8_t bytes[28];
    if (!find_box(input, trak, 0, EDTS, &container) ||
        !find_box(input, &container, 0, ELST, &box) || box.end - box.body < 8 ||
        !read_bytes(input, box.body, bytes, 8) ||
        (bytes_be32(bytes) & ~(uint32_t)FULL_BOX_VERSION_1) != 0 || bytes_be32(bytes + 4) != 1) {
        return false;
    }
    uint32_t size = bytes[0] == 0 ? 20 : 28;
    if (box.end - box.body < size || !read_bytes(input, box.body, bytes, size) ||
        bytes_be32(bytes + size - 4) != 0x00010000) {
        return false;
    }
    edit->duration = bytes[0] == 0 ? bytes_be32(bytes + 8) : big_wide(bytes + 8);
    edit->media_time = bytes[0] == 0 ? bytes_be32(bytes + 12) : big_wide(bytes + 16);
    uint64_t limit = bytes[0] == 0 ? INT32_MAX : INT64_MAX;
    return edit->duration != 0 && edit->media_time <= limit;
}

static void read_edits(FlacInput input, const Mp4Box *moov, const Mp4Box *trak, Mp4Track *track)
{
    Mp4Box mdia;
    EditRange edit;
    uint32_t delay;
    uint32_t valid;
    if (!read_edit(input, trak, &edit) || !find_box(input, trak, 0, MDIA, &mdia) ||
        !sample_units(edit.media_time, time_scale(input, &mdia, MDHD), track->sample_rate,
                      &delay) ||
        !sample_units(edit.duration, time_scale(input, moov, MVHD), track->sample_rate, &valid) ||
        delay > track->total_samples) {
        return;
    }
    track->delay = delay;
    uint32_t available = track->total_samples - delay;
    track->valid_samples = valid < available && !track->frames_counted ? valid : available;
}

static bool track_defaults(FlacInput input, const Mp4Box *trak, const Mp4Box *mvex,
                           Mp4FragmentDefaults *defaults)
{
    Mp4Box tkhd;
    uint32_t version;
    if (!find_box(input, trak, 0, TKHD, &tkhd) || !read_word(input, tkhd.body, &version) ||
        version >> 24 > 1) {
        return false;
    }
    uint32_t id_at = version >> 24 == 0 ? 12 : 20;
    if (tkhd.end - tkhd.body < id_at + 4 ||
        !read_word(input, tkhd.body + id_at, &defaults->track_id) || defaults->track_id == 0) {
        return false;
    }
    Mp4Box trex;
    uint32_t skip = 0;
    while (find_box(input, mvex, skip, TREX, &trex)) {
        uint8_t bytes[24];
        if (trex.end - trex.body != sizeof bytes ||
            !read_bytes(input, trex.body, bytes, sizeof bytes) || bytes_be32(bytes) != 0) {
            return false;
        }
        if (bytes_be32(bytes + 4) == defaults->track_id) {
            defaults->duration = bytes_be32(bytes + 12);
            defaults->size = bytes_be32(bytes + 16);
            return bytes_be32(bytes + 8) == 1;
        }
        skip = trex.end - mvex->body;
    }
    return false;
}

static bool fragment_header(FlacInput input, const Mp4Box *box, const Mp4FragmentDefaults *defaults,
                            Mp4FragmentRun *run)
{
    uint8_t bytes[32];
    uint32_t length = box->end - box->body;
    if (length < 8 || length > sizeof bytes || !read_bytes(input, box->body, bytes, length)) {
        return false;
    }
    uint32_t flags = bytes_be32(bytes);
    const uint32_t known = TFHD_BASE | TFHD_DESCRIPTION | TFHD_DURATION | TFHD_SIZE |
                           TFHD_SAMPLE_FLAGS | TFHD_MOOF_BASE;
    if ((flags & ~known) ||
        (flags & (TFHD_BASE | TFHD_MOOF_BASE)) == (TFHD_BASE | TFHD_MOOF_BASE)) {
        return false;
    }
    uint32_t expected = 8u + 8u * ((flags & TFHD_BASE) != 0) +
                        4u * ((flags & TFHD_DESCRIPTION) != 0) +
                        4u * ((flags & TFHD_DURATION) != 0) + 4u * ((flags & TFHD_SIZE) != 0) +
                        4u * ((flags & TFHD_SAMPLE_FLAGS) != 0);
    if (length != expected) {
        return false;
    }
    uint32_t at = 8;
    if (flags & TFHD_BASE) {
        if (bytes_be32(bytes + at) != 0) {
            return false;
        }
        run->offset = bytes_be32(bytes + at + 4);
        at += 8;
    }
    if (flags & TFHD_DESCRIPTION) {
        if (bytes_be32(bytes + at) != 1) {
            return false;
        }
        at += 4;
    }
    run->duration = flags & TFHD_DURATION ? bytes_be32(bytes + at) : defaults->duration;
    at += 4u * ((flags & TFHD_DURATION) != 0);
    run->size = flags & TFHD_SIZE ? bytes_be32(bytes + at) : defaults->size;
    return true;
}

static bool fragment_table(FlacInput input, const Mp4Box *box, Mp4FragmentRun *run)
{
    uint8_t bytes[12];
    if (box->end - box->body < sizeof bytes || !read_bytes(input, box->body, bytes, sizeof bytes)) {
        return false;
    }
    uint32_t flags = bytes_be32(bytes) & 0xFFFFFF;
    const uint32_t known =
        TRUN_DATA_OFFSET | TRUN_FIRST_FLAGS | TRUN_DURATION | TRUN_SIZE | TRUN_SAMPLE_FLAGS;
    if (bytes[0] > 1 || (flags & ~known) || !(flags & TRUN_DATA_OFFSET)) {
        return false;
    }
    uint32_t delta = bytes_be32(bytes + 8);
    if (delta > INT32_MAX || delta > UINT32_MAX - run->offset) {
        return false;
    }
    run->offset += delta;
    run->count = bytes_be32(bytes + 4);
    run->durations = (flags & TRUN_DURATION) != 0;
    run->sizes = (flags & TRUN_SIZE) != 0;
    run->stride = (uint8_t)(4 * (run->durations + run->sizes + ((flags & TRUN_SAMPLE_FLAGS) != 0)));
    uint32_t header = sizeof bytes + 4u * ((flags & TRUN_FIRST_FLAGS) != 0);
    if (box->end - box->body < header) {
        return false;
    }
    run->table = box->body + header;
    return run->count != 0 && (!run->stride || run->count <= (box->end - run->table) / run->stride);
}

static bool fragment_time(FlacInput input, const Mp4Box *traf, const uint64_t *expected)
{
    Mp4Box box;
    uint8_t time[12];
    if (!expected || !find_box(input, traf, 0, TFDT, &box)) {
        return true;
    }
    const uint32_t length = box.end - box.body;
    if ((length != 8 && length != 12) || !read_bytes(input, box.body, time, length)) {
        return false;
    }
    if (length == 8) {
        return bytes_be32(time) == 0 && bytes_be32(time + 4) == *expected;
    }
    return bytes_be32(time) == 0x01000000 && big_wide(time + 4) == *expected;
}

typedef enum Mp4FragmentResult {
    MP4_FRAGMENT_END,
    MP4_FRAGMENT_READY,
    MP4_FRAGMENT_INVALID
} Mp4FragmentResult;

static Mp4FragmentResult fragment_run(FlacInput input, const Mp4FragmentDefaults *defaults,
                                      Mp4FragmentRun *run, const uint64_t *time)
{
    while (run->next < input.size) {
        Mp4Box moof;
        if (!read_box(input, run->next, input.size, &moof)) {
            return MP4_FRAGMENT_INVALID;
        }
        if (moof.type != MOOF) {
            run->next = moof.end;
            continue;
        }
        Mp4Box traf;
        uint32_t skip = 0;
        while (find_box(input, &moof, skip, TRAF, &traf)) {
            Mp4Box header;
            Mp4Box table;
            Mp4Box extra;
            uint32_t id;
            if (!find_box(input, &traf, 0, TFHD, &header) || header.end - header.body < 8 ||
                !read_word(input, header.body + 4, &id)) {
                return MP4_FRAGMENT_INVALID;
            }
            if (id != defaults->track_id) {
                skip = traf.end - moof.body;
                continue;
            }
            uint32_t flags;
            if (!read_word(input, header.body, &flags) ||
                (skip && !(flags & (TFHD_BASE | TFHD_MOOF_BASE)))) {
                return MP4_FRAGMENT_INVALID;
            }
            run->start = moof.body - BOX_HEADER;
            run->offset = run->start;
            Mp4Box mdat;
            if (!fragment_header(input, &header, defaults, run) ||
                !find_box(input, &traf, 0, TRUN, &table) ||
                find_box(input, &traf, table.end - traf.body, TRUN, &extra) ||
                !fragment_table(input, &table, run) || !fragment_time(input, &traf, time) ||
                !read_box(input, moof.end, input.size, &mdat) || mdat.type != MDAT ||
                run->offset < mdat.body || run->offset >= mdat.end) {
                return MP4_FRAGMENT_INVALID;
            }
            run->end = mdat.end;
            run->next = mdat.end;
            return MP4_FRAGMENT_READY;
        }
        run->next = moof.end;
    }
    return MP4_FRAGMENT_END;
}

static uint32_t fragment_packet_size(const Mp4FragmentRun *run, const uint8_t *entry)
{
    return run->sizes ? bytes_be32(entry + 4 * run->durations) : run->size;
}

static bool fragment_span(FlacInput input, const Mp4FragmentRun *run, uint32_t count,
                          uint32_t *offset)
{
    if (!run->sizes) {
        if (!run->size || count > (run->end - *offset) / run->size) {
            return false;
        }
        *offset += count * run->size;
        return true;
    }
    uint8_t entries[FRAGMENT_TABLE_BYTES];
    uint32_t at = run->table;
    while (count) {
        uint32_t batch = sizeof entries / run->stride;
        batch = count < batch ? count : batch;
        if (!read_bytes(input, at, entries, batch * run->stride)) {
            return false;
        }
        for (uint32_t i = 0; i < batch; i++) {
            uint32_t size = fragment_packet_size(run, entries + i * run->stride);
            if (!size || size > run->end - *offset) {
                return false;
            }
            *offset += size;
        }
        count -= batch;
        at += batch * run->stride;
    }
    return true;
}

static bool fragment_duration(FlacInput input, const Mp4FragmentRun *run, uint32_t frame,
                              uint32_t *last)
{
    if (!run->durations) {
        *last = run->duration;
        return *last && *last <= frame && (*last == frame || run->count == 1);
    }
    uint8_t entries[FRAGMENT_TABLE_BYTES];
    uint32_t count = run->count;
    uint32_t at = run->table;
    while (count) {
        uint32_t batch = sizeof entries / run->stride;
        batch = count < batch ? count : batch;
        if (!read_bytes(input, at, entries, batch * run->stride)) {
            return false;
        }
        for (uint32_t i = 0; i < batch; i++) {
            *last = bytes_be32(entries + i * run->stride);
            if (*last != frame && (!*last || *last > frame || count != i + 1)) {
                return false;
            }
        }
        count -= batch;
        at += batch * run->stride;
    }
    return true;
}

static void fragment_checkpoint(Mp4Track *track, uint32_t offset, uint32_t number, uint32_t *step)
{
    if (number & (*step - 1)) {
        return;
    }
    if (track->checkpoint_count == MP4_FRAGMENT_CHECKPOINTS) {
        track->checkpoint_count /= 2;
        for (uint32_t i = 1; i < track->checkpoint_count; i++) {
            track->checkpoints[i] = track->checkpoints[2 * i];
        }
        *step *= 2;
    }
    track->checkpoints[track->checkpoint_count++] =
        (Mp4FragmentPoint){.offset = offset, .packet = track->sample_count};
}

static bool read_fragments(FlacInput input, const Mp4Box *mvex, const Mp4Box *trak, Mp4Track *track,
                           uint32_t scale, uint32_t start)
{
    uint64_t ticks = (uint64_t)track->frame_samples * scale;
    if (track->codec != MP4_CODEC_AAC || scale == 0 || ticks % track->sample_rate ||
        ticks / track->sample_rate > UINT32_MAX ||
        !track_defaults(input, trak, mvex, &track->defaults)) {
        return false;
    }
    uint32_t frame = (uint32_t)(ticks / track->sample_rate);
    uint32_t last = frame;
    uint32_t number = 0;
    uint32_t step = 1;
    uint64_t time = 0;
    Mp4FragmentRun run = {.next = start};
    Mp4FragmentResult result;
    while ((result = fragment_run(input, &track->defaults, &run, &time)) == MP4_FRAGMENT_READY) {
        if (last != frame || run.count > UINT32_MAX / track->frame_samples - track->sample_count ||
            !fragment_duration(input, &run, frame, &last)) {
            return false;
        }
        uint32_t end = run.offset;
        if (!fragment_span(input, &run, run.count, &end) ||
            end - run.offset > UINT32_MAX - track->audio_bytes) {
            return false;
        }
        fragment_checkpoint(track, run.start, number++, &step);
        track->sample_count += run.count;
        track->audio_bytes += end - run.offset;
        time += (uint64_t)(run.count - 1) * frame + last;
    }
    return result == MP4_FRAGMENT_END && track->sample_count != 0 &&
           sample_units(time, scale, track->sample_rate, &track->total_samples);
}

bool mp4_probe(FlacInput input, Mp4Track *track)
{
    static const uint32_t TABLE_PATH[2] = {MINF, STBL};
    Mp4Box moov = {.body = 0, .end = input.size};
    Mp4Box mdia;
    Mp4Box trak;
    Mp4Box stbl;
    Mp4Tables tables;
    *track = (Mp4Track){0};
    if (!find_path(input, &moov, &MOOV_PATH, 1) || !find_sound(input, &moov, &mdia, &trak)) {
        return false;
    }
    stbl = mdia;
    uint32_t scale = time_scale(input, &mdia, MDHD);
    Mp4Box media_header;
    if ((scale == 0 && find_box(input, &mdia, 0, MDHD, &media_header)) ||
        !find_path(input, &stbl, TABLE_PATH, 2) || !collect_tables(input, &stbl, &tables) ||
        !read_codec(input, &tables.box[0], track)) {
        return false;
    }
    Mp4Box mvex;
    const Mp4Box *sizes = &tables.box[TABLE_SIZES];
    uint32_t count;
    track->fragmented = sizes->end - sizes->body >= 12 &&
                        read_word(input, sizes->body + 8, &count) && count == 0 &&
                        find_box(input, &moov, 0, MVEX, &mvex);
    if (track->fragmented) {
        if (!MP4_READ_FRAGMENTED || !read_fragments(input, &mvex, &trak, track, scale, moov.end)) {
            return false;
        }
    } else {
        if (!MP4_READ_FLAT || !read_tables(input, &tables, track) ||
            !read_timing(input, &tables.box[1], track, scale)) {
            return false;
        }
        Mp4Box root = {.end = input.size};
        Mp4Box mdat;
        track->audio_bytes = find_box(input, &root, 0, MDAT, &mdat) ? mdat.end - mdat.body : 0;
    }
    track->valid_samples = track->total_samples;
    read_edits(input, &moov, &trak, track);
    read_gapless(input, &moov, track);
    return true;
}

static bool chunk_offset(FlacInput input, const Mp4Track *track, uint32_t chunk, uint32_t *offset)
{
    if (chunk == 0 || chunk > track->chunk_count) {
        return false;
    }
    uint32_t shift = track->wide_offsets ? 3 : 2;
    if (chunk - 1 > ((UINT32_MAX - track->chunks_at) >> shift)) {
        return false;
    }
    uint32_t at = track->chunks_at + ((chunk - 1) << shift);
    if (!track->wide_offsets) {
        return read_word(input, at, offset);
    }
    uint32_t high;
    return at <= UINT32_MAX - 4 && read_word(input, at, &high) && high == 0 &&
           read_word(input, at + 4, offset);
}

typedef struct Mp4Run {
    uint32_t first;
    uint32_t samples;
} Mp4Run;

typedef struct RunBatch {
    FlacInput input;
    const Mp4Track *track;
    uint32_t start;
    uint32_t count;
    uint8_t bytes[STSC_BATCH * STSC_ENTRY_BYTES];
} RunBatch;

static bool parse_run(const uint8_t *bytes, Mp4Run *out)
{
    out->first = bytes_be32(bytes);
    out->samples = bytes_be32(bytes + 4);
    return bytes_be32(bytes + 8) == 1;
}

static bool read_run(FlacInput input, const Mp4Track *track, uint32_t run, Mp4Run *out)
{
    uint8_t bytes[STSC_ENTRY_BYTES];
    if (run > (UINT32_MAX - track->runs_at) / STSC_ENTRY_BYTES ||
        !read_bytes(input, track->runs_at + STSC_ENTRY_BYTES * run, bytes, sizeof bytes)) {
        return false;
    }
    return parse_run(bytes, out);
}

/* Batch 12-byte stsc entries on stack to avoid per-entry I/O calls during seeks. */
static bool batch_run(RunBatch *batch, uint32_t run, Mp4Run *out)
{
    if (run - batch->start >= batch->count) {
        uint32_t left = batch->track->run_count - run;
        uint32_t count = left < STSC_BATCH ? left : STSC_BATCH;
        if (run > (UINT32_MAX - batch->track->runs_at) / STSC_ENTRY_BYTES ||
            !read_bytes(batch->input, batch->track->runs_at + STSC_ENTRY_BYTES * run, batch->bytes,
                        count * STSC_ENTRY_BYTES)) {
            return false;
        }
        batch->start = run;
        batch->count = count;
    }
    return parse_run(batch->bytes + STSC_ENTRY_BYTES * (run - batch->start), out);
}

static bool run_end(FlacInput input, const Mp4Track *track, uint32_t run, uint32_t *end)
{
    if (run + 1 >= track->run_count) {
        *end = track->chunk_count + 1;
        return true;
    }
    Mp4Run next;
    if (!read_run(input, track, run + 1, &next)) {
        return false;
    }
    *end = next.first;
    return true;
}

static bool size_at(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track, uint32_t index,
                    uint32_t *size)
{
    if (track->fixed_size != 0) {
        *size = track->fixed_size;
        return true;
    }
    if (index >= track->sample_count) {
        return false;
    }
    if (index < cursor->window_first || index - cursor->window_first >= cursor->window_count) {
        uint32_t left = track->sample_count - index;
        uint32_t count = left < MP4_SIZE_WINDOW ? left : MP4_SIZE_WINDOW;
        uint8_t bytes[4 * MP4_SIZE_WINDOW];
        if (index > (UINT32_MAX - track->sizes_at) / 4 ||
            !read_bytes(input, track->sizes_at + 4 * index, bytes, 4 * count)) {
            return false;
        }
        for (uint32_t item = 0; item < count; item++) {
            cursor->window[item] = bytes_be32(bytes + 4 * item);
        }
        cursor->window_first = index;
        cursor->window_count = count;
    }
    *size = cursor->window[index - cursor->window_first];
    return true;
}

static bool find_run(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track, uint32_t sample)
{
    RunBatch batch;
    batch.input = input;
    batch.track = track;
    batch.start = 0;
    batch.count = 0;
    Mp4Run current;
    if (track->run_count == 0 || !batch_run(&batch, 0, &current) || current.first != 1) {
        return false;
    }
    uint32_t passed = 0;
    for (uint32_t run = 0; run < track->run_count; run++) {
        Mp4Run next = {.first = track->chunk_count + 1};
        if ((run + 1 < track->run_count && !batch_run(&batch, run + 1, &next)) ||
            current.samples == 0 || next.first <= current.first) {
            return false;
        }
        uint64_t span = (uint64_t)(next.first - current.first) * current.samples;
        if (sample - passed < span) {
            uint32_t into = sample - passed;
            *cursor = (Mp4Cursor){.sample = sample,
                                  .chunk = current.first + into / current.samples,
                                  .in_chunk = into % current.samples,
                                  .chunk_samples = current.samples,
                                  .run = run,
                                  .run_end = next.first};
            return true;
        }
        passed += (uint32_t)span;
        current = next;
    }
    return false;
}

static bool sample_fits(FlacInput input, const Mp4Track *track, uint32_t offset, uint32_t size)
{
    bool inside = offset <= input.size && size <= input.size - offset;
    return size <= UINT32_MAX - offset && (track->audio_bytes == 0 || inside);
}

static bool fragment_seek(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track,
                          uint32_t sample)
{
    if (sample >= track->sample_count || !track->checkpoint_count) {
        return false;
    }
    uint32_t point = track->checkpoint_count - 1;
    while (track->checkpoints[point].packet > sample && point) {
        point--;
    }
    Mp4FragmentPoint checkpoint = track->checkpoints[point];
    *cursor = (Mp4Cursor){.sample = checkpoint.packet, .fragment.run.next = checkpoint.offset};
    for (;;) {
        if (fragment_run(input, &track->defaults, &cursor->fragment.run, NULL) !=
            MP4_FRAGMENT_READY) {
            return false;
        }
        uint32_t into = sample - cursor->sample;
        if (into < cursor->fragment.run.count) {
            cursor->in_chunk = into;
            cursor->sample = sample;
            cursor->offset = cursor->fragment.run.offset;
            return fragment_span(input, &cursor->fragment.run, into, &cursor->offset);
        }
        cursor->sample += cursor->fragment.run.count;
    }
}

bool mp4_cursor_seek(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track, uint32_t sample)
{
    if (MP4_READ_FRAGMENTED && track->fragmented) {
        return fragment_seek(cursor, input, track, sample);
    }
    if (!MP4_READ_FLAT) {
        return false;
    }
    if (sample >= track->sample_count || !find_run(cursor, input, track, sample) ||
        !chunk_offset(input, track, cursor->chunk, &cursor->offset)) {
        return false;
    }
    for (uint32_t index = sample - cursor->in_chunk; index < sample; index++) {
        uint32_t size;
        if (!size_at(cursor, input, track, index, &size) ||
            !sample_fits(input, track, cursor->offset, size)) {
            return false;
        }
        cursor->offset += size;
    }
    return true;
}

static bool next_chunk(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track)
{
    cursor->chunk++;
    cursor->in_chunk = 0;
    if (cursor->chunk >= cursor->run_end && cursor->run + 1 < track->run_count) {
        Mp4Run run;
        cursor->run++;
        if (!read_run(input, track, cursor->run, &run) ||
            !run_end(input, track, cursor->run, &cursor->run_end) || run.samples == 0) {
            return false;
        }
        cursor->chunk_samples = run.samples;
    }
    return chunk_offset(input, track, cursor->chunk, &cursor->offset);
}

static bool fragment_peek_size(Mp4Cursor *cursor, FlacInput input, uint32_t *size)
{
    const Mp4FragmentRun *run = &cursor->fragment.run;
    uint32_t packet = cursor->in_chunk;
    if (!run->sizes) {
        *size = run->size;
        return true;
    }
    if (packet - cursor->window_first >= cursor->window_count) {
        uint8_t entries[FRAGMENT_TABLE_BYTES];
        uint32_t limit = sizeof entries / run->stride;
        uint32_t count = run->count - packet;
        count = count < limit ? count : limit;
        uint32_t offset = run->table + packet * run->stride;
        if (!read_bytes(input, offset, entries, count * run->stride)) {
            return false;
        }
        for (uint32_t i = 0; i < count; i++) {
            cursor->fragment.window[i] = fragment_packet_size(run, entries + i * run->stride);
        }
        cursor->window_first = packet;
        cursor->window_count = count;
    }
    *size = cursor->fragment.window[packet - cursor->window_first];
    return true;
}

static bool fragment_next(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track, uint32_t *size)
{
    Mp4FragmentRun *run = &cursor->fragment.run;
    if (cursor->in_chunk == run->count) {
        if (fragment_run(input, &track->defaults, run, NULL) != MP4_FRAGMENT_READY) {
            return false;
        }
        cursor->offset = run->offset;
        cursor->in_chunk = 0;
        cursor->window_count = 0;
    }
    if (!fragment_peek_size(cursor, input, size)) {
        return false;
    }
    cursor->in_chunk++;
    return *size != 0 && *size <= run->end - cursor->offset;
}

bool mp4_cursor_next(Mp4Cursor *cursor, FlacInput input, const Mp4Track *track, uint32_t *offset,
                     uint32_t *size)
{
    if (MP4_READ_FRAGMENTED && track->fragmented) {
        if (cursor->failed || cursor->sample >= track->sample_count) {
            return false;
        }
        if (!fragment_next(cursor, input, track, size)) {
            cursor->failed = true;
            return false;
        }
        *offset = cursor->offset;
        cursor->offset += *size;
        cursor->sample++;
        return true;
    }
    if (!MP4_READ_FLAT) {
        return false;
    }
    uint32_t sample_size;
    if (cursor->failed || cursor->sample >= track->sample_count) {
        return false;
    }
    if (!size_at(cursor, input, track, cursor->sample, &sample_size) ||
        !sample_fits(input, track, cursor->offset, sample_size)) {
        cursor->failed = true;
        return false;
    }
    *offset = cursor->offset;
    *size = sample_size;
    cursor->sample++;
    cursor->in_chunk++;
    cursor->offset += sample_size;
    if (cursor->in_chunk >= cursor->chunk_samples && cursor->sample < track->sample_count &&
        !next_chunk(cursor, input, track)) {
        cursor->failed = true;
    }
    return true;
}
