#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "library/lyrics_embed.h"

enum {
    BUFFER_BYTES = 131072
};

typedef struct Buffer {
    uint8_t bytes[BUFFER_BYTES];
    uint32_t size;
    bool fail;
} Buffer;

static Buffer file_buf;
static LyricsIndex index_file;
static LyricsEmbedSource embed_source;

static bool read_buf(void *context, uint32_t offset, void *out, uint32_t length)
{
    const Buffer *buf = context;
    if (buf->fail || offset > buf->size || length > buf->size - offset) {
        return false;
    }
    if (length > 0) {
        memcpy(out, buf->bytes + offset, length);
    }
    return true;
}

static void reset_buf(void)
{
    file_buf.size = 0;
    file_buf.fail = false;
}

static void put_bytes(const void *data, uint32_t length)
{
    CHECK(length <= BUFFER_BYTES - file_buf.size);
    memcpy(file_buf.bytes + file_buf.size, data, length);
    file_buf.size += length;
}

static void put_u8(uint8_t value)
{
    put_bytes(&value, 1);
}

static void put_be32(uint32_t value)
{
    uint8_t raw[4];
    bytes_put_be32(raw, value);
    put_bytes(raw, 4);
}

static void put_le32(uint32_t value)
{
    uint8_t raw[4];
    bytes_put_le32(raw, value);
    put_bytes(raw, 4);
}

static void put_synchsafe(uint32_t value)
{
    uint8_t raw[4] = {(uint8_t)((value >> 21) & 0x7F), (uint8_t)((value >> 14) & 0x7F),
                      (uint8_t)((value >> 7) & 0x7F), (uint8_t)(value & 0x7F)};
    put_bytes(raw, 4);
}

static uint32_t apply_unsync(const uint8_t *in, uint32_t length, uint8_t *out)
{
    uint32_t used = 0;
    for (uint32_t at = 0; at < length; at++) {
        out[used++] = in[at];
        if (in[at] == 0xFF &&
            (at + 1 == length || in[at + 1] == 0x00 || (in[at + 1] & 0xE0) == 0xE0)) {
            out[used++] = 0x00;
        }
    }
    return used;
}

static bool parse_embed(void)
{
    return lyrics_embed_parse(&index_file, &embed_source, (ByteSource){read_buf, &file_buf},
                              file_buf.size);
}

static bool read_line(uint16_t line, char *text, size_t capacity)
{
    LyricsEmbedReader reader;
    ByteSource source =
        lyrics_embed_open(&reader, &embed_source, (ByteSource){read_buf, &file_buf}, file_buf.size);
    return lyrics_text(source, &index_file.lines[line], text, capacity);
}

static void append_id3_frame(uint8_t version, const char *id, uint8_t flags, const uint8_t *body,
                             uint32_t body_len)
{
    if (version == 2) {
        put_bytes(id, 3);
        uint8_t size[3] = {(uint8_t)(body_len >> 16), (uint8_t)(body_len >> 8), (uint8_t)body_len};
        put_bytes(size, 3);
    } else {
        put_bytes(id, 4);
        if (version == 4) {
            put_synchsafe(body_len);
        } else {
            put_be32(body_len);
        }
        put_u8(0);
        put_u8(flags);
    }
    put_bytes(body, body_len);
}

static void wrap_id3(uint8_t version, uint8_t flags, const uint8_t *frames, uint32_t frames_len)
{
    put_bytes("ID3", 3);
    put_u8(version);
    put_u8(0);
    put_u8(flags);
    put_synchsafe(frames_len);
    put_bytes(frames, frames_len);
}

