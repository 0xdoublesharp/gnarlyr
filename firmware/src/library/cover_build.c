#include "library/cover_build.h"

#include <stddef.h>

#include "core/bytes.h"
#include "core/hash.h"
#include "image/cover_image.h"
#include "library/covers.h"
#include "library/library.h"
#include "library/track_tags.h"
#include "library_records.h"
#include "tags_internal.h"

enum {
    ALIGNMENT = 8,
    MAX_FOLDERS = 16,
    STEM_COUNT = 6,
    SUFFIX_COUNT = 3,
    MATCH_CAPACITY = 16,
    FULL_BYTES = COVER_GRID_FULL_CELLS * 2,
    HALF_BYTES = COVER_HALF_PIXELS * 2,
    BAND_PIXELS = COVER_GRID_CELLS,
    INDEX_CHUNK = 64,
    STAMP_FIELD = 12,
    STAMP_BYTES = 4,
    SLOT_BYTES = COVERS_ENTRY_SIZE + STAMP_BYTES + COVER_BUILD_RECORD_BYTES,
    STAMP_NUMBERS = 3,
    ART_FILE = 4,
    CRC_VALUES = 256,
    COVER_BUCKETS = 256,
    BITS_PER_BYTE = 8,
    NO_FOLDER = 0x10000
};

static const char *const STEMS[STEM_COUNT] = {"cover",    "folder", "front",
                                              "albumart", "album",  "artwork"};
static const char *const SUFFIXES[SUFFIX_COUNT] = {".jpg", ".jpeg", ".png"};

typedef struct CoverEntry {
    uint32_t key;
    uint32_t stamp;
} CoverEntry;

typedef struct CoverLinks {
    uint16_t key;
    uint16_t stamp;
} CoverLinks;

typedef struct CoverLayout {
    uint32_t slots;
    uint32_t stamps_start;
    uint32_t records_start;
} CoverLayout;

typedef struct ArtFile {
    ImageSource image;
    uint32_t stamp;
} ArtFile;

typedef struct CoverMatch {
    char name[MATCH_CAPACITY];
    uint32_t modified;
} CoverMatch;

typedef struct CoverState {
    const CoverJob *job;
    uint32_t write_offset, band_writes, capacity, count, kept, next_slot;
    uint32_t key, folder_count, listed_folder;
    bool separate, read_failed, header_cleared, destructive;
    CoverEntry *index;
    uint16_t *slots;
    uint8_t *claimed, *occupied;
    CoverLinks *links;
    uint16_t *references;
    uint8_t *decode_memory;
    uint32_t decode_size;
    CoverLayout layout;
    ImageSource art;
    LibraryAlbum album;
    Library library;
    CoverMatch listed;
    TrackTags tags;
    TagPictureReader picture;
    ScanEntry entry;
    char path[SCAN_PATH_CAPACITY + 2];
    CoverMatch matches[STEM_COUNT];
    uint32_t crc[CRC_VALUES];
    uint16_t band[BAND_PIXELS];
    uint16_t half[COVER_HALF_PIXELS];
    uint16_t folders[MAX_FOLDERS];
    CoverLinks buckets[COVER_BUCKETS];
} CoverState;

static uint8_t *take(uint8_t **cursor, uint8_t *end, uint32_t bytes)
{
    uintptr_t address = (uintptr_t)*cursor;
    uint8_t *start = *cursor + (ALIGNMENT - address % ALIGNMENT) % ALIGNMENT;
    if (start > end || (uint32_t)(end - start) < bytes) {
        return NULL;
    }
    *cursor = start + bytes;
    return start;
}

static void clear(uint8_t *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        bytes[index] = 0;
    }
}

static uint32_t bit_bytes(uint32_t bits)
{
    return (bits + BITS_PER_BYTE - 1) / BITS_PER_BYTE;
}

static bool bit_set(const uint8_t *bits, uint32_t index)
{
    return (bits[index / BITS_PER_BYTE] >> (index % BITS_PER_BYTE) & 1u) != 0;
}

static void set_bit(uint8_t *bits, uint32_t index)
{
    bits[index / BITS_PER_BYTE] |= (uint8_t)(1u << (index % BITS_PER_BYTE));
}

static void clear_bit(uint8_t *bits, uint32_t index)
{
    bits[index / BITS_PER_BYTE] &= (uint8_t)~(1u << (index % BITS_PER_BYTE));
}

