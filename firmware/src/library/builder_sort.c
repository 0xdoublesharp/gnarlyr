#include <stddef.h>

#include "builder_internal.h"

enum {
    STREAM_BUFFER = 4096,
    MAX_RUNS = 1024,
    MAX_FAN_IN = 32,
    MINIMUM_RUN_BUFFER = 512,
    MINIMUM_CHUNK = 8 * 1024
};

typedef struct Chunk {
    uint8_t *memory;
    uint32_t size;
    uint32_t used;
    uint32_t count;
} Chunk;

typedef struct Runs {
    Region *list;
    uint32_t count;
} Runs;

static uint32_t *chunk_offsets(const Chunk *chunk)
{
    return (uint32_t *)(void *)(chunk->memory + chunk->size - chunk->count * 4);
}

static bool fits(const Chunk *chunk, uint32_t length)
{
    uint32_t need = ((chunk->used + length + 3) & ~3u) + (chunk->count + 1) * 8;
    return need <= chunk->size;
}

static void add_record(Chunk *chunk, const uint8_t *record, uint32_t length)
{
    uint8_t *to = chunk->memory + chunk->used;
    for (uint32_t index = 0; index < length; index++) {
        to[index] = record[index];
    }
    chunk->count++;
    chunk_offsets(chunk)[0] = chunk->used;
    chunk->used += length;
}

static void merge(const Chunk *chunk, const uint32_t *from, uint32_t *to, uint32_t start,
                  uint32_t middle, uint32_t end, const SortJob *job)
{
    uint32_t left = start;
    uint32_t right = middle;
    for (uint32_t out = start; out < end; out++) {
        bool take_left = left < middle && (right >= end || job->compare(chunk->memory + from[left],
                                                                        chunk->memory + from[right],
                                                                        job->context) <= 0);
        to[out] = take_left ? from[left++] : from[right++];
    }
}

static uint32_t *sort_chunk(Chunk *chunk, const SortJob *job)
{
    uint32_t count = chunk->count;
    uint32_t *items = chunk_offsets(chunk);
    for (uint32_t low = 0, high = count; low + 1 < high; low++, high--) {
        uint32_t swap = items[low];
        items[low] = items[high - 1];
        items[high - 1] = swap;
    }
    uint32_t *scratch = (uint32_t *)(void *)(chunk->memory + ((chunk->used + 3) & ~3u));
    uint32_t *from = items;
    uint32_t *to = scratch;
    for (uint32_t width = 1; width < count; width *= 2) {
        for (uint32_t start = 0; start < count; start += 2 * width) {
            uint32_t middle = start + width < count ? start + width : count;
            uint32_t end = start + 2 * width < count ? start + 2 * width : count;
            merge(chunk, from, to, start, middle, end, job);
        }
        store_progress_add(job->store, (count >> 3) * job->store->progress.record_unit);
        uint32_t *swap = from;
        from = to;
        to = swap;
    }
    return from;
}

static bool write_run(const Chunk *chunk, const uint32_t *order, const SortJob *job,
                      uint8_t *buffer, Runs *runs)
{
    if (runs->count >= MAX_RUNS) {
        job->store->failed = true;
        return false;
    }
    Region region = store_take(job->store, chunk->used);
    if (job->store->failed) {
        return false;
    }
    Out out;
    out_open(&out, job->store, region, buffer, STREAM_BUFFER);
    for (uint32_t index = 0; index < chunk->count; index++) {
        const uint8_t *record = chunk->memory + order[index];
        if (!out_put(&out, record, builder_get16(record))) {
            return false;
        }
    }
    runs->list[runs->count++] = (Region){.offset = region.offset, .size = chunk->used};
    return out_close(&out);
}

static bool make_runs(const SortJob *job, Runs *runs)
{
    Arena *arena = job->arena;
    uint8_t *in_buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *out_buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *pending = arena_take(arena, BUILDER_MAX_RECORD);
    uint32_t left = arena_left(arena);
    Chunk chunk = {.memory = arena_take(arena, left), .size = left, .used = 0, .count = 0};
    if (arena->failed || left < MINIMUM_CHUNK) {
        arena->failed = true;
        return false;
    }
    In in;
    in_open(&in, job->store, job->input.offset, job->input.offset + job->input.size, in_buffer,
            STREAM_BUFFER);
    bool have_pending = false;
    for (;;) {
        if (!have_pending) {
            if (in_done(&in)) {
                break;
            }
            if (!in_record(&in, pending)) {
                return false;
            }
        }
        uint32_t length = builder_get16(pending);
        have_pending = false;
        if (!fits(&chunk, length)) {
            if (chunk.count == 0) {
                arena->failed = true;
                return false;
            }
            if (!write_run(&chunk, sort_chunk(&chunk, job), job, out_buffer, runs)) {
                return false;
            }
            chunk.used = 0;
            chunk.count = 0;
            have_pending = true;
            continue;
        }
        add_record(&chunk, pending, length);
    }
    return chunk.count == 0 || write_run(&chunk, sort_chunk(&chunk, job), job, out_buffer, runs);
}

