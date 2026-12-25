#include "library/lyrics_embed.h"

#include <stddef.h>

#include "core/bytes.h"

enum {
    CHUNK_BYTES = 64,
    ID3_HEADER_BYTES = 10,
    ID3_MAX_TAGS = 8,
    ID3_FLAG_UNSYNC = 0x80,
    ID3_FLAG_EXTENDED = 0x40,
    ID3_FLAG_FOOTER = 0x10,
    ID3_V23_SKIP = 0xC0,
    ID3_V23_GROUP = 0x20,
    ID3_V24_GROUP = 0x40,
    ID3_V24_SKIP = 0x0C,
    ID3_V24_UNSYNC = 0x02,
    ID3_V24_DLI = 0x01,
    ID3_SYLT_MS = 2,
    ID3_SYLT_LYRICS = 1,
    ID3_UNSYNC_LIMIT = LYRICS_FILE_BYTES + 1024,
    FLAC_VORBIS_COMMENT = 4,
    OGG_HEADER_BYTES = 27,
    OGG_MAX_PAGES = 512,
    MP4_ATOM_HEADER = 8,
    APE_HEADER_BYTES = 32,
    APE_VERSION = 2000,
    APE_HEADER_FLAG = 0x20000000,
    ID3V1_BYTES = 128,
    RIFF_HEADER_BYTES = 12,
    CHUNK_HEADER_BYTES = 8
};

typedef struct EmbedContext {
    ByteSource file;
    uint32_t size;
    LyricsIndex *index;
    LyricsEmbedSource *embed;
} EmbedContext;

typedef struct OggPage {
    uint32_t offset;
    uint32_t header_length;
    uint32_t body_length;
    uint32_t serial;
    uint8_t flags;
} OggPage;

typedef struct Mp4Atom {
    uint32_t offset;
    uint32_t body;
    uint32_t end;
    char type[4];
} Mp4Atom;

typedef struct Id3State {
    LyricsEmbedSource tag_desc;
    uint8_t version;
    bool whole_unsync;
    bool v24_unsync;
    bool has_sylt_other;
    bool has_uslt;
    uint8_t uslt_enc;
    LyricsEmbedSource sylt_other;
    LyricsEmbedSource uslt_desc;
} Id3State;

typedef struct Id3Frame {
    char id[4];
    uint32_t data;
    uint32_t size;
    uint8_t flags;
} Id3Frame;

typedef struct SyltCursor {
    ByteSource src;
    uint32_t limit;
    uint8_t id3_enc;
    uint8_t def_enc;
} SyltCursor;

typedef struct Candidate {
    bool has_fallback;
    LyricsEmbedSource fallback;
} Candidate;

typedef struct UnsyncSpan {
    uint8_t *out;
    uint32_t target;
    uint32_t left;
} UnsyncSpan;

typedef struct VorbisEntry {
    LyricsEmbedSource desc;
    uint32_t offset;
} VorbisEntry;

static bool same_bytes(const void *left, const char *right, uint32_t length)
{
    const uint8_t *bytes = left;
    for (uint32_t at = 0; at < length; at++) {
        if (bytes[at] != (uint8_t)right[at]) {
            return false;
        }
    }
    return true;
}

static bool same_folded(const char *text, uint32_t length, const char *lower)
{
    for (uint32_t at = 0; at < length; at++) {
        char ch = text[at];
        if (ch >= 'A' && ch <= 'Z') {
            ch = (char)(ch - 'A' + 'a');
        }
        if (lower[at] == '\0' || ch != lower[at]) {
            return false;
        }
    }
    return lower[length] == '\0';
}

static uint64_t read_be64(const uint8_t *bytes)
{
    return (uint64_t)bytes_be32(bytes) << 32 | bytes_be32(bytes + 4);
}

static uint32_t sum_bytes(const uint8_t *bytes, uint32_t count)
{
    uint32_t total = 0;
    for (uint32_t at = 0; at < count; at++) {
        total += bytes[at];
    }
    return total;
}

static bool file_read_at(const EmbedContext *ctx, uint32_t offset, void *out, uint32_t length)
{
    if (length == 0) {
        return true;
    }
    return offset <= ctx->size && length <= ctx->size - offset &&
           ctx->file.read(ctx->file.context, offset, out, length);
}

static bool ogg_read_page(ByteSource file, uint32_t size, uint32_t offset, OggPage *page)
{
    uint8_t header[OGG_HEADER_BYTES];
    uint8_t segments[255];
    if (offset > size || size - offset < OGG_HEADER_BYTES ||
        !file.read(file.context, offset, header, sizeof header) || !same_bytes(header, "OggS", 4) ||
        header[4] != 0 || (header[5] & ~7u) != 0) {
        return false;
    }
    uint32_t count = header[26];
    uint32_t header_length = OGG_HEADER_BYTES + count;
    if (size - offset < header_length ||
        !file.read(file.context, offset + OGG_HEADER_BYTES, segments, count)) {
        return false;
    }
    uint32_t body = sum_bytes(segments, count);
    if (body > size - offset - header_length) {
        return false;
    }
    *page = (OggPage){offset, header_length, body, bytes_le32(header + 14), header[5]};
    return true;
}

static uint32_t ogg_page_end(const OggPage *page)
{
    return page->offset + page->header_length + page->body_length;
}

static bool ogg_next_serial(ByteSource file, uint32_t size, uint32_t offset, OggPage *page)
{
    uint32_t serial = page->serial;
    while (offset < size) {
        if (!ogg_read_page(file, size, offset, page)) {
            return false;
        }
        if (page->serial == serial) {
            return true;
        }
        offset = ogg_page_end(page);
    }
    return false;
}

static void unsync_rewind(LyricsEmbedReader *reader)
{
    reader->raw = reader->desc.base;
    reader->decoded = 0;
    reader->after_ff = false;
}