static void init_crc(uint32_t *table)
{
    for (uint32_t i = 0; i < CRC_VALUES; i++) {
        uint32_t crc = i;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0);
        }
        table[i] = crc;
    }
}

static CoverLayout layout_for(uint32_t capacity)
{
    uint32_t room = capacity > COVERS_HEADER_SIZE ? capacity - COVERS_HEADER_SIZE : 0;
    uint32_t slots = room / SLOT_BYTES;
    slots = slots < COVER_BUILD_MAX_COVERS ? slots : COVER_BUILD_MAX_COVERS;
    uint32_t stamps_start = COVERS_HEADER_SIZE + slots * COVERS_ENTRY_SIZE;
    return (CoverLayout){slots, stamps_start, stamps_start + slots * STAMP_BYTES};
}

static uint32_t index_capacity(CoverLayout layout, uint32_t tracks, uint32_t previous)
{
    return previous >= layout.slots || tracks >= layout.slots - previous ? layout.slots
                                                                         : tracks + previous;
}

static CoverState *prepare(const CoverJob *job, uint32_t tracks, CoverLayout layout,
                           uint32_t previous)
{
    uint8_t *cursor = job->memory;
    uint8_t *end = cursor + job->size;
    uint32_t capacity = index_capacity(layout, tracks, previous);
    CoverState *state = (CoverState *)take(&cursor, end, sizeof(CoverState));
    CoverEntry *index = (CoverEntry *)take(&cursor, end, capacity * sizeof(CoverEntry) + 1);
    uint16_t *slots = (uint16_t *)take(&cursor, end, capacity * sizeof(uint16_t) + 1);
    uint8_t *claimed = take(&cursor, end, bit_bytes(capacity) + 1);
    uint8_t *occupied = take(&cursor, end, bit_bytes(layout.slots) + 1);
    CoverLinks *links = (CoverLinks *)take(&cursor, end, capacity * sizeof(CoverLinks) + 1);
    uint16_t *references = (uint16_t *)take(&cursor, end, layout.slots * sizeof(uint16_t) + 1);
    if (state == NULL || index == NULL || slots == NULL || claimed == NULL || occupied == NULL ||
        links == NULL || references == NULL) {
        return NULL;
    }
    clear((uint8_t *)state->buckets, sizeof state->buckets);
    clear((uint8_t *)references, layout.slots * sizeof *references);
    clear(occupied, bit_bytes(layout.slots));
    state->layout = layout;
    state->index = index;
    state->slots = slots;
    state->claimed = claimed;
    state->occupied = occupied;
    state->links = links;
    state->references = references;
    state->capacity = capacity;
    state->count = state->next_slot = state->band_writes = 0;
    state->read_failed = state->header_cleared = false;
    state->listed_folder = NO_FOLDER;
    init_crc(state->crc);
    state->decode_memory = cursor;
    state->decode_size = (uint32_t)(end - cursor);
    return state;
}

static bool write_bytes(const CoverJob *job, uint32_t offset, const void *bytes, uint32_t length)
{
    return job->sink.write(job->sink.context, offset, bytes, length);
}

static bool stop_requested(const CoverJob *job)
{
    return job->stop.requested != NULL && job->stop.requested(job->stop.context);
}

