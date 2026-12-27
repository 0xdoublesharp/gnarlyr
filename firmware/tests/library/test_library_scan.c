#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "core/drive_path.h"
#include "hal/storage.h"
#include "library/library.h"
#include "library/library_browse.h"
#include "library/library_scan.h"
#include "library_compare.h"
#include "sim_storage.h"

enum {
    MEMORY_SIZE = 384 * 1024,
    OUTPUT_CAPACITY = 1024 * 1024,
    SCRATCH_SIZE = 16 * 1024 * 1024
};

typedef struct HostFiles {
    HalDir dir;
    HalFile file;
    HalDirEntry entry;
} HostFiles;

typedef struct Output {
    uint8_t bytes[OUTPUT_CAPACITY];
    uint32_t length;
} Output;

static bool open_dir(void *context, const char *path, const ScanPlace *place)
{
    HostFiles *files = context;
    (void)place;
    return hal_dir_open(&files->dir, path);
}

static bool next_entry(void *context, ScanEntry *entry)
{
    HostFiles *files = context;
    if (!hal_dir_next(&files->dir, &files->entry)) {
        return false;
    }
    entry->directory = files->entry.directory;
    memcpy(entry->name, files->entry.name, sizeof entry->name);
    return true;
}

static void close_dir(void *context)
{
    HostFiles *files = context;
    hal_dir_close(&files->dir);
}

static bool read_host(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    HostFiles *files = context;
    return hal_file_read(files->file, offset, buffer, length);
}

static bool open_file(void *context, const char *path, ByteSource *source, uint32_t *size)
{
    HostFiles *files = context;
    if (!hal_file_open(&files->file, path)) {
        return false;
    }
    *source = (ByteSource){.read = read_host, .context = files};
    *size = files->file.size;
    return true;
}

static void close_file(void *context)
{
    HostFiles *files = context;
    hal_file_close(&files->file);
}

static bool write_output(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    Output *output = context;
    if (offset + length > OUTPUT_CAPACITY) {
        return false;
    }
    memcpy(output->bytes + offset, bytes, length);
    output->length = offset + length > output->length ? offset + length : output->length;
    return true;
}

static bool output_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const Output *output = context;
    if (offset > output->length || length > output->length - offset) {
        return false;
    }
    memcpy(buffer, output->bytes + offset, length);
    return true;
}

static uint8_t *scratch_bytes(void)
{
    static uint8_t *bytes;
    if (bytes == NULL) {
        bytes = calloc(SCRATCH_SIZE, 1);
    }
    return bytes;
}

static bool scratch_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (offset > SCRATCH_SIZE || length > SCRATCH_SIZE - offset) {
        return false;
    }
    memcpy(buffer, scratch_bytes() + offset, length);
    return true;
}

static bool scratch_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    (void)context;
    if (offset > SCRATCH_SIZE || length > SCRATCH_SIZE - offset) {
        return false;
    }
    memcpy(scratch_bytes() + offset, bytes, length);
    return true;
}

static const BuilderScratch SCRATCH = {scratch_read, scratch_write, NULL, SCRATCH_SIZE};

typedef struct Progress {
    uint32_t calls;
    uint32_t last_tracks;
} Progress;

static void report(void *context, uint32_t files, uint32_t tracks)
{
    Progress *progress = context;
    (void)files;
    progress->calls++;
    progress->last_tracks = tracks;
}

typedef struct PhaseLog {
    uint32_t count;
    uint32_t phase[512];
    uint32_t percent[512];
} PhaseLog;

static void log_phase(void *context, uint32_t phase, uint32_t percent)
{
    PhaseLog *log = context;
    if (log->count < 512) {
        log->phase[log->count] = phase;
        log->percent[log->count++] = percent;
    }
}

static uint8_t *read_fixture(const char *name, uint32_t *size)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", ECHO_FIXTURE_DIR, name);
    FILE *file = fopen(path, "rb");
    CHECK(file != NULL);
    fseek(file, 0, SEEK_END);
    *size = (uint32_t)ftell(file);
    fseek(file, 0, SEEK_SET);
    uint8_t *bytes = malloc(*size);
    CHECK(fread(bytes, 1, *size, file) == *size);
    fclose(file);
    return bytes;
}