static void unsync_consume(LyricsEmbedReader *reader, const uint8_t *chunk, uint32_t take,
                           UnsyncSpan *span)
{
    for (uint32_t at = 0; at < take && span->left > 0; at++) {
        uint8_t byte = chunk[at];
        bool dropped = reader->after_ff && byte == 0;
        reader->after_ff = !dropped && byte == 0xFF;
        if (!dropped && reader->decoded++ == span->target) {
            *span->out++ = byte;
            span->target++;
            span->left--;
        }
        reader->raw++;
    }
}

static bool unsync_read(LyricsEmbedReader *reader, uint32_t offset, uint8_t *out, uint32_t length)
{
    if (offset > reader->desc.length || length > reader->desc.length - offset) {
        return false;
    }
    UnsyncSpan span = {out, reader->desc.stream_offset + offset, length};
    if (span.target < reader->decoded) {
        unsync_rewind(reader);
    }
    uint8_t chunk[CHUNK_BYTES];
    while (span.left > 0) {
        uint32_t left = reader->desc.aux > reader->raw ? reader->desc.aux - reader->raw : 0;
        uint32_t take = left < sizeof chunk ? left : (uint32_t)sizeof chunk;
        if (take == 0 || !reader->file.read(reader->file.context, reader->raw, chunk, take)) {
            return false;
        }
        unsync_consume(reader, chunk, take, &span);
    }
    return true;
}

static bool ogg_load_first(LyricsEmbedReader *reader)
{
    OggPage page;
    if (!ogg_read_page(reader->file, reader->file_size, reader->desc.base, &page) ||
        page.serial != reader->desc.serial) {
        return false;
    }
    reader->page_offset = page.offset;
    reader->page_header = page.header_length;
    reader->page_body = page.body_length;
    reader->page_start = 0;
    reader->page_flags = page.flags;
    reader->page_loaded = true;
    return true;
}

static bool ogg_advance_page(LyricsEmbedReader *reader)
{
    if ((reader->page_flags & 4u) != 0) {
        return false;
    }
    uint32_t next = reader->page_offset + reader->page_header + reader->page_body;
    OggPage page = {.serial = reader->desc.serial};
    if (!ogg_next_serial(reader->file, reader->file_size, next, &page) || (page.flags & 2u) != 0 ||
        (page.flags & 1u) == 0) {
        return false;
    }
    reader->page_start += reader->page_body;
    reader->page_offset = page.offset;
    reader->page_header = page.header_length;
    reader->page_body = page.body_length;
    reader->page_flags = page.flags;
    return true;
}

static bool ogg_seek_pos(LyricsEmbedReader *reader, uint32_t pos)
{
    if ((!reader->page_loaded || pos < reader->page_start) && !ogg_load_first(reader)) {
        return false;
    }
    while (pos >= reader->page_start + reader->page_body) {
        if (!ogg_advance_page(reader)) {
            return false;
        }
    }
    return true;
}

static bool ogg_read(LyricsEmbedReader *reader, uint32_t offset, uint8_t *out, uint32_t length)
{
    if (offset > reader->desc.length || length > reader->desc.length - offset) {
        return false;
    }
    uint32_t pos = reader->desc.stream_offset + offset;
    while (length > 0) {
        if (!ogg_seek_pos(reader, pos)) {
            return false;
        }
        uint32_t within = pos - reader->page_start;
        uint32_t chunk = reader->page_body - within;
        chunk = chunk < length ? chunk : length;
        uint32_t file_at = reader->page_offset + reader->page_header + within;
        if (!reader->file.read(reader->file.context, file_at, out, chunk)) {
            return false;
        }
        out += chunk;
        pos += chunk;
        length -= chunk;
    }
    return true;
}

static bool embed_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    LyricsEmbedReader *reader = context;
    if (length == 0) {
        return true;
    }
    if (reader->desc.kind == LYRICS_SOURCE_SLICE) {
        return offset <= reader->desc.length && length <= reader->desc.length - offset &&
               reader->file.read(reader->file.context, reader->desc.base + offset, buffer, length);
    }
    if (reader->desc.kind == LYRICS_SOURCE_UNSYNC) {
        return unsync_read(reader, offset, buffer, length);
    }
    return reader->desc.kind == LYRICS_SOURCE_OGG && ogg_read(reader, offset, buffer, length);
}

ByteSource lyrics_embed_open(LyricsEmbedReader *reader, const LyricsEmbedSource *embed,
                             ByteSource file, uint32_t size)
{
    if (embed->kind == LYRICS_SOURCE_SIDECAR) {
        return file;
    }
    *reader =
        (LyricsEmbedReader){.file = file, .file_size = size, .desc = *embed, .raw = embed->base};
    return (ByteSource){embed_read, reader};
}

static LyricsEmbedSource sub_desc(LyricsEmbedSource parent, uint32_t offset, uint32_t length)
{
    if (parent.kind == LYRICS_SOURCE_SLICE) {
        parent.base += offset;
    } else {
        parent.stream_offset += offset;
    }
    parent.length = length;
    return parent;
}

static bool try_lrc_encoded(EmbedContext *ctx, LyricsEmbedSource desc, uint8_t encoding)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &desc, ctx->file, ctx->size);
    if (lyrics_parse_encoded(ctx->index, src, desc.length, encoding) && ctx->index->count > 0) {
        *ctx->embed = desc;
        return true;
    }
    *ctx->index = (LyricsIndex){0};
    return false;
}

static bool try_lrc_auto(EmbedContext *ctx, LyricsEmbedSource desc)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &desc, ctx->file, ctx->size);
    if (lyrics_parse(ctx->index, src, desc.length) && ctx->index->count > 0) {
        *ctx->embed = desc;
        return true;
    }
    *ctx->index = (LyricsIndex){0};
    return false;
}

static bool offer_candidate(EmbedContext *ctx, Candidate *cand, LyricsEmbedSource desc,
                            uint8_t priority)
{
    if (priority == 2 && try_lrc_auto(ctx, desc)) {
        return true;
    }
    if (priority == 1 && !cand->has_fallback && try_lrc_auto(ctx, desc)) {
        cand->fallback = desc;
        cand->has_fallback = true;
    }
    return false;
}