static uint32_t text_length(const char *text)
{
    uint32_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static uint32_t art_stamp(const char *path, uint32_t first, uint32_t second, uint32_t third)
{
    uint8_t numbers[STAMP_NUMBERS * 4];
    bytes_put_le32(numbers, first);
    bytes_put_le32(numbers + 4, second);
    bytes_put_le32(numbers + 8, third);
    uint32_t hash = hash_update(HASH_START, path, text_length(path));
    return hash_update(hash, numbers, sizeof numbers);
}

static bool slot_of(const CoverState *state, uint32_t offset, uint32_t *slot)
{
    const CoverLayout *layout = &state->layout;
    if (offset < layout->records_start) {
        return false;
    }
    uint32_t delta = offset - layout->records_start;
    *slot = delta / COVER_BUILD_RECORD_BYTES;
    return delta % COVER_BUILD_RECORD_BYTES == 0 && *slot < layout->slots;
}

static uint32_t offset_of(const CoverState *state, uint32_t position)
{
    return state->layout.records_start + state->slots[position] * COVER_BUILD_RECORD_BYTES;
}

static bool free_slot(CoverState *state, uint32_t *slot)
{
    while (state->next_slot < state->layout.slots && state->references[state->next_slot]) {
        state->next_slot++;
    }
    *slot = state->next_slot;
    return state->next_slot < state->layout.slots;
}

static void move_entry(CoverState *state, uint32_t from, uint32_t to)
{
    state->index[to] = state->index[from];
    state->slots[to] = state->slots[from];
}

static uint32_t previous_count(const CoverJob *job, CoverLayout layout)
{
    uint8_t header[COVERS_HEADER_SIZE];
    Covers covers;
    if (job->previous.read == NULL || !covers_open(&covers, job->previous, job->capacity) ||
        !job->previous.read(job->previous.context, 0, header, sizeof header)) {
        return 0;
    }
    bool stamped = covers.full_size == COVER_BUILD_SIZE &&
                   bytes_le32(header + STAMP_FIELD) == layout.stamps_start;
    return stamped && covers.count <= layout.slots ? covers.count : 0;
}

static bool accept_entry(CoverState *state, CoverEntry entry, uint32_t offset)
{
    uint32_t slot = 0;
    bool ordered = state->count == 0 || state->index[state->count - 1].key < entry.key;
    if (!ordered || !slot_of(state, offset, &slot)) {
        return false;
    }
    uint16_t owner = state->references[slot];
    if (owner && (!entry.stamp || state->index[owner - 1].stamp != entry.stamp)) {
        return false;
    }
    state->references[slot] = (uint16_t)(state->count + 1);
    state->slots[state->count] = (uint16_t)slot;
    set_bit(state->occupied, slot);
    state->index[state->count++] = entry;
    return true;
}

static bool load_chunk(CoverState *state, const CoverJob *job, uint32_t first, uint32_t count)
{
    uint8_t entries[INDEX_CHUNK * COVERS_ENTRY_SIZE];
    uint8_t stamps[INDEX_CHUNK * STAMP_BYTES];
    ByteSource source = job->previous;
    uint32_t entries_at = COVERS_HEADER_SIZE + first * COVERS_ENTRY_SIZE;
    uint32_t stamps_at = state->layout.stamps_start + first * STAMP_BYTES;
    if (!source.read(source.context, entries_at, entries, count * COVERS_ENTRY_SIZE) ||
        !source.read(source.context, stamps_at, stamps, count * STAMP_BYTES)) {
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        const uint8_t *entry = entries + index * COVERS_ENTRY_SIZE;
        CoverEntry loaded = {bytes_le32(entry), bytes_le32(stamps + index * STAMP_BYTES)};
        if (!accept_entry(state, loaded, bytes_le32(entry + 4))) {
            return false;
        }
    }
    return true;
}

static void load_previous(CoverState *state, const CoverJob *job, uint32_t previous)
{
    bool loaded = true;
    for (uint32_t first = 0; loaded && first < previous && !stop_requested(job);
         first += INDEX_CHUNK) {
        uint32_t count = previous - first < INDEX_CHUNK ? previous - first : INDEX_CHUNK;
        loaded = load_chunk(state, job, first, count);
    }
    state->count = loaded ? state->count : 0;
    state->kept = state->count;
    clear((uint8_t *)state->references, state->layout.slots * sizeof *state->references);
    clear(state->claimed, bit_bytes(state->count));
}

static bool find_kept(const CoverState *state, uint32_t key, uint32_t *position)
{
    uint32_t low = 0;
    uint32_t high = state->kept;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        uint32_t found = state->index[middle].key;
        if (found == key) {
            *position = middle;
            return true;
        }
        low = found < key ? middle + 1 : low;
        high = found < key ? high : middle;
    }
    return false;
}

static void drop_unclaimed(CoverState *state)
{
    uint32_t count = 0;
    for (uint32_t index = 0; index < state->count; index++) {
        if (bit_set(state->claimed, index)) {
            move_entry(state, index, count++);
        }
    }
    clear(state->claimed, bit_bytes(state->count));
    state->count = count;
}

static bool read_album(CoverState *state, uint32_t index, uint32_t *key)
{
    char title[sizeof LIBRARY_UNKNOWN_ALBUM + 4];
    if (!library_read_album_identity(&state->library, index, &state->album, key) ||
        !library_read_string(&state->library, state->album.title, title, sizeof title)) {
        return false;
    }
    state->separate = covers_tracks_separate(title, state->album.track_count);
    return true;
}