static ScanResult scan_folder(const char *folder, Output *output, Progress *progress,
                              ScanStats *stats)
{
    static uint8_t memory[MEMORY_SIZE];
    static HostFiles files;
    sim_storage_configure(folder, NULL);
    output->length = 0;
    ScanJob job = {
        .files = {open_dir, next_entry, close_dir, open_file, close_file, &files, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .scratch = SCRATCH,
        .sink = {write_output, output},
        .progress = {report, progress, NULL},
    };
    return library_scan(&job, stats);
}

static void scanning_the_tag_fixtures_matches_the_pc_indexer(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/tags", &output, &progress, &stats));
    CHECK_EQUAL(15u, stats.tracks);
    CHECK_EQUAL(15u, progress.last_tracks);
    CHECK(progress.calls >= 14);
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("tags_library.db", &expected_size);
    CHECK_EQUAL(stats.length, output.length);
    CHECK(library_compare(expected, expected_size, output.bytes, output.length));
    free(expected);
}

static void scanning_folders_and_playlists_matches_the_pc_indexer(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/scan_music", &output, &progress, &stats));
    CHECK_EQUAL(4u, stats.tracks);
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("scan_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

typedef struct DriveFiles {
    HostFiles host;
    bool at_root;
    bool marker_listed;
} DriveFiles;

static bool open_drive_dir(void *context, const char *path, const ScanPlace *place)
{
    DriveFiles *files = context;
    files->at_root = strcmp(path, "/") == 0;
    files->marker_listed = false;
    return open_dir(&files->host, path, place);
}

static bool next_drive_entry(void *context, ScanEntry *entry)
{
    DriveFiles *files = context;
    if (next_entry(&files->host, entry)) {
        return true;
    }
    if (!files->at_root || files->marker_listed) {
        return false;
    }
    files->marker_listed = true;
    *entry = (ScanEntry){.directory = true, .name = {'"'}};
    return true;
}

static bool on_card(void *context, const char *path)
{
    HostFiles *files = context;
    HalFile file;
    bool found = hal_file_open(&file, path);
    hal_file_close(&file);
    (void)files;
    return found;
}

static void scanning_both_drives_matches_the_pc_indexer(void)
{
    static uint8_t memory[MEMORY_SIZE];
    static DriveFiles files;
    static Output output;
    sim_storage_configure(ECHO_FIXTURE_DIR "/combined_music/card", NULL);
    sim_storage_configure_internal(ECHO_FIXTURE_DIR "/combined_music/internal");
    output.length = 0;
    ScanJob job = {
        .files = {open_drive_dir, next_drive_entry, close_dir, open_file, close_file, &files, NULL,
                  NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .scratch = SCRATCH,
        .sink = {write_output, &output},
        .filter = {.shadowed = on_card, .context = &files},
    };
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, library_scan(&job, &stats));
    sim_storage_configure_internal(NULL);
    CHECK_EQUAL(22u, stats.tracks);
    CHECK_EQUAL(0u, stats.skipped);
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("combined_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

static bool phases_rise_in_order(const PhaseLog *log)
{
    for (uint32_t index = 1; index < log->count; index++) {
        bool same = log->phase[index] == log->phase[index - 1];
        bool next = log->phase[index] > log->phase[index - 1] && log->percent[index] == 0;
        if ((same && log->percent[index] <= log->percent[index - 1]) || (!same && !next)) {
            return false;
        }
    }
    return true;
}

static void each_build_phase_after_the_walk_reports_its_progress(void)
{
    static uint8_t memory[MEMORY_SIZE];
    static HostFiles files;
    static Output output;
    static PhaseLog log;
    log.count = 0;
    sim_storage_configure(ECHO_FIXTURE_DIR "/scan_music", NULL);
    output.length = 0;
    ScanJob job = {
        .files = {open_dir, next_entry, close_dir, open_file, close_file, &files, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .scratch = SCRATCH,
        .sink = {write_output, &output},
        .progress = {NULL, &log, log_phase},
    };
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, library_scan(&job, &stats));
    CHECK(log.count > 3);
    CHECK_EQUAL(BUILDER_PHASE_SORTING, log.phase[0]);
    CHECK_EQUAL(0u, log.percent[0]);
    CHECK_EQUAL(BUILDER_PHASE_SAVING, log.phase[log.count - 1]);
    CHECK(log.percent[log.count - 1] > 50 && log.percent[log.count - 1] <= 99);
    CHECK(phases_rise_in_order(&log));
    bool playlists = false;
    for (uint32_t index = 0; index < log.count; index++) {
        playlists = playlists || log.phase[index] == BUILDER_PHASE_PLAYLISTS;
    }
    CHECK(playlists);
}

static void a_separate_listing_leaves_the_memory_to_the_builder(void)
{
    static uint8_t memory[128 * 1024];
    static uint8_t listing[16 * 1024];
    static HostFiles files;
    static Output output;
    sim_storage_configure(ECHO_FIXTURE_DIR "/scan_music", NULL);
    output.length = 0;
    ScanJob job = {
        .files = {open_dir, next_entry, close_dir, open_file, close_file, &files, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .listing = listing,
        .listing_size = sizeof listing,
        .scratch = SCRATCH,
        .sink = {write_output, &output},
    };
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, library_scan(&job, &stats));
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("scan_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

static void a_listing_at_an_odd_address_is_used_from_its_next_aligned_byte(void)
{
    static uint8_t memory[128 * 1024];
    static uint32_t words[4 * 1024 + 1];
    static HostFiles files;
    static Output output;
    sim_storage_configure(ECHO_FIXTURE_DIR "/scan_music", NULL);
    output.length = 0;
    ScanJob job = {
        .files = {open_dir, next_entry, close_dir, open_file, close_file, &files, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .listing = (uint8_t *)words + 1,
        .listing_size = 16 * 1024 + 3,
        .scratch = SCRATCH,
        .sink = {write_output, &output},
    };
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, library_scan(&job, &stats));
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("scan_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

static void a_missing_music_root_says_so(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_NO_MUSIC_ROOT,
                scan_folder(ECHO_FIXTURE_DIR "/no such folder", &output, &progress, &stats));
}

enum {
    TREE_CAPACITY = 4608,
    TREE_PATH = 96,
    FRAME_BYTES = 417,
    FRAMES = 3
};

typedef struct TreeEntry {
    char name[TREE_PATH];
    bool directory;
    uint32_t place;
} TreeEntry;

typedef struct Tree {
    char paths[TREE_CAPACITY][TREE_PATH];
    uint32_t count;
    TreeEntry listing[TREE_CAPACITY];
    uint32_t listed;
    uint32_t cursor;
    uint32_t opens;
    uint32_t placed_opens;
    uint32_t misplaced_opens;
    char open_path[TREE_PATH];
    const char *unreadable;
    const char *open_fail_dir;
    const char *fail_dir;
    uint32_t fail_after;
    bool dir_read_failed;
    bool files_open;
    uint8_t *pinyin;
    bool fail_pinyin;
    uint32_t file_opens;
    uint32_t file_reads;
    char file_name[TREE_PATH];
    const char *edited;
    uint32_t edit_stamp;
    const uint8_t *tagged_media;
    uint32_t tagged_size;
    const char *cue_text;
    const char *playlist_text;
    const char *active_text;
    uint32_t active_size;
    uint32_t fail_cue_open;
    uint32_t cue_opens;
    uint32_t fail_text_read;
    uint32_t text_reads;
    bool fail_audio_read;
    bool corrupt_audio;
    bool file_skipped;
    bool file_pre_skipped;
    const char *z_cue_text;
    uint8_t blob[FRAMES * FRAME_BYTES];
} Tree;

static Tree tree;

static void tree_add(const char *path)
{
    snprintf(tree.paths[tree.count++], TREE_PATH, "%s", path);
}

static uint32_t tree_place(const char *folder, const char *name)
{
    uint32_t hash = 2166136261u;
    for (const char *text = folder; *text != '\0'; text++) {
        hash = (hash ^ (uint8_t)*text) * 16777619u;
    }
    for (const char *text = name; *text != '\0'; text++) {
        hash = (hash ^ (uint8_t)*text) * 16777619u;
    }
    return hash | 1u;
}

static void note_place(const char *path, const ScanPlace *place)
{
    if (place == NULL || place->flags == 0) {
        return;
    }
    char folder[TREE_PATH];
    size_t length = strlen(path);
    snprintf(folder, sizeof folder, "%.*s", (int)(length > 0 ? length - 1 : 0), path);
    char *slash = strrchr(folder, '/');
    bool right = slash != NULL && place->start == tree_place(path, "") &&
                 place->size == (uint32_t)strlen(slash + 1);
    tree.placed_opens += right ? 1u : 0u;
    tree.misplaced_opens += right ? 0u : 1u;
}

static bool tree_open_dir(void *context, const char *path, const ScanPlace *place)
{
    (void)context;
    size_t prefix = strlen(path);
    tree.listed = 0;
    tree.cursor = 0;
    tree.dir_read_failed = false;
    tree.opens++;
    note_place(path, place);
    if (tree.open_fail_dir != NULL && strcmp(path, tree.open_fail_dir) == 0) {
        tree.dir_read_failed = true;
        return false;
    }
    if (tree.unreadable != NULL && strcmp(path, tree.unreadable) == 0) {
        return false;
    }
    snprintf(tree.open_path, sizeof tree.open_path, "%s", path);
    for (uint32_t index = 0; index < tree.count; index++) {
        const char *file = tree.paths[index];
        if (strncmp(file, path, prefix) != 0) {
            continue;
        }
        const char *rest = file + prefix;
        const char *slash = strchr(rest, '/');
        size_t length = slash == NULL ? strlen(rest) : (size_t)(slash - rest);
        bool seen = false;
        for (uint32_t other = 0; other < tree.listed && !seen; other++) {
            seen = strlen(tree.listing[other].name) == length &&
                   strncmp(tree.listing[other].name, rest, length) == 0;
        }
        if (!seen) {
            TreeEntry *entry = &tree.listing[tree.listed++];
            snprintf(entry->name, TREE_PATH, "%.*s", (int)length, rest);
            entry->directory = slash != NULL;
        }
    }
    return tree.listed > 0;
}

static bool tree_next_entry(void *context, ScanEntry *entry)
{
    (void)context;
    if (tree.dir_read_failed) {
        return false;
    }
    if (tree.fail_dir != NULL && strcmp(tree.open_path, tree.fail_dir) == 0 &&
        tree.cursor >= tree.fail_after) {
        tree.dir_read_failed = true;
        return false;
    }
    if (tree.cursor >= tree.listed) {
        return false;
    }
    const TreeEntry *next = &tree.listing[tree.listed - 1 - tree.cursor++];
    entry->directory = next->directory;
    entry->modified =
        1 + (tree.edited != NULL && strcmp(next->name, tree.edited) == 0 ? tree.edit_stamp : 0);
    bool tagged = strstr(next->name, ".opus") != NULL || strstr(next->name, ".m4b") != NULL ||
                  strstr(next->name, ".ape") != NULL || strstr(next->name, ".wv") != NULL ||
                  strstr(next->name, ".wav") != NULL;
    entry->size = tagged ? tree.tagged_size : sizeof tree.blob;
    entry->cluster = 2;
    snprintf(entry->name, sizeof entry->name, "%s", next->name);
    char folder[TREE_PATH * 2];
    snprintf(folder, sizeof folder, "%s%s/", tree.open_path, next->name);
    entry->place = next->directory ? (ScanPlace){.start = tree_place(folder, ""),
                                                 .size = (uint32_t)strlen(next->name),
                                                 .flags = 1}
                                   : (ScanPlace){.flags = 0};
    return true;
}

static void tree_close_dir(void *context)
{
    (void)context;
}

static bool tree_dir_failed(void *context)
{
    (void)context;
    return tree.dir_read_failed;
}

static bool tree_file_skipped(void *context)
{
    (void)context;
    return tree.file_skipped;
}

static bool tree_file_pre_skipped(void *context)
{
    (void)context;
    return tree.file_pre_skipped;
}

static bool tree_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    tree.file_reads++;
    if (tree.fail_audio_read) {
        return false;
    }
    if (offset > sizeof tree.blob || length > sizeof tree.blob - offset) {
        return false;
    }
    if (tree.corrupt_audio) {
        memset(buffer, 0, length);
        return true;
    }
    memcpy(buffer, tree.blob + offset, length);
    uint32_t year = sizeof tree.blob - 128 + 93;
    if (offset <= year + 3 && year + 3 - offset < length) {
        char *text = buffer;
        text[year + 3 - offset] = tree.edited != NULL && strcmp(tree.file_name, tree.edited) == 0
                                      ? '1'
                                  : tree.file_name[0] == '1' ? '5'
                                                             : '8';
    }
    return true;
}

static bool tree_read_tagged(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    tree.file_reads++;
    if (offset > tree.tagged_size || length > tree.tagged_size - offset) {
        return false;
    }
    memcpy(buffer, tree.tagged_media + offset, length);
    return true;
}

static const char TREE_CUE[] = "FILE \"Z.mp3\" MP3\r\n"
                               "  TRACK 01 AUDIO\r\n    TITLE \"One\"\r\n    INDEX 01 00:00:00\r\n"
                               "  TRACK 02 AUDIO\r\n    TITLE \"Two\"\r\n    INDEX 01 00:00:02\r\n";

static bool tree_read_text(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    const char *text = tree.active_text;
    if (++tree.text_reads == tree.fail_text_read) {
        return false;
    }
    uint32_t total = tree.active_size;
    if (offset > total || length > total - offset) {
        return false;
    }
    memcpy(buffer, text + offset, length);
    return true;
}

static bool tree_read_pinyin(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    CHECK_EQUAL(0, offset);
    CHECK_EQUAL(PINYIN_FILE_SIZE, length);
    if (tree.fail_pinyin) {
        return false;
    }
    memcpy(buffer, context, length);
    return true;
}

static bool tree_open_file(void *context, const char *path, ByteSource *source, uint32_t *size)
{
    (void)context;
    if (strcmp(path, "/" FIRMWARE_DATA_DIRECTORY "/pinyin.bin") == 0) {
        *source = (ByteSource){tree_read_pinyin, tree.pinyin};
        *size = PINYIN_FILE_SIZE;
        return tree.pinyin != NULL;
    }
    if (!tree.files_open || (tree.unreadable != NULL && strcmp(tree.unreadable, path) == 0)) {
        return false;
    }
    tree.file_opens++;
    snprintf(tree.file_name, sizeof tree.file_name, "%s", strrchr(path, '/') + 1);
    size_t length = strlen(path);
    bool cue = length > 4 && strcmp(path + length - 4, ".cue") == 0;
    if (cue && ++tree.cue_opens == tree.fail_cue_open) {
        return false;
    }
    if (strstr(tree.file_name, ".opus") != NULL || strstr(tree.file_name, ".m4b") != NULL ||
        strstr(tree.file_name, ".ape") != NULL || strstr(tree.file_name, ".wv") != NULL ||
        strstr(tree.file_name, ".wav") != NULL) {
        *source = (ByteSource){tree_read_tagged, NULL};
        *size = tree.tagged_size;
        return true;
    }
    const char *cue_body = tree.z_cue_text != NULL && strcmp(tree.file_name, "Z.cue") == 0
                               ? tree.z_cue_text
                           : tree.cue_text != NULL ? tree.cue_text
                                                   : TREE_CUE;
    tree.active_text = cue ? cue_body : strstr(path, ".m3u") != NULL ? tree.playlist_text : NULL;
    *source = (ByteSource){.read = tree.active_text != NULL ? tree_read_text : tree_read};
    tree.active_size =
        tree.active_text != NULL ? (uint32_t)strlen(tree.active_text) : (uint32_t)sizeof tree.blob;
    *size = tree.active_size;
    return true;
}

static void tree_close_file(void *context)
{
    (void)context;
}

static void start_tree(void)
{
    tree.count = 0;
    tree.opens = 0;
    tree.placed_opens = 0;
    tree.misplaced_opens = 0;
    tree.unreadable = NULL;
    tree.open_fail_dir = NULL;
    tree.fail_dir = NULL;
    tree.fail_after = 0;
    tree.dir_read_failed = false;
    tree.files_open = true;
    tree.pinyin = NULL;
    tree.file_opens = 0;
    tree.file_reads = 0;
    tree.edited = NULL;
    tree.edit_stamp = 0;
    tree.tagged_media = NULL;
    tree.tagged_size = 0;
    tree.cue_text = NULL;
    tree.playlist_text = NULL;
    tree.fail_cue_open = 0;
    tree.cue_opens = 0;
    tree.fail_text_read = 0;
    tree.text_reads = 0;
    tree.fail_audio_read = false;
    tree.corrupt_audio = false;
    tree.file_skipped = false;
    tree.file_pre_skipped = false;
    tree.z_cue_text = NULL;
    memset(tree.blob, 0, sizeof tree.blob);
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        uint8_t *header = tree.blob + frame * FRAME_BYTES;
        header[0] = 0xFF;
        header[1] = 0xFB;
        header[2] = 0x90;
        header[3] = 0xC0;
    }
}

static ScanResult scan_tree_job(uint32_t listing_size, Output *output, ScanStats *stats,
                                const ScanJob *options)
{
    static uint8_t memory[MEMORY_SIZE];
    static uint8_t listing[96 * 1024];
    output->length = 0;
    ScanJob job = {
        .files = {tree_open_dir, tree_next_entry, tree_close_dir, tree_open_file, tree_close_file,
                  NULL, tree_dir_failed, tree_file_skipped, tree_file_pre_skipped},
        .memory = memory,
        .size = sizeof memory,
        .listing = listing,
        .listing_size = listing_size,
        .scratch = SCRATCH,
        .sink = {write_output, output},
        .tag_cache = options->tag_cache,
        .full = options->full,
    };
    return library_scan(&job, stats);
}

static ScanResult scan_tree(uint32_t listing_size, Output *output, ScanStats *stats)
{
    return scan_tree_job(listing_size, output, stats, &(ScanJob){0});
}

static uint8_t tag_cache_disk[SCAN_TAG_CACHE_BYTES];
static bool tag_cache_writable;

static bool tag_disk_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    CHECK(offset <= sizeof tag_cache_disk && length <= sizeof tag_cache_disk - offset);
    memcpy(buffer, tag_cache_disk + offset, length);
    return true;
}

static bool tag_disk_write(void *context, uint32_t offset, const void *buffer, uint32_t length)
{
    (void)context;
    if (!tag_cache_writable) {
        return false;
    }
    CHECK(offset <= sizeof tag_cache_disk && length <= sizeof tag_cache_disk - offset);
    memcpy(tag_cache_disk + offset, buffer, length);
    return true;
}

static ScanJob cache_options(void)
{
    return (ScanJob){.tag_cache = {tag_disk_read, tag_disk_write, NULL, sizeof tag_cache_disk}};
}

static void start_cache_tree(void)
{
    start_tree();
    memset(tag_cache_disk, 0, sizeof tag_cache_disk);
    tag_cache_writable = true;
    uint8_t *tag = tree.blob + sizeof tree.blob - 128;
    memcpy(tag, "TAG", 3);
    memcpy(tag + 33, "Artist", 6);
    memcpy(tag + 63, "Album", 5);
    memcpy(tag + 93, "2000", 4);
    tree_add("/Music/2.mp3");
    tree_add("/Music/1.mp3");
}

static void compare_cached_tree(const ScanJob *options, uint32_t expected_opens)
{
    static Output cached;
    static Output fresh;
    ScanStats stats;
    tree.file_opens = 0;
    tree.file_reads = 0;
    CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &cached, &stats, options));
    CHECK_EQUAL(expected_opens, tree.file_opens);
    if (expected_opens == 0) {
        CHECK_EQUAL(0u, tree.file_reads);
    }
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &fresh, &stats));
    CHECK_EQUAL(fresh.length, cached.length);
    CHECK(memcmp(fresh.bytes, cached.bytes, fresh.length) == 0);
}

static void cached_missing_albums_do_not_turn_singles_into_one_album(void)
{
    start_cache_tree();
    snprintf(tree.paths[0], TREE_PATH, "/Music/Blue.mp3");
    snprintf(tree.paths[1], TREE_PATH, "/Music/Aqua.mp3");
    uint8_t *tag = tree.blob + sizeof tree.blob - 128;
    memset(tag + 63, 0, 30);
    tag[125] = 0;
    tag[126] = 1;
    ScanJob options = cache_options();
    static Output output;
    for (int pass = 0; pass < 2; pass++) {
        ScanStats stats;
        tree.file_opens = 0;
        CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &output, &stats, &options));
        CHECK_EQUAL(pass == 0 ? 2 : 0, tree.file_opens);
        Library library;
        CHECK_EQUAL(LIBRARY_OK,
                    library_open(&library, (ByteSource){output_read, &output}, output.length));
        LibraryFolder folder;
        LibraryAlbum album;
        char title[32];
        CHECK(library_read_album(&library, 0, &album));
        CHECK(library_read_string(&library, album.title, title, sizeof title));
        CHECK(strcmp(title, "Music") == 0);
        CHECK(library_read_folder(&library, 1, &folder));
        CHECK_EQUAL(LIBRARY_FOLDER_NAMED | LIBRARY_FOLDER_TITLED, folder.flags);
    }
}

