#include "listening_export_file.h"
#include "listening_work.h"

#include <string.h>

#include "core/hash.h"
#include "core/string_builder.h"
#include "hal/system.h"

enum {
    LOG_EXTENSION_BYTES = 4,
    HEADER_PROBE_BYTES = 256,
    COMPARE_CHUNK_BYTES = 256,
    MAX_HEADER_LINES = 3,
    MAX_SUFFIX_TRIES = 1000
};

typedef enum CandidateKind {
    CANDIDATE_OWNED,
    CANDIDATE_FOREIGN,
    CANDIDATE_ERROR
} CandidateKind;

enum {
    COMPARE_LINE_START,
    COMPARE_PLAY,
    COMPARE_PAD_HASH,
    COMPARE_PAD_MAYBE,
    COMPARE_PAD_LINE,
    COMPARE_PAD_OK,
    COMPARE_PAD_SPACE
};

static const char SCROBBLER_BANNER[] = "#AUDIOSCROBBLER/1.1\n";

static uint32_t history_first(const ListeningRoot *root)
{
    return root->next > root->counters.totals.plays ? root->next - root->counters.totals.plays : 1;
}

__attribute__((noinline)) static void format_candidate(uint32_t first, uint32_t suffix, char *path,
                                                       size_t capacity)
{
    StringBuilder name = string_builder_make(path, capacity);
    string_builder_append(&name, LISTENING_EXPORT_PATH);
    if (first == 1 && suffix == 0) {
        return;
    }
    name.length -= LOG_EXTENSION_BYTES;
    const char *extension = LISTENING_EXPORT_PATH + name.length;
    string_builder_append_char(&name, '-');
    string_builder_append_unsigned(&name, first);
    if (suffix > 0) {
        string_builder_append_char(&name, '-');
        string_builder_append_unsigned(&name, suffix + 1);
    }
    string_builder_append(&name, extension);
}

static bool reserve_ok(HalReserveResult result, StringId *reason)
{
    if (result == HAL_RESERVE_CREATED) {
        return true;
    }
    *reason = result == HAL_RESERVE_NO_SPACE ? STR_STORAGE_FULL : STR_EXPORT_WRITE_FAILED;
    return false;
}

__attribute__((noinline)) static CandidateKind skip_headers(HalFile file, uint32_t *offset)
{
    uint8_t head[HEADER_PROBE_BYTES];
    uint32_t count = file.size < sizeof head ? file.size : sizeof head;
    uint32_t at = sizeof SCROBBLER_BANNER - 1;
    if (count < at) {
        return CANDIDATE_FOREIGN;
    }
    if (!hal_file_read(file, 0, head, count)) {
        return CANDIDATE_ERROR;
    }
    if (memcmp(head, SCROBBLER_BANNER, at) != 0) {
        return CANDIDATE_FOREIGN;
    }
    for (int lines = 1; lines < MAX_HEADER_LINES && at < count && head[at] == '#'; lines++) {
        uint32_t end = at;
        while (end < count && head[end] != '\n' && head[end] != '\t') {
            end++;
        }
        if (end < count && head[end] == '\t') {
            break;
        }
        if (end == count) {
            return CANDIDATE_FOREIGN;
        }
        at = end + 1;
    }
    if (at >= count) {
        return CANDIDATE_FOREIGN;
    }
    *offset = at;
    return CANDIDATE_OWNED;
}

