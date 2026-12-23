#include "missing_fonts.h"

#include <stddef.h>

#include "core/bytes.h"
#include "core/utf8.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/library.h"
#include "library/lyrics.h"
#include "library_store.h"
#include "player.h"

enum {
    MAP_BYTES = 0x10000 / 8,
    CHUNK_BYTES = 1024,
    ROW_BYTES = 768,
    SECTION_TABLE = 8,
    SECTION_ENTRY_BYTES = 12,
    MAGIC = 0x42445344,
    TRACK_STRIDE = 32,
    TRACK_PATH = 4,
    LYRIC_BYTES = 512,
    UTF8_CARRY = 3,
    TEXT_AT = 3 * MAP_BYTES + ROW_BYTES + CHUNK_BYTES + 1,
    LYRICS_AT = TEXT_AT + MISSING_FONTS_FILE_BYTES,
    PATH_AT = LYRICS_AT + LYRIC_BYTES + 1,
    PREVIOUS_AT = PATH_AT + PLAYER_PATH_CAPACITY,
    ENTRY_AT = (PREVIOUS_AT + PLAYER_PATH_CAPACITY + 7) & ~7,
    WORK_BYTES = ENTRY_AT + sizeof(ScanEntry)
};

typedef struct MissingScan {
    uint8_t *checked;
    uint8_t *missing;
    uint8_t *lyric;
    uint8_t *rows;
    char *chunk;
    uint8_t *text;
    char *lyrics;
    char *path;
    char *previous;
    ScanEntry *entry;
    const ScanFileSystem *files;
    const Font *font;
    HalFile file;
    uint32_t strings_offset;
    uint32_t strings_size;
    uint32_t cached_start;
    uint32_t cached_size;
    uint32_t names;
    uint32_t lyric_files;
    size_t folder;
    bool lyrics_here;
    bool found;
} MissingScan;

typedef bool (*RowCheck)(MissingScan *scan, uint32_t bytes, uint32_t stride);

static bool bit_of(const uint8_t *map, uint32_t codepoint)
{
    return ((map[codepoint >> 3] >> (codepoint & 7)) & 1u) != 0;
}

static void set_bit(uint8_t *map, uint32_t codepoint)
{
    map[codepoint >> 3] = (uint8_t)(map[codepoint >> 3] | (1u << (codepoint & 7)));
}

static bool undrawable(MissingScan *scan, uint32_t codepoint)
{
    uint32_t code = font_glyph_codepoint(codepoint);
    if (code > 0xFFFF) {
        return false;
    }
    if (!bit_of(scan->checked, code)) {
        set_bit(scan->checked, code);
        if (missing_fonts_undrawable(scan->font, codepoint)) {
            set_bit(scan->missing, code);
            scan->found = true;
        }
    }
    return bit_of(scan->missing, code);
}

static void check_name(MissingScan *scan, const char *name)
{
    bool affected = false;
    for (uint32_t codepoint = utf8_next(&name); codepoint != 0; codepoint = utf8_next(&name)) {
        affected |= undrawable(scan, codepoint);
    }
    scan->names += affected;
}

static const char *cached_name(const MissingScan *scan, uint32_t offset)
{
    uint32_t start = offset - scan->cached_start;
    for (uint32_t at = start; at < scan->cached_size; at++) {
        if (scan->chunk[at] == '\0') {
            return scan->chunk + start;
        }
    }
    return NULL;
}

static const char *read_name(MissingScan *scan, uint32_t offset)
{
    const char *name = cached_name(scan, offset);
    if (name != NULL) {
        return name;
    }
    if (offset >= scan->strings_size) {
        return NULL;
    }
    uint32_t left = scan->strings_size - offset;
    uint32_t take = left < CHUNK_BYTES ? left : CHUNK_BYTES;
    if (!hal_file_read(scan->file, scan->strings_offset + offset, scan->chunk, take)) {
        return NULL;
    }
    scan->cached_start = offset;
    scan->cached_size = (uint32_t)utf8_complete_length(scan->chunk, take);
    scan->chunk[scan->cached_size] = '\0';
    return scan->chunk;
}