static bool read_track_path(CoverState *state, uint32_t track_index, LibraryTrack *track)
{
    state->path[0] = '/';
    return library_read_track(&state->library, track_index, track) &&
           library_read_string(&state->library, track->path, state->path + 1,
                               sizeof state->path - 1);
}

static void keep_key(CoverState *state, uint32_t key)
{
    uint32_t position;
    if (find_kept(state, key, &position)) {
        set_bit(state->claimed, position);
    }
}

static bool keep_album(CoverState *state, uint32_t index)
{
    uint32_t key;
    if (!read_album(state, index, &key)) {
        return false;
    }
    if (!state->separate) {
        keep_key(state, key);
    }
    if (state->album.track_count == 1) {
        return true;
    }
    for (uint32_t track = 0; track < state->album.track_count && !stop_requested(state->job);
         track++) {
        LibraryTrack info;
        if (!read_track_path(state, state->album.first_track + track, &info)) {
            return false;
        }
        keep_key(state, covers_track_key(state->path + 1));
        if (info.disc > 1) {
            keep_key(state, covers_disc_key(key, info.disc));
        }
    }
    return true;
}

static bool keep_present(CoverState *state, uint32_t albums)
{
    for (uint32_t album_index = 0;
         album_index < albums && state->kept > 0 && !stop_requested(state->job); album_index++) {
        if (!keep_album(state, album_index)) {
            return false;
        }
    }
    if (stop_requested(state->job)) {
        return false;
    }
    drop_unclaimed(state);
    state->kept = state->count;
    for (uint32_t index = 0; index < state->count; index++) {
        state->references[state->slots[index]]++;
        set_bit(state->claimed, index);
    }
    return true;
}

static void unclaim(CoverState *state, uint32_t key)
{
    uint32_t position = 0;
    if (find_kept(state, key, &position)) {
        clear_bit(state->claimed, position);
    }
}

static bool picture_stamp(CoverState *state, ArtFile *art)
{
    uint8_t *bytes = (uint8_t *)state->band;
    uint32_t crc = UINT32_MAX;
    ImageSource image = art->image;
    for (uint32_t at = 0; at < image.length;) {
        uint32_t part = image.length - at;
        part = part < sizeof state->band ? part : sizeof state->band;
        if (stop_requested(state->job) ||
            !image.read(image.context, image.offset + at, bytes, part)) {
            return false;
        }
        for (uint32_t i = 0; i < part; i++) {
            crc = (crc >> 8) ^ state->crc[(uint8_t)(crc ^ bytes[i])];
        }
        at += part;
    }
    art->stamp = ~crc ? ~crc : 1;
    return true;
}

static bool open_embedded(CoverState *state, const CoverJob *job, ArtFile *art)
{
    ByteSource source;
    uint32_t size = 0;
    if (!job->files.open_file(job->files.context, state->path, &source, &size)) {
        return false;
    }
    TagFormat format = track_tags_format_for_name(state->path);
    if (!track_tags_read(source, size, format, &state->tags) ||
        !tag_picture_open(&state->picture, source, size, &state->tags.picture, &art->image) ||
        !picture_stamp(state, art)) {
        job->files.close_file(job->files.context);
        return false;
    }
    return true;
}

static char lower(char character)
{
    return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
}

static bool is_name(const char *name, const char *stem, const char *suffix)
{
    while (*stem != '\0') {
        if (lower(*name++) != *stem++) {
            return false;
        }
    }
    while (*suffix != '\0') {
        if (lower(*name++) != *suffix++) {
            return false;
        }
    }
    return *name == '\0';
}

static bool before(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return (uint8_t)*left < (uint8_t)*right;
}

static void copy_name(char *target, const char *name)
{
    uint32_t index = 0;
    while (name[index] != '\0' && index + 1 < MATCH_CAPACITY) {
        target[index] = name[index];
        index++;
    }
    target[index] = '\0';
}

static void consider(CoverState *state, const ScanEntry *entry)
{
    for (uint32_t stem = 0; stem < STEM_COUNT; stem++) {
        CoverMatch *match = &state->matches[stem];
        for (uint32_t suffix = 0; suffix < SUFFIX_COUNT; suffix++) {
            if (is_name(entry->name, STEMS[stem], SUFFIXES[suffix]) &&
                (match->name[0] == '\0' || before(entry->name, match->name))) {
                copy_name(match->name, entry->name);
                match->modified = entry->modified;
            }
        }
    }
}

