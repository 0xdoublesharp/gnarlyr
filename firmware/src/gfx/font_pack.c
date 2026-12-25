#include "gfx/font_pack.h"
#include "core/bytes.h"
#include "core/hash.h"
#include "core/seam.h"
#include "gfx/font_pack_extra.h"
#include "gfx/text.h"

enum {
    FACE_UNKNOWN = 0,
    FACE_MISSING = 16,
    FACE_READY = 17,
    MAX_SLOTS = 128,
    SLOT_HEADER_BYTES = 6 + sizeof(Glyph),
    SLOT_BITMAP = (FONT_PACK_MAX_BITMAP - SLOT_HEADER_BYTES) / 2,
    SLOT_INDEX_BYTES = 4,
    HELD_BUCKETS = 1024,
    HELD_SMALL_BUCKETS = 256,
    HELD_DEVICE_BUCKETS = 512,
    HELD_LARGE_ARENA = 8192,
    HELD_PROBES = 32,
    HELD_MISS_BUCKETS = 64,
    MISS_PROBES = 8
};

#define FACE_MAGIC 0x464C4745u

typedef struct PackFace {
    uint8_t state;
    uint8_t roots;
    uint16_t first;
    uint16_t last;
    uint8_t root[2 * FONT_PACK_MAX_ROOT];
    uint32_t count;
    uint32_t size;
    uint32_t seed;
} PackFace;

typedef struct PackSlot {
    uint32_t key;
    bool recent;
    bool wide;
    Glyph glyph;
    uint8_t bitmap[SLOT_BITMAP];
} PackSlot;

_Static_assert(offsetof(PackSlot, bitmap) == offsetof(PackSlot, glyph) + sizeof(Glyph),
               "a bitmap follows its glyph");
_Static_assert(2 * sizeof(PackSlot) - offsetof(PackSlot, bitmap) == FONT_PACK_MAX_BITMAP,
               "two slots hold the largest bitmap");

typedef struct PackState {
    PackFace faces[FONT_PACK_FACES];
    uint8_t sector[FONT_PACK_SECTOR_BYTES];
    uint16_t leaf_face;
    uint16_t leaf;
    uint32_t used;
    uint32_t victim;
} PackState;

static FontPackReader pack_reader;
static FontPackExtra extra_source;
static PackState *state;
static PackSlot *slots;
static uint8_t *cache_index;
static uint32_t slot_count;
static size_t cache_bytes;
static FontPackHold hold;
static uint32_t held_bytes;

static inline uint32_t pack_word(const uint8_t *bytes)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint32_t word;
    __builtin_memcpy(&word, bytes, sizeof word);
    return word;
#else
    return bytes_le32(bytes);
#endif
}

uint32_t font_pack_attach(FontPackReader reader, void *memory, size_t bytes)
{
    font_pack_detach();
    size_t slot_bytes = sizeof(PackSlot) + SLOT_INDEX_BYTES;
    if (reader.read == NULL || memory == NULL ||
        bytes < sizeof(PackState) + 2 * FONT_PACK_MIN_SLOTS * slot_bytes) {
        return 0;
    }
    size_t fitting = (bytes - sizeof(PackState)) / slot_bytes & ~1u;
    uint32_t count = fitting < MAX_SLOTS ? (uint32_t)fitting : MAX_SLOTS;
    pack_reader = reader;
    state = memory;
    slots = (PackSlot *)(state + 1);
    slot_count = count;
    cache_index = (uint8_t *)(slots + count);
    cache_bytes = bytes - sizeof(PackState);
    font_pack_hold(FONT_PACK_HOLD_NONE);
    return slot_count;
}

void font_pack_detach(void)
{
    state = NULL;
    slots = NULL;
    slot_count = 0;
}

static uint32_t held_buckets(void)
{
#ifdef ECHO_DEVICE_OVERLAYS
    return HELD_DEVICE_BUCKETS;
#else
    return cache_bytes >= HELD_LARGE_ARENA ? HELD_BUCKETS : HELD_SMALL_BUCKETS;
#endif
}

static size_t held_limit(uint32_t buckets)
{
    size_t index_bytes = buckets * sizeof(uint16_t) + HELD_MISS_BUCKETS * sizeof(uint32_t);
    return (cache_bytes - index_bytes) & ~3u;
}