static void id3v2_uslt_supports_utf8_latin1_utf16le_and_utf16be(void)
{
    char line[64];

    reset_buf();
    static const uint8_t UTF8_BODY[] = "\x03"
                                       "eng"
                                       "desc\x00"
                                       "[00:01.50]Hello\n[00:03]World";
    uint8_t tag_frames[256];
    Buffer saved = file_buf;
    (void)saved;
    uint32_t start = file_buf.size;
    append_id3_frame(3, "USLT", 0, UTF8_BODY, sizeof UTF8_BODY - 1);
    uint32_t flen = file_buf.size - start;
    memcpy(tag_frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, tag_frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(2, index_file.count);
    CHECK_EQUAL(1500u, index_file.lines[0].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Hello") == 0);
    CHECK(read_line(1, line, sizeof line));
    CHECK(strcmp(line, "World") == 0);

    reset_buf();
    static const uint8_t LATIN1_BODY[] = "\x00"
                                         "fra"
                                         "\x00"
                                         "[00:02]Caf\xe9\n";
    append_id3_frame(3, "USLT", 0, LATIN1_BODY, sizeof LATIN1_BODY - 1);
    flen = file_buf.size;
    memcpy(tag_frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, tag_frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Caf\xc3\xa9") == 0);

    reset_buf();
    static const uint8_t UTF16LE_BODY[] =
        "\x01"
        "eng"
        "\xff\xfe\x00\x00"
        "\xff\xfe\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x34\x00\x5d\x00"
        "\x03\x4e\xcc\x91\x99\x99";
    append_id3_frame(3, "USLT", 0, UTF16LE_BODY, sizeof UTF16LE_BODY - 1);
    flen = file_buf.size;
    memcpy(tag_frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, tag_frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(4000u, index_file.lines[0].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "\xe4\xb8\x83\xe9\x87\x8c\xe9\xa6\x99") == 0);

    reset_buf();
    static const uint8_t UTF16BE_BODY[] =
        "\x02"
        "jpn"
        "\x00\x00"
        "\x00\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x35\x00\x5d\x59\x1c\x66\xf2";
    append_id3_frame(4, "USLT", 0, UTF16BE_BODY, sizeof UTF16BE_BODY - 1);
    flen = file_buf.size;
    memcpy(tag_frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(4, 0, tag_frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(5000u, index_file.lines[0].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "\xe5\xa4\x9c\xe6\x9b\xb2") == 0);
}

static void id3v2_handles_v23_whole_tag_and_v24_per_frame_unsync(void)
{
    char line[64];
    uint8_t raw[256];
    uint8_t unsynced[512];

    reset_buf();
    static const uint8_t UTF16LE_BODY[] =
        "\x01"
        "eng"
        "\xff\xfe\x00\x00"
        "\xff\xfe\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x32\x00\x5d\x00\x4f\x00\x4b\x00"
        "\x0a\x00\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x31\x00\x5d\x00\x48\x00\x69\x00";
    append_id3_frame(3, "USLT", 0, UTF16LE_BODY, sizeof UTF16LE_BODY - 1);
    uint32_t raw_len = file_buf.size;
    memcpy(raw, file_buf.bytes, raw_len);
    uint32_t unsync_len = apply_unsync(raw, raw_len, unsynced);
    CHECK(unsync_len > raw_len);
    reset_buf();
    wrap_id3(3, 0x80, unsynced, unsync_len);
    CHECK(parse_embed());
    CHECK_EQUAL(LYRICS_SOURCE_UNSYNC, embed_source.kind);
    CHECK_EQUAL(2, index_file.count);
    CHECK(read_line(1, line, sizeof line));
    CHECK(strcmp(line, "OK") == 0);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Hi") == 0);

    reset_buf();
    static const uint8_t V24_BODY[] = "\x00"
                                      "eng"
                                      "\x00"
                                      "[00:01]A\xff"
                                      "B\n[00:02]End";
    uint32_t decoded_len = sizeof V24_BODY - 1;
    unsync_len = apply_unsync(V24_BODY, decoded_len, unsynced);
    uint8_t frame_payload[512];
    frame_payload[0] = (uint8_t)((decoded_len >> 21) & 0x7F);
    frame_payload[1] = (uint8_t)((decoded_len >> 14) & 0x7F);
    frame_payload[2] = (uint8_t)((decoded_len >> 7) & 0x7F);
    frame_payload[3] = (uint8_t)(decoded_len & 0x7F);
    memcpy(frame_payload + 4, unsynced, unsync_len);
    append_id3_frame(4, "USLT", 0x03, frame_payload, 4 + unsync_len);
    raw_len = file_buf.size;
    memcpy(raw, file_buf.bytes, raw_len);
    reset_buf();
    wrap_id3(4, 0, raw, raw_len);
    CHECK(parse_embed());
    CHECK_EQUAL(LYRICS_SOURCE_UNSYNC, embed_source.kind);
    CHECK_EQUAL(2, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "A\xc3\xbf"
                       "B") == 0);
    CHECK(read_line(1, line, sizeof line));
    CHECK(strcmp(line, "End") == 0);
}

static void id3v2_sylt_sorts_ms_skips_mpeg_frames_and_beats_uslt(void)
{
    char line[64];
    uint8_t frames[512];

    reset_buf();
    static const uint8_t USLT_BODY[] = "\x03"
                                       "eng"
                                       "\x00"
                                       "[00:01]Fallback";
    static const uint8_t MPEG_SYLT[] = "\x03"
                                       "eng"
                                       "\x01\x01"
                                       "\x00"
                                       "SkipMe\x00\x00\x00\x00\x64";
    static const uint8_t MS_SYLT[] = "\x03"
                                     "eng"
                                     "\x02\x01"
                                     "\x00"
                                     "\r\nSecond\n\x00\x00\x00\x0b\xb8"
                                     "\n\x00\x00\x00\x07\xd0"
                                     "\nFirst\x00\x00\x00\x03\xe8"
                                     "Third\r\n\x00\x00\x00\x13\x88";
    append_id3_frame(3, "USLT", 0, USLT_BODY, sizeof USLT_BODY - 1);
    append_id3_frame(3, "SYLT", 0, MPEG_SYLT, sizeof MPEG_SYLT - 1);
    append_id3_frame(3, "SYLT", 0, MS_SYLT, sizeof MS_SYLT - 1);
    uint32_t flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(3, index_file.count);
    CHECK_EQUAL(1000u, index_file.lines[0].time_ms);
    CHECK_EQUAL(3000u, index_file.lines[1].time_ms);
    CHECK_EQUAL(5000u, index_file.lines[2].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "First") == 0);
    CHECK(read_line(1, line, sizeof line));
    CHECK(strcmp(line, "Second") == 0);
    CHECK(read_line(2, line, sizeof line));
    CHECK(strcmp(line, "Third") == 0);

    reset_buf();
    append_id3_frame(3, "SYLT", 0, MPEG_SYLT, sizeof MPEG_SYLT - 1);
    append_id3_frame(3, "USLT", 0, USLT_BODY, sizeof USLT_BODY - 1);
    flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Fallback") == 0);
}

static void put_vorbis_comment_block(const char *const *entries, uint32_t count)
{
    put_le32(4);
    put_bytes("test", 4);
    put_le32(count);
    for (uint32_t at = 0; at < count; at++) {
        uint32_t len = (uint32_t)strlen(entries[at]);
        put_le32(len);
        put_bytes(entries[at], len);
    }
}

static void flac_vorbis_comment_prefers_syncedlyrics_and_handles_prepended_id3(void)
{
    char line[64];
    const char *entries[] = {"ARTIST=Someone", "lyrics=[00:01]FromLyrics",
                             "SyncedLyrics=[00:02]FromSynced"};
    reset_buf();
    put_vorbis_comment_block(entries, 3);
    uint8_t vc[256];
    uint32_t vc_len = file_buf.size;
    memcpy(vc, file_buf.bytes, vc_len);

    reset_buf();
    static const uint8_t DUMMY_ID3[] = "\x03"
                                       "Hello";
    uint8_t id3_frame[64];
    append_id3_frame(3, "TIT2", 0, DUMMY_ID3, sizeof DUMMY_ID3 - 1);
    uint32_t flen = file_buf.size;
    memcpy(id3_frame, file_buf.bytes, flen);

    reset_buf();
    wrap_id3(3, 0, id3_frame, flen);
    put_bytes("fLaC", 4);
    uint8_t streaminfo_hdr[4] = {0x00, 0, 0, 34};
    put_bytes(streaminfo_hdr, 4);
    uint8_t zeros[34] = {0};
    put_bytes(zeros, 34);
    uint8_t vc_hdr[4] = {0x84, (uint8_t)(vc_len >> 16), (uint8_t)(vc_len >> 8), (uint8_t)vc_len};
    put_bytes(vc_hdr, 4);
    put_bytes(vc, vc_len);

    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(2000u, index_file.lines[0].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "FromSynced") == 0);
}

static void put_ogg_page(uint8_t flags, uint32_t serial, uint32_t seq, const uint8_t *body,
                         uint32_t len, bool finish_packet)
{
    uint8_t segs[255];
    uint32_t count = 0;
    uint32_t left = len;
    while (left >= 255) {
        segs[count++] = 255;
        left -= 255;
    }
    if (left > 0 || finish_packet) {
        segs[count++] = (uint8_t)left;
    }
    put_bytes("OggS", 4);
    put_u8(0);
    put_u8(flags);
    put_le32(0);
    put_le32(0);
    put_le32(serial);
    put_le32(seq);
    put_le32(0);
    put_u8((uint8_t)count);
    put_bytes(segs, count);
    put_bytes(body, len);
}

static void build_multipage_ogg(bool opus)
{
    static uint8_t packet[8192];
    uint32_t used = 0;
    if (opus) {
        memcpy(packet, "OpusTags", 8);
        used = 8;
    } else {
        memcpy(packet, "\x03vorbis", 7);
        used = 7;
    }
    bytes_put_le32(packet + used, 4);
    used += 4;
    memcpy(packet + used, "test", 4);
    used += 4;
    bytes_put_le32(packet + used, 2);
    used += 4;
    uint32_t pad_len = 600;
    bytes_put_le32(packet + used, pad_len + 4);
    used += 4;
    memcpy(packet + used, "PAD=", 4);
    used += 4;
    memset(packet + used, 'x', pad_len);
    used += pad_len;

    char lrc[2048];
    uint32_t lrc_len = 0;
    for (uint32_t at = 0; at < 40; at++) {
        lrc_len += (uint32_t)snprintf(lrc + lrc_len, sizeof lrc - lrc_len,
                                      "[00:%02u.00]Ogg Line %02u\n", at, at);
    }
    bytes_put_le32(packet + used, 7 + lrc_len);
    used += 4;
    memcpy(packet + used, "LYRICS=", 7);
    used += 7;
    memcpy(packet + used, lrc, lrc_len);
    used += lrc_len;
    if (!opus) {
        packet[used++] = 1;
    }

    reset_buf();
    uint8_t id_head[30] = {0};
    if (opus) {
        memcpy(id_head, "OpusHead", 8);
        put_ogg_page(2, 0x11223344u, 0, id_head, 19, true);
    } else {
        id_head[0] = 1;
        memcpy(id_head + 1, "vorbis", 6);
        put_ogg_page(2, 0x11223344u, 0, id_head, 30, true);
    }
    uint8_t other[16] = "otherstreamdata!";
    uint32_t pos = 0;
    uint32_t seq = 1;
    while (pos < used) {
        uint32_t chunk = used - pos > 510 ? 510 : used - pos;
        bool last = pos + chunk == used;
        put_ogg_page(pos == 0 ? 0 : 1, 0x11223344u, seq++, packet + pos, chunk, last);
        if (!last) {
            put_ogg_page(0, 0x99887766u, seq, other, sizeof other, true);
        }
        pos += chunk;
    }
}

static void ogg_vorbis_and_opus_multipage_comments_support_random_access(void)
{
    char line[64];
    for (int mode = 0; mode < 2; mode++) {
        build_multipage_ogg(mode == 1);
        CHECK(parse_embed());
        CHECK_EQUAL(LYRICS_SOURCE_OGG, embed_source.kind);
        CHECK_EQUAL(40, index_file.count);
        LyricsEmbedReader reader;
        ByteSource src = lyrics_embed_open(&reader, &embed_source,
                                           (ByteSource){read_buf, &file_buf}, file_buf.size);
        CHECK(lyrics_text(src, &index_file.lines[39], line, sizeof line));
        CHECK(strcmp(line, "Ogg Line 39") == 0);
        CHECK(lyrics_text(src, &index_file.lines[0], line, sizeof line));
        CHECK(strcmp(line, "Ogg Line 00") == 0);
        CHECK(lyrics_text(src, &index_file.lines[25], line, sizeof line));
        CHECK(strcmp(line, "Ogg Line 25") == 0);
        CHECK(lyrics_text(src, &index_file.lines[5], line, sizeof line));
        CHECK(strcmp(line, "Ogg Line 05") == 0);
    }
}

static void mp4_lyr_atom_extracts_synced_lyrics(void)
{
    char line[64];
    static const char LRC[] = "[00:01]MP4 First\n[00:05.25]MP4 Second";
    uint32_t lrc_len = sizeof LRC - 1;
    uint32_t data_size = 8 + 8 + lrc_len;
    uint32_t lyr_size = 8 + data_size;
    uint32_t ilst_size = 8 + lyr_size;
    uint32_t meta_size = 8 + 4 + ilst_size;
    uint32_t udta_size = 8 + meta_size;
    uint32_t moov_size = 8 + udta_size;

    reset_buf();
    put_be32(16);
    put_bytes("ftypM4A \x00\x00\x00\x00", 12);
    put_be32(moov_size);
    put_bytes("moov", 4);
    put_be32(udta_size);
    put_bytes("udta", 4);
    put_be32(meta_size);
    put_bytes("meta", 4);
    put_be32(0);
    put_be32(ilst_size);
    put_bytes("ilst", 4);
    put_be32(lyr_size);
    put_bytes("\xa9lyr", 4);
    put_be32(data_size);
    put_bytes("data", 4);
    put_be32(1);
    put_be32(0);
    put_bytes(LRC, lrc_len);

    CHECK(parse_embed());
    CHECK_EQUAL(LYRICS_SOURCE_SLICE, embed_source.kind);
    CHECK_EQUAL(2, index_file.count);
    CHECK_EQUAL(5250u, index_file.lines[1].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "MP4 First") == 0);
    CHECK(read_line(1, line, sizeof line));
    CHECK(strcmp(line, "MP4 Second") == 0);
}