static bool check_rows(MissingScan *scan, uint32_t bytes, uint32_t stride)
{
    for (uint32_t at = 0; at < bytes; at += stride) {
        uint32_t offset = bytes_le32(scan->rows + at);
        if (offset != 0) {
            const char *name = read_name(scan, offset);
            if (name == NULL) {
                return false;
            }
            check_name(scan, name);
        }
    }
    return true;
}

static bool scan_section(MissingScan *scan, const uint8_t *entry, uint32_t stride, RowCheck check)
{
    uint32_t offset = bytes_le32(entry);
    uint32_t count = bytes_le32(entry + 4);
    if (bytes_le16(entry + 8) != stride || offset < LIBRARY_HEADER_SIZE ||
        offset > scan->file.size || count > (scan->file.size - offset) / stride) {
        return false;
    }
    for (uint32_t left = count * stride; left > 0;) {
        hal_system_keep_alive();
        uint32_t take = left < ROW_BYTES ? left : ROW_BYTES;
        if (!hal_file_read(scan->file, offset, scan->rows, take) || !check(scan, take, stride)) {
            return false;
        }
        offset += take;
        left -= take;
    }
    return true;
}

static bool scan_library(MissingScan *scan)
{
    uint8_t header[LIBRARY_HEADER_SIZE];
    if (!hal_file_read(scan->file, 0, header, sizeof header) || bytes_le32(header) != MAGIC ||
        bytes_le16(header + 4) != LIBRARY_VERSION ||
        bytes_le16(header + 6) != LIBRARY_SECTION_COUNT) {
        return false;
    }
    const uint8_t *table = header + SECTION_TABLE;
    const uint8_t *strings = table + LIBRARY_STRINGS * SECTION_ENTRY_BYTES;
    scan->strings_offset = bytes_le32(strings);
    scan->strings_size = bytes_le32(strings + 4);
    if (scan->strings_offset < sizeof header || scan->strings_offset > scan->file.size ||
        scan->strings_size > scan->file.size - scan->strings_offset) {
        return false;
    }
    static const uint8_t NAME_STRIDES[] = {32, 16, 12, 12, 12, 16, 0, 12};
    for (uint32_t section = LIBRARY_TRACKS; section <= LIBRARY_PLAYLISTS; section++) {
        if (section == LIBRARY_TITLE_ORDER) {
            continue;
        }
        if (!scan_section(scan, table + section * SECTION_ENTRY_BYTES, NAME_STRIDES[section],
                          check_rows)) {
            return false;
        }
    }
    return true;
}

static bool check_lyric(MissingScan *scan, uint32_t codepoint)
{
    uint32_t code = font_glyph_codepoint(codepoint);
    if (code > 0xFFFF) {
        return false;
    }
    if (!bit_of(scan->checked, code)) {
        set_bit(scan->checked, code);
        if (missing_fonts_undrawable(scan->font, codepoint)) {
            set_bit(scan->lyric, code);
            scan->found = true;
        }
    }
    return bit_of(scan->missing, code) || bit_of(scan->lyric, code);
}

static uint32_t check_lyric_chunk(MissingScan *scan, uint32_t length, bool *affected)
{
    uint32_t whole = (uint32_t)utf8_complete_length(scan->lyrics, length);
    whole = length - whole > UTF8_CARRY ? length : whole;
    const char *cursor = scan->lyrics;
    while (cursor < scan->lyrics + whole) {
        uint32_t codepoint = utf8_next(&cursor);
        cursor += codepoint == 0;
        *affected |= check_lyric(scan, codepoint);
    }
    uint32_t carry = length - whole;
    for (uint32_t index = 0; index < carry; index++) {
        scan->lyrics[index] = scan->lyrics[whole + index];
    }
    return carry;
}