static void incremental_edits_match_fresh_libraries_byte_for_byte(void)
{
    start_cache_tree();
    ScanJob options = cache_options();
    compare_cached_tree(&options, 2);
    compare_cached_tree(&options, 0);
    tree_add("/Music/0.mp3");
    compare_cached_tree(&options, 1);
    memmove(tree.paths, tree.paths + 1, 2 * sizeof tree.paths[0]);
    tree.count--;
    compare_cached_tree(&options, 0);
    snprintf(tree.paths[0], TREE_PATH, "/Music/3.mp3");
    compare_cached_tree(&options, 1);
    tree.edited = "0.mp3";
    tree.edit_stamp++;
    compare_cached_tree(&options, 1);
}

static void a_full_rescan_recovers_a_retag_that_preserved_identity(void)
{
    start_cache_tree();
    ScanJob options = cache_options();
    compare_cached_tree(&options, 2);
    tree.edited = "1.mp3";
    options.full = true;
    compare_cached_tree(&options, 2);
    options.full = false;
    compare_cached_tree(&options, 0);
}

static void cue_sheets_and_their_audio_are_read_on_every_rescan(void)
{
    start_cache_tree();
    tree_add("/Music/Z.mp3");
    tree_add("/Music/Z.cue");
    ScanJob options = cache_options();
    compare_cached_tree(&options, 6);
    compare_cached_tree(&options, 4);
}

static void chaptered_books_are_read_on_every_rescan(void)
{
    start_cache_tree();
    uint8_t *book = read_fixture("m4b_music/Audiobooks/Chpl Book.m4b", &tree.tagged_size);
    tree.tagged_media = book;
    tree_add("/Books/Chpl Book.m4b");
    ScanJob options = cache_options();
    compare_cached_tree(&options, 3);
    compare_cached_tree(&options, 1);
    free(book);
}

static void unreadable_tag_caches_fall_back_to_a_full_scan(void)
{
    start_cache_tree();
    ScanJob options = cache_options();
    compare_cached_tree(&options, 2);
    tag_cache_disk[sizeof tag_cache_disk / 2 + 512] ^= 1;
    compare_cached_tree(&options, 2);
    tag_cache_disk[3] ^= 1;
    compare_cached_tree(&options, 2);
    options.tag_cache.size--;
    compare_cached_tree(&options, 2);
    compare_cached_tree(&(ScanJob){0}, 2);
    options.tag_cache.size++;
    start_cache_tree();
    tag_cache_writable = false;
    compare_cached_tree(&options, 2);
}

static double test_seconds(void)
{
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static uint32_t timed_cache_tree(const ScanJob *options)
{
    static Output output;
    ScanStats stats;
    tree.file_reads = 0;
    tree.file_opens = 0;
    double start = test_seconds();
    CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &output, &stats, options));
    printf("%u tracks in %.2f ms, %u file opens, %u file reads\n", stats.tracks,
           (test_seconds() - start) * 1000, tree.file_opens, tree.file_reads);
    return tree.file_reads;
}

static void mixed_opus_benchmark_reads_only_the_added_track(void)
{
    start_cache_tree();
    uint8_t *opus = read_fixture("tags/tagged.opus", &tree.tagged_size);
    tree.tagged_media = opus;
    for (int index = 2; index < 200; index++) {
        char path[TREE_PATH];
        snprintf(path, sizeof path, "/Music/%03d.%s", index, index % 5 == 0 ? "mp3" : "opus");
        tree_add(path);
    }
    ScanJob options = cache_options();
    uint32_t cold = timed_cache_tree(&options);
    tree_add("/Music/200.opus");
    uint32_t warm = timed_cache_tree(&options);
    CHECK_EQUAL(1u, tree.file_opens);
    CHECK(warm * 8 < cold);
    free(opus);
}

static void too_little_scan_memory_is_reported_before_the_filesystem_is_used(void)
{
    uint8_t memory[1] = {0};
    ScanJob job = {.memory = memory, .size = sizeof memory};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OUT_OF_MEMORY, library_scan(&job, &stats));
    CHECK_EQUAL(0u, stats.files);
    CHECK_EQUAL(0u, stats.tracks);
    CHECK_EQUAL(0u, stats.length);
}