static bool step_byte(ListeningExportCommit *commit, uint8_t byte, bool matches)
{
    uint8_t mode = commit->mode;
    if (mode >= COMPARE_PAD_LINE) {
        commit->mode = mode == COMPARE_PAD_LINE ? COMPARE_PAD_OK
                       : byte == '\n'           ? COMPARE_PAD_LINE
                                                : COMPARE_PAD_SPACE;
        return mode == COMPARE_PAD_LINE ? byte == '#' : (byte == '\n' || byte == ' ');
    }
    if (matches) {
        if (byte == '\n') {
            commit->saw_play |= mode == COMPARE_PLAY;
            commit->mode = COMPARE_LINE_START;
        } else if (mode == COMPARE_LINE_START) {
            commit->mode = byte == '#' ? COMPARE_PAD_HASH : COMPARE_PLAY;
        } else if (mode != COMPARE_PLAY) {
            commit->mode = byte == ' ' ? COMPARE_PAD_MAYBE : COMPARE_PLAY;
        }
        return true;
    }
    if (mode == COMPARE_LINE_START && byte == '#') {
        commit->mode = COMPARE_PAD_OK;
        return true;
    }
    if ((mode == COMPARE_PAD_HASH || mode == COMPARE_PAD_MAYBE) && (byte == ' ' || byte == '\n')) {
        commit->mode = byte == '\n' ? COMPARE_PAD_LINE : COMPARE_PAD_SPACE;
        return true;
    }
    return false;
}

static bool cand_eof_owned(const ListeningExportCommit *commit)
{
    return commit->saw_play && commit->mode != COMPARE_PLAY && commit->mode != COMPARE_PAD_MAYBE &&
           commit->mode != COMPARE_PAD_SPACE;
}

__attribute__((noinline)) static void close_cand(ListeningExportCommit *commit)
{
    if (commit->cand_open) {
        hal_file_close(&commit->cand);
        commit->cand_open = false;
    }
}

void listening_export_commit_abort(ListeningExportCommit *commit)
{
    if (commit->staged_open) {
        (void)hal_file_stage(&commit->staged, NULL, 0, HAL_STAGE_DISCARD);
        commit->staged_open = false;
    }
    close_cand(commit);
}

static bool compare_cand_chunk(ListeningExportCommit *commit, const uint8_t *gen, uint32_t limit)
{
    uint8_t cand_buf[COMPARE_CHUNK_BYTES];
    uint32_t left = commit->cand.size - commit->cand_off;
    uint32_t count = left < limit ? left : limit;
    count = count < COMPARE_CHUNK_BYTES ? count : COMPARE_CHUNK_BYTES;
    if (count > 0) {
        hal_system_keep_alive();
        if (!hal_file_read(commit->cand, commit->cand_off, cand_buf, count)) {
            commit->compare = LISTENING_COMPARE_IO_ERROR;
            return false;
        }
        uint32_t matched = 0;
        for (; matched < count; matched++) {
            uint8_t byte = cand_buf[matched];
            commit->cand_off++;
            if (!step_byte(commit, byte, gen != NULL && byte == gen[matched])) {
                commit->compare = LISTENING_COMPARE_MISMATCH;
                return false;
            }
            if (gen != NULL && commit->mode >= COMPARE_PAD_LINE) {
                commit->compare = LISTENING_COMPARE_DRAIN;
                break;
            }
        }
        if (gen != NULL) {
            commit->prefix_hash = hash_update(commit->prefix_hash, gen, matched);
            commit->prefix_bytes += matched;
            if (matched < count) {
                return false;
            }
        }
    }
    if (commit->cand_off >= commit->cand.size) {
        commit->compare =
            cand_eof_owned(commit) ? LISTENING_COMPARE_MATCHED : LISTENING_COMPARE_MISMATCH;
        return false;
    }
    return true;
}

__attribute__((noinline)) static const uint8_t *body_bytes(uint32_t offset, const void *bytes,
                                                           uint32_t *length)
{
    uint32_t header = listening_export_header_length();
    uint32_t skip = offset < header ? header - offset : 0;
    if (skip > *length) {
        skip = *length;
    }
    *length -= skip;
    return (const uint8_t *)bytes + skip;
}

static bool compare_sink_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    ListeningExportCommit *commit = context;
    const uint8_t *gen = body_bytes(offset, bytes, &length);
    for (uint32_t pos = 0; pos < length;) {
        uint32_t before = commit->cand_off;
        if (!compare_cand_chunk(commit, gen + pos, length - pos)) {
            return false;
        }
        pos += commit->cand_off - before;
    }
    return true;
}

