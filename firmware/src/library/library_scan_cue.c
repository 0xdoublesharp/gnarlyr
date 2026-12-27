#include <stddef.h>
#include <stdint.h>

#include "core/string_builder.h"
#include "library/library.h"
#include "scan_internal.h"

#define NO_TARGET 0xFFFFFFFFu

enum {
    CUE_TRACK_TITLE = 32,
    SMALL_MAX = 255,
    DIR_FIND_EXACT = 0,
    DIR_FIND_STEM = 1,
    DIR_FIND_CUE = 2
};

static char fold(char character)
{
    return (char)(character >= 'A' && character <= 'Z' ? character - 'A' + 'a' : character);
}

static bool same_folded(const char *left, const char *right, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        if (fold(left[index]) != fold(right[index])) {
            return false;
        }
    }
    return true;
}

bool scan_has_suffix(const char *name, const char *suffix)
{
    uint32_t length = scan_text_length(name);
    uint32_t suffix_length = scan_text_length(suffix);
    return length > suffix_length &&
           same_folded(name + length - suffix_length, suffix, suffix_length);
}

bool scan_is_cue_name(const char *name)
{
    return scan_has_suffix(name, ".cue");
}

static bool is_audio_name(const char *name)
{
    static const uint32_t CUE_FORMATS = (1u << TAG_FORMAT_FLAC) | (1u << TAG_FORMAT_MP3) |
                                        (1u << TAG_FORMAT_WAV) | (1u << TAG_FORMAT_APE) |
                                        (1u << TAG_FORMAT_WAVPACK);
    return (CUE_FORMATS >> track_tags_format_for_name(name) & 1u) != 0;
}

static uint32_t stem_length(const char *name)
{
    uint32_t length = scan_text_length(name);
    uint32_t dot = length;
    for (uint32_t index = 0; index < length; index++) {
        dot = name[index] == '.' ? index : dot;
    }
    return dot;
}

static const char *base_name(const char *path)
{
    const char *base = path;
    for (const char *cursor = path; *cursor != '\0'; cursor++) {
        base = *cursor == '/' || *cursor == '\\' ? cursor + 1 : base;
    }
    return base;
}

static bool names_match(const char *left, uint32_t left_length, const char *right,
                        uint32_t right_length)
{
    return left_length == right_length && same_folded(left, right, left_length);
}

static const uint32_t *level_offsets(const ScanState *state, const Level *level)
{
    return (const uint32_t *)(const void *)(state->listing + level->first);
}

static bool audio_matches(ScanState *state, const char *name, const char *wanted, uint32_t length,
                          bool by_stem)
{
    uint32_t name_length = by_stem ? stem_length(name) : scan_text_length(name);
    return is_audio_name(name) && names_match(name, name_length, wanted, length) &&
           !scan_shadowed(state, name);
}

__attribute__((noinline)) bool scan_file_skipped(const ScanFileSystem *files)
{
    return files->file_skipped != NULL && files->file_skipped(files->context);
}

__attribute__((noinline)) bool scan_dir_failed(const ScanFileSystem *files)
{
    return files->dir_failed != NULL && files->dir_failed(files->context);
}

static void copy_name(char *to, const char *from)
{
    __builtin_memcpy(to, from, scan_text_length(from) + 1);
}