static void apev2_footer_with_and_without_id3v1_extracts_lyrics(void)
{
    char line[64];
    static const char LRC[] = "[00:02]APE Line";
    uint32_t val_len = sizeof LRC - 1;
    uint32_t item_len = 8 + 7 + val_len;
    uint32_t tag_size = item_len + 32;

    for (int with_v1 = 0; with_v1 < 2; with_v1++) {
        reset_buf();
        put_bytes("MAC \x00\x00\x00\x00\x00\x00\x00\x00", 12);
        put_le32(val_len);
        put_le32(0);
        put_bytes("Lyrics\x00", 7);
        put_bytes(LRC, val_len);
        put_bytes("APETAGEX", 8);
        put_le32(2000);
        put_le32(tag_size);
        put_le32(1);
        put_le32(0);
        put_le32(0);
        put_le32(0);
        if (with_v1) {
            uint8_t v1[128] = {0};
            memcpy(v1, "TAG", 3);
            put_bytes(v1, sizeof v1);
        }
        CHECK(parse_embed());
        CHECK_EQUAL(1, index_file.count);
        CHECK_EQUAL(2000u, index_file.lines[0].time_ms);
        CHECK(read_line(0, line, sizeof line));
        CHECK(strcmp(line, "APE Line") == 0);
    }
}