static uint32_t folder_length(const char *path)
{
    uint32_t slash = 0;
    for (uint32_t index = 0; path[index] != '\0'; index++) {
        slash = path[index] == '/' ? index : slash;
    }
    return slash;
}

static void list_folder(CoverState *state, const CoverJob *job)
{
    for (uint32_t stem = 0; stem < STEM_COUNT; stem++) {
        state->matches[stem].name[0] = '\0';
    }
    if (!job->files.open_dir(job->files.context, state->path, NULL)) {
        return;
    }
    while (!stop_requested(job) && job->files.next_entry(job->files.context, &state->entry)) {
        if (!state->entry.directory) {
            consider(state, &state->entry);
        }
    }
    job->files.close_dir(job->files.context);
}

static void pick_match(CoverState *state)
{
    state->listed.name[0] = '\0';
    for (uint32_t stem = 0; stem < STEM_COUNT && state->listed.name[0] == '\0'; stem++) {
        state->listed = state->matches[stem];
    }
}

static const CoverMatch *best_match(CoverState *state, const CoverJob *job, uint32_t folder)
{
    uint32_t length = folder_length(state->path);
    state->path[length > 0 ? length : 1] = '\0';
    if (state->listed_folder != folder) {
        list_folder(state, job);
        pick_match(state);
        state->listed_folder = folder;
    }
    return state->listed.name[0] != '\0' ? &state->listed : NULL;
}

static bool append_name(CoverState *state, const char *name)
{
    uint32_t length = text_length(state->path);
    if (length > 1) {
        state->path[length++] = '/';
    }
    for (uint32_t index = 0; name[index] != '\0'; index++) {
        if (length + 1 >= sizeof state->path) {
            return false;
        }
        state->path[length++] = name[index];
    }
    state->path[length] = '\0';
    return true;
}

static bool open_art_file(CoverState *state, const CoverJob *job, CoverMatch match, ArtFile *art)
{
    uint32_t size = 0;
    ByteSource source;
    if (!append_name(state, match.name) ||
        !job->files.open_file(job->files.context, state->path, &source, &size)) {
        return false;
    }
    art->image = (ImageSource){source.read, source.context, 0, size};
    art->stamp = art_stamp(state->path, size, match.modified, ART_FILE);
    return true;
}

static bool folder_tried(CoverState *state, uint16_t folder)
{
    for (uint32_t index = 0; index < state->folder_count; index++) {
        if (state->folders[index] == folder) {
            return true;
        }
    }
    if (state->folder_count < MAX_FOLDERS) {
        state->folders[state->folder_count++] = folder;
    }
    return false;
}

static bool open_folder_art(CoverState *state, const CoverJob *job, ArtFile *art)
{
    const LibraryAlbum *album = &state->album;
    state->folder_count = 0;
    for (uint32_t track = 0; track < album->track_count && state->folder_count < MAX_FOLDERS;
         track++) {
        LibraryTrack info;
        if (!read_track_path(state, album->first_track + track, &info)) {
            state->read_failed = true;
            return false;
        }
        if (folder_tried(state, info.folder)) {
            continue;
        }
        const CoverMatch *match = best_match(state, job, info.folder);
        if (match != NULL) {
            return open_art_file(state, job, *match, art);
        }
    }
    return false;
}

static bool read_unless_stopped(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const CoverState *state = context;
    return !stop_requested(state->job) &&
           state->art.read(state->art.context, offset, buffer, length);
}

static void pack_pixels(uint16_t *pixels, uint32_t count)
{
    uint8_t *bytes = (uint8_t *)pixels;
    for (uint32_t index = 0; index < count; index++) {
        bytes_put_le16(bytes + index * 2, pixels[index]);
    }
}

__attribute__((noinline)) static bool clear_header(const CoverJob *job)
{
    uint8_t header[COVERS_HEADER_SIZE] = {0};
    return write_bytes(job, 0, header, sizeof header);
}