static void check_lyric_file(MissingScan *scan)
{
    HalFile file;
    hal_system_keep_alive();
    if (!hal_file_open(&file, scan->path)) {
        return;
    }
    uint32_t size = file.size < LYRICS_FILE_BYTES ? file.size : LYRICS_FILE_BYTES;
    uint32_t carry = 0;
    bool affected = false;
    for (uint32_t offset = 0; offset < size;) {
        hal_system_keep_alive();
        uint32_t take = size - offset < LYRIC_BYTES - carry ? size - offset : LYRIC_BYTES - carry;
        if (!hal_file_read(file, offset, scan->lyrics + carry, take)) {
            break;
        }
        offset += take;
        carry = check_lyric_chunk(scan, carry + take, &affected);
    }
    scan->lyric_files += affected;
    hal_file_close(&file);
}

static bool sidecar_path(char *path, const char *name)
{
    static const char EXTENSION[] = ".lrc";
    size_t end = 1;
    size_t dot = 0;
    path[0] = '/';
    for (; *name != '\0'; name++, end++) {
        if (end + 1 >= PLAYER_PATH_CAPACITY) {
            return false;
        }
        path[end] = *name;
        dot = *name == '/' ? 0 : *name == '.' ? end : dot;
    }
    end = dot != 0 ? dot : end;
    if (end + sizeof EXTENSION > PLAYER_PATH_CAPACITY) {
        return false;
    }
    for (size_t index = 0; index < sizeof EXTENSION; index++) {
        path[end + index] = EXTENSION[index];
    }
    return true;
}

static bool is_lyric_file(const char *name)
{
    size_t length = 0;
    while (name[length] != '\0') {
        length++;
    }
    return length >= 4 && name[length - 4] == '.' && (name[length - 3] | 0x20) == 'l' &&
           (name[length - 2] | 0x20) == 'r' && (name[length - 1] | 0x20) == 'c';
}

static bool folder_has_lyrics(MissingScan *scan)
{
    const ScanFileSystem *files = scan->files;
    if (files == NULL || scan->folder == 0) {
        return true;
    }
    scan->path[scan->folder] = '\0';
    bool opened = files->open_dir(files->context, scan->path, NULL);
    scan->path[scan->folder] = '/';
    if (!opened) {
        return true;
    }
    bool found = false;
    while (!found && files->next_entry(files->context, scan->entry)) {
        found = !scan->entry->directory && is_lyric_file(scan->entry->name);
    }
    found |= files->dir_failed(files->context);
    files->close_dir(files->context);
    return found;
}

static void enter_folder(MissingScan *scan, size_t shared)
{
    size_t folder = 0;
    for (size_t index = 0; scan->path[index] != '\0'; index++) {
        folder = scan->path[index] == '/' ? index : folder;
    }
    if (folder != scan->folder || shared <= folder) {
        scan->folder = folder;
        scan->lyrics_here = folder_has_lyrics(scan);
    }
}

static bool new_path(MissingScan *scan)
{
    size_t index = 0;
    while (scan->path[index] == scan->previous[index] && scan->path[index] != '\0') {
        index++;
    }
    enter_folder(scan, index);
    bool differs = scan->path[index] != scan->previous[index];
    for (index = 0; differs && index < PLAYER_PATH_CAPACITY; index++) {
        scan->previous[index] = scan->path[index];
    }
    return differs;
}

static bool check_track_lyrics(MissingScan *scan, uint32_t bytes, uint32_t stride)
{
    for (uint32_t at = 0; at < bytes; at += stride) {
        uint32_t offset = bytes_le32(scan->rows + at + TRACK_PATH);
        if (offset != 0) {
            const char *name = read_name(scan, offset);
            if (name == NULL) {
                return false;
            }
            if (sidecar_path(scan->path, name) && new_path(scan) && scan->lyrics_here) {
                check_lyric_file(scan);
            }
        }
    }
    return true;
}

static void scan_lyrics(MissingScan *scan)
{
    uint8_t entry[SECTION_ENTRY_BYTES];
    if (hal_file_read(scan->file, SECTION_TABLE + LIBRARY_TRACKS * SECTION_ENTRY_BYTES, entry,
                      sizeof entry)) {
        (void)scan_section(scan, entry, TRACK_STRIDE, check_track_lyrics);
    }
}

