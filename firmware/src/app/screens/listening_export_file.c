#include "listening_export_file.h"
#include "listening_work.h"

#include <string.h>

#include "core/string_builder.h"
#include "hal/system.h"
#include "playback/listening_export.h"

enum {
    LOG_EXTENSION_BYTES = 4,
    HEADER_PROBE_BYTES = 256,
    COMPARE_CHUNK_BYTES = 256,
    COPY_CHUNK_BYTES = 512,
    MAX_HEADER_LINES = 3,
    MAX_SUFFIX_TRIES = 1000
};

typedef enum CandidateKind {
    CANDIDATE_ABSENT,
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

const char LISTENING_EXPORT_TEMP_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/scrobbler.tmp";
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

void listening_export_default_path(const ListeningRoot *root, char *path, size_t capacity)
{
    format_candidate(history_first(root), 0, path, capacity);
}

static bool reserve_ok(HalReserveResult result, StringId *reason)
{
    if (result == HAL_RESERVE_CREATED) {
        return true;
    }
    *reason = result == HAL_RESERVE_NO_SPACE ? STR_STORAGE_FULL : STR_EXPORT_WRITE_FAILED;
    return false;
}

bool listening_export_prepare_temp(uint32_t bytes, StringId *reason)
{
    (void)hal_file_remove(LISTENING_EXPORT_TEMP_PATH);
    return reserve_ok(hal_file_reserve(LISTENING_EXPORT_TEMP_PATH, bytes), reason);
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
        commit->tmp_off++;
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

__attribute__((noinline)) static void close_handle(HalFile *file, bool *open)
{
    if (*open) {
        hal_file_close(file);
        *open = false;
    }
}

void listening_export_commit_abort(ListeningExportCommit *commit)
{
    if (commit->staged_open) {
        (void)hal_file_stage(&commit->staged, NULL, 0, HAL_STAGE_DISCARD);
        commit->staged_open = false;
    }
    close_handle(&commit->cand, &commit->cand_open);
    close_handle(&commit->tmp, &commit->tmp_open);
}

__attribute__((noinline)) static StoreResult finish_commit(ListeningExportCommit *commit,
                                                           StoreResult out)
{
    listening_export_commit_abort(commit);
    (void)hal_file_remove(LISTENING_EXPORT_TEMP_PATH);
    return out;
}

static StoreResult copy_step(ListeningExportCommit *commit, const char *path, uint8_t *buf,
                             StringId *reason)
{
    if (!commit->staged_open) {
        HalStageAction open = commit->replace ? HAL_STAGE_OPEN_REPLACE : HAL_STAGE_OPEN;
        HalReserveResult open_result =
            hal_file_stage(&commit->staged, path, commit->tmp.size, open);
        if (open_result == HAL_RESERVE_EXISTS) {
            commit->target_ready = false;
            commit->suffix++;
            return STORE_WORKING;
        }
        if (!reserve_ok(open_result, reason)) {
            return finish_commit(commit, STORE_FAILED);
        }
        commit->staged_open = true;
        commit->copy_off = 0;
        return STORE_WORKING;
    }
    if (commit->copy_off < commit->tmp.size) {
        uint32_t left = commit->tmp.size - commit->copy_off;
        uint32_t count = left < COPY_CHUNK_BYTES ? left : COPY_CHUNK_BYTES;
        if (!hal_file_read(commit->tmp, commit->copy_off, buf, count) ||
            !hal_file_write_open(commit->staged, commit->copy_off, buf, count)) {
            *reason = STR_EXPORT_WRITE_FAILED;
            return finish_commit(commit, STORE_FAILED);
        }
        commit->copy_off += count;
        return STORE_WORKING;
    }
    HalReserveResult result =
        hal_file_stage(&commit->staged, path, 0,
                       commit->replace ? HAL_STAGE_COMMIT_REPLACE : HAL_STAGE_COMMIT_CREATE);
    if (result == HAL_RESERVE_EXISTS) {
        commit->target_ready = false;
        commit->suffix++;
        return STORE_WORKING;
    }
    if (result == HAL_RESERVE_CREATED) {
        commit->staged_open = false;
    }
    return finish_commit(commit, reserve_ok(result, reason) ? STORE_DONE : STORE_FAILED);
}

StoreResult listening_export_commit_step(ListeningExportCommit *commit, const ListeningRoot *root,
                                         char *path, StringId *reason)
{
    uint8_t buf[COPY_CHUNK_BYTES];
    hal_system_keep_alive();
    if (!commit->tmp_open) {
        commit->first = history_first(root);
        if (!hal_file_open(&commit->tmp, LISTENING_EXPORT_TEMP_PATH)) {
            goto fail;
        }
        commit->tmp_open = true;
        if (commit->tmp.size != commit->bytes ||
            skip_headers(commit->tmp, &commit->tmp_off_start) != CANDIDATE_OWNED) {
            goto fail;
        }
    }
    if (commit->target_ready) {
        return copy_step(commit, path, buf, reason);
    }
    if (!commit->cand_open) {
        if (commit->suffix >= MAX_SUFFIX_TRIES) {
            goto fail;
        }
        format_candidate(commit->first, commit->suffix, path, LISTENING_VALUE_BYTES);
        if (!hal_file_open(&commit->cand, path)) {
            commit->replace = false;
            goto ready;
        }
        commit->cand_open = true;
        CandidateKind kind =
            commit->cand.size == 0 || commit->cand.size > LISTENING_EXPORT_FILE_BYTES
                ? CANDIDATE_FOREIGN
                : skip_headers(commit->cand, &commit->cand_off);
        if (kind != CANDIDATE_OWNED) {
            if (kind == CANDIDATE_ERROR) {
                goto fail;
            }
            goto next;
        }
        commit->tmp_off = commit->tmp_off_start;
        commit->mode = COMPARE_LINE_START;
        commit->saw_play = false;
        return STORE_WORKING;
    }
    uint8_t *cand_buf = buf;
    uint8_t *tmp_buf = buf + COMPARE_CHUNK_BYTES;
    uint32_t left = commit->cand.size - commit->cand_off;
    uint32_t count = left < COMPARE_CHUNK_BYTES ? left : COMPARE_CHUNK_BYTES;
    uint32_t tmp_left = commit->tmp.size - commit->tmp_off;
    uint32_t avail = commit->mode >= COMPARE_PAD_LINE ? 0 : (count < tmp_left ? count : tmp_left);
    if (!hal_file_read(commit->cand, commit->cand_off, cand_buf, count) ||
        (avail > 0 && !hal_file_read(commit->tmp, commit->tmp_off, tmp_buf, avail))) {
        goto fail;
    }
    for (uint32_t index = 0; index < count; index++) {
        uint8_t byte = cand_buf[index];
        if (!step_byte(commit, byte, index < avail && byte == tmp_buf[index])) {
            goto next;
        }
    }
    commit->cand_off += count;
    if (commit->cand_off < commit->cand.size) {
        return STORE_WORKING;
    }
    close_handle(&commit->cand, &commit->cand_open);
    if (commit->saw_play && commit->mode != COMPARE_PLAY && commit->mode != COMPARE_PAD_MAYBE &&
        commit->mode != COMPARE_PAD_SPACE) {
        commit->replace = true;
    ready:
        commit->target_ready = true;
        return STORE_WORKING;
    }
next:
    close_handle(&commit->cand, &commit->cand_open);
    commit->suffix++;
    return STORE_WORKING;
fail:
    *reason = STR_EXPORT_WRITE_FAILED;
    return finish_commit(commit, STORE_FAILED);
}
