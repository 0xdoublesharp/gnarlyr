#include "mixtape_store.h"

#include <stddef.h>

enum {
    MEASURE = 1,
    CHECKPOINT,
    ALLOCATE,
    WRITE_TAPE,
    PUBLISH,
    OPEN,
    RECOVER
};

static uint16_t local_slot(uint16_t slot)
{
    return slot % MIX_CATALOG_SLOTS;
}

static StoreLoad open_catalog(MixtapeRoot *root, bool disc)
{
    return disc ? mix_catalog_open_disc(&root->catalog, path_file_store(&root->file))
                : mix_catalog_open(&root->catalog, path_file_store(&root->file));
}

StoreLoad mixtape_store_init(MixtapeStore *store)
{
    *store = (MixtapeStore){.roots = {{.file.path = "/" FIRMWARE_DATA_DIRECTORY "/mixes.bin"},
                                      {.file.path = "/" FIRMWARE_DATA_DIRECTORY "/mixes2.bin"},
                                      {.file.path = "/" FIRMWARE_DATA_DIRECTORY "/mixes3.bin"},
                                      {.file.path = "/" FIRMWARE_DATA_DIRECTORY "/discs.bin"}}};
    for (int disc = 0; disc <= MIX_PLAYLIST_BANKS; disc++) {
        MixtapeRoot *root = &store->roots[disc];
        root->load = path_file_find(&root->file) ? open_catalog(root, disc == MIX_PLAYLIST_BANKS)
                                                 : STORE_EMPTY;
    }
    return store->roots[0].load;
}

bool mixtape_store_read(const MixtapeStore *store, uint16_t slot, MixEntry *entry)
{
    if (slot >= MIX_SLOT_COUNT) {
        return false;
    }
    const MixtapeRoot *root = &store->roots[slot / MIX_CATALOG_SLOTS];
    if (root->load != STORE_EMPTY && root->load != STORE_READY) {
        return false;
    }
    if (root->load == STORE_EMPTY) {
        *entry = (MixEntry){0};
        return true;
    }
    return mix_catalog_read(&root->catalog, local_slot(slot), entry);
}

static bool writable_catalog(MixtapeStore *store, uint16_t slot)
{
    bool disc = mix_is_disc(slot);
    MixtapeRoot *root = &store->roots[slot / MIX_CATALOG_SLOTS];
    if (store->result == STORE_WORKING ||
        (root->load != STORE_READY && root->load != STORE_EMPTY) ||
        !path_file_prepare(&root->file, MIX_CATALOG_BYTES)) {
        return false;
    }
    root->load = open_catalog(root, disc);
    return root->load == STORE_READY || root->load == STORE_EMPTY;
}

static bool copy_name(char *to, const char *from)
{
    bool named = false;
    if (from == NULL) {
        return false;
    }
    for (int index = 0; index < MIX_NAME_BYTES; index++) {
        uint8_t value = (uint8_t)from[index];
        to[index] = (char)value;
        if (value == 0) {
            return named;
        }
        if (value < 32 || value == 127) {
            return false;
        }
        named |= value != ' ';
    }
    return false;
}

static bool begin_catalog(MixtapeStore *store, MixEntry entry, uint8_t stage)
{
    MixCatalog *catalog = &store->roots[store->slot / MIX_CATALOG_SLOTS].catalog;
    MixPatch patch = {.entry = entry, .slot = local_slot(store->slot)};
    if (!mix_catalog_begin(&store->job.catalog, catalog, catalog->generation, patch)) {
        return false;
    }
    store->stage = stage;
    store->result = STORE_WORKING;
    return true;
}

static bool saves_content(MixtapeOperation operation)
{
    return operation == MIXTAPE_SAVE || operation == MIXTAPE_DUPLICATE;
}

static bool valid_content(bool disc, MixtapeChange change)
{
    uint16_t count = change.source.count;
    if (count != 0 && change.source.read == NULL) {
        return false;
    }
    if (disc) {
        uint8_t allowed = change.operation == MIXTAPE_DUPLICATE ? MIX_DISC_FLAGS : MIX_DISC_PREGAP;
        return (change.flags & ~allowed) == 0 && count != 0 && count <= MIX_DISC_TRACKS &&
               (change.side_minutes == 74 || change.side_minutes == 80) && change.side_a_count == 0;
    }
    return change.flags == 0 && (change.side_minutes == 0 ||
                                 (change.slot < MIX_CATALOG_SLOTS &&
                                  (change.side_minutes == 30 || change.side_minutes == 45) &&
                                  change.side_a_count <= count && change.side_a_count <= 64 &&
                                  count - change.side_a_count <= 64));
}