static void select_winner(const SortJob *job, const Stream *heads, uint8_t *tree, uint32_t node)
{
    uint8_t left = tree[node * 2];
    uint8_t right = tree[node * 2 + 1];
    if (heads[left].live && heads[right].live) {
        int order = job->compare(heads[left].record, heads[right].record, job->context);
        /* Leaves wrap for non-power-of-two fan-in. Equal keys follow the original run order. */
        tree[node] = order < 0 || (order == 0 && left < right) ? left : right;
    } else {
        tree[node] = heads[left].live ? left : right;
    }
}

static bool merge_streams(const SortJob *job, Stream *heads, uint32_t count, Out *out)
{
    uint8_t tree[2 * MAX_FAN_IN];
    for (uint32_t run = 0; run < count; run++) {
        tree[count + run] = (uint8_t)run;
    }
    for (uint32_t node = count - 1; node > 0; node--) {
        select_winner(job, heads, tree, node);
    }
    while (heads[tree[1]].live) {
        uint8_t run = tree[1];
        Stream *head = &heads[run];
        if (!out_put(out, head->record, builder_get16(head->record)) || !stream_pull(head)) {
            return false;
        }
        for (uint32_t node = (count + run) / 2; node > 0; node /= 2) {
            select_winner(job, heads, tree, node);
        }
    }
    return out_close(out);
}

static bool merge_group(const SortJob *job, const Region *group, uint32_t count, Region *merged)
{
    Arena *arena = job->arena;
    uint32_t mark = arena->used;
    uint32_t total = 0;
    for (uint32_t index = 0; index < count; index++) {
        total += group[index].size;
    }
    Stream *heads = arena_take(arena, count * (uint32_t)sizeof(Stream));
    uint8_t *out_buffer = arena_take(arena, STREAM_BUFFER);
    for (uint32_t index = 0; heads != NULL && index < count; index++) {
        heads[index].record = arena_take(arena, BUILDER_MAX_RECORD);
    }
    uint32_t share = arena_left(arena) / (count > 0 ? count : 1);
    share &= ~7u;
    if (heads == NULL || arena->failed || share < MINIMUM_RUN_BUFFER) {
        arena->failed = true;
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        in_open(&heads[index].in, job->store, group[index].offset,
                group[index].offset + group[index].size, arena_take(arena, share), share);
        if (!stream_pull(&heads[index])) {
            return false;
        }
    }
    *merged = store_take(job->store, total);
    if (job->store->failed) {
        return false;
    }
    merged->size = total;
    Out out;
    out_open(&out, job->store, *merged, out_buffer, STREAM_BUFFER);
    bool closed = merge_streams(job, heads, count, &out);
    arena->used = mark;
    return closed;
}

bool sort_records(const SortJob *job, Region *output)
{
    Arena *arena = job->arena;
    uint32_t mark = arena->used;
    *output = (Region){.offset = job->input.offset, .size = 0};
    if (job->input.size == 0) {
        return true;
    }
    Runs runs = {.list = arena_take(arena, MAX_RUNS * (uint32_t)sizeof(Region)), .count = 0};
    uint32_t runs_mark = arena->used;
    if (runs.list == NULL || !make_runs(job, &runs)) {
        return false;
    }
    while (runs.count > 1) {
        arena->used = runs_mark;
        uint32_t merged = 0;
        for (uint32_t start = 0; start < runs.count; start += MAX_FAN_IN) {
            uint32_t count = runs.count - start < MAX_FAN_IN ? runs.count - start : MAX_FAN_IN;
            Region result = runs.list[start];
            if (count > 1 && !merge_group(job, runs.list + start, count, &result)) {
                return false;
            }
            runs.list[merged++] = result;
        }
        runs.count = merged;
    }
    *output = runs.list[0];
    arena->used = mark;
    return true;
}

bool builder_sort(BuilderState *state, Region input, SortCompare compare, Region *sorted)
{
    SortJob job = {
        .store = &state->store, .arena = &state->arena, .input = input, .compare = compare};
    return sort_records(&job, sorted);
}