static bool staged_sink_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    ListeningExportCommit *commit = context;
    if (!hal_file_write_open(commit->staged, offset, bytes, length)) {
        return false;
    }
    const uint8_t *data = body_bytes(offset, bytes, &length);
    uint32_t left = commit->prefix_bytes - commit->write_bytes;
    uint32_t take = length < left ? length : left;
    commit->write_hash = hash_update(commit->write_hash, data, take);
    commit->write_bytes += take;
    return true;
}

__attribute__((noinline)) static bool
restart_sink(ListeningExportCommit *commit, ListeningExport *job,
             bool (*write)(void *context, uint32_t offset, const void *bytes, uint32_t length),
             StringId *reason)
{
    StoreFile file = {.source = {.context = commit}, .write = write, .size = commit->bytes};
    if (listening_export_restart(job, file)) {
        return true;
    }
    listening_export_commit_abort(commit);
    *reason = STR_HISTORY_UNAVAILABLE;
    return false;
}

__attribute__((noinline)) static StoreResult
open_stage(ListeningExportCommit *commit, ListeningExport *job, const char *path, StringId *reason)
{
    HalStageAction action = commit->replace ? HAL_STAGE_OPEN_REPLACE : HAL_STAGE_OPEN;
    HalReserveResult result = hal_file_stage(&commit->staged, path, commit->bytes, action);
    if (result == HAL_RESERVE_EXISTS) {
        commit->suffix++;
        return STORE_WORKING;
    }
    if (!reserve_ok(result, reason)) {
        return STORE_FAILED;
    }
    commit->staged_open = true;
    commit->write_bytes = 0;
    commit->write_hash = HASH_START;
    return restart_sink(commit, job, staged_sink_write, reason) ? STORE_DONE : STORE_FAILED;
}

__attribute__((noinline)) static StoreResult resolve_compare(ListeningExportCommit *commit,
                                                             ListeningExport *job, const char *path,
                                                             StringId *reason)
{
    if (commit->compare == LISTENING_COMPARE_DRAIN) {
        return STORE_WORKING;
    }
    close_cand(commit);
    if (commit->compare == LISTENING_COMPARE_MATCHED) {
        commit->replace = true;
        return open_stage(commit, job, path, reason);
    }
    if (commit->compare == LISTENING_COMPARE_MISMATCH) {
        commit->suffix++;
        return STORE_WORKING;
    }
    *reason = commit->compare == LISTENING_COMPARE_IO_ERROR ? STR_EXPORT_WRITE_FAILED
                                                            : STR_HISTORY_UNAVAILABLE;
    return STORE_FAILED;
}

static StoreResult prepare_step(ListeningExportCommit *commit, ListeningExport *job, char *path,
                                StringId *reason)
{
    hal_system_keep_alive();
    if (commit->cand_open) {
        return compare_cand_chunk(commit, NULL, COMPARE_CHUNK_BYTES)
                   ? STORE_WORKING
                   : resolve_compare(commit, job, path, reason);
    }
    if (commit->suffix >= MAX_SUFFIX_TRIES) {
        *reason = STR_EXPORT_WRITE_FAILED;
        return STORE_FAILED;
    }
    format_candidate(commit->first, commit->suffix, path, LISTENING_VALUE_BYTES);
    commit->prefix_bytes = 0;
    commit->prefix_hash = HASH_START;
    HalFile probe = {.handle = -1};
    HalReserveResult check = hal_file_stage(&probe, path, 0, HAL_STAGE_CHECK);
    if (check == HAL_RESERVE_CREATED) {
        commit->replace = false;
        return open_stage(commit, job, path, reason);
    }
    if (check != HAL_RESERVE_EXISTS) {
        *reason = STR_EXPORT_WRITE_FAILED;
        return STORE_FAILED;
    }
    if (!hal_file_open(&commit->cand, path)) {
        commit->suffix++;
        return STORE_WORKING;
    }
    commit->cand_open = true;
    CandidateKind kind = commit->cand.size == 0 || commit->cand.size > LISTENING_EXPORT_FILE_BYTES
                             ? CANDIDATE_FOREIGN
                             : skip_headers(commit->cand, &commit->cand_off);
    if (kind != CANDIDATE_OWNED) {
        close_cand(commit);
        if (kind == CANDIDATE_ERROR) {
            *reason = STR_EXPORT_WRITE_FAILED;
            return STORE_FAILED;
        }
        commit->suffix++;
        return STORE_WORKING;
    }
    commit->mode = COMPARE_LINE_START;
    commit->compare = LISTENING_COMPARE_RUNNING;
    commit->saw_play = false;
    return restart_sink(commit, job, compare_sink_write, reason) ? STORE_WORKING : STORE_FAILED;
}