static uint32_t term_width(uint8_t id3_enc)
{
    return id3_enc == 1 || id3_enc == 2 ? 2u : 1u;
}

static bool find_nul(ByteSource src, uint32_t *cursor, uint32_t end, uint32_t width)
{
    uint8_t unit[2];
    uint32_t at = *cursor;
    while (at + width <= end) {
        if (!src.read(src.context, at, unit, width)) {
            return false;
        }
        if (unit[0] == 0 && (width == 1 || unit[1] == 0)) {
            *cursor = at;
            return true;
        }
        at += width;
    }
    return false;
}

static uint8_t utf16_bom_or(ByteSource src, uint32_t offset, uint32_t length, uint8_t fallback)
{
    uint8_t bom[2];
    if (length < 2 || !src.read(src.context, offset, bom, 2)) {
        return fallback;
    }
    if (bom[0] == 0xFE && bom[1] == 0xFF) {
        return LYRICS_UTF16BE;
    }
    return bom[0] == 0xFF && bom[1] == 0xFE ? LYRICS_UTF16LE : fallback;
}

static bool is_utf16_bom(ByteSource src, uint32_t offset, uint32_t length)
{
    uint8_t bom[2];
    if (length < 2 || !src.read(src.context, offset, bom, 2)) {
        return false;
    }
    return (bom[0] == 0xFE && bom[1] == 0xFF) || (bom[0] == 0xFF && bom[1] == 0xFE);
}

static uint32_t trim_trailing_nuls(ByteSource src, uint32_t start, uint32_t end, uint32_t width)
{
    uint8_t unit[2];
    while (end >= start + width && src.read(src.context, end - width, unit, width) &&
           unit[0] == 0 && (width == 1 || unit[1] == 0)) {
        end -= width;
    }
    return end;
}

static uint8_t id3_base_encoding(uint8_t id3_enc)
{
    return id3_enc == 0   ? LYRICS_LATIN1
           : id3_enc == 2 ? LYRICS_UTF16BE
           : id3_enc == 3 ? LYRICS_UTF8
                          : LYRICS_UTF16LE;
}

static bool prepare_uslt(EmbedContext *ctx, LyricsEmbedSource frame, LyricsEmbedSource *out_desc,
                         uint8_t *out_enc)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &frame, ctx->file, ctx->size);
    uint8_t head[4];
    uint32_t nul = 4;
    if (frame.length < 4 || !src.read(src.context, 0, head, 4) || head[0] > 3 ||
        !find_nul(src, &nul, frame.length, term_width(head[0]))) {
        return false;
    }
    uint32_t body = nul + term_width(head[0]);
    uint32_t end = trim_trailing_nuls(src, body, frame.length, term_width(head[0]));
    uint8_t def =
        head[0] == 1 ? utf16_bom_or(src, 4, nul - 4, LYRICS_UTF16LE) : id3_base_encoding(head[0]);
    *out_enc = head[0] == 1 ? utf16_bom_or(src, body, end - body, def) : def;
    *out_desc = sub_desc(frame, body, end - body);
    return true;
}

static bool is_newline_at(ByteSource src, uint32_t offset, uint8_t encoding)
{
    uint8_t bytes[2];
    uint32_t width = encoding == LYRICS_UTF8 || encoding == LYRICS_LATIN1 ? 1u : 2u;
    if (!src.read(src.context, offset, bytes, width)) {
        return false;
    }
    uint32_t unit = width == 1                   ? bytes[0]
                    : encoding == LYRICS_UTF16BE ? bytes_be16(bytes)
                                                 : bytes_le16(bytes);
    return unit == '\r' || unit == '\n';
}

static void add_sylt_entry(LyricsIndex *index, ByteSource src, LyricsLine raw)
{
    uint32_t width = raw.encoding == LYRICS_UTF8 || raw.encoding == LYRICS_LATIN1 ? 1u : 2u;
    uint32_t start = raw.offset;
    uint32_t end = start + raw.bytes;
    while (start + width <= end && is_newline_at(src, start, raw.encoding)) {
        start += width;
    }
    while (end >= start + width && is_newline_at(src, end - width, raw.encoding)) {
        end -= width;
    }
    if (end > start) {
        uint32_t length = end - start;
        lyrics_add_line(index, (LyricsLine){raw.time_ms, start,
                                            (uint16_t)(length > UINT16_MAX ? UINT16_MAX : length),
                                            raw.encoding});
    }
}

static LyricsLine sylt_line_for(SyltCursor *cur, uint32_t start, uint32_t nul, uint32_t time_ms)
{
    uint8_t enc = cur->def_enc;
    if (cur->id3_enc == 1 && is_utf16_bom(cur->src, start, nul - start)) {
        enc = utf16_bom_or(cur->src, start, nul - start, cur->def_enc);
        cur->def_enc = enc;
        start += 2;
    }
    uint32_t len = nul - start;
    return (LyricsLine){time_ms, start, (uint16_t)(len > UINT16_MAX ? UINT16_MAX : len), enc};
}

static bool parse_sylt_entries(LyricsIndex *index, SyltCursor *cur, uint32_t cursor)
{
    uint32_t width = term_width(cur->id3_enc);
    uint8_t ts[4];
    while (cursor < cur->limit) {
        uint32_t nul = cursor;
        if (!find_nul(cur->src, &nul, cur->limit, width) || cur->limit - nul < width + 4 ||
            !cur->src.read(cur->src.context, nul + width, ts, 4)) {
            return false;
        }
        add_sylt_entry(index, cur->src, sylt_line_for(cur, cursor, nul, bytes_be32(ts)));
        cursor = nul + width + 4;
    }
    return index->count > 0;
}