static bool write_band(void *context, CoverBand band, uint16_t *pixels)
{
    CoverState *state = context;
    if (state->destructive && !state->header_cleared) {
        if (!clear_header(state->job)) {
            return false;
        }
        state->header_cleared = true;
    }
    uint32_t count = band.rows * COVER_BUILD_SIZE;
    pack_pixels(pixels, count);
    state->band_writes++;
    return write_bytes(state->job, state->write_offset + band.first * COVER_BUILD_SIZE * 2, pixels,
                       count * 2);
}

static bool record_slot(CoverState *state, bool known, uint32_t position, uint32_t *slot)
{
    if (free_slot(state, slot)) {
        return known || state->count < state->capacity;
    }
    if (known && state->references[state->slots[position]] == 1) {
        *slot = state->slots[position];
        return true;
    }
    return false;
}

static uint32_t append_entry(CoverState *state, uint32_t slot)
{
    uint32_t position = state->count++;
    state->slots[position] = (uint16_t)slot;
    state->references[slot]++;
    return position;
}

static bool decode_and_write(CoverState *state, const CoverJob *job, const ArtFile *art,
                             uint32_t slot)
{
    state->art = art->image;
    state->write_offset = state->layout.records_start + slot * COVER_BUILD_RECORD_BYTES;
    ImageSource image = {read_unless_stopped, state, art->image.offset, art->image.length};
    CoverDecodeOutput output = {
        .sink = {write_band, state}, .band = state->band, .half = state->half};
    if (cover_image_decode_bands(image, state->decode_memory, state->decode_size, output) !=
        COVER_IMAGE_OK) {
        return false;
    }
    pack_pixels(state->half, COVER_HALF_PIXELS);
    return write_bytes(job, state->write_offset + FULL_BYTES, state->half, HALF_BYTES);
}

static bool matching_slot(const CoverState *state, uint32_t stamp, uint32_t *slot)
{
    uint16_t link = state->buckets[stamp % COVER_BUCKETS].stamp;
    while (link) {
        uint32_t position = link - 1u;
        if (stamp == state->index[position].stamp) {
            *slot = state->slots[position];
            return true;
        }
        link = state->links[position].stamp;
    }
    return false;
}

static bool already_placed(const CoverState *state, uint32_t key)
{
    uint16_t link = state->buckets[key % COVER_BUCKETS].key;
    while (link) {
        uint32_t position = link - 1u;
        if (state->index[position].key == key) {
            return true;
        }
        link = state->links[position].key;
    }
    return false;
}

static void mark_placed(CoverState *state, uint32_t position)
{
    CoverEntry entry = state->index[position];
    CoverLinks *by_key = &state->buckets[entry.key % COVER_BUCKETS];
    CoverLinks *by_stamp = &state->buckets[entry.stamp % COVER_BUCKETS];
    state->links[position] = (CoverLinks){by_key->key, by_stamp->stamp};
    by_key->key = by_stamp->stamp = (uint16_t)(position + 1);
    set_bit(state->claimed, position);
}

static void replace_slot(CoverState *state, uint32_t position, uint32_t slot)
{
    uint32_t old = state->slots[position];
    if (--state->references[old] == 0) {
        state->next_slot = old < state->next_slot ? old : state->next_slot;
    }
    state->slots[position] = (uint16_t)slot;
    state->references[slot]++;
}

static bool place_cover(CoverState *state, const ArtFile *art, CoverStats *stats)
{
    if (already_placed(state, state->key)) {
        return false;
    }
    uint32_t position = 0;
    uint32_t slot = 0;
    bool known = find_kept(state, state->key, &position);
    uint32_t stored = known ? state->index[position].stamp : 0;
    if (stored != 0 && stored == art->stamp) {
        mark_placed(state, position);
        stats->reused++;
        return true;
    }
    if (!record_slot(state, known, position, &slot)) {
        if (state->job->shortage) {
            (*state->job->shortage)++;
        }
        return false;
    }
    uint32_t before = state->band_writes;
    state->destructive = !state->kept || bit_set(state->occupied, slot);
    if (art->stamp && matching_slot(state, art->stamp, &slot)) {
        stats->reused++;
    } else if (!decode_and_write(state, state->job, art, slot)) {
        /* A stopped in-place rewrite may have replaced only the first bands. */
        if (state->band_writes != before && known && state->slots[position] == slot) {
            clear_bit(state->claimed, position);
            state->index[position].stamp = 0;
        }
        return false;
    }
    if (known && state->slots[position] != slot) {
        replace_slot(state, position, slot);
    } else if (!known) {
        position = append_entry(state, slot);
    }
    state->index[position] = (CoverEntry){state->key, art->stamp};
    mark_placed(state, position);
    return true;
}