static uint32_t encode(uint8_t *out, uint32_t codepoint)
{
    if (codepoint < 0x80) {
        out[0] = (uint8_t)codepoint;
        return 1;
    }
    if (codepoint < 0x800) {
        out[0] = (uint8_t)(0xC0 | (codepoint >> 6));
        out[1] = (uint8_t)(0x80 | (codepoint & 0x3F));
        return 2;
    }
    uint32_t start = codepoint < 0x10000 ? 0 : 1;
    if (start != 0) {
        out[0] = (uint8_t)(0xF0 | (codepoint >> 18));
    }
    out[start] = (uint8_t)((start != 0 ? 0x80 : 0xE0) | ((codepoint >> 12) & 0x3F));
    out[start + 1] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
    out[start + 2] = (uint8_t)(0x80 | (codepoint & 0x3F));
    return start + 3;
}

static uint32_t character_of(uint32_t code)
{
    if (code - FONT_EMOJI_ALIAS < FONT_EMOJI_COUNT) {
        return code - FONT_EMOJI_ALIAS + FONT_EMOJI_FIRST;
    }
    return code - FONT_MATH_ALIAS < FONT_MATH_COUNT ? code - FONT_MATH_ALIAS + FONT_MATH_FIRST
                                                    : code;
}

static uint32_t write_map(const MissingScan *scan, const uint8_t *map, uint32_t length)
{
    for (uint32_t codepoint = 0; codepoint <= 0xFFFF; codepoint++) {
        if (bit_of(map, codepoint) && length + 4 <= MISSING_FONTS_FILE_BYTES) {
            length += encode(scan->text + length, character_of(codepoint));
        }
    }
    return length;
}

static void write_text(const MissingScan *scan)
{
    for (uint32_t index = 0; index < MISSING_FONTS_FILE_BYTES; index++) {
        scan->text[index] = 0;
    }
    (void)write_map(scan, scan->lyric, write_map(scan, scan->missing, 0) + 1);
}

static void store(const char *path, const uint8_t *bytes, uint32_t size, bool create)
{
    HalFile file;
    if (create) {
        (void)hal_file_reserve(path, size);
    }
    if (!hal_file_open(&file, path)) {
        return;
    }
    (void)hal_file_write_open(file, 0, bytes, file.size < size ? file.size : size);
    hal_file_close(&file);
}

uint32_t missing_fonts_record(void *memory, uint32_t size, const Font *font,
                              const ScanFileSystem *files)
{
    if (memory == NULL || size < WORK_BYTES || font == NULL) {
        return 0;
    }
    uint8_t *work = memory;
    for (uint32_t index = 0; index < 3 * MAP_BYTES; index++) {
        work[index] = 0;
    }
    work[PREVIOUS_AT] = 0;
    MissingScan scan = {.checked = work,
                        .missing = work + MAP_BYTES,
                        .lyric = work + 2 * MAP_BYTES,
                        .rows = work + 3 * MAP_BYTES,
                        .chunk = (char *)work + 3 * MAP_BYTES + ROW_BYTES,
                        .text = work + TEXT_AT,
                        .lyrics = (char *)work + LYRICS_AT,
                        .path = (char *)work + PATH_AT,
                        .previous = (char *)work + PREVIOUS_AT,
                        .entry = (ScanEntry *)(void *)(work + ENTRY_AT),
                        .files = files,
                        .font = font};
    if (!hal_file_open(&scan.file, LIBRARY_STORE_PATH)) {
        return 0;
    }
    bool sound = scan_library(&scan);
    if (sound) {
        scan_lyrics(&scan);
    }
    hal_file_close(&scan.file);
    if (!sound) {
        return 0;
    }
    write_text(&scan);
    uint32_t reported = scan.names != 0 ? scan.names : scan.lyric_files;
    uint8_t count[MISSING_FONTS_COUNT_BYTES];
    bytes_put_le32(count, reported);
    store(MISSING_FONTS_PATH, scan.text, MISSING_FONTS_FILE_BYTES, scan.found);
    store(MISSING_FONTS_COUNT_PATH, count, sizeof count, scan.found);
    return reported;
}