static bool parse_sylt(EmbedContext *ctx, LyricsEmbedSource frame)
{
    *ctx->index = (LyricsIndex){0};
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &frame, ctx->file, ctx->size);
    uint8_t head[6];
    uint32_t nul = 6;
    if (frame.length < 6 || frame.length > LYRICS_FILE_BYTES ||
        !src.read(src.context, 0, head, 6) || head[0] > 3 || head[4] != ID3_SYLT_MS ||
        head[5] > 2 || !find_nul(src, &nul, frame.length, term_width(head[0]))) {
        return false;
    }
    uint8_t def =
        head[0] == 1 ? utf16_bom_or(src, 6, nul - 6, LYRICS_UTF16LE) : id3_base_encoding(head[0]);
    SyltCursor cur = {src, frame.length, head[0], def};
    if (parse_sylt_entries(ctx->index, &cur, nul + term_width(head[0]))) {
        *ctx->embed = frame;
        return true;
    }
    *ctx->index = (LyricsIndex){0};
    return false;
}

static bool synchsafe_valid(const uint8_t *bytes)
{
    return ((bytes[0] | bytes[1] | bytes[2] | bytes[3]) & 0x80) == 0;
}

static uint8_t v24_boundary_rank(ByteSource src, uint32_t limit, uint32_t offset)
{
    if (offset >= limit) {
        return offset == limit ? 2 : 0;
    }
    uint8_t next[4];
    uint32_t wanted = limit - offset < 4 ? limit - offset : 4;
    if (!src.read(src.context, offset, next, wanted)) {
        return 0;
    }
    bool zero = true;
    bool valid_id = wanted == 4 && limit - offset >= ID3_HEADER_BYTES;
    for (uint32_t at = 0; at < wanted; at++) {
        zero &= next[at] == 0;
        valid_id &= (next[at] >= 'A' && next[at] <= 'Z') || (next[at] >= '0' && next[at] <= '9');
    }
    return valid_id ? 2 : zero ? 1 : 0;
}

static uint32_t id3_frame_size(ByteSource src, const Id3State *state, const uint8_t *header,
                               uint32_t data)
{
    if (state->version == 2) {
        return (uint32_t)header[3] << 16 | (uint32_t)header[4] << 8 | header[5];
    }
    uint32_t raw = bytes_be32(header + 4);
    if (state->version != 4 || !synchsafe_valid(header + 4)) {
        return raw;
    }
    uint32_t sync = bytes_synchsafe(header + 4);
    uint32_t limit = state->tag_desc.length;
    if (sync != raw && raw <= limit - data &&
        v24_boundary_rank(src, limit, data + raw) > v24_boundary_rank(src, limit, data + sync)) {
        return raw;
    }
    return sync;
}

static uint32_t count_unsync_bytes(const EmbedContext *ctx, uint32_t start, uint32_t end,
                                   uint32_t cap)
{
    uint8_t chunk[CHUNK_BYTES];
    uint32_t decoded = 0;
    bool after_ff = false;
    for (uint32_t at = start; at < end;) {
        uint32_t take = end - at < sizeof chunk ? end - at : (uint32_t)sizeof chunk;
        if (!file_read_at(ctx, at, chunk, take)) {
            return UINT32_MAX;
        }
        for (uint32_t idx = 0; idx < take; idx++) {
            bool dropped = after_ff && chunk[idx] == 0;
            after_ff = !dropped && chunk[idx] == 0xFF;
            if (!dropped && ++decoded > cap) {
                return decoded;
            }
        }
        at += take;
    }
    return decoded;
}

static bool id3_frame_skip(const Id3State *state, uint8_t flags, uint32_t *skip, bool *unsync)
{
    *skip = 0;
    *unsync = false;
    if (state->version == 3) {
        if ((flags & ID3_V23_SKIP) != 0) {
            return false;
        }
        *skip = (flags & ID3_V23_GROUP) != 0 ? 1u : 0u;
    } else if (state->version == 4) {
        if ((flags & ID3_V24_SKIP) != 0) {
            return false;
        }
        *skip = ((flags & ID3_V24_GROUP) != 0 ? 1u : 0u) + ((flags & ID3_V24_DLI) != 0 ? 4u : 0u);
        *unsync = (flags & ID3_V24_UNSYNC) != 0 || state->v24_unsync;
    }
    return true;
}

static bool make_unsync_desc(const EmbedContext *ctx, uint32_t file_off, uint32_t length,
                             LyricsEmbedSource *out)
{
    uint32_t decoded = count_unsync_bytes(ctx, file_off, file_off + length, ID3_UNSYNC_LIMIT);
    if (decoded == UINT32_MAX || decoded > ID3_UNSYNC_LIMIT) {
        return false;
    }
    *out = (LyricsEmbedSource){.kind = LYRICS_SOURCE_UNSYNC,
                               .base = file_off,
                               .length = decoded,
                               .aux = file_off + length};
    return true;
}

static bool build_id3_frame_desc(const EmbedContext *ctx, const Id3State *state,
                                 const Id3Frame *frame, LyricsEmbedSource *out)
{
    uint32_t skip = 0;
    bool per_frame_unsync = false;
    if (!id3_frame_skip(state, frame->flags, &skip, &per_frame_unsync) || skip > frame->size) {
        return false;
    }
    uint32_t offset = frame->data + skip;
    uint32_t length = frame->size - skip;
    if (state->whole_unsync) {
        *out = sub_desc(state->tag_desc, offset, length);
        return true;
    }
    uint32_t file_off = state->tag_desc.base + offset;
    if (per_frame_unsync) {
        return make_unsync_desc(ctx, file_off, length, out);
    }
    *out = (LyricsEmbedSource){.kind = LYRICS_SOURCE_SLICE, .base = file_off, .length = length};
    return true;
}

static bool handle_id3_sylt(EmbedContext *ctx, Id3State *state, LyricsEmbedSource desc)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &desc, ctx->file, ctx->size);
    uint8_t head[6];
    if (desc.length < 6 || !src.read(src.context, 0, head, 6) || head[4] != ID3_SYLT_MS ||
        head[5] > 2) {
        return false;
    }
    if (head[5] == ID3_SYLT_LYRICS) {
        return parse_sylt(ctx, desc);
    }
    if (!state->has_sylt_other) {
        state->sylt_other = desc;
        state->has_sylt_other = true;
    }
    return false;
}