static uint16_t *held_table(size_t limit)
{
    return (uint16_t *)((uint8_t *)slots + limit);
}

static void clear_slot(PackSlot *slot)
{
    slot->key = 0;
    slot->recent = false;
    slot->wide = false;
}

void font_pack_forget(void)
{
    held_bytes = 0;
    if (state == NULL) {
        return;
    }
    for (uint32_t face = 0; face < FONT_PACK_FACES; face++) {
        state->faces[face].state = FACE_UNKNOWN;
    }
    for (uint32_t index = 0; index < slot_count; index++) {
        clear_slot(&slots[index]);
    }
    __builtin_memset(cache_index, 0, slot_count * SLOT_INDEX_BYTES);
    size_t limit = held_limit(held_buckets());
    __builtin_memset(held_table(limit), 0, cache_bytes - limit);
    state->leaf_face = 0;
    state->used = 0;
    state->victim = 0;
}

CORE_SEAM void font_pack_hold(FontPackHold next)
{
    if (next != FONT_PACK_HOLD_FREEZE) {
        font_pack_forget();
    }
    hold = next;
}

uint32_t font_pack_held_bytes(void)
{
    return held_bytes;
}

CORE_SEAM bool font_pack_attach_extra(FontPackReader reader, uint32_t size)
{
    font_pack_detach_extra();
    if (state == NULL || reader.read == NULL ||
        !reader.read(reader.context, FONT_PACK_IMAGE_FACES, 0, state->sector,
                     FONT_PACK_SECTOR_BYTES) ||
        !font_pack_decode_extra(&extra_source, state->sector, size)) {
        return false;
    }
    extra_source.reader = reader;
    font_pack_hold(FONT_PACK_HOLD_NONE);
    return true;
}

void font_pack_detach_extra(void)
{
    extra_source.reader.read = NULL;
    extra_source.language_count = 0;
    if (state != NULL) {
        state->leaf_face = 0;
    }
}

bool font_pack_extra_attached(void)
{
    return extra_source.reader.read != NULL;
}

const char *font_pack_extra_language(uint32_t index)
{
    return index < extra_source.language_count
               ? extra_source.languages + index * FONT_PACK_LANGUAGE_BYTES
               : NULL;
}

static bool read_extra(uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    uint32_t index = face - FONT_PACK_IMAGE_FACES;
    if (extra_source.reader.read == NULL || hold == FONT_PACK_HOLD_FREEZE ||
        offset > extra_source.size[index] || length > extra_source.size[index] - offset) {
        return false;
    }
    return extra_source.reader.read(extra_source.reader.context, face,
                                    extra_source.start[index] + offset, buffer, length);
}

static bool read_face(uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    if (face >= FONT_PACK_IMAGE_FACES) {
        return read_extra(face, offset, buffer, length);
    }
    return (hold != FONT_PACK_HOLD_FREEZE || !text_service_active()) &&
           pack_reader.read(pack_reader.context, face, offset, buffer, length);
}

static uint32_t sectors_for(uint32_t items, uint32_t per_sector)
{
    return (items + per_sector - 1) / per_sector;
}

static uint32_t index_sectors(const PackFace *face)
{
    return sectors_for(face->count, FONT_PACK_ENTRIES_PER_SECTOR);
}

bool font_pack_header_valid(const uint8_t *header)
{
    const uint32_t format =
        FONT_PACK_VERSION | FONT_PACK_ENTRY_BYTES << 8 | FONT_PACK_ENTRIES_PER_SECTOR << 16;
    uint32_t count = pack_word(header + 8);
    uint32_t sectors = sectors_for(count, FONT_PACK_ENTRIES_PER_SECTOR);
    uint32_t roots = sectors_for(sectors, FONT_PACK_DIRECTORY_ENTRIES);
    return pack_word(header) == FACE_MAGIC && pack_word(header + 4) == format &&
           count - 1u < FONT_PACK_MAX_GLYPHS && bytes_le16(header + 20) == roots &&
           roots <= FONT_PACK_MAX_ROOT && bytes_le16(header + 16) <= bytes_le16(header + 18) &&
           (1u + roots + sectors) * FONT_PACK_SECTOR_BYTES <= pack_word(header + 12) &&
           hash_update(HASH_START, header, FONT_PACK_HEADER_CHECK) ==
               pack_word(header + FONT_PACK_HEADER_CHECK);
}