static void a_file_that_disappears_during_the_scan_is_skipped(void)
{
    static Output output;
    start_tree();
    tree_add("/Missing.mp3");
    tree.files_open = false;
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1u, stats.files);
    CHECK_EQUAL(0u, stats.tracks);
    CHECK_EQUAL(1u, stats.skipped);
}

static void an_unreadable_folder_leaves_its_siblings_scannable(void)
{
    static Output output;
    start_tree();
    tree_add("/A/Missing.mp3");
    tree_add("/B/First.mp3");
    tree_add("/C/Second.mp3");
    tree.unreadable = "/A/";
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    CHECK_EQUAL(0u, tree.misplaced_opens);
}

static void a_directory_read_error_aborts_the_scan_without_writing_output(void)
{
    static Output output;
    ScanStats stats;
    start_tree();
    tree_add("/A/First.mp3");
    tree_add("/A/Second.mp3");
    tree_add("/B/Third.mp3");
    tree.fail_dir = "/A/";
    tree.fail_after = 1;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);

    start_tree();
    tree_add("/A/First.mp3");
    tree_add("/B/Second.mp3");
    tree.open_fail_dir = "/A/";
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);

    start_tree();
    for (uint32_t index = 0; index < 1200; index++) {
        char path[TREE_PATH];
        snprintf(path, sizeof path, "/Big/Track_%04u_long_name_for_batching.mp3", index);
        tree_add(path);
    }
    tree.fail_dir = "/Big/";
    tree.fail_after = 600;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);
}

static void be32_put(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static void fragmented_m4b_chapters_get_final_duration_from_mehd(void)
{
    static uint8_t m4b[512];
    memset(m4b, 0, sizeof m4b);
    uint32_t length = 0;
    uint32_t moov = length;
    memcpy(m4b + length + 4, "moov", 4);
    length += 8;

    uint32_t mvhd = length;
    memcpy(m4b + length + 4, "mvhd", 4);
    length += 8;
    be32_put(m4b + length + 12, 1000);
    length += 20;
    be32_put(m4b + mvhd, length - mvhd);

    uint32_t trak = length;
    memcpy(m4b + length + 4, "trak", 4);
    length += 8;
    uint32_t tkhd = length;
    memcpy(m4b + length + 4, "tkhd", 4);
    length += 8;
    be32_put(m4b + length + 12, 1);
    length += 20;
    be32_put(m4b + tkhd, length - tkhd);
    uint32_t mdia = length;
    memcpy(m4b + length + 4, "mdia", 4);
    length += 8;
    uint32_t mdhd = length;
    memcpy(m4b + length + 4, "mdhd", 4);
    length += 8;
    be32_put(m4b + length + 12, 48000);
    length += 20;
    be32_put(m4b + mdhd, length - mdhd);
    uint32_t hdlr = length;
    memcpy(m4b + length + 4, "hdlr", 4);
    length += 8;
    memcpy(m4b + length + 8, "soun", 4);
    length += 12;
    be32_put(m4b + hdlr, length - hdlr);
    be32_put(m4b + mdia, length - mdia);
    be32_put(m4b + trak, length - trak);

    uint32_t mvex = length;
    memcpy(m4b + length + 4, "mvex", 4);
    length += 8;
    uint32_t mehd = length;
    memcpy(m4b + length + 4, "mehd", 4);
    length += 8;
    be32_put(m4b + length + 4, 3000);
    length += 8;
    be32_put(m4b + mehd, length - mehd);
    be32_put(m4b + mvex, length - mvex);

    uint32_t udta = length;
    memcpy(m4b + length + 4, "udta", 4);
    length += 8;
    uint32_t chpl = length;
    memcpy(m4b + length + 4, "chpl", 4);
    length += 8 + 8;
    m4b[length++] = 2;
    length += 8;
    m4b[length++] = 3;
    memcpy(m4b + length, "One", 3);
    length += 3;
    be32_put(m4b + length + 4, 10000000);
    length += 8;
    m4b[length++] = 3;
    memcpy(m4b + length, "Two", 3);
    length += 3;
    be32_put(m4b + chpl, length - chpl);
    be32_put(m4b + udta, length - udta);
    be32_put(m4b + moov, length - moov);

    static Output output;
    ScanStats stats;
    start_tree();
    tree.tagged_media = m4b;
    tree.tagged_size = length;
    tree_add("/Books/Frag.m4b");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    LibraryTrack first;
    LibraryTrack second;
    CHECK(library_read_track(&library, 0, &first));
    CHECK(library_read_track(&library, 1, &second));
    CHECK_EQUAL(1000u, first.duration_ms);
    CHECK_EQUAL(2000u, second.duration_ms);
}

static void an_unreadable_audio_header_is_skipped(void)
{
    static Output output;
    start_tree();
    tree_add("/Broken.mp3");
    memset(tree.blob, 0, sizeof tree.blob);
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1u, stats.files);
    CHECK_EQUAL(0u, stats.tracks);
    CHECK_EQUAL(1u, stats.skipped);
}

static void pinyin_order_can_be_toggled_without_retagging_tracks(void)
{
    start_tree();
    tree_add("/Music/李.mp3");
    tree_add("/Music/Lion.mp3");
    static Output output;
    ScanStats stats;
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 1) {
            tree.pinyin = calloc(PINYIN_FILE_SIZE, 1);
            CHECK(tree.pinyin != NULL);
            memcpy(tree.pinyin, "PY01", 4);
            memcpy(tree.pinyin + 4 + (0x674E - PINYIN_FIRST) * PINYIN_BYTES, "li", 2);
        }
        CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
        Library library;
        CHECK_EQUAL(LIBRARY_OK,
                    library_open(&library, (ByteSource){output_read, &output}, output.length));
        uint16_t id;
        LibraryTrack first;
        char name[32];
        CHECK(library_read_index(&library, LIBRARY_TITLE_ORDER, 0, &id));
        CHECK(library_read_track(&library, id, &first));
        CHECK(library_read_string(&library, first.title, name, sizeof name));
        CHECK(strcmp(name, pass == 1 ? "李" : "Lion") == 0);
        free(tree.pinyin);
        tree.pinyin = NULL;
    }
}

static void a_failed_pinyin_read_falls_back_without_aborting_the_scan(void)
{
    start_tree();
    tree_add("/Music/李.mp3");
    tree_add("/Music/Lion.mp3");
    tree.pinyin = calloc(PINYIN_FILE_SIZE, 1);
    CHECK(tree.pinyin != NULL);
    memcpy(tree.pinyin, "PY01", 4);
    tree.fail_pinyin = true;
    static Output output;
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    uint16_t id;
    LibraryTrack first;
    char name[32];
    CHECK(library_read_index(&library, LIBRARY_TITLE_ORDER, 0, &id));
    CHECK(library_read_track(&library, id, &first));
    CHECK(library_read_string(&library, first.title, name, sizeof name));
    CHECK(strcmp(name, "Lion") == 0);
    free(tree.pinyin);
    tree.pinyin = NULL;
}

static const char HIDDEN_SONG[] = "Artist A/Album One/02 - Second.ogg";

static bool hide_second(void *context, const BuilderTrack *track)
{
    uint32_t *asked = context;
    (*asked)++;
    return strcmp(track->path, HIDDEN_SONG) == 0;
}

static bool library_has_path(Output *output, const char *wanted)
{
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, output}, output->length));
    for (uint32_t index = 0; index < library_count(&library, LIBRARY_TRACKS); index++) {
        LibraryTrack track;
        char path[256];
        CHECK(library_read_track(&library, index, &track));
        CHECK(library_read_string(&library, track.path, path, sizeof path));
        if (strcmp(path, wanted) == 0) {
            return true;
        }
    }
    return false;
}

static void a_hidden_track_is_left_out_of_the_library(void)
{
    static uint8_t memory[MEMORY_SIZE];
    static HostFiles files;
    static Output output;
    uint32_t asked = 0;
    sim_storage_configure(ECHO_FIXTURE_DIR "/scan_music", NULL);
    output.length = 0;
    ScanJob job = {
        .files = {open_dir, next_entry, close_dir, open_file, close_file, &files, NULL, NULL, NULL},
        .memory = memory,
        .size = sizeof memory,
        .scratch = SCRATCH,
        .sink = {write_output, &output},
        .filter = {hide_second, &asked, NULL},
    };
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, library_scan(&job, &stats));
    output.length = stats.length;
    CHECK_EQUAL(4u, asked);
    CHECK_EQUAL(3u, stats.tracks);
    CHECK(!library_has_path(&output, HIDDEN_SONG));
    CHECK(library_has_path(&output, "Artist A/Album One/01 - First.ape"));
}

static bool library_holds_every_path(Output *output)
{
    Library library;
    if (library_open(&library, (ByteSource){output_read, output}, output->length) != LIBRARY_OK ||
        library_count(&library, LIBRARY_TRACKS) != tree.count) {
        return false;
    }
    static bool found[TREE_CAPACITY];
    memset(found, 0, sizeof found);
    for (uint32_t index = 0; index < tree.count; index++) {
        LibraryTrack track;
        char path[TREE_PATH + 1];
        path[0] = '/';
        if (!library_read_track(&library, index, &track) ||
            !library_read_string(&library, track.path, path + 1, sizeof path - 1)) {
            return false;
        }
        for (uint32_t file = 0; file < tree.count; file++) {
            if (!found[file] && strcmp(tree.paths[file], path) == 0) {
                found[file] = true;
                break;
            }
        }
    }
    for (uint32_t file = 0; file < tree.count; file++) {
        if (!found[file]) {
            return false;
        }
    }
    return true;
}