typedef struct AlbumArt {
    uint32_t key;
    uint32_t stamp;
    uint32_t disc_stamp;
    uint32_t last_path;
    uint8_t disc;
    bool separate;
} AlbumArt;

static void finish_disc(CoverState *state, const AlbumArt *album)
{
    if (album->disc > 1 && (!album->disc_stamp || album->disc_stamp == album->stamp)) {
        unclaim(state, covers_disc_key(album->key, album->disc));
    }
}

static bool place_picture(CoverState *state, AlbumArt *album, const ArtFile *art, CoverStats *stats)
{
    if (album->separate) {
        return place_cover(state, art, stats);
    }
    if (!album->stamp) {
        state->key = album->key;
    } else if (art->stamp == album->disc_stamp) {
        return false;
    } else if (!album->disc_stamp && album->disc > 1) {
        if (art->stamp == album->stamp) {
            album->disc_stamp = art->stamp;
            return false;
        }
        state->key = covers_disc_key(album->key, album->disc);
    }
    if (!place_cover(state, art, stats)) {
        return false;
    }
    if (!album->stamp) {
        album->stamp = art->stamp;
    }
    if (!album->disc_stamp) {
        album->disc_stamp = art->stamp;
    }
    return true;
}

static void track_picture(CoverState *state, AlbumArt *album, CoverStats *stats)
{
    uint32_t key = covers_track_key(state->path + 1);
    if ((album->last_path && album->last_path == key) || already_placed(state, key)) {
        return;
    }
    album->last_path = key;
    const CoverJob *job = state->job;
    state->key = key;
    ArtFile art;
    bool placed = false;
    if (open_embedded(state, job, &art)) {
        placed = place_picture(state, album, &art, stats);
        job->files.close_file(job->files.context);
    }
    if ((!placed || state->key != key) && !stop_requested(job)) {
        unclaim(state, key);
        stats->missing += album->separate;
    }
}

static void cover_album(CoverState *state, uint32_t key, CoverStats *stats)
{
    const CoverJob *job = state->job;
    AlbumArt album = {.key = key, .separate = state->separate};
    for (uint32_t index = 0; index < state->album.track_count && !stop_requested(job); index++) {
        LibraryTrack track;
        if (!read_track_path(state, state->album.first_track + index, &track)) {
            state->read_failed = true;
            return;
        }
        if (album.disc != track.disc) {
            finish_disc(state, &album);
            album.disc = track.disc;
            album.disc_stamp = 0;
        }
        track_picture(state, &album, stats);
    }
    if (stop_requested(job) || album.separate) {
        return;
    }
    finish_disc(state, &album);
    if (album.stamp) {
        return;
    }
    ArtFile art;
    state->key = key;
    if (open_folder_art(state, job, &art)) {
        bool placed = place_cover(state, &art, stats);
        job->files.close_file(job->files.context);
        if (placed) {
            return;
        }
    }
    if (!state->read_failed && !stop_requested(job)) {
        unclaim(state, key);
        stats->missing++;
    }
}

static void sort_index(CoverState *state)
{
    for (uint32_t index = 1; index < state->count; index++) {
        CoverEntry entry = state->index[index];
        uint16_t slot = state->slots[index];
        uint32_t position = index;
        while (position > 0 && state->index[position - 1].key > entry.key) {
            move_entry(state, position - 1, position);
            position--;
        }
        state->index[position] = entry;
        state->slots[position] = slot;
    }
}

static void pack_entry(const CoverState *state, uint32_t position, uint8_t *bytes, bool stamps)
{
    if (stamps) {
        bytes_put_le32(bytes, state->index[position].stamp);
        return;
    }
    bytes_put_le32(bytes, state->index[position].key);
    bytes_put_le32(bytes + 4, offset_of(state, position));
}