static uint32_t data_offset(const PackFace *face)
{
    return (1u + face->roots + index_sectors(face)) * FONT_PACK_SECTOR_BYTES;
}

static uint8_t open_face(uint32_t index, PackFace *face)
{
    const uint8_t *header = state->sector;
    state->leaf_face = 0;
    if (!read_face(index, 0, state->sector, FONT_PACK_HEADER_BYTES)) {
        return face->state + 1;
    }
    if (!font_pack_header_valid(header)) {
        return FACE_MISSING;
    }
    face->count = pack_word(header + 8);
    face->size = pack_word(header + 12);
    face->first = (uint16_t)bytes_le16(header + 16);
    face->last = (uint16_t)bytes_le16(header + 18);
    face->roots = (uint8_t)bytes_le16(header + 20);
    for (uint32_t byte = 0; byte < sizeof face->root; byte++) {
        face->root[byte] = header[FONT_PACK_ROOT_OFFSET + byte];
    }
    face->seed = pack_word(header + FONT_PACK_HEADER_CHECK);
    return FACE_READY;
}

static PackFace *ready_face(uint32_t index)
{
    PackFace *face = &state->faces[index];
    if (face->state < FACE_MISSING) {
        face->state = open_face(index, face);
    }
    return face->state == FACE_READY ? face : NULL;
}

static bool read_sector(uint32_t index, const PackFace *face, uint32_t number)
{
    state->leaf_face = 0;
    return read_face(index, number * FONT_PACK_SECTOR_BYTES, state->sector,
                     FONT_PACK_SECTOR_BYTES) &&
           hash_update(face->seed, state->sector, FONT_PACK_SECTOR_CHECK) ==
               pack_word(state->sector + FONT_PACK_SECTOR_CHECK);
}