static void a_folder_bigger_than_the_listing_is_read_in_batches(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 3000; index++) {
        snprintf(path, sizeof path, "/Big/%04u - %s %04u.mp3", index, index % 3 ? "song" : "Song",
                 index * 7919 % 3000);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(3000u, stats.tracks);
    CHECK(library_holds_every_path(&output));
    CHECK(tree.opens > 2);
}

static void many_sibling_folders_fit_a_small_listing(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 700; index++) {
        snprintf(path, sizeof path, "/Music/Artist %03u/Album/01 - One.mp3", index);
        tree_add(path);
        snprintf(path, sizeof path, "/Music/Artist %03u/Album/02 - Two.mp3", index);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1400u, stats.tracks);
    CHECK(library_holds_every_path(&output));
}

static void a_big_folder_nested_in_big_folders_is_read_in_batches(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t outer = 0; outer < 700; outer++) {
        for (uint32_t inner = 0; inner < 5; inner++) {
            snprintf(path, sizeof path, "/Outer folder %03u/Inner %u.mp3", outer, inner);
            tree_add(path);
        }
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(3500u, stats.tracks);
    CHECK(library_holds_every_path(&output));
}

static void batches_build_the_same_library_as_one_whole_read(void)
{
    static Output whole;
    static Output batched;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t outer = 0; outer < 700; outer++) {
        for (uint32_t inner = 0; inner < 5; inner++) {
            snprintf(path, sizeof path, "/Outer folder %03u/Inner %u.mp3", (outer * 37) % 700,
                     inner);
            tree_add(path);
        }
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &whole, &stats));
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &batched, &stats));
    CHECK(library_compare(whole.bytes, whole.length, batched.bytes, batched.length));
}

static void subfolders_are_opened_from_the_place_their_listing_gave(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 300; index++) {
        snprintf(path, sizeof path, "/Library/Artist %03u/Album %u/01 - One.mp3", index, index % 3);
        tree_add(path);
    }
    for (uint32_t index = 0; index < 900; index++) {
        snprintf(path, sizeof path, "/Library/Artist 299/Album 2/Disc/%04u - Song.mp3", index);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1200u, stats.tracks);
    CHECK(library_holds_every_path(&output));
    CHECK_EQUAL(0u, tree.misplaced_opens);
    CHECK(tree.opens >= 604u);
    CHECK_EQUAL(2u, tree.opens - tree.placed_opens);
}

static void a_cue_sheet_beside_thousands_of_folders_still_claims_its_audio(void)
{
    static Output output;
    start_tree();
    tree_add("/A.cue");
    tree_add("/Z.mp3");
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 3600; index++) {
        snprintf(path, sizeof path, "/D%07u/a.mp3", index);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &output, &stats));
    CHECK_EQUAL(3602u, stats.tracks);
    CHECK_EQUAL(0u, tree.placed_opens);
}

static void a_cue_sheet_below_a_folder_of_thousands_of_folders_still_claims_its_audio(void)
{
    static Output output;
    start_tree();
    tree_add("/F0000000/A.cue");
    tree_add("/F0000000/Z.mp3");
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1500; index++) {
        snprintf(path, sizeof path, "/F0000000/M%07u.TXT", index);
        tree_add(path);
    }
    for (uint32_t index = 1; index < 3000; index++) {
        snprintf(path, sizeof path, "/F%07u/a.mp3", index);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &output, &stats));
    CHECK_EQUAL(3001u, stats.tracks);
}

static void relisting_the_folders_above_a_big_folder_keeps_their_places_and_claims(void)
{
    static Output output;
    start_tree();
    tree_add("/A.cue");
    tree_add("/Z.mp3");
    tree_add("/F0000000/0 before.mp3");
    tree_add("/F0000000/~after.mp3");
    tree_add("/F0000000/Big/b.mp3");
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1500; index++) {
        snprintf(path, sizeof path, "/F0000000/Big/M%07u.TXT", index);
        tree_add(path);
    }
    for (uint32_t index = 1; index < 3000; index++) {
        snprintf(path, sizeof path, "/F%07u/a.mp3", index);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &output, &stats));
    CHECK_EQUAL(3004u, stats.tracks);
}

static void playlist_extensions_are_case_insensitive_and_exact(void)
{
    static Output output;
    start_tree();
    tree_add("/lower.m3u");
    tree_add("/upper.M3U");
    tree_add("/utf.m3u8");
    tree_add("/utf-upper.M3U8");
    tree_add("/no-extension");
    tree_add("/short.m3");
    tree_add("/long.m3u8x");
    tree_add("/suffix.m3u.bak");
    tree_add("/.m3u");
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    CHECK_EQUAL(4u, library_count(&library, LIBRARY_PLAYLISTS));
}

static uint32_t scanned_playlists(Output *output)
{
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, output}, output->length));
    return library_count(&library, LIBRARY_PLAYLISTS);
}

static void playlists_past_the_library_limit_are_left_out(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1100; index++) {
        snprintf(path, sizeof path, "/Artist %03u/%u/01.mp3", index / 4, index % 4);
        tree_add(path);
        snprintf(path, sizeof path, "/Artist %03u/%u/all.m3u", index / 4, index % 4);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &output, &stats));
    CHECK_EQUAL(1100u, stats.tracks);
    CHECK_EQUAL(1024u, scanned_playlists(&output));
}

static void playlists_give_way_to_the_folders_they_leave_no_room_to_list(void)
{
    static Output output;
    start_tree();
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1500; index++) {
        static const char FOLDER[] = "Artist Name %04u - Album Title %04u (2004) [FLAC]";
        char folder[TREE_PATH];
        snprintf(folder, sizeof folder, FOLDER, index, index);
        snprintf(path, sizeof path, "/%s/01 - Song.mp3", folder);
        tree_add(path);
        snprintf(path, sizeof path, "/%s/Every song of the album.m3u", folder);
        tree_add(path);
    }
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &output, &stats));
    CHECK_EQUAL(1500u, stats.tracks);
    CHECK(scanned_playlists(&output) > 100);
}

typedef struct CueCheck {
    uint32_t count;
    uint32_t starts[4];
    uint32_t ends[4];
    uint32_t durations[4];
    char titles[4][80];
} CueCheck;

static void collect_cue_tracks(Output *output, const char *wanted_path, CueCheck *check)
{
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, output}, output->length));
    *check = (CueCheck){.count = 0};
    for (uint32_t index = 0; index < library_count(&library, LIBRARY_TRACKS); index++) {
        LibraryTrack track;
        char path[TREE_PATH];
        CHECK(library_read_track(&library, index, &track));
        CHECK(library_read_string(&library, track.path, path, sizeof path));
        if (strcmp(path, wanted_path) != 0 || check->count == 4) {
            continue;
        }
        check->starts[check->count] = track.start_ms;
        check->ends[check->count] = track.end_ms;
        check->durations[check->count] = track.duration_ms;
        CHECK(library_read_string(&library, track.title, check->titles[check->count], 80));
        check->count++;
    }
}

static void scanning_cue_sheets_matches_the_pc_indexer(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/cue_music", &output, &progress, &stats));
    CHECK_EQUAL(9u, stats.tracks);
    CHECK_EQUAL(9u, progress.last_tracks);
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("cue_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

typedef struct PlaylistCheck {
    uint32_t count;
    char titles[8][32];
} PlaylistCheck;

static void collect_playlist(Output *output, const char *name, PlaylistCheck *check)
{
    Library library;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, output}, output->length));
    *check = (PlaylistCheck){.count = 0};
    for (uint32_t index = 0; index < library_count(&library, LIBRARY_PLAYLISTS); index++) {
        LibraryGroup group;
        char found[64];
        CHECK(library_read_group(&library, LIBRARY_PLAYLISTS, index, &group));
        CHECK(library_read_string(&library, group.name, found, sizeof found));
        if (strcmp(found, name) != 0) {
            continue;
        }
        CHECK(group.link_count <= 8);
        check->count = group.link_count;
        for (uint32_t link = 0; link < group.link_count && link < 8; link++) {
            uint16_t position = 0;
            LibraryTrack track;
            CHECK(library_read_index(&library, LIBRARY_LINKS, group.first_link + link, &position));
            CHECK(library_read_track(&library, position, &track));
            CHECK(library_read_string(&library, track.title, check->titles[link], 32));
        }
        return;
    }
    check->count = UINT32_MAX;
}

static void a_skipped_card_favorites_file_never_joins_an_unrelated_playlist(void)
{
    static Output output;
    for (int prior = 0; prior <= 1; prior++) {
        start_tree();
        tree.playlist_text = "Z.mp3\n";
        tree.unreadable = "/Favorite Tracks.m3u";
        tree_add(tree.unreadable);
        tree_add(DRIVE_PATH_INTERNAL_ROOT "/Favorite Tracks.m3u");
        tree_add(DRIVE_PATH_INTERNAL_ROOT "/Z.mp3");
        if (prior) {
            tree_add("/Earlier.m3u");
            tree_add("/Z.mp3");
        }
        ScanStats stats;
        CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
        PlaylistCheck check;
        collect_playlist(&output, "Favorite Tracks", &check);
        CHECK_EQUAL(1u, check.count);
        if (prior) {
            collect_playlist(&output, "Earlier", &check);
            CHECK_EQUAL(1u, check.count);
        }
    }
}