static bool handle_id3_frame(EmbedContext *ctx, Id3State *state, const Id3Frame *frame)
{
    bool is_sylt =
        state->version == 2 ? same_bytes(frame->id, "SLT", 3) : same_bytes(frame->id, "SYLT", 4);
    bool is_uslt =
        state->version == 2 ? same_bytes(frame->id, "ULT", 3) : same_bytes(frame->id, "USLT", 4);
    LyricsEmbedSource desc;
    if ((!is_sylt && (!is_uslt || state->has_uslt)) ||
        !build_id3_frame_desc(ctx, state, frame, &desc)) {
        return false;
    }
    if (is_sylt) {
        return handle_id3_sylt(ctx, state, desc);
    }
    LyricsEmbedSource text_desc;
    uint8_t enc = 0;
    if (prepare_uslt(ctx, desc, &text_desc, &enc) && try_lrc_encoded(ctx, text_desc, enc)) {
        state->uslt_desc = text_desc;
        state->uslt_enc = enc;
        state->has_uslt = true;
    }
    return false;
}

static uint32_t id3_extended_size(EmbedContext *ctx, const Id3State *state)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &state->tag_desc, ctx->file, ctx->size);
    uint8_t raw[4];
    if (state->tag_desc.length < 4 || !src.read(src.context, 0, raw, 4)) {
        return UINT32_MAX;
    }
    return state->version == 4 ? bytes_synchsafe(raw) : bytes_be32(raw) + 4;
}

static bool read_id3_frame_hdr(ByteSource src, const Id3State *state, uint32_t cursor,
                               Id3Frame *frame)
{
    uint32_t hdr_size = state->version == 2 ? 6u : ID3_HEADER_BYTES;
    uint8_t hdr[ID3_HEADER_BYTES];
    if (cursor > state->tag_desc.length || state->tag_desc.length - cursor < hdr_size ||
        !src.read(src.context, cursor, hdr, hdr_size) || hdr[0] == 0) {
        return false;
    }
    uint32_t data = cursor + hdr_size;
    uint32_t size = id3_frame_size(src, state, hdr, data);
    if (size > state->tag_desc.length - data) {
        return false;
    }
    *frame = (Id3Frame){{(char)hdr[0], (char)hdr[1], (char)hdr[2], (char)hdr[3]},
                        data,
                        size,
                        state->version == 2 ? 0 : hdr[9]};
    return true;
}

static bool scan_id3_tag(EmbedContext *ctx, Id3State *state, uint32_t cursor)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &state->tag_desc, ctx->file, ctx->size);
    Id3Frame frame;
    while (read_id3_frame_hdr(src, state, cursor, &frame)) {
        if (handle_id3_frame(ctx, state, &frame)) {
            return true;
        }
        cursor = frame.data + frame.size;
    }
    if (state->has_sylt_other && parse_sylt(ctx, state->sylt_other)) {
        return true;
    }
    return state->has_uslt && try_lrc_encoded(ctx, state->uslt_desc, state->uslt_enc);
}

static Id3State make_id3_state(const uint8_t *header, uint32_t body_start, uint32_t body_len)
{
    bool whole = header[3] < 4 && (header[5] & ID3_FLAG_UNSYNC) != 0;
    return (Id3State){.tag_desc = {.kind = whole ? LYRICS_SOURCE_UNSYNC : LYRICS_SOURCE_SLICE,
                                   .base = body_start,
                                   .length = body_len,
                                   .aux = body_start + body_len},
                      .version = header[3],
                      .whole_unsync = whole,
                      .v24_unsync = header[3] == 4 && (header[5] & ID3_FLAG_UNSYNC) != 0};
}

static bool parse_id3_at(EmbedContext *ctx, uint32_t offset, uint32_t limit, uint32_t *next_out)
{
    uint8_t header[ID3_HEADER_BYTES];
    if (offset > limit || limit - offset < ID3_HEADER_BYTES ||
        !file_read_at(ctx, offset, header, sizeof header) || !same_bytes(header, "ID3", 3) ||
        header[3] < 2 || header[3] > 4 || !synchsafe_valid(header + 6)) {
        return false;
    }
    uint32_t size = bytes_synchsafe(header + 6);
    uint32_t body = offset + ID3_HEADER_BYTES;
    uint32_t footer = header[3] == 4 && (header[5] & ID3_FLAG_FOOTER) != 0 ? ID3_HEADER_BYTES : 0;
    uint32_t avail = limit - body;
    *next_out = size <= avail && footer <= avail - size ? body + size + footer : limit;
    Id3State state = make_id3_state(header, body, size < avail ? size : avail);
    uint32_t cursor = state.version >= 3 && (header[5] & ID3_FLAG_EXTENDED) != 0
                          ? id3_extended_size(ctx, &state)
                          : 0;
    return cursor <= state.tag_desc.length && scan_id3_tag(ctx, &state, cursor);
}

static uint32_t skip_id3_prefix(const EmbedContext *ctx)
{
    uint32_t offset = 0;
    uint8_t header[ID3_HEADER_BYTES];
    for (uint32_t tags = 0; tags < ID3_MAX_TAGS; tags++) {
        if (!file_read_at(ctx, offset, header, sizeof header) || !same_bytes(header, "ID3", 3) ||
            header[3] < 2 || header[3] > 4 || !synchsafe_valid(header + 6)) {
            break;
        }
        uint32_t size = bytes_synchsafe(header + 6);
        uint32_t footer =
            header[3] == 4 && (header[5] & ID3_FLAG_FOOTER) != 0 ? ID3_HEADER_BYTES : 0;
        uint32_t avail = ctx->size - offset - ID3_HEADER_BYTES;
        if (size > avail || footer > avail - size) {
            break;
        }
        offset += ID3_HEADER_BYTES + size + footer;
    }
    return offset;
}

