#include "playback/store.h"

#include <stddef.h>

#include "core/hash.h"

enum {
    STAGE_INVALIDATE,
    STAGE_WRITE,
    STAGE_VERIFY,
    STAGE_COMMIT
};

StoreScan store_scan_begin(void)
{
    return (StoreScan){.position = 0, .hash = HASH_START};
}

__attribute__((noinline)) uint32_t store_scan_chunk(const StoreScan *scan, uint32_t bytes)
{
    uint32_t left = bytes - scan->position;
    return left < STORE_BLOCK_BYTES ? left : STORE_BLOCK_BYTES;
}

static uint32_t payload_offset(const StoreSlot *slot, uint32_t position)
{
    return slot->offset + STORE_BLOCK_BYTES + position;
}

bool store_scan_next(const StoreSlot *slot, StoreScan *scan, uint32_t bytes, uint8_t *block)
{
    uint32_t count = store_scan_chunk(scan, bytes);
    if (!store_file_read(slot->file, payload_offset(slot, scan->position), block, count)) {
        return false;
    }
    scan->hash = hash_update(scan->hash, block, count);
    scan->position += count;
    return true;
}

void store_write_begin(StoreWrite *job, const uint32_t *active)
{
    job->written = store_scan_begin();
    job->verified = store_scan_begin();
    job->active = active != NULL ? *active : 0;
    job->has_active = active != NULL;
    job->stage = STAGE_INVALIDATE;
    job->result = STORE_WORKING;
}

static StoreResult finish(StoreWrite *job, StoreResult result)
{
    job->result = result;
    return result;
}

static StoreResult invalidate(StoreWrite *job, const StoreSlot *slot)
{
    uint8_t block[STORE_BLOCK_BYTES] = {0};
    if (!store_file_write(slot->file, slot->offset, block, sizeof block)) {
        return finish(job, STORE_FAILED);
    }
    job->stage = job->header.bytes == 0 ? STAGE_COMMIT : STAGE_WRITE;
    return STORE_WORKING;
}

static StoreResult write_block(StoreWrite *job, const StoreSlot *slot, StoreFill fill)
{
    StoreBlock block;
    uint32_t position = job->written.position;
    uint32_t count = store_scan_chunk(&job->written, job->header.bytes);
    if (fill.fill == NULL || !fill.fill(fill.context, position, &block, count) ||
        !store_file_write(slot->file, payload_offset(slot, position), block.bytes, count)) {
        return finish(job, STORE_FAILED);
    }
    job->written.hash = hash_update(job->written.hash, block.bytes, count);
    job->written.position += count;
    if (job->written.position == job->header.bytes) {
        job->stage = STAGE_VERIFY;
    }
    return STORE_WORKING;
}

static StoreResult verify_block(StoreWrite *job, const StoreSlot *slot)
{
    uint8_t block[STORE_BLOCK_BYTES];
    if (!store_scan_next(slot, &job->verified, job->header.bytes, block)) {
        return finish(job, STORE_FAILED);
    }
    if (job->verified.position < job->header.bytes) {
        return STORE_WORKING;
    }
    if (job->verified.hash != job->written.hash) {
        return finish(job, STORE_FAILED);
    }
    job->stage = STAGE_COMMIT;
    return STORE_WORKING;
}

static StoreResult commit(StoreWrite *job, const StoreSlot *slot)
{
    uint8_t block[STORE_BLOCK_BYTES] = {0};
    job->header.hash = job->written.hash;
    store_encode(slot->kind, &job->header, block);
    return finish(job, store_publish(slot, block, job->has_active ? &job->active : NULL));
}

StoreResult store_write_step(StoreWrite *job, const StoreSlot *slot, StoreFill fill)
{
    if (job->result != STORE_WORKING) {
        return job->result;
    }
    switch (job->stage) {
    case STAGE_INVALIDATE:
        return invalidate(job, slot);
    case STAGE_WRITE:
        return write_block(job, slot, fill);
    case STAGE_VERIFY:
        return verify_block(job, slot);
    case STAGE_COMMIT:
        return commit(job, slot);
    }
    return finish(job, STORE_FAILED);
}