static bool write_table(const CoverState *state, const CoverJob *job, bool stamps)
{
    uint8_t chunk[INDEX_CHUNK * COVERS_ENTRY_SIZE];
    uint32_t width = stamps ? STAMP_BYTES : COVERS_ENTRY_SIZE;
    uint32_t start = stamps ? state->layout.stamps_start : COVERS_HEADER_SIZE;
    for (uint32_t first = 0; first < state->count; first += INDEX_CHUNK) {
        uint32_t count = state->count - first < INDEX_CHUNK ? state->count - first : INDEX_CHUNK;
        for (uint32_t index = 0; index < count; index++) {
            pack_entry(state, first + index, chunk + index * width, stamps);
        }
        if (!write_bytes(job, start + first * width, chunk, count * width)) {
            return false;
        }
    }
    return true;
}

static bool write_header(const CoverState *state, const CoverJob *job)
{
    uint8_t header[COVERS_HEADER_SIZE] = {'D', 'S', 'C', 'V'};
    bytes_put_le16(header + 4, COVERS_VERSION);
    bytes_put_le16(header + 6, state->count);
    bytes_put_le16(header + 8, COVER_BUILD_SIZE);
    bytes_put_le16(header + 10, COVER_HALF_SIZE);
    bytes_put_le32(header + STAMP_FIELD, state->layout.stamps_start);
    return write_bytes(job, 0, header, sizeof header);
}

static void report(const CoverJob *job, uint32_t done, uint32_t total)
{
    if (job->progress.report != NULL) {
        job->progress.report(job->progress.context, done, total);
    }
}

static ScanResult build_albums(CoverState *state, const CoverJob *job, CoverStats *stats)
{
    for (uint32_t album_index = job->first_album; album_index < stats->albums; album_index++) {
        report(job, album_index, stats->albums);
        stats->next_album = album_index;
        if (stop_requested(job)) {
            return SCAN_STOPPED;
        }
        uint32_t key;
        if (!read_album(state, album_index, &key)) {
            return SCAN_READ_FAILED;
        }
        if (!already_placed(state, key)) {
            cover_album(state, key, stats);
        }
        if (state->read_failed) {
            return SCAN_READ_FAILED;
        }
        if (stop_requested(job)) {
            return SCAN_STOPPED;
        }
    }
    report(job, stats->albums, stats->albums);
    stats->next_album = stats->albums;
    return SCAN_OK;
}

static ScanResult finish(CoverState *state, const CoverJob *job, CoverStats *stats,
                         ScanResult result)
{
    drop_unclaimed(state);
    sort_index(state);
    stats->covers = state->count;
    /* If records changed, seal their updated index even after a later library read failed. */
    bool keep = result != SCAN_READ_FAILED || state->band_writes != 0;
    if (keep && (!clear_header(job) || !write_table(state, job, false) ||
                 !write_table(state, job, true) || !write_header(state, job))) {
        result = SCAN_WRITE_FAILED;
    }
    return result;
}

static CoverState *start(const CoverJob *job, uint32_t tracks, CoverLayout layout)
{
    uint32_t previous = previous_count(job, layout);
    CoverState *state = prepare(job, tracks, layout, previous);
    if (state == NULL && previous > 0) {
        previous = 0;
        state = prepare(job, tracks, layout, previous);
    }
    if (state != NULL) {
        load_previous(state, job, previous);
    }
    return state;
}

ScanResult cover_build(const CoverJob *job, CoverStats *stats)
{
    *stats = (CoverStats){.next_album = job->first_album};
    Library probe;
    if (stop_requested(job)) {
        return SCAN_STOPPED;
    }
    if (library_open_layout(&probe, job->library, job->library_size) != LIBRARY_OK) {
        return SCAN_NO_MUSIC_ROOT;
    }
    stats->albums = library_count(&probe, LIBRARY_ALBUMS);
    CoverLayout layout = layout_for(job->capacity);
    uint32_t sources = library_count(&probe, LIBRARY_TRACKS);
    if (stop_requested(job)) {
        return SCAN_STOPPED;
    }
    CoverState *state = start(job, sources, layout);
    if (stop_requested(job) || state == NULL) {
        return stop_requested(job) ? SCAN_STOPPED : SCAN_OUT_OF_MEMORY;
    }
    if (layout.slots == 0 && stats->albums > 0) {
        return SCAN_NO_ROOM;
    }
    state->library = probe;
    state->job = job;
    if (!keep_present(state, stats->albums)) {
        return stop_requested(job) ? SCAN_STOPPED : SCAN_READ_FAILED;
    }
    return finish(state, job, stats, build_albums(state, job, stats));
}