static bool try_id3_prefix(EmbedContext *ctx, uint32_t id3_end)
{
    uint32_t offset = 0;
    for (uint32_t tags = 0; tags < ID3_MAX_TAGS && offset < id3_end; tags++) {
        uint32_t next = offset;
        if (parse_id3_at(ctx, offset, id3_end, &next)) {
            return true;
        }
        if (next <= offset) {
            break;
        }
        offset = next;
    }
    return false;
}

static uint8_t vorbis_key_priority(const uint8_t *prefix, uint32_t length, uint32_t *key_len)
{
    for (uint32_t at = 0; at < length; at++) {
        if (prefix[at] == '=') {
            *key_len = at;
            if (same_folded((const char *)prefix, at, "syncedlyrics")) {
                return 2;
            }
            return same_folded((const char *)prefix, at, "lyrics") ? 1 : 0;
        }
    }
    return 0;
}

static bool check_vorbis_entry(EmbedContext *ctx, Candidate *cand, ByteSource src,
                               VorbisEntry entry)
{
    uint8_t head[16];
    uint32_t take = entry.desc.length < sizeof head ? entry.desc.length : (uint32_t)sizeof head;
    uint32_t key_len = 0;
    if (!src.read(src.context, entry.offset, head, take)) {
        return false;
    }
    uint8_t prio = vorbis_key_priority(head, take, &key_len);
    if (prio == 0) {
        return false;
    }
    LyricsEmbedSource val = sub_desc(entry.desc, key_len + 1, entry.desc.length - key_len - 1);
    return offer_candidate(ctx, cand, val, prio);
}

static bool scan_vorbis_entries(EmbedContext *ctx, LyricsEmbedSource block, ByteSource src,
                                uint32_t cursor)
{
    uint8_t word[4];
    if (block.length - cursor < 4 || !src.read(src.context, cursor, word, 4)) {
        return false;
    }
    uint32_t count = bytes_le32(word);
    Candidate cand = {0};
    for (cursor += 4; count > 0 && block.length - cursor >= 4; count--) {
        uint32_t len = src.read(src.context, cursor, word, 4) ? bytes_le32(word) : UINT32_MAX;
        cursor += 4;
        if (len > block.length - cursor) {
            break;
        }
        VorbisEntry entry = {sub_desc(block, cursor, len), cursor};
        if (check_vorbis_entry(ctx, &cand, src, entry)) {
            return true;
        }
        cursor += len;
    }
    return cand.has_fallback && try_lrc_auto(ctx, cand.fallback);
}

static bool scan_vorbis_comment(EmbedContext *ctx, LyricsEmbedSource block)
{
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &block, ctx->file, ctx->size);
    uint8_t word[4];
    if (block.length < 8 || !src.read(src.context, 0, word, 4)) {
        return false;
    }
    uint32_t vendor = bytes_le32(word);
    return vendor <= block.length - 8 && scan_vorbis_entries(ctx, block, src, 4 + vendor);
}

static bool try_flac(EmbedContext *ctx, uint32_t offset)
{
    uint8_t header[4];
    if (!file_read_at(ctx, offset, header, 4) || !same_bytes(header, "fLaC", 4)) {
        return false;
    }
    uint32_t cursor = offset + 4;
    for (bool last = false; !last && file_read_at(ctx, cursor, header, 4);) {
        last = (header[0] & 0x80) != 0;
        uint32_t len = (uint32_t)header[1] << 16 | (uint32_t)header[2] << 8 | header[3];
        uint32_t body = cursor + 4;
        if (len > ctx->size - body) {
            return false;
        }
        LyricsEmbedSource desc = {.kind = LYRICS_SOURCE_SLICE, .base = body, .length = len};
        if ((header[0] & 0x7F) == FLAC_VORBIS_COMMENT && scan_vorbis_comment(ctx, desc)) {
            return true;
        }
        cursor = body + len;
    }
    return false;
}

static int ogg_lacing_step(const uint8_t *segs, uint32_t count, uint32_t *total)
{
    for (uint32_t at = 0; at < count; at++) {
        if (*total > UINT32_MAX - segs[at]) {
            return -1;
        }
        *total += segs[at];
        if (segs[at] < 255) {
            return 1;
        }
    }
    return 0;
}

static bool ogg_packet_length(const EmbedContext *ctx, const OggPage *start, uint32_t *length_out)
{
    OggPage page = *start;
    uint32_t total = 0;
    uint8_t segs[255];
    for (uint32_t pages = 0; pages < OGG_MAX_PAGES; pages++) {
        uint32_t count = page.header_length - OGG_HEADER_BYTES;
        if (!file_read_at(ctx, page.offset + OGG_HEADER_BYTES, segs, count)) {
            return false;
        }
        int state = ogg_lacing_step(segs, count, &total);
        if (state != 0) {
            *length_out = total;
            return state > 0;
        }
        if ((page.flags & 4u) != 0 ||
            !ogg_next_serial(ctx->file, ctx->size, ogg_page_end(&page), &page) ||
            (page.flags & 2u) != 0 || (page.flags & 1u) == 0) {
            return false;
        }
    }
    return false;
}

static uint32_t ogg_comment_magic(const uint8_t *id, const char **magic)
{
    if (same_bytes(id, "\x01vorbis", 7)) {
        *magic = "\x03vorbis";
        return 7;
    }
    if (same_bytes(id, "OpusHead", 8)) {
        *magic = "OpusTags";
        return 8;
    }
    return 0;
}