static uint32_t find_in_batch(const ScanState *state, const Level *level, const char *name)
{
    const uint32_t *offsets = level_offsets(state, level);
    uint32_t low = 0;
    uint32_t high = level->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        int order = scan_compare_texts(scan_entry_name(state, offsets[middle]), name);
        if (order == 0) {
            return offsets[middle];
        }
        if (order < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return NO_TARGET;
}

static int find_audio_batch(ScanState *state, const Level *level, const char *wanted,
                            uint32_t length, bool by_stem)
{
    const uint32_t *offsets = level_offsets(state, level);
    for (uint32_t index = 0; index < level->count; index++) {
        const char *name = scan_entry_name(state, offsets[index]);
        if (state->listing[offsets[index]] != ENTRY_DIRECTORY &&
            audio_matches(state, name, wanted, length, by_stem)) {
            copy_name(state->sheet_name, name);
            return 1;
        }
    }
    return 0;
}

static bool dir_entry_wanted(ScanState *state, const Level *level, const char *name,
                             const char *wanted, uint32_t length, int mode)
{
    if (mode != DIR_FIND_CUE) {
        return audio_matches(state, name, wanted, length, mode == DIR_FIND_STEM);
    }
    return scan_is_cue_name(name) && scan_compare_texts(name, state->cutoff) > 0 &&
           find_in_batch(state, level, name) == NO_TARGET && !scan_shadowed(state, name);
}

static int find_in_dir(ScanState *state, const ScanFileSystem *files, const Level *level,
                       const char *wanted, uint32_t length, int mode)
{
    if (!files->open_dir(files->context, state->path, &level->place)) {
        return -1;
    }
    bool found = false;
    while (files->next_entry(files->context, &state->entry)) {
        const char *name = state->entry.name;
        if (!state->entry.directory && name[0] != '.' &&
            dir_entry_wanted(state, level, name, wanted, length, mode) &&
            (!found || scan_compare_texts(name, state->sheet_name) < 0)) {
            copy_name(state->sheet_name, name);
            found = true;
        }
    }
    bool failed = scan_dir_failed(files);
    files->close_dir(files->context);
    return failed ? -1 : found ? 1 : 0;
}

static int find_audio(ScanState *state, const ScanFileSystem *files, const Level *level,
                      const char *wanted, bool by_stem)
{
    uint32_t length = by_stem ? stem_length(wanted) : scan_text_length(wanted);
    return level->batched ? find_in_dir(state, files, level, wanted, length,
                                        by_stem ? DIR_FIND_STEM : DIR_FIND_EXACT)
                          : find_audio_batch(state, level, wanted, length, by_stem);
}

__attribute__((noinline)) static bool cue_skip_allowed(const ScanFileSystem *files,
                                                       const Level *level)
{
    if (level->revisited) {
        return files->file_pre_skipped != NULL && files->file_pre_skipped(files->context);
    }
    return scan_file_skipped(files);
}

static int open_cue(ScanState *state, const ScanFileSystem *files, const Level *level,
                    const char *name, bool strict)
{
    ByteSource source;
    uint32_t size = 0;
    if (!scan_append_path(state, name, false)) {
        return 0;
    }
    if (!files->open_file(files->context, state->path, &source, &size)) {
        return strict && !cue_skip_allowed(files, level) ? -1 : 0;
    }
    cue_sheet_open(&state->cue, source, size);
    return 1;
}

static int resolve_cue(ScanState *state, const ScanFileSystem *files, const Level *level,
                       const char *cue_name)
{
    uint32_t folder = state->path_length;
    int opened = open_cue(state, files, level, cue_name, level->batched || level->revisited);
    if (opened <= 0) {
        scan_truncate_path(state, folder);
        return opened;
    }
    bool usable = cue_sheet_usable(&state->cue);
    files->close_file(files->context);
    scan_truncate_path(state, folder);
    if (state->cue.reader.failed) {
        return cue_skip_allowed(files, level) ? 0 : -1;
    }
    if (!usable) {
        return 0;
    }
    int found = find_audio(state, files, level, base_name(state->cue.album.file), false);
    return found != 0 ? found : find_audio(state, files, level, cue_name, true);
}

static void claim_in_batch(ScanState *state, const Level *level)
{
    uint32_t target = find_in_batch(state, level, state->sheet_name);
    if (target != NO_TARGET && state->listing[target] != ENTRY_DIRECTORY) {
        state->listing[target] = ENTRY_CLAIMED;
    }
}

static ScanResult claim_cue(ScanState *state, const ScanFileSystem *files, const Level *level,
                            const char *name, uint32_t offset)
{
    int resolved = resolve_cue(state, files, level, name);
    if (resolved < 0) {
        return SCAN_READ_FAILED;
    }
    if (resolved > 0) {
        if (offset != NO_TARGET) {
            state->listing[offset] = ENTRY_CUE_SOURCE;
        }
        claim_in_batch(state, level);
    }
    return SCAN_OK;
}

static ScanResult mark_off_batch_cues(ScanState *state, const ScanFileSystem *files,
                                      const Level *level)
{
    state->cutoff[0] = '\0';
    for (;;) {
        int next = find_in_dir(state, files, level, NULL, 0, DIR_FIND_CUE);
        if (next <= 0) {
            return next < 0 ? SCAN_READ_FAILED : SCAN_OK;
        }
        copy_name(state->cutoff, state->sheet_name);
        ScanResult result = claim_cue(state, files, level, state->cutoff, NO_TARGET);
        if (result != SCAN_OK) {
            return result;
        }
    }
}

ScanResult scan_mark_cue_targets(ScanState *state, const ScanFileSystem *files, const Level *level)
{
    const uint32_t *offsets = level_offsets(state, level);
    for (uint32_t index = 0; index < level->count; index++) {
        uint32_t offset = offsets[index];
        const char *name = scan_entry_name(state, offset);
        if (state->listing[offset] == ENTRY_DIRECTORY || !scan_is_cue_name(name) ||
            scan_shadowed(state, name)) {
            continue;
        }
        ScanResult result = claim_cue(state, files, level, name, offset);
        if (result != SCAN_OK) {
            return result;
        }
    }
    return level->batched && level->has_cue ? mark_off_batch_cues(state, files, level) : SCAN_OK;
}

static bool copy_audio_path(ScanState *state, const char *name)
{
    uint32_t length = scan_text_length(name);
    if (state->path_length + length + 1 > SCAN_PATH_CAPACITY) {
        return false;
    }
    __builtin_memcpy(state->audio_path, state->path, state->path_length);
    __builtin_memcpy(state->audio_path + state->path_length, name, length + 1);
    return true;
}

typedef struct CueTagSource {
    ByteSource inner;
    bool failed;
} CueTagSource;

static bool read_cue_tag_bytes(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    CueTagSource *source = context;
    bool ok = source->inner.read(source->inner.context, offset, buffer, length);
    if (!ok) {
        source->failed = true;
    }
    return ok;
}

typedef enum AudioTagOutcome {
    AUDIO_TAGS_OK,
    AUDIO_TAGS_UNSUPPORTED,
    AUDIO_TAGS_IO_ERROR
} AudioTagOutcome;

static AudioTagOutcome read_audio_tags(ScanState *state, const ScanJob *job)
{
    ByteSource source;
    uint32_t size = 0;
    bool read = false;
    bool io_failed = !job->files.open_file(job->files.context, state->audio_path, &source, &size);
    if (!io_failed) {
        CueTagSource checked = {.inner = source};
        ByteSource tag_source = {.context = &checked, .read = read_cue_tag_bytes};
        read = track_tags_read_index(tag_source, size,
                                     track_tags_format_for_name(state->audio_path), &state->tags);
        job->files.close_file(job->files.context);
        io_failed = checked.failed;
    }
    if (io_failed) {
        return scan_file_skipped(&job->files) ? AUDIO_TAGS_UNSUPPORTED : AUDIO_TAGS_IO_ERROR;
    }
    if (!read) {
        return AUDIO_TAGS_UNSUPPORTED;
    }
    track_fields_from_tags(state->audio_path + 1, &state->tags, &state->fields);
    return AUDIO_TAGS_OK;
}

static uint32_t duration_between(uint32_t start, uint32_t end, uint32_t file_duration)
{
    uint32_t limit = end != 0 ? end : file_duration;
    return limit > start ? limit - start : 0;
}

static void track_title(const CueEntry *entry, char *text)
{
    StringBuilder builder = string_builder_make(text, CUE_TRACK_TITLE);
    string_builder_append(&builder, LIBRARY_TRACK_PREFIX);
    string_builder_append_unsigned(&builder, entry->number);
}

static const char *non_empty(const char *text, const char *fallback)
{
    return text[0] != '\0' ? text : fallback;
}

static void apply_entry(const ScanState *state, const CueEntry *entry, char *title,
                        BuilderTrack *track)
{
    const CueAlbum *album = &state->cue.album;
    track_title(entry, title);
    track->title = non_empty(entry->title, title);
    track->artist = non_empty(entry->performer, non_empty(album->performer, track->artist));
    track->album_artist_guessed = track->album_artist_guessed && album->performer[0] == '\0';
    track->album_artist = non_empty(album->performer, track->album_artist);
    track->album = non_empty(album->title, track->album);
    track->album_guessed = track->album_guessed && album->title[0] == '\0';
    track->genre = non_empty(album->genre, track->genre);
    uint16_t year = (uint16_t)track_fields_year(album->date);
    track->year = year != 0 ? year : track->year;
    track->number = (uint8_t)(entry->number < SMALL_MAX ? entry->number : SMALL_MAX);
    track->start_ms = entry->start_ms;
    track->end_ms = entry->end_ms;
    track->duration_ms = duration_between(entry->start_ms, entry->end_ms, track->duration_ms);
}

static ScanResult add_entry(ScanState *state, const CueEntry *entry, const char *cue_name)
{
    char title[CUE_TRACK_TITLE];
    BuilderTrack track = state->fields.track;
    apply_entry(state, entry, title, &track);
    track.sheet = cue_name;
    return scan_add_track(state, &track);
}

static ScanResult add_entries(ScanState *state, const ScanJob *job, ScanStats *stats,
                              const char *cue_name)
{
    ScanResult result = SCAN_OK;
    const CueEntry *entry;
    while (result == SCAN_OK && (entry = cue_sheet_next(&state->cue)) != NULL) {
        result = add_entry(state, entry, cue_name);
        stats->tracks += result == SCAN_OK;
        scan_report(job, stats);
    }
    return state->cue.reader.failed ? SCAN_READ_FAILED : result;
}

static ScanResult add_from_cue(ScanState *state, const ScanJob *job, ScanStats *stats,
                               const Level *level, const char *cue_name)
{
    uint32_t folder = state->path_length;
    int opened = open_cue(state, &job->files, level, cue_name, true);
    ScanResult result = opened <= 0 ? SCAN_READ_FAILED : add_entries(state, job, stats, cue_name);
    if (opened > 0) {
        job->files.close_file(job->files.context);
    }
    scan_truncate_path(state, folder);
    return result;
}

ScanResult scan_add_cue(ScanState *state, const ScanJob *job, ScanStats *stats, uint32_t offset)
{
    stats->files++;
    // Only sheets that claimed audio may emit tracks. Their audio is already hidden.
    if (state->listing[offset] != ENTRY_CUE_SOURCE) {
        return SCAN_OK;
    }
    const Level *level = &state->levels[state->depth - 1];
    const char *cue_name = scan_entry_name(state, offset);
    int resolved = resolve_cue(state, &job->files, level, cue_name);
    if (resolved <= 0) {
        return SCAN_READ_FAILED;
    }
    if (!copy_audio_path(state, state->sheet_name)) {
        stats->skipped++;
        return SCAN_OK;
    }
    AudioTagOutcome tags = read_audio_tags(state, job);
    if (tags != AUDIO_TAGS_OK) {
        if (tags == AUDIO_TAGS_UNSUPPORTED) {
            stats->skipped++;
            return SCAN_OK;
        }
        return SCAN_READ_FAILED;
    }
    return add_from_cue(state, job, stats, level, cue_name);
}