static void wav_and_aiff_id3_chunks_extract_synced_lyrics(void)
{
    char line[64];
    static const uint8_t USLT[] = "\x03"
                                  "eng"
                                  "\x00"
                                  "[00:04]Chunked";
    uint8_t id3[128];
    uint8_t frames[64];

    reset_buf();
    append_id3_frame(3, "USLT", 0, USLT, sizeof USLT - 1);
    uint32_t flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, frames, flen);
    uint32_t id3_len = file_buf.size;
    memcpy(id3, file_buf.bytes, id3_len);

    reset_buf();
    put_bytes("RIFF", 4);
    put_le32(4 + 8 + id3_len + (id3_len & 1u));
    put_bytes("WAVE", 4);
    put_bytes("id3 ", 4);
    put_le32(id3_len);
    put_bytes(id3, id3_len);
    if (id3_len & 1u) {
        put_u8(0);
    }
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Chunked") == 0);

    reset_buf();
    put_bytes("FORM", 4);
    put_be32(4 + 8 + id3_len + (id3_len & 1u));
    put_bytes("AIFF", 4);
    put_bytes("ID3 ", 4);
    put_be32(id3_len);
    put_bytes(id3, id3_len);
    if (id3_len & 1u) {
        put_u8(0);
    }
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Chunked") == 0);
}