static bool try_ogg(EmbedContext *ctx)
{
    OggPage first;
    uint8_t id[8];
    const char *magic = NULL;
    if (!ogg_read_page(ctx->file, ctx->size, 0, &first) || (first.flags & 4u) != 0 ||
        first.body_length < 19 || !file_read_at(ctx, first.header_length, id, sizeof id)) {
        return false;
    }
    uint32_t prefix = ogg_comment_magic(id, &magic);
    OggPage page = {.serial = first.serial};
    uint32_t pkt_len = 0;
    if (prefix == 0 || !ogg_next_serial(ctx->file, ctx->size, ogg_page_end(&first), &page) ||
        (page.flags & 3u) != 0 || !ogg_packet_length(ctx, &page, &pkt_len) || pkt_len < prefix) {
        return false;
    }
    LyricsEmbedSource pkt = {
        .kind = LYRICS_SOURCE_OGG, .base = page.offset, .length = pkt_len, .serial = first.serial};
    LyricsEmbedReader reader;
    ByteSource src = lyrics_embed_open(&reader, &pkt, ctx->file, ctx->size);
    return src.read(src.context, 0, id, prefix) && same_bytes(id, magic, prefix) &&
           scan_vorbis_comment(ctx, sub_desc(pkt, prefix, pkt_len - prefix));
}

static bool mp4_atom_size(const EmbedContext *ctx, uint32_t offset, uint32_t limit, Mp4Atom *atom)
{
    uint64_t size = atom->end;
    if (size == 1) {
        uint8_t ext[8];
        if (limit - atom->body < 8 || !file_read_at(ctx, atom->body, ext, 8)) {
            return false;
        }
        size = read_be64(ext);
        atom->body += 8;
    } else if (size == 0) {
        size = limit - offset;
    }
    if (size < atom->body - offset || size > limit - offset) {
        return false;
    }
    atom->end = offset + (uint32_t)size;
    return true;
}

static bool mp4_atom_bounds(const EmbedContext *ctx, uint32_t offset, uint32_t limit, Mp4Atom *atom)
{
    uint8_t header[MP4_ATOM_HEADER];
    if (offset > limit || limit - offset < MP4_ATOM_HEADER ||
        !file_read_at(ctx, offset, header, sizeof header)) {
        return false;
    }
    *atom = (Mp4Atom){offset,
                      offset + MP4_ATOM_HEADER,
                      bytes_be32(header),
                      {(char)header[4], (char)header[5], (char)header[6], (char)header[7]}};
    return mp4_atom_size(ctx, offset, limit, atom);
}

static bool mp4_find_child(const EmbedContext *ctx, const Mp4Atom *parent, const char *type,
                           Mp4Atom *found)
{
    uint32_t cursor = parent->body;
    Mp4Atom atom;
    while (mp4_atom_bounds(ctx, cursor, parent->end, &atom)) {
        if (same_bytes(atom.type, type, 4)) {
            *found = atom;
            return true;
        }
        cursor = atom.end;
    }
    return false;
}

static bool mp4_is_top_box(const char *type)
{
    return same_bytes(type, "ftyp", 4) || same_bytes(type, "moov", 4) ||
           same_bytes(type, "free", 4) || same_bytes(type, "wide", 4) ||
           same_bytes(type, "mdat", 4) || same_bytes(type, "skip", 4);
}

static bool mp4_try_lyr(EmbedContext *ctx, const Mp4Atom *lyr)
{
    uint32_t cursor = lyr->body;
    Mp4Atom data;
    while (mp4_atom_bounds(ctx, cursor, lyr->end, &data)) {
        uint8_t head[8];
        if (same_bytes(data.type, "data", 4) && data.end - data.body > 8 &&
            file_read_at(ctx, data.body, head, sizeof head)) {
            uint32_t type = bytes_be32(head) & 0xFFFFFFu;
            LyricsEmbedSource desc = {.kind = LYRICS_SOURCE_SLICE,
                                      .base = data.body + 8,
                                      .length = data.end - data.body - 8};
            if (type == 2 ? try_lrc_encoded(ctx, desc, LYRICS_UTF16BE)
                          : (type == 0 || type == 1) && try_lrc_auto(ctx, desc)) {
                return true;
            }
        }
        cursor = data.end;
    }
    return false;
}

static bool mp4_scan_ilst(EmbedContext *ctx, const Mp4Atom *ilst)
{
    uint32_t cursor = ilst->body;
    Mp4Atom item;
    while (mp4_atom_bounds(ctx, cursor, ilst->end, &item)) {
        if (same_bytes(item.type, "\xa9lyr", 4) && mp4_try_lyr(ctx, &item)) {
            return true;
        }
        cursor = item.end;
    }
    return false;
}

static bool try_mp4(EmbedContext *ctx)
{
    Mp4Atom first;
    Mp4Atom moov;
    Mp4Atom udta;
    Mp4Atom meta;
    Mp4Atom ilst;
    Mp4Atom root = {.offset = 0, .body = 0, .end = ctx->size};
    if (!mp4_atom_bounds(ctx, 0, ctx->size, &first) || !mp4_is_top_box(first.type) ||
        !mp4_find_child(ctx, &root, "moov", &moov) || !mp4_find_child(ctx, &moov, "udta", &udta) ||
        !mp4_find_child(ctx, &udta, "meta", &meta) || meta.end - meta.body < 4) {
        return false;
    }
    Mp4Atom meta_body = {.body = meta.body + 4, .end = meta.end};
    return mp4_find_child(ctx, &meta_body, "ilst", &ilst) && mp4_scan_ilst(ctx, &ilst);
}

static bool ape_footer_at(const EmbedContext *ctx, uint32_t end, uint8_t *footer)
{
    return end >= APE_HEADER_BYTES &&
           file_read_at(ctx, end - APE_HEADER_BYTES, footer, APE_HEADER_BYTES) &&
           same_bytes(footer, "APETAGEX", 8) && bytes_le32(footer + 8) == APE_VERSION;
}

static uint8_t ape_key_priority(const char *key, uint32_t len, uint32_t capacity)
{
    if (len > capacity) {
        return 0;
    }
    return same_folded(key, len, "syncedlyrics") ? 2 : same_folded(key, len, "lyrics") ? 1 : 0;
}

