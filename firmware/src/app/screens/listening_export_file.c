#include "listening_export_file.h"
#include "listening_work.h"

#include <string.h>

#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "playback/listening_export.h"

enum {
    LOG_EXTENSION_BYTES = 4,
    HEADER_PROBE_BYTES = 256,
    COMPARE_CHUNK_BYTES = 256,
    MAX_HEADER_LINES = 3,
    MAX_SUFFIX_TRIES = 1000
};

typedef enum CandidateKind {
    CANDIDATE_ABSENT,
    CANDIDATE_OWNED,
    CANDIDATE_FOREIGN,
    CANDIDATE_ERROR
} CandidateKind;

typedef struct TempSource {
    HalFile file;
    uint32_t offset;
} TempSource;

typedef struct CompareState {
    uint32_t tmp_off;
    uint8_t mode;
    bool saw_play;
} CompareState;

enum {
    COMPARE_LINE_START,
    COMPARE_PLAY,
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

static void format_candidate(uint32_t first, uint32_t suffix, char *path, size_t capacity)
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

void listening_export_discard_temp(void)
{
    (void)hal_file_remove(LISTENING_EXPORT_TEMP_PATH);
}

static CandidateKind skip_headers(HalFile file, uint32_t *offset)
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

static bool step_byte(CompareState *state, uint8_t byte, bool matches)
{
    if (state->mode >= COMPARE_PAD_LINE) {
        if (state->mode == COMPARE_PAD_LINE) {
            state->mode = COMPARE_PAD_OK;
            return byte == '#';
        }
        state->mode = byte == '\n' ? COMPARE_PAD_LINE : COMPARE_PAD_SPACE;
        return byte == '\n' || byte == ' ';
    }
    if (matches) {
        state->tmp_off++;
        if (byte == '\n') {
            state->saw_play |= state->mode == COMPARE_PLAY;
            state->mode = COMPARE_LINE_START;
        } else if (state->mode == COMPARE_LINE_START) {
            state->mode = byte == '#' ? COMPARE_PAD_MAYBE : COMPARE_PLAY;
        } else if (byte != ' ') {
            state->mode = COMPARE_PLAY;
        }
        return true;
    }
    if (state->mode == COMPARE_LINE_START && byte == '#') {
        state->mode = COMPARE_PAD_OK;
        return true;
    }
    if (state->mode == COMPARE_PAD_MAYBE && (byte == ' ' || byte == '\n')) {
        state->mode = byte == '\n' ? COMPARE_PAD_LINE : COMPARE_PAD_SPACE;
        return true;
    }
    return false;
}

static CandidateKind check_candidate(HalFile tmp, uint32_t tmp_off, const char *path)
{
    HalFile cand;
    if (!hal_file_open(&cand, path)) {
        return CANDIDATE_ABSENT;
    }
    uint32_t cand_off_start = 0;
    CandidateKind kind = cand.size == 0 || cand.size > LISTENING_EXPORT_FILE_BYTES
                             ? CANDIDATE_FOREIGN
                             : skip_headers(cand, &cand_off_start);
    CompareState state = {.tmp_off = tmp_off};
    uint8_t cand_buf[COMPARE_CHUNK_BYTES];
    uint8_t tmp_buf[COMPARE_CHUNK_BYTES];
    for (uint32_t cand_off = cand_off_start; kind == CANDIDATE_OWNED && cand_off < cand.size;) {
        uint32_t left = cand.size - cand_off;
        uint32_t count = left < COMPARE_CHUNK_BYTES ? left : COMPARE_CHUNK_BYTES;
        uint32_t tmp_left = tmp.size - state.tmp_off;
        uint32_t avail = state.mode >= COMPARE_PAD_LINE ? 0 : (count < tmp_left ? count : tmp_left);
        if (!hal_file_read(cand, cand_off, cand_buf, count) ||
            (avail > 0 && !hal_file_read(tmp, state.tmp_off, tmp_buf, avail))) {
            kind = CANDIDATE_ERROR;
            break;
        }
        for (uint32_t index = 0; index < count; index++) {
            uint8_t byte = cand_buf[index];
            if (!step_byte(&state, byte, index < avail && byte == tmp_buf[index])) {
                kind = CANDIDATE_FOREIGN;
                break;
            }
        }
        cand_off += count;
        hal_audio_service();
    }
    hal_file_close(&cand);
    if (kind != CANDIDATE_OWNED) {
        return kind;
    }
    return state.saw_play && state.mode != COMPARE_PLAY && state.mode != COMPARE_PAD_MAYBE &&
                   state.mode != COMPARE_PAD_SPACE
               ? CANDIDATE_OWNED
               : CANDIDATE_FOREIGN;
}

static bool read_temp(void *context, void *buffer, uint32_t length)
{
    TempSource *source = context;
    hal_system_keep_alive();
    if (!hal_file_read(source->file, source->offset, buffer, length)) {
        return false;
    }
    source->offset += length;
    return true;
}

bool listening_export_commit(const ListeningRoot *root, uint32_t bytes, char *path,
                             StringId *reason)
{
    HalFile tmp;
    uint32_t tmp_off = 0;
    *reason = STR_EXPORT_WRITE_FAILED;
    if (!hal_file_open(&tmp, LISTENING_EXPORT_TEMP_PATH)) {
        return false;
    }
    bool ok = false;
    if (tmp.size == bytes && skip_headers(tmp, &tmp_off) == CANDIDATE_OWNED) {
        uint32_t first = history_first(root);
        for (uint32_t suffix = 0; suffix < MAX_SUFFIX_TRIES; suffix++) {
            format_candidate(first, suffix, path, LISTENING_VALUE_BYTES);
            CandidateKind kind = check_candidate(tmp, tmp_off, path);
            if (kind == CANDIDATE_ABSENT || kind == CANDIDATE_OWNED) {
                TempSource source = {.file = tmp};
                FileSource input = {.read = read_temp, .context = &source};
                HalReserveResult result = kind == CANDIDATE_OWNED
                                              ? hal_file_replace(path, tmp.size, &input)
                                              : hal_file_publish(path, tmp.size, &input);
                ok = reserve_ok(result, reason);
                break;
            }
            if (kind == CANDIDATE_ERROR) {
                break;
            }
        }
    }
    hal_file_close(&tmp);
    listening_export_discard_temp();
    return ok;
}