static void unreadable_playlist_and_cue_text_never_publish_an_incomplete_scan(void)
{
    static Output output;
    char playlist[540];
    memset(playlist, ' ', sizeof playlist);
    memcpy(playlist, "Z.mp3\n", 6);
    playlist[sizeof playlist - 1] = '\0';
    for (uint32_t fail = 1; fail <= 7; fail++) {
        start_tree();
        tree_add("/Z.mp3");
        if (fail <= 4) {
            tree.playlist_text = playlist;
            tree_add("/list.m3u");
            tree.fail_text_read = fail;
        } else {
            tree_add("/Z.cue");
            tree.fail_text_read = fail - 4;
        }
        ScanStats stats;
        CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
        CHECK_EQUAL(tree.fail_text_read, tree.text_reads);
        CHECK_EQUAL(0u, output.length);
    }
    /* When recovery skips an unreadable playlist header, no empty playlist row is published. */
    start_tree();
    tree_add("/Z.mp3");
    tree.playlist_text = playlist;
    tree_add("/list.m3u");
    tree.fail_text_read = 1;
    tree.file_skipped = true;
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, scanned_playlists(&output));
    /* Once playlist emission starts, a mid-read failure still aborts rather than publishing partial
     * playlist links. */
    start_tree();
    tree_add("/Z.mp3");
    tree.playlist_text = playlist;
    tree_add("/list.m3u");
    tree.fail_text_read = 4;
    tree.file_skipped = true;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(4u, tree.text_reads);
    CHECK_EQUAL(0u, output.length);
    /* Once a CUE has claimed its audio, a subsequent CUE open failure must still abort even if
     * file_skipped is reported. */
    start_tree();
    tree_add("/Z.mp3");
    tree_add("/Z.cue");
    tree.fail_cue_open = 2;
    tree.file_skipped = true;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);
}

static void a_cue_open_failure_only_allows_fallback_before_claiming_audio(void)
{
    static Output output;
    for (int guarded = 0; guarded <= 1; guarded++) {
        for (uint32_t fail = 1; fail <= 3; fail++) {
            start_tree();
            tree_add("/Other.mp3");
            tree_add("/Z.mp3");
            tree_add("/Z.cue");
            tree.fail_cue_open = fail;
            tree.file_skipped = guarded != 0;
            ScanStats stats;
            ScanResult result = scan_tree(16 * 1024, &output, &stats);
            CHECK_EQUAL(fail, tree.cue_opens);
            if (guarded != 0 && fail == 1) {
                CHECK_EQUAL(SCAN_OK, result);
                CHECK_EQUAL(2u, stats.tracks);
            } else {
                CHECK_EQUAL(SCAN_READ_FAILED, result);
                CHECK_EQUAL(0u, output.length);
            }
        }
    }
}

static void add_parent_reread_folder(void)
{
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1000; index++) {
        snprintf(path, sizeof path, "/M/M%07u.TXT", index);
        tree_add(path);
    }
}

static void cue_open_failure_before_parent_reread_aborts_cleanly(void)
{
    static Output output;
    static const char Z_CUE[] =
        "FILE \"A.mp3\" MP3\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Alpha\"\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    TITLE \"Beta\"\r\n    INDEX 01 00:00:02\r\n";
    ScanStats stats;

    /* Forward order: A.cue before M/ (which forces unplace_path() to reread /) and Z.mp3. */
    start_tree();
    tree_add("/A.cue");
    add_parent_reread_folder();
    tree_add("/Z.mp3");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    CHECK_EQUAL(4u, tree.cue_opens);

    /* Unguarded pass-0 CUE open failure must abort rather than omitting Z.mp3 on reread. */
    tree.cue_opens = 0;
    tree.fail_cue_open = 1;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1u, tree.cue_opens);
    CHECK_EQUAL(0u, output.length);

    /* Recovery skip persisted across the parent reread falls back cleanly to Z.mp3. */
    tree.cue_opens = 0;
    tree.fail_cue_open = 0;
    tree.unreadable = "/A.cue";
    tree.file_skipped = true;
    tree.file_pre_skipped = true;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1u, stats.tracks);

    /* Inverse order: A.mp3 before M/ and Z.cue referencing A.mp3. */
    start_tree();
    tree.z_cue_text = Z_CUE;
    tree_add("/A.mp3");
    add_parent_reread_folder();
    tree_add("/Z.cue");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    CHECK_EQUAL(4u, tree.cue_opens);

    /* Unguarded pass-0 Z.cue open failure must abort rather than duplicating A.mp3 after reread. */
    tree.cue_opens = 0;
    tree.fail_cue_open = 1;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(1u, tree.cue_opens);
    CHECK_EQUAL(0u, output.length);

    /* Fresh Z.cue failure during parent reread (not pre-skipped) must abort instead of losing A. */
    tree.cue_opens = 0;
    tree.fail_cue_open = 2;
    tree.file_skipped = true;
    tree.file_pre_skipped = false;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, tree.cue_opens);
    CHECK_EQUAL(0u, output.length);
}

static void claimed_cue_audio_io_failure_aborts_without_publishing(void)
{
    static Output output;
    ScanStats stats;

    /* Opening a claimed audio image failing must abort instead of vanishing from the library. */
    start_tree();
    tree_add("/Z.mp3");
    tree_add("/Z.cue");
    tree.unreadable = "/Z.mp3";
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);

    /* Reading a claimed audio image failing mid-read must also abort publication. */
    start_tree();
    tree_add("/Z.mp3");
    tree_add("/Z.cue");
    tree.fail_audio_read = true;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);

    /* A readable but unsupported/corrupt audio file still skips cleanly. */
    start_tree();
    tree_add("/Z.mp3");
    tree_add("/Z.cue");
    tree.corrupt_audio = true;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, stats.tracks);
    CHECK_EQUAL(1u, stats.skipped);
}

static void cue_resolution_works_across_directory_batches_in_both_directions(void)
{
    static Output batched;
    static Output whole;
    static const char Z_CUE[] =
        "FILE \"A.mp3\" MP3\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Alpha\"\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    TITLE \"Beta\"\r\n    INDEX 01 00:00:02\r\n";
    start_tree();
    tree.z_cue_text = Z_CUE;
    tree_add("/A.cue");
    tree_add("/A.mp3");
    tree_add("/Z.cue");
    tree_add("/Z.mp3");
    char path[TREE_PATH];
    for (uint32_t index = 0; index < 1500; index++) {
        snprintf(path, sizeof path, "/M%07u.TXT", index);
        tree_add(path);
    }
    ScanStats batched_stats;
    ScanStats whole_stats;
    /* 16 KiB listing forces multi-batch directory reads even without placement metadata. */
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &batched, &batched_stats));
    CHECK_EQUAL(4u, batched_stats.tracks);
    CHECK_EQUAL(SCAN_OK, scan_tree(96 * 1024, &whole, &whole_stats));
    CHECK_EQUAL(4u, whole_stats.tracks);
    CHECK(library_compare(whole.bytes, whole_stats.length, batched.bytes, batched_stats.length));
    /* An unguarded CUE open failure during batched resolution must abort rather than drop/dup. */
    for (uint32_t fail = 1; fail <= 4; fail++) {
        tree.cue_opens = 0;
        tree.fail_cue_open = fail;
        ScanStats fail_stats;
        CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &batched, &fail_stats));
        CHECK_EQUAL(0u, batched.length);
    }
    /* Recovery mode (fresh file_skipped without pre_skipped) failing on Z.cue in Batch 1 after
     * Batch 0 hid A.mp3 must still abort rather than silently losing the album. */
    tree.cue_opens = 0;
    tree.fail_cue_open = 3;
    tree.file_skipped = true;
    tree.file_pre_skipped = false;
    ScanStats fresh_fail_stats;
    CHECK_EQUAL(SCAN_READ_FAILED, scan_tree(16 * 1024, &batched, &fresh_fail_stats));
    CHECK_EQUAL(0u, batched.length);
}

static void old_version_tag_cache_is_invalidated_and_rereads_wav_info(void)
{
    static const uint8_t WAV[] = {
        'R', 'I', 'F', 'F', 68,  0,   0,   0,   'W',  'A',  'V', 'E', 'f',  'm',  't', ' ',
        16,  0,   0,   0,   1,   0,   2,   0,   0x44, 0xAC, 0,   0,   0x10, 0xB1, 2,   0,
        4,   0,   16,  0,   'd', 'a', 't', 'a', 4,    0,    0,   0,   0,    0,    0,   0,
        'L', 'I', 'S', 'T', 20,  0,   0,   0,   'I',  'N',  'F', 'O', 'I',  'N',  'A', 'M',
        8,   0,   0,   0,   'W', 'a', 'v', ' ', 'T',  'a',  'g', 0,
    };
    start_tree();
    memset(tag_cache_disk, 0, sizeof tag_cache_disk);
    tag_cache_writable = true;
    tree.tagged_media = WAV;
    tree.tagged_size = sizeof WAV;
    tree_add("/Song.wav");
    ScanJob options = cache_options();
    static Output output;
    ScanStats stats;
    /* First scan populates v3 tag cache. */
    tree.file_opens = 0;
    CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &output, &stats, &options));
    CHECK_EQUAL(1u, tree.file_opens);
    CHECK_EQUAL(0x03, tag_cache_disk[3]);
    /* Second scan with v3 hits cache without opening Song.wav. */
    tree.file_opens = 0;
    CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &output, &stats, &options));
    CHECK_EQUAL(0u, tree.file_opens);
    /* Simulate a previous-generation v2 (0x02545344) tag cache upgrade: must re-read Song.wav. */
    tag_cache_disk[3] ^= 0x01;
    tree.file_opens = 0;
    CHECK_EQUAL(SCAN_OK, scan_tree_job(16 * 1024, &output, &stats, &options));
    CHECK_EQUAL(1u, tree.file_opens);
    CHECK_EQUAL(0x03, tag_cache_disk[3]);
    Library library;
    LibraryTrack track;
    char title[32];
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    CHECK(library_read_track(&library, 0, &track));
    CHECK(library_read_string(&library, track.title, title, sizeof title));
    CHECK(strcmp(title, "Wav Tag") == 0);
}