static void malformed_oversized_and_untimed_embedded_tags_fail_safely(void)
{
    reset_buf();
    static const uint8_t UNTIMED[] = "\x03"
                                     "eng"
                                     "\x00"
                                     "Just plain lyrics without timestamps";
    uint8_t frames[128];
    append_id3_frame(3, "USLT", 0, UNTIMED, sizeof UNTIMED - 1);
    uint32_t flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, frames, flen);
    CHECK(!parse_embed());
    CHECK_EQUAL(0, index_file.count);

    reset_buf();
    put_bytes("ID3\x03\x00\x00\x00\x00\x00\x20USLT\x00\x00\x00\x10\x00\x00\x03", 21);
    CHECK(!parse_embed());
    CHECK_EQUAL(0, index_file.count);

    reset_buf();
    static uint8_t big_uslt[LYRICS_FILE_BYTES + 16];
    big_uslt[0] = 3;
    memcpy(big_uslt + 1, "eng", 3);
    big_uslt[4] = 0;
    memcpy(big_uslt + 5, "[00:01]", 7);
    memset(big_uslt + 12, 'a', LYRICS_FILE_BYTES + 4);
    put_bytes("ID3", 3);
    put_u8(3);
    put_u8(0);
    put_u8(0);
    put_synchsafe(10 + sizeof big_uslt);
    append_id3_frame(3, "USLT", 0, big_uslt, sizeof big_uslt);
    CHECK(!parse_embed());
    CHECK_EQUAL(0, index_file.count);

    reset_buf();
    put_bytes("OggS\x00\x02\x00\x00", 8);
    CHECK(!parse_embed());
    CHECK_EQUAL(0, index_file.count);
}