static int32_t last_at_or_below(const uint8_t *base, uint32_t count, uint32_t stride,
                                uint32_t codepoint)
{
    uint32_t low = 0;
    uint32_t high = count;
    while (low < high) {
        uint32_t middle = (low + high) / 2;
        if (bytes_le16(base + middle * stride) <= codepoint) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return (int32_t)low - 1;
}

static uint32_t smaller(uint32_t left, uint32_t right)
{
    return left < right ? left : right;
}

static int32_t find_index_sector(uint32_t index, const PackFace *face, uint32_t codepoint,
                                 bool *failed)
{
    int32_t directory = last_at_or_below(face->root, face->roots, 2, codepoint);
    if (directory < 0) {
        return -1;
    }
    if (!read_sector(index, face, 1u + (uint32_t)directory)) {
        *failed = true;
        return -1;
    }
    uint32_t first = (uint32_t)directory * FONT_PACK_DIRECTORY_ENTRIES;
    uint32_t count = smaller(FONT_PACK_DIRECTORY_ENTRIES, index_sectors(face) - first);
    int32_t within = last_at_or_below(state->sector, count, 2, codepoint);
    return within < 0 ? -1 : (int32_t)(first + (uint32_t)within);
}

static bool bitmap_fits(const PackFace *face, uint32_t offset, uint32_t bytes)
{
    return bytes <= FONT_PACK_MAX_BITMAP && offset >= data_offset(face) && offset <= face->size &&
           bytes <= face->size - offset;
}

static uint32_t glyph_bytes(const uint8_t *entry)
{
    return ((uint32_t)entry[2] * entry[3] + 1) / 2;
}

static uint32_t leaf_entries(const PackFace *face)
{
    return smaller(FONT_PACK_ENTRIES_PER_SECTOR,
                   face->count - state->leaf * FONT_PACK_ENTRIES_PER_SECTOR);
}

static bool leaf_covers(uint32_t index, const PackFace *face, uint32_t codepoint)
{
    if (state->leaf_face != index + 1) {
        return false;
    }
    const uint8_t *last = state->sector + (leaf_entries(face) - 1) * FONT_PACK_ENTRY_BYTES;
    return codepoint >= bytes_le16(state->sector) && codepoint <= bytes_le16(last);
}

static bool open_leaf(uint32_t index, const PackFace *face, uint32_t codepoint, bool *failed)
{
    if (leaf_covers(index, face, codepoint)) {
        return true;
    }
    int32_t sector = find_index_sector(index, face, codepoint, failed);
    if (sector < 0) {
        return false;
    }
    if (!read_sector(index, face, 1u + face->roots + (uint32_t)sector)) {
        *failed = true;
        return false;
    }
    state->leaf_face = (uint16_t)(index + 1);
    state->leaf = (uint16_t)sector;
    return true;
}

static const uint8_t *find_entry(uint32_t index, const PackFace *face, uint32_t codepoint,
                                 bool *failed)
{
    if (!open_leaf(index, face, codepoint, failed)) {
        return NULL;
    }
    uint32_t count = leaf_entries(face);
    int32_t position = last_at_or_below(state->sector, count, FONT_PACK_ENTRY_BYTES, codepoint);
    if (position < 0) {
        return NULL;
    }
    const uint8_t *entry = state->sector + (uint32_t)position * FONT_PACK_ENTRY_BYTES;
    bool usable = bytes_le16(entry) == codepoint &&
                  bitmap_fits(face, pack_word(entry + 8), glyph_bytes(entry));
    return usable ? entry : NULL;
}

static bool load_glyph(uint32_t index, const uint8_t *entry, PackSlot *slot)
{
    uint32_t bytes = glyph_bytes(entry);
    uint32_t offset = pack_word(entry + 8);
    slot->glyph = (Glyph){.codepoint = (uint16_t)bytes_le16(entry),
                          .bitmap_offset = 0,
                          .width = entry[2],
                          .height = entry[3],
                          .left = (int8_t)entry[4],
                          .top = (int8_t)entry[5],
                          .advance = entry[6]};
    return bytes == 0 ||
           read_face(index, offset, (uint8_t *)slot + offsetof(PackSlot, bitmap), bytes);
}

static uint32_t key_hash(uint32_t key)
{
    uint32_t hash = key * 2654435761u;
    return hash ^ (hash >> 16);
}

static uint8_t *cell_for(uint32_t key)
{
    uint8_t *cell = &cache_index[key_hash(key) % slot_count];
    while (*cell != 0 && slots[*cell - 1].key != key) {
        cell = &cache_index[slot_count + *cell - 1];
    }
    return cell;
}

static uint32_t *miss_cell(uint32_t key)
{
    uint32_t *keys = (uint32_t *)(cache_index + 2 * slot_count);
    uint32_t count = slot_count / 2;
    uint32_t first = key_hash(key) % count;
    uint32_t index = first;
    uint32_t probes = smaller(count, MISS_PROBES);
    for (uint32_t probe = 0; probe < probes; probe++) {
        if (keys[index] == 0 || keys[index] == key) {
            return &keys[index];
        }
        if (++index == count) {
            index = 0;
        }
    }
    return &keys[first];
}

static uint32_t slot_owner(uint32_t index)
{
    return slots[index & ~1u].wide ? index & ~1u : index;
}

static bool take_recent(uint32_t index, uint32_t width)
{
    bool recent = false;
    for (uint32_t end = index + width; index < end; index++) {
        PackSlot *slot = &slots[slot_owner(index)];
        recent |= slot->recent;
        slot->recent = false;
    }
    return recent;
}

static void evict(uint32_t index)
{
    uint32_t owner = slot_owner(index);
    PackSlot *slot = &slots[owner];
    if (slot->key != 0) {
        *cell_for(slot->key) = cache_index[slot_count + owner];
    }
    if (slot->wide) {
        clear_slot(slot + 1);
    }
    clear_slot(slot);
}

static uint32_t replacement_slot(uint32_t width)
{
    uint32_t index = (state->used + width - 1) & ~(width - 1);
    if (index < slot_count) {
        state->used = index + width;
        return index;
    }
    /* A large letter may have left the last slot free, and is about to take it as a victim. */
    state->used = slot_count;
    index = state->victim & ~(width - 1);
    while (take_recent(index, width)) {
        index = (index + width) % slot_count;
    }
    state->victim = (index + width) % slot_count;
    evict(index);
    evict(index + width - 1);
    return index;
}

typedef struct HeldIndex {
    size_t limit;
    uint16_t *cell;
    uint32_t *miss;
} HeldIndex;

static const Glyph *hold_glyph(uint32_t face, const PackFace *ready, uint32_t key, HeldIndex index)
{
    if (hold == FONT_PACK_HOLD_FREEZE && (face >= FONT_PACK_IMAGE_FACES || text_service_active())) {
        return NULL;
    }
    if (*index.miss == key || held_bytes + offsetof(PackSlot, bitmap) > index.limit) {
        return NULL;
    }
    bool failed = false;
    const uint8_t *entry = find_entry(face, ready, key & 0xFFFFu, &failed);
    if (entry == NULL) {
        if (!failed) {
            *index.miss = key;
        }
        return NULL;
    }
    uint32_t bytes = (offsetof(PackSlot, bitmap) + glyph_bytes(entry) + 3u) & ~3u;
    PackSlot *slot = (PackSlot *)((uint8_t *)slots + held_bytes);
    if (held_bytes + bytes > index.limit || !load_glyph(face, entry, slot)) {
        return NULL;
    }
    slot->key = key;
    *index.cell = (uint16_t)((held_bytes >> 2) + 1);
    held_bytes += bytes;
    return &slot->glyph;
}

static const Glyph *find_held(uint32_t face, const PackFace *ready, uint32_t codepoint)
{
    uint32_t key = (face + 1) << 16 | codepoint;
    uint32_t buckets = held_buckets();
    size_t limit = held_limit(buckets);
    uint16_t *table = held_table(limit);
    uint32_t bucket = key_hash(key);
    for (uint32_t probe = 0; probe < HELD_PROBES; probe++) {
        uint16_t *cell = &table[(bucket + probe) & (buckets - 1)];
        if (*cell == 0) {
            uint32_t *misses = (uint32_t *)(table + buckets);
            uint32_t *miss = &misses[bucket & (HELD_MISS_BUCKETS - 1)];
            return hold_glyph(face, ready, key, (HeldIndex){limit, cell, miss});
        }
        PackSlot *slot = (PackSlot *)((uint8_t *)slots + ((uint32_t)(*cell - 1) << 2));
        if (slot->key == key) {
            return &slot->glyph;
        }
    }
    return NULL;
}

static const Glyph *cache_glyph(uint32_t face, const PackFace *ready, uint32_t codepoint)
{
    uint32_t key = (face + 1) << 16 | codepoint;
    uint32_t *miss = miss_cell(key);
    if (*miss == key) {
        return NULL;
    }
    bool failed = false;
    const uint8_t *entry = find_entry(face, ready, codepoint, &failed);
    if (entry == NULL) {
        if (!failed) {
            *miss = key;
        }
        return NULL;
    }
    bool wide = glyph_bytes(entry) > SLOT_BITMAP;
    uint32_t index = replacement_slot(wide ? 2 : 1);
    PackSlot *slot = &slots[index];
    slot->wide = wide;
    cache_index[slot_count + index] = 0;
    if (!load_glyph(face, entry, slot)) {
        state->victim = index;
        return NULL;
    }
    slot->key = key;
    *cell_for(key) = (uint8_t)(index + 1);
    return &slot->glyph;
}

static const Glyph *find_cached(uint32_t face, const PackFace *ready, uint32_t codepoint)
{
    uint32_t found = *cell_for((face + 1) << 16 | codepoint);
    if (found == 0) {
        return cache_glyph(face, ready, codepoint);
    }
    PackSlot *slot = &slots[found - 1];
    slot->recent = true;
    return &slot->glyph;
}

const Glyph *font_pack_find(uint32_t face, uint32_t codepoint)
{
    const PackFace *ready = state != NULL && face < FONT_PACK_FACES ? ready_face(face) : NULL;
    if (ready == NULL || codepoint < ready->first || codepoint > ready->last) {
        return NULL;
    }
    if (hold != FONT_PACK_HOLD_NONE) {
        return find_held(face, ready, codepoint);
    }
    return find_cached(face, ready, codepoint);
}

const uint8_t *font_pack_bitmap(const Glyph *glyph)
{
    const uint8_t *address = (const uint8_t *)glyph;
    const uint8_t *start = (const uint8_t *)slots;
    size_t used_bytes = hold == FONT_PACK_HOLD_NONE ? slot_count * sizeof(PackSlot) : held_bytes;
    if (slots == NULL || address < start || address >= start + used_bytes) {
        return NULL;
    }
    return address + sizeof(Glyph);
}