static bool verified_contents(const MixtapeStore *store, uint16_t slot, const MixEntry *entry)
{
    return (store->stage == OPEN || store->stage == RECOVER) && store->result == STORE_DONE &&
           store->slot == slot && store->entry.file_bank == entry->file_bank &&
           store->tape.generation == entry->generation && store->tape.count == entry->count &&
           store->tape.bytes == entry->bytes;
}

static bool valid_change(const MixtapeStore *store, MixtapeChange change, const MixEntry *previous)
{
    bool disc = mix_is_disc(change.slot);
    switch (change.operation) {
    case MIXTAPE_SAVE:
        return (previous->flags & MIX_DISC_FINALIZED) == 0 && valid_content(disc, change);
    case MIXTAPE_DUPLICATE:
        return disc && !previous->active && valid_content(disc, change);
    case MIXTAPE_RENAME:
    case MIXTAPE_DELETE:
        return previous->active;
    case MIXTAPE_FINALIZE:
        return disc && previous->active && (previous->flags & MIX_DISC_FINALIZED) == 0 &&
               store->entry.flags == previous->flags &&
               verified_contents(store, change.slot, previous);
    case MIXTAPE_DISC_GAP:
        return disc && previous->active && (previous->flags & MIX_DISC_FINALIZED) == 0 &&
               (change.flags & ~MIX_DISC_PREGAP) == 0;
    }
    return false;
}

bool mixtape_store_change(MixtapeStore *store, MixtapeChange change)
{
    MixEntry previous;
    if (store->result == STORE_WORKING || !mixtape_store_read(store, change.slot, &previous) ||
        !valid_change(store, change, &previous) || !writable_catalog(store, change.slot) ||
        !mixtape_store_read(store, change.slot, &previous) ||
        !valid_change(store, change, &previous)) {
        return false;
    }
    MixEntry next = previous;
    bool content = saves_content(change.operation);
    if ((content || change.operation == MIXTAPE_RENAME) && !copy_name(next.name, change.name)) {
        return false;
    }
    store->slot = change.slot;
    if (change.operation == MIXTAPE_DELETE) {
        next = (MixEntry){.generation = previous.generation};
    } else if (change.operation == MIXTAPE_FINALIZE) {
        next.flags |= MIX_DISC_FINALIZED;
    } else if (change.operation == MIXTAPE_DISC_GAP) {
        next.flags = change.flags;
    }
    store->entry = next;
    if (!content) {
        return begin_catalog(store, next, PUBLISH);
    }
    store->entry.side_minutes = change.side_minutes;
    store->entry.side_a_count = change.side_minutes != 0 ? change.side_a_count : 0;
    store->entry.flags = change.flags & MIX_DISC_PREGAP;
    store->entry.active = true;
    store->entry.generation++;
    store->entry.file_bank = previous.active ? (uint8_t)(1 - previous.file_bank) : 0;
    mix_measure_begin(&store->measured, change.source);
    store->stage = MEASURE;
    store->result = STORE_WORKING;
    return true;
}

static void data_path(MixtapeStore *store)
{
    store->data_file.file.path = store->data_file.path;
    if (mix_is_disc(store->slot)) {
        mix_disc_path(local_slot(store->slot), store->entry.file_bank, store->data_file.path);
    } else {
        mix_tape_path(store->slot, store->entry.file_bank, store->data_file.path);
    }
}

static bool start_check(MixtapeStore *store)
{
    data_path(store);
    if (!path_file_find(&store->data_file.file)) {
        store->tape.load = STORE_UNREADABLE;
        return false;
    }
    mix_tape_check_begin(&store->job.check, &store->tape, path_file_store(&store->data_file.file),
                         store->entry.generation);
    return true;
}

bool mixtape_store_open(MixtapeStore *store, uint16_t slot)
{
    if (store->result == STORE_WORKING || !mixtape_store_read(store, slot, &store->entry) ||
        !store->entry.active) {
        return false;
    }
    store->slot = slot;
    store->recovered = false;
    store->stage = OPEN;
    store->result = STORE_WORKING;
    if (!start_check(store)) {
        store->job.check.result = STORE_FAILED;
    }
    return true;
}