static void id3v22_and_utf16_sylt_and_leading_ape_work(void)
{
    char line[64];
    uint8_t frames[256];

    reset_buf();
    static const uint8_t ULT_BODY[] = "\x00"
                                      "eng"
                                      "\x00"
                                      "[00:01]V22 Line";
    append_id3_frame(2, "ULT", 0, ULT_BODY, sizeof ULT_BODY - 1);
    uint32_t flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(2, 0, frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "V22 Line") == 0);

    reset_buf();
    static const uint8_t UTF16_SYLT[] = "\x01"
                                        "eng"
                                        "\x02\x00"
                                        "\xff\xfe\x00\x00"
                                        "\xff\xfe\x0a\x00\x48\x00\x69\x00\x00\x00\x00\x00\x07\xd0";
    append_id3_frame(3, "SYLT", 0, UTF16_SYLT, sizeof UTF16_SYLT - 1);
    flen = file_buf.size;
    memcpy(frames, file_buf.bytes, flen);
    reset_buf();
    wrap_id3(3, 0, frames, flen);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(2000u, index_file.lines[0].time_ms);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Hi") == 0);

    reset_buf();
    static const char LRC[] = "[00:03]Leading APE";
    uint32_t val_len = sizeof LRC - 1;
    uint32_t bin_item = 8 + 7 + 4;
    uint32_t txt_item = 8 + 13 + val_len;
    uint32_t tag_size = bin_item + txt_item;
    put_bytes("APETAGEX", 8);
    put_le32(2000);
    put_le32(tag_size);
    put_le32(2);
    put_le32(0x20000000u);
    put_le32(0);
    put_le32(0);
    put_le32(4);
    put_le32(2);
    put_bytes("Lyrics\x00", 7);
    put_bytes("skip", 4);
    put_le32(val_len);
    put_le32(0);
    put_bytes("SyncedLyrics\x00", 13);
    put_bytes(LRC, val_len);
    put_bytes("MAC \x00\x00\x00\x00", 8);
    CHECK(parse_embed());
    CHECK_EQUAL(1, index_file.count);
    CHECK(read_line(0, line, sizeof line));
    CHECK(strcmp(line, "Leading APE") == 0);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(id3v2_uslt_supports_utf8_latin1_utf16le_and_utf16be),
        TEST_CASE(id3v2_handles_v23_whole_tag_and_v24_per_frame_unsync),
        TEST_CASE(id3v2_sylt_sorts_ms_skips_mpeg_frames_and_beats_uslt),
        TEST_CASE(flac_vorbis_comment_prefers_syncedlyrics_and_handles_prepended_id3),
        TEST_CASE(ogg_vorbis_and_opus_multipage_comments_support_random_access),
        TEST_CASE(mp4_lyr_atom_extracts_synced_lyrics),
        TEST_CASE(apev2_footer_with_and_without_id3v1_extracts_lyrics),
        TEST_CASE(wav_and_aiff_id3_chunks_extract_synced_lyrics),
        TEST_CASE(malformed_oversized_and_untimed_embedded_tags_fail_safely),
        TEST_CASE(id3v22_and_utf16_sylt_and_leading_ape_work),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