static bool ape_read_key(const EmbedContext *ctx, uint32_t *cursor, uint32_t end, uint8_t *priority)
{
    char key[16];
    uint32_t len = 0;
    for (uint32_t at = *cursor; at < end; at++) {
        uint8_t byte = 0;
        if (!file_read_at(ctx, at, &byte, 1)) {
            return false;
        }
        if (byte == 0) {
            *cursor = at + 1;
            *priority = ape_key_priority(key, len, sizeof key);
            return true;
        }
        if (len < sizeof key) {
            key[len] = (char)byte;
        }
        len++;
    }
    return false;
}

static bool scan_ape_items(EmbedContext *ctx, uint32_t cursor, uint32_t end, uint32_t count)
{
    Candidate cand = {0};
    uint8_t head[8];
    for (; count > 0 && end - cursor >= 8; count--) {
        if (!file_read_at(ctx, cursor, head, sizeof head)) {
            break;
        }
        uint32_t size = bytes_le32(head);
        uint32_t val_off = cursor + 8;
        uint8_t prio = 0;
        if (!ape_read_key(ctx, &val_off, end, &prio) || size > end - val_off) {
            break;
        }
        LyricsEmbedSource desc = {.kind = LYRICS_SOURCE_SLICE, .base = val_off, .length = size};
        if ((bytes_le32(head + 4) & 6u) == 0 && prio > 0 &&
            offer_candidate(ctx, &cand, desc, prio)) {
            return true;
        }
        cursor = val_off + size;
    }
    return cand.has_fallback && try_lrc_auto(ctx, cand.fallback);
}

static bool try_ape_footer(EmbedContext *ctx)
{
    uint8_t footer[APE_HEADER_BYTES];
    uint32_t end = ctx->size;
    if (!ape_footer_at(ctx, end, footer)) {
        if (end < ID3V1_BYTES || !ape_footer_at(ctx, end - ID3V1_BYTES, footer)) {
            return false;
        }
        end -= ID3V1_BYTES;
    }
    uint32_t tag_size = bytes_le32(footer + 12);
    uint32_t count = bytes_le32(footer + 16);
    if (tag_size < APE_HEADER_BYTES || tag_size > end) {
        return false;
    }
    return scan_ape_items(ctx, end - tag_size, end - APE_HEADER_BYTES, count);
}

static bool try_ape_header(EmbedContext *ctx, uint32_t offset)
{
    uint8_t head[APE_HEADER_BYTES];
    if (!file_read_at(ctx, offset, head, sizeof head) || !same_bytes(head, "APETAGEX", 8) ||
        bytes_le32(head + 8) != APE_VERSION ||
        (bytes_le32(head + 20) & (uint32_t)APE_HEADER_FLAG) == 0) {
        return false;
    }
    uint32_t tag_size = bytes_le32(head + 12);
    if (tag_size > ctx->size - offset - APE_HEADER_BYTES) {
        return false;
    }
    uint32_t end = offset + APE_HEADER_BYTES + tag_size;
    uint8_t tail[APE_HEADER_BYTES];
    uint32_t items_end = tag_size >= APE_HEADER_BYTES && ape_footer_at(ctx, end, tail)
                             ? end - APE_HEADER_BYTES
                             : end;
    return scan_ape_items(ctx, offset + APE_HEADER_BYTES, items_end, bytes_le32(head + 16));
}

static bool scan_chunked_id3(EmbedContext *ctx, uint32_t end, bool big_endian)
{
    uint8_t header[CHUNK_HEADER_BYTES];
    for (uint32_t cursor = RIFF_HEADER_BYTES; end > cursor && end - cursor >= CHUNK_HEADER_BYTES;) {
        if (!file_read_at(ctx, cursor, header, sizeof header)) {
            break;
        }
        uint32_t size = big_endian ? bytes_be32(header + 4) : bytes_le32(header + 4);
        uint32_t body = cursor + CHUNK_HEADER_BYTES;
        if (size > end - body) {
            break;
        }
        bool is_id3 =
            same_bytes(header, "ID3 ", 4) || (!big_endian && same_bytes(header, "id3 ", 4));
        uint32_t ignored = 0;
        if (is_id3 && parse_id3_at(ctx, body, body + size, &ignored)) {
            return true;
        }
        uint32_t step = size + (size & 1u);
        cursor = step > end - body ? end : body + step;
    }
    return false;
}

static bool try_wav(EmbedContext *ctx)
{
    uint8_t header[RIFF_HEADER_BYTES];
    return file_read_at(ctx, 0, header, sizeof header) && same_bytes(header, "RIFF", 4) &&
           same_bytes(header + 8, "WAVE", 4) && scan_chunked_id3(ctx, ctx->size, false);
}

static bool try_aiff(EmbedContext *ctx)
{
    uint8_t header[RIFF_HEADER_BYTES];
    if (!file_read_at(ctx, 0, header, sizeof header) || !same_bytes(header, "FORM", 4) ||
        (!same_bytes(header + 8, "AIFF", 4) && !same_bytes(header + 8, "AIFC", 4))) {
        return false;
    }
    uint32_t form_size = bytes_be32(header + 4);
    return form_size >= 4 && form_size <= ctx->size - 8 &&
           scan_chunked_id3(ctx, form_size + 8, true);
}

bool lyrics_embed_parse(LyricsIndex *index, LyricsEmbedSource *embed, ByteSource file,
                        uint32_t size)
{
    *index = (LyricsIndex){0};
    *embed = (LyricsEmbedSource){0};
    if (file.read == NULL || size == 0) {
        return false;
    }
    EmbedContext ctx = {file, size, index, embed};
    uint32_t id3_end = skip_id3_prefix(&ctx);
    if (try_flac(&ctx, id3_end)) {
        return true;
    }
    if (id3_end == 0 && (try_ogg(&ctx) || try_wav(&ctx) || try_aiff(&ctx) || try_mp4(&ctx))) {
        return true;
    }
    if (id3_end > 0 && try_id3_prefix(&ctx, id3_end)) {
        return true;
    }
    return try_ape_footer(&ctx) || try_ape_header(&ctx, id3_end);
}