static void a_playlist_link_count_must_fit_its_database_field(void)
{
    static const char ENTRY[] = "Z.mp3\n";
    enum {
        STEP = sizeof ENTRY - 1
    };
    static char text[STEP * (UINT16_MAX + 1) + 1];
    for (uint32_t i = 0; i < UINT16_MAX; i++) {
        memcpy(text + i * STEP, ENTRY, STEP);
    }
    start_tree();
    tree_add("/Z.mp3");
    tree_add("/All.m3u");
    tree.playlist_text = text;
    static Output output;
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    Library library;
    LibraryGroup group;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    CHECK(library_read_group(&library, LIBRARY_PLAYLISTS, 0, &group));
    CHECK_EQUAL(UINT16_MAX, group.link_count);
    memcpy(text + UINT16_MAX * STEP, ENTRY, sizeof ENTRY);
    CHECK_EQUAL(SCAN_TOO_MANY, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(0u, output.length);
}

static void a_favorites_file_in_the_music_root_resolves_each_cue_part(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    PlaylistCheck check;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/cue_music", &output, &progress, &stats));
    collect_playlist(&output, "Favorite Tracks", &check);
    CHECK_EQUAL(6u, check.count);
    static const char *const WANTED[] = {"Middle Part", "Opening", "Closing",
                                         "Closing",     "Closing", "a"};
    for (uint32_t index = 0; index < 6; index++) {
        CHECK(strncmp(check.titles[index], WANTED[index], strlen(WANTED[index])) == 0);
    }
}

static void a_padded_favorites_file_without_directives_resolves_to_the_last_part(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    PlaylistCheck check;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/cue_music", &output, &progress, &stats));
    collect_playlist(&output, "Legacy Favorites", &check);
    CHECK_EQUAL(1u, check.count);
    CHECK(strcmp(check.titles[0], "Closing") == 0);
}

static void scanning_m4a_files_matches_the_pc_indexer(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/m4a_music", &output, &progress, &stats));
    CHECK_EQUAL(6u, stats.tracks);
    uint32_t expected_size = 0;
    uint8_t *expected = read_fixture("m4a_music.db", &expected_size);
    CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
    free(expected);
}

static void indexing_m4b_chapters_matches_the_device_scanner(void)
{
    static const char *const TREES[] = {"m4b_music", "m4b_real"};
    static Output output;
    for (size_t index = 0; index < sizeof TREES / sizeof TREES[0]; index++) {
        char folder[512];
        char database[64];
        snprintf(folder, sizeof folder, "%s/%s", ECHO_FIXTURE_DIR, TREES[index]);
        snprintf(database, sizeof database, "%s.db", TREES[index]);
        Progress progress = {.calls = 0};
        ScanStats stats;
        CHECK_EQUAL(SCAN_OK, scan_folder(folder, &output, &progress, &stats));
        uint32_t expected_size = 0;
        uint8_t *expected = read_fixture(database, &expected_size);
        CHECK(library_compare(expected, expected_size, output.bytes, stats.length));
        free(expected);
    }
}

static void an_ape_cue_sheet_splits_tracks_for_explicit_file_and_stem_fallback(void)
{
    static const char EXPLICIT_CUE[] =
        "TITLE \"Ape Record\"\r\nFILE \"album.ape\" WAVE\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Part A\"\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    TITLE \"Part B\"\r\n    INDEX 01 00:01:00\r\n";
    static const char FALLBACK_CUE[] =
        "TITLE \"Fallback Record\"\r\nFILE \"album.wav\" WAVE\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Side A\"\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    TITLE \"Side B\"\r\n    INDEX 01 00:02:00\r\n";
    uint32_t ape_size = 0;
    uint8_t *ape = read_fixture("tags/tagged.ape", &ape_size);
    static Output output;
    ScanStats stats;
    CueCheck check;

    start_tree();
    tree.tagged_media = ape;
    tree.tagged_size = ape_size;
    tree.cue_text = EXPLICIT_CUE;
    tree_add("/Music/album.ape");
    tree_add("/Music/album.cue");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    collect_cue_tracks(&output, "Music/album.ape", &check);
    CHECK_EQUAL(2u, check.count);
    CHECK_EQUAL(0u, check.starts[0]);
    CHECK_EQUAL(1000u, check.ends[0]);
    CHECK_EQUAL(1000u, check.starts[1]);
    CHECK_EQUAL(0u, check.ends[1]);
    CHECK_EQUAL(2442u, check.durations[1]);
    CHECK(strcmp(check.titles[0], "Part A") == 0);
    CHECK(strcmp(check.titles[1], "Part B") == 0);

    start_tree();
    tree.tagged_media = ape;
    tree.tagged_size = ape_size;
    tree.cue_text = FALLBACK_CUE;
    tree_add("/Music/album.ape");
    tree_add("/Music/album.cue");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    collect_cue_tracks(&output, "Music/album.ape", &check);
    CHECK_EQUAL(2u, check.count);
    CHECK_EQUAL(2000u, check.starts[1]);
    CHECK_EQUAL(1442u, check.durations[1]);
    CHECK(strcmp(check.titles[0], "Side A") == 0);
    CHECK(strcmp(check.titles[1], "Side B") == 0);
    free(ape);
}

static void a_wavpack_cue_sheet_splits_its_tracks(void)
{
    static const char CUE[] =
        "TITLE \"WavPack Record\"\r\nFILE \"album.wav\" WAVE\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Part A\"\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    TITLE \"Part B\"\r\n    INDEX 01 00:00:30\r\n";
    uint32_t size = 0;
    uint8_t *audio = read_fixture("tags/tagged.wv", &size);
    static Output output;
    ScanStats stats;
    CueCheck check;
    start_tree();
    tree.tagged_media = audio;
    tree.tagged_size = size;
    tree.cue_text = CUE;
    tree_add("/Music/album.wv");
    tree_add("/Music/album.cue");
    CHECK_EQUAL(SCAN_OK, scan_tree(16 * 1024, &output, &stats));
    CHECK_EQUAL(2u, stats.tracks);
    collect_cue_tracks(&output, "Music/album.wv", &check);
    CHECK_EQUAL(2u, check.count);
    CHECK_EQUAL(400u, check.starts[1]);
    CHECK_EQUAL(600u, check.durations[1]);
    CHECK(strcmp(check.titles[1], "Part B") == 0);
    free(audio);
}

static void a_cue_sheet_makes_a_track_per_cue_track_and_hides_its_audio(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CueCheck check;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/cue_music", &output, &progress, &stats));
    collect_cue_tracks(&output, "Cue Artist/Cue Album/Cue Album.flac", &check);
    CHECK_EQUAL(3u, check.count);
    CHECK_EQUAL(0u, check.starts[0]);
    CHECK_EQUAL(1000u, check.starts[1]);
    CHECK_EQUAL(2493u, check.starts[2]);
    CHECK_EQUAL(1000u, check.ends[0]);
    CHECK_EQUAL(2493u, check.ends[1]);
    CHECK_EQUAL(0u, check.ends[2]);
    CHECK_EQUAL(1507u, check.durations[2]);
    CHECK(strcmp(check.titles[0], "Opening") == 0);
    CHECK(strcmp(check.titles[2], "Closing") == 0);
}

static void a_cue_sheet_that_cannot_be_used_leaves_the_audio_alone(void)
{
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CueCheck check;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/cue_music", &output, &progress, &stats));
    collect_cue_tracks(&output, "Plain/Unsupported/a.wav", &check);
    CHECK_EQUAL(1u, check.count);
    CHECK_EQUAL(0u, check.ends[0]);
    CHECK_EQUAL(1000u, check.durations[0]);
}

static const char *const AUDIOBOOKS = "Audiobooks/";

static void collect_book(Output *output, const char *file, CueCheck *check)
{
    char path[TREE_PATH];
    snprintf(path, sizeof path, "%s%s", AUDIOBOOKS, file);
    collect_cue_tracks(output, path, check);
}

static void scan_books(Output *output, ScanStats *stats)
{
    Progress progress = {.calls = 0};
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/m4b_music", output, &progress, stats));
}

static void an_m4b_with_a_chpl_atom_has_a_track_per_chapter(void)
{
    static Output output;
    ScanStats stats;
    CueCheck check;
    scan_books(&output, &stats);
    CHECK_EQUAL(16u, stats.tracks);
    collect_book(&output, "Chpl Book.m4b", &check);
    CHECK_EQUAL(3u, check.count);
    CHECK_EQUAL(0u, check.starts[0]);
    CHECK_EQUAL(100000u, check.starts[1]);
    CHECK_EQUAL(220000u, check.starts[2]);
    CHECK_EQUAL(100000u, check.ends[0]);
    CHECK_EQUAL(220000u, check.ends[1]);
    CHECK_EQUAL(0u, check.ends[2]);
    CHECK_EQUAL(100000u, check.durations[0]);
    CHECK_EQUAL(120000u, check.durations[1]);
    CHECK_EQUAL(80000u, check.durations[2]);
    CHECK(strcmp(check.titles[0], "Opening") == 0);
    CHECK(strcmp(check.titles[1], "The Middle") == 0);
    CHECK(strcmp(check.titles[2], "Finale") == 0);
}

static void a_chpl_atom_without_the_reserved_word_is_read_too(void)
{
    static Output output;
    ScanStats stats;
    CueCheck check;
    scan_books(&output, &stats);
    collect_book(&output, "Nero Book.m4b", &check);
    CHECK_EQUAL(2u, check.count);
    CHECK_EQUAL(50000u, check.starts[1]);
    CHECK_EQUAL(70000u, check.durations[1]);
    CHECK(strcmp(check.titles[0], "Part One") == 0);
    CHECK(strcmp(check.titles[1], "Part Two") == 0);
}

static void an_m4b_with_a_chapter_text_track_has_a_track_per_sample(void)
{
    static Output output;
    ScanStats stats;
    CueCheck check;
    scan_books(&output, &stats);
    collect_book(&output, "Track Book.m4b", &check);
    CHECK_EQUAL(4u, check.count);
    CHECK_EQUAL(0u, check.starts[0]);
    CHECK_EQUAL(60000u, check.starts[1]);
    CHECK_EQUAL(120000u, check.starts[2]);
    CHECK_EQUAL(210000u, check.starts[3]);
    CHECK_EQUAL(0u, check.ends[3]);
    CHECK_EQUAL(90000u, check.durations[3]);
    CHECK(strcmp(check.titles[0], "One") == 0);
    CHECK(strcmp(check.titles[2], "Three") == 0);
    CHECK(strcmp(check.titles[3], "Four") == 0);
}

static void an_m4b_without_usable_chapters_is_one_track(void)
{
    static const char *const FILES[] = {"Plain Book.m4b", "Single Chapter.m4b", "Broken Chpl.m4b",
                                        "Broken Track.m4b"};
    static Output output;
    ScanStats stats;
    scan_books(&output, &stats);
    for (size_t index = 0; index < sizeof FILES / sizeof FILES[0]; index++) {
        CueCheck check;
        collect_book(&output, FILES[index], &check);
        CHECK_EQUAL(1u, check.count);
        CHECK_EQUAL(0u, check.starts[0]);
        CHECK_EQUAL(0u, check.ends[0]);
    }
}

static void odd_chapter_lists_are_cleaned_up(void)
{
    static Output output;
    ScanStats stats;
    CueCheck check;
    scan_books(&output, &stats);
    collect_book(&output, "Messy Chpl.m4b", &check);
    CHECK_EQUAL(3u, check.count);
    CHECK_EQUAL(100000u, check.starts[1]);
    CHECK_EQUAL(150000u, check.starts[2]);
    CHECK_EQUAL(150000u, check.durations[2]);
    CHECK(strcmp(check.titles[0], "A") == 0);
    CHECK_EQUAL(62u, strlen(check.titles[1]));
    CHECK(strcmp(check.titles[2], "Chapter 3") == 0);
}

static void real_ffmpeg_chapters_are_read_from_either_style(void)
{
    static const char *const FILES[] = {"Real Book.m4b", "Real Track.m4b"};
    static Output output;
    Progress progress = {.calls = 0};
    ScanStats stats;
    CHECK_EQUAL(SCAN_OK, scan_folder(ECHO_FIXTURE_DIR "/m4b_real", &output, &progress, &stats));
    CHECK_EQUAL(6u, stats.tracks);
    for (size_t index = 0; index < sizeof FILES / sizeof FILES[0]; index++) {
        CueCheck check;
        collect_book(&output, FILES[index], &check);
        CHECK_EQUAL(3u, check.count);
        CHECK_EQUAL(400u, check.starts[1]);
        CHECK_EQUAL(700u, check.starts[2]);
        CHECK(strcmp(check.titles[0], "Intro") == 0);
        CHECK(strcmp(check.titles[1], "Middle") == 0);
        CHECK(strcmp(check.titles[2], "End") == 0);
    }
}

static bool find_folder(const Library *library, const char *name, LibraryFolder *folder)
{
    for (uint32_t index = 0; index < library_count(library, LIBRARY_FOLDERS); index++) {
        char text[TREE_PATH];
        if (library_read_folder(library, index, folder) &&
            library_read_string(library, folder->name, text, sizeof text) &&
            strcmp(text, name) == 0) {
            return true;
        }
    }
    return false;
}

static void a_chaptered_book_is_a_folder_of_its_chapters_and_not_a_file_row(void)
{
    static Output output;
    ScanStats stats;
    Library library;
    LibraryFolder book;
    LibraryFolder shelf;
    scan_books(&output, &stats);
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&library, (ByteSource){output_read, &output}, output.length));
    CHECK(find_folder(&library, "Chpl Book", &book));
    CHECK_EQUAL(LIBRARY_FOLDER_SHEET | LIBRARY_FOLDER_CHAPTERS, book.flags);
    CHECK_EQUAL(3u, book.track_count);
    CHECK_EQUAL(0u, book.subfolder_count);
    CHECK(find_folder(&library, "Audiobooks", &shelf));
    CHECK_EQUAL(4u, shelf.subfolder_count);
    CHECK_EQUAL(4u, shelf.track_count);
    BrowseQuery whole = {.kind = BROWSE_FOLDER_TREE, .subject = book.parent};
    CHECK_EQUAL(stats.tracks, browse_count(&library, whole));
}