static bool allocate_tape(MixtapeStore *store)
{
    uint32_t size = STORE_BLOCK_BYTES + store->measured.bytes;
    data_path(store);
    if (path_file_find(&store->data_file.file) && store->data_file.file.size < size &&
        !hal_file_remove(store->data_file.file.path)) {
        return false;
    }
    if (!path_file_prepare(&store->data_file.file, size)) {
        return false;
    }
    return mix_tape_write_begin(&store->job.writer, path_file_store(&store->data_file.file),
                                &store->measured, store->entry.generation);
}

static StoreResult measure(MixtapeStore *store)
{
    StoreResult result = mix_measure_step(&store->measured);
    if (result != STORE_DONE) {
        return result;
    }
    MixEntry previous;
    if (!mixtape_store_read(store, store->slot, &previous) ||
        !begin_catalog(store, previous, CHECKPOINT)) {
        return STORE_FAILED;
    }
    store->entry.count = store->measured.source.count;
    store->entry.bytes = store->measured.bytes;
    return STORE_WORKING;
}

static bool previous_tape(MixtapeStore *store)
{
    MixCatalog previous = store->roots[store->slot / MIX_CATALOG_SLOTS].catalog;
    MixEntry entry;
    if (store->recovered || (store->entry.flags & MIX_DISC_FINALIZED) != 0 ||
        mix_catalog_previous(&previous) != STORE_READY ||
        !mix_catalog_read(&previous, local_slot(store->slot), &entry) || !entry.active ||
        (entry.generation == store->entry.generation &&
         entry.file_bank == store->entry.file_bank)) {
        return false;
    }
    store->entry = entry;
    store->recovered = true;
    return start_check(store);
}

static StoreResult open_tape(MixtapeStore *store)
{
    StoreResult result = mix_tape_check_step(&store->job.check);
    if (result == STORE_DONE &&
        (store->entry.count != store->tape.count || store->entry.bytes != store->tape.bytes)) {
        result = STORE_FAILED;
        store->tape.load = STORE_CORRUPT;
    }
    if (result == STORE_DONE && store->recovered) {
        return begin_catalog(store, store->entry, RECOVER) ? STORE_WORKING : STORE_FAILED;
    }
    if (result == STORE_FAILED && store->tape.load != STORE_UNSUPPORTED && previous_tape(store)) {
        return STORE_WORKING;
    }
    return result;
}

StoreResult mixtape_store_step(MixtapeStore *store)
{
    if (store->result != STORE_WORKING) {
        return store->result;
    }
    StoreResult result = STORE_FAILED;
    switch (store->stage) {
    case MEASURE:
        result = measure(store);
        break;
    case CHECKPOINT:
        result = mix_catalog_step(&store->job.catalog);
        if (result == STORE_DONE) {
            store->roots[store->slot / MIX_CATALOG_SLOTS].load = STORE_READY;
            store->stage = ALLOCATE;
            result = STORE_WORKING;
        }
        break;
    case ALLOCATE:
        result = allocate_tape(store) ? STORE_WORKING : STORE_FAILED;
        store->stage = WRITE_TAPE;
        break;
    case WRITE_TAPE:
        result = mix_tape_write_step(&store->job.writer);
        if (result == STORE_DONE) {
            result = begin_catalog(store, store->entry, PUBLISH) ? STORE_WORKING : STORE_FAILED;
        }
        break;
    case PUBLISH:
    case RECOVER:
        result = mix_catalog_step(&store->job.catalog);
        if (result == STORE_DONE) {
            store->roots[store->slot / MIX_CATALOG_SLOTS].load = STORE_READY;
        }
        break;
    case OPEN:
        result = open_tape(store);
        break;
    }
    store->result = result;
    return result;
}

void mixtape_store_cancel(MixtapeStore *store)
{
    if (store->result == STORE_WORKING) {
        if (store->stage == CHECKPOINT || store->stage == PUBLISH || store->stage == RECOVER) {
            mix_catalog_abort(&store->job.catalog);
        } else if (store->stage == WRITE_TAPE) {
            mix_tape_write_abort(&store->job.writer);
        }
        store->result = STORE_FAILED;
    }
}