static StoreResult stage_commit(ListeningExportCommit *commit, const char *path, StringId *reason)
{
    HalReserveResult result = HAL_RESERVE_FAILED;
    if (!commit->replace || (commit->write_bytes == commit->prefix_bytes &&
                             commit->write_hash == commit->prefix_hash)) {
        HalStageAction action =
            commit->replace ? HAL_STAGE_COMMIT_REPLACE : HAL_STAGE_COMMIT_CREATE;
        result = hal_file_stage(&commit->staged, path, 0, action);
    }
    if (result == HAL_RESERVE_CREATED) {
        commit->staged_open = false;
        return STORE_DONE;
    }
    listening_export_commit_abort(commit);
    if (result == HAL_RESERVE_EXISTS) {
        commit->suffix++;
        return STORE_WORKING;
    }
    (void)reserve_ok(result, reason);
    return STORE_FAILED;
}

static void set_result(ListeningWork *work, StoreResult result, uint8_t done_stage,
                       uint8_t work_stage)
{
    work->export_stage = result == STORE_DONE      ? done_stage
                         : result == STORE_WORKING ? work_stage
                                                   : EXPORT_FAILED;
}

void listening_export_file_step(ListeningWork *work, StoreResult stream, bool clearing)
{
    ListeningExport *job = &work->export_job;
    ListeningExportCommit *commit = &work->export_commit;
    if (work->export_stage == EXPORT_COMPARE) {
        StoreResult next;
        if (stream == STORE_IDLE) {
            next = prepare_step(commit, job, work->export_path, &work->export_reason);
        } else {
            if (stream == STORE_DONE) {
                commit->compare = commit->cand_off < commit->cand.size ? LISTENING_COMPARE_DRAIN
                                  : cand_eof_owned(commit)             ? LISTENING_COMPARE_MATCHED
                                                                       : LISTENING_COMPARE_MISMATCH;
            }
            next = resolve_compare(commit, job, work->export_path, &work->export_reason);
        }
        set_result(work, next, EXPORT_WRITE, EXPORT_COMPARE);
        return;
    }
    bool writing = work->export_stage == EXPORT_WRITE;
    if (stream != STORE_DONE ||
        (clearing && (writing ? job->exported : job->plays) != job->cursor.kept)) {
        listening_export_commit_abort(commit);
        work->export_reason = writing ? STR_EXPORT_WRITE_FAILED : STR_HISTORY_UNAVAILABLE;
        work->export_stage = EXPORT_FAILED;
    } else if (writing) {
        set_result(work, stage_commit(commit, work->export_path, &work->export_reason), EXPORT_DONE,
                   EXPORT_COMPARE);
    } else if (job->plays == 0) {
        work->export_stage = EXPORT_EMPTY;
    } else {
        uint32_t bytes =
            job->bytes < LISTENING_EXPORT_FILE_BYTES ? job->bytes : LISTENING_EXPORT_FILE_BYTES;
        *commit =
            (ListeningExportCommit){.bytes = bytes, .first = history_first(&job->cursor.log->root)};
        format_candidate(commit->first, 0, work->export_path, LISTENING_VALUE_BYTES);
        work->export_stage = EXPORT_COMPARE;
    }
}