static int compare_external(const char *folder, const char *expected_path)
{
    static Output output;
    static uint8_t expected[OUTPUT_CAPACITY];
    Progress progress = {0};
    ScanStats stats;
    FILE *file = fopen(expected_path, "rb");
    if (file == NULL) {
        return 2;
    }
    size_t size = fread(expected, 1, sizeof expected, file);
    bool read_ok = !ferror(file) && feof(file);
    fclose(file);
    return read_ok && scan_folder(folder, &output, &progress, &stats) == SCAN_OK &&
                   library_compare(expected, (uint32_t)size, output.bytes, stats.length)
               ? 0
               : 1;
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--compare") == 0) {
        return compare_external(argv[2], argv[3]);
    }
    if (argc != 1) {
        return 2;
    }
    static const TestCase cases[] = {
        TEST_CASE(scanning_the_tag_fixtures_matches_the_pc_indexer),
        TEST_CASE(pinyin_order_can_be_toggled_without_retagging_tracks),
        TEST_CASE(a_failed_pinyin_read_falls_back_without_aborting_the_scan),
        TEST_CASE(a_listing_at_an_odd_address_is_used_from_its_next_aligned_byte),
        TEST_CASE(scanning_folders_and_playlists_matches_the_pc_indexer),
        TEST_CASE(scanning_both_drives_matches_the_pc_indexer),
        TEST_CASE(a_hidden_track_is_left_out_of_the_library),
        TEST_CASE(scanning_cue_sheets_matches_the_pc_indexer),
        TEST_CASE(scanning_m4a_files_matches_the_pc_indexer),
        TEST_CASE(indexing_m4b_chapters_matches_the_device_scanner),
        TEST_CASE(an_ape_cue_sheet_splits_tracks_for_explicit_file_and_stem_fallback),
        TEST_CASE(a_wavpack_cue_sheet_splits_its_tracks),
        TEST_CASE(a_cue_sheet_makes_a_track_per_cue_track_and_hides_its_audio),
        TEST_CASE(a_favorites_file_in_the_music_root_resolves_each_cue_part),
        TEST_CASE(a_padded_favorites_file_without_directives_resolves_to_the_last_part),
        TEST_CASE(a_cue_sheet_that_cannot_be_used_leaves_the_audio_alone),
        TEST_CASE(an_m4b_with_a_chpl_atom_has_a_track_per_chapter),
        TEST_CASE(a_chpl_atom_without_the_reserved_word_is_read_too),
        TEST_CASE(an_m4b_with_a_chapter_text_track_has_a_track_per_sample),
        TEST_CASE(an_m4b_without_usable_chapters_is_one_track),
        TEST_CASE(odd_chapter_lists_are_cleaned_up),
        TEST_CASE(real_ffmpeg_chapters_are_read_from_either_style),
        TEST_CASE(a_chaptered_book_is_a_folder_of_its_chapters_and_not_a_file_row),
        TEST_CASE(a_missing_music_root_says_so),
        TEST_CASE(too_little_scan_memory_is_reported_before_the_filesystem_is_used),
        TEST_CASE(a_file_that_disappears_during_the_scan_is_skipped),
        TEST_CASE(cached_missing_albums_do_not_turn_singles_into_one_album),
        TEST_CASE(incremental_edits_match_fresh_libraries_byte_for_byte),
        TEST_CASE(a_full_rescan_recovers_a_retag_that_preserved_identity),
        TEST_CASE(cue_sheets_and_their_audio_are_read_on_every_rescan),
        TEST_CASE(chaptered_books_are_read_on_every_rescan),
        TEST_CASE(unreadable_tag_caches_fall_back_to_a_full_scan),
        TEST_CASE(mixed_opus_benchmark_reads_only_the_added_track),
        TEST_CASE(an_unreadable_folder_leaves_its_siblings_scannable),
        TEST_CASE(a_directory_read_error_aborts_the_scan_without_writing_output),
        TEST_CASE(fragmented_m4b_chapters_get_final_duration_from_mehd),
        TEST_CASE(an_unreadable_audio_header_is_skipped),
        TEST_CASE(each_build_phase_after_the_walk_reports_its_progress),
        TEST_CASE(a_separate_listing_leaves_the_memory_to_the_builder),
        TEST_CASE(a_folder_bigger_than_the_listing_is_read_in_batches),
        TEST_CASE(many_sibling_folders_fit_a_small_listing),
        TEST_CASE(a_big_folder_nested_in_big_folders_is_read_in_batches),
        TEST_CASE(batches_build_the_same_library_as_one_whole_read),
        TEST_CASE(playlist_extensions_are_case_insensitive_and_exact),
        TEST_CASE(a_skipped_card_favorites_file_never_joins_an_unrelated_playlist),
        TEST_CASE(unreadable_playlist_and_cue_text_never_publish_an_incomplete_scan),
        TEST_CASE(a_cue_open_failure_only_allows_fallback_before_claiming_audio),
        TEST_CASE(cue_open_failure_before_parent_reread_aborts_cleanly),
        TEST_CASE(claimed_cue_audio_io_failure_aborts_without_publishing),
        TEST_CASE(cue_resolution_works_across_directory_batches_in_both_directions),
        TEST_CASE(old_version_tag_cache_is_invalidated_and_rereads_wav_info),
        TEST_CASE(a_playlist_link_count_must_fit_its_database_field),
        TEST_CASE(playlists_past_the_library_limit_are_left_out),
        TEST_CASE(playlists_give_way_to_the_folders_they_leave_no_room_to_list),
        TEST_CASE(subfolders_are_opened_from_the_place_their_listing_gave),
        TEST_CASE(a_cue_sheet_beside_thousands_of_folders_still_claims_its_audio),
        TEST_CASE(a_cue_sheet_below_a_folder_of_thousands_of_folders_still_claims_its_audio),
        TEST_CASE(relisting_the_folders_above_a_big_folder_keeps_their_places_and_claims),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
