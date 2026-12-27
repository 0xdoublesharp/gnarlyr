#include "library_rescan.h"

#include <stddef.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "core/bytes.h"
#include "core/drive_path.h"
#include "cover_cache.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "hidden_scan.h"
#include "library/cjk_tables.h"
#include "library_store.h"
#include "missing_fonts.h"
#include "music_check.h"
#include "scan_guard.h"
#include "ui/theme.h"

enum {
    TIME_LIST,
    TIME_OPEN,
    TIME_READ,
    TIME_WRITE,
    TIME_TOTAL,
    TIME_KINDS,
    RESCAN_PASSES = 2,
    TIME_SLOTS = RESCAN_PASSES * TIME_KINDS
};

static uint32_t spent[TIME_SLOTS * 2];
static uint32_t pass;
static ScanGuard guard;
static HalFile guard_file;
static bool recovering;
static ScanSessionSkips session_skips;

#ifdef __arm__
bool rescan_overlay_next_entry(HalDir *dir, ScanEntry *entry);
#endif

static void spend(uint32_t kind, uint32_t since)
{
    uint32_t slot = pass * TIME_KINDS + kind;
    spent[slot] += hal_clock_microseconds() - since;
    spent[TIME_SLOTS + slot]++;
}

typedef struct RescanFiles {
    HalDir dir;
    HalFile file;
    HalFile library;
    HalFile covers;
    HalFile scratch;
    HiddenScan hidden;
    RescanProgress progress;
    void (*cover_progress)(uint32_t done, uint32_t total);
    uint32_t first_album;
    uint32_t open_mark;
    uint32_t file_mark;
    uint32_t failed_mark;
    bool combined;
    bool at_root;
    bool file_read_failed;
    bool file_skipped;
    bool file_pre_skipped;
} RescanFiles;

static RescanFiles rescan_files;

static bool open_dir(void *context, const char *path, const ScanPlace *place)
{
    RescanFiles *files = context;
    files->failed_mark = 0;
    uint32_t since = hal_clock_microseconds();
    HalDirPlace at = place != NULL ? (HalDirPlace){place->start, place->size, place->flags}
                                   : (HalDirPlace){.flags = 0};
    bool opened = hal_dir_open_place(&files->dir, path, at);
    files->at_root = files->combined && path[0] == '/' && path[1] == '\0';
    spend(TIME_LIST, since);
    return opened;
}

static bool list_internal_root(RescanFiles *files, ScanEntry *entry)
{
    if (!files->at_root) {
        return false;
    }
    files->at_root = false;
    entry->directory = true;
    entry->modified = 0;
    entry->place = (ScanPlace){.flags = 0};
    entry->name[0] = DRIVE_PATH_INTERNAL;
    entry->name[1] = '\0';
    return true;
}

#ifndef __arm__
static bool rescan_overlay_next_entry(HalDir *dir, ScanEntry *entry)
{
    HalDirEntry listed_entry;
    if (!hal_dir_next(dir, &listed_entry)) {
        return false;
    }
    entry->directory = listed_entry.directory;
    entry->modified = listed_entry.modified;
    entry->size = listed_entry.size;
    entry->cluster = 0;
    if (entry->directory) {
        HalDirPlace at = hal_dir_place(dir);
        entry->place = (ScanPlace){.start = at.start, .size = at.size, .flags = at.flags};
    }
    size_t index = 0;
    while (index + 1 < sizeof entry->name && listed_entry.name[index] != '\0') {
        entry->name[index] = listed_entry.name[index];
        index++;
    }
    entry->name[index] = '\0';
    return true;
}
#endif

static bool next_entry(void *context, ScanEntry *entry)
{
    RescanFiles *files = context;
    files->failed_mark = 0;
    hal_system_keep_alive();
    uint32_t since = hal_clock_microseconds();
    bool listed = rescan_overlay_next_entry(&files->dir, entry);
    spend(TIME_LIST, since);
    if (listed || files->dir.failed) {
        return listed;
    }
    return list_internal_root(files, entry);
}

static bool dir_failed(void *context)
{
    return ((const RescanFiles *)context)->dir.failed;
}
static void close_dir(void *context)
{
    hal_dir_close(&((RescanFiles *)context)->dir);
}
static void save_guard(void)
{
    (void)hal_file_write_open(guard_file, SCAN_GUARD_OFFSET, &guard, SCAN_GUARD_BYTES);
}

static void read_guard(void)
{
    guard = (ScanGuard){.magic = 0};
    if (hal_file_open(&guard_file, MUSIC_CHECK_PATH)) {
        (void)hal_file_read(guard_file, SCAN_GUARD_OFFSET, &guard, SCAN_GUARD_BYTES);
    }
}

static void start_guard(uint32_t stops, bool full)
{
    read_guard();
    recovering = guard.magic == SCAN_GUARD_MAGIC && guard.running != 0;
    session_skips.count = 0;
    if (full && !recovering) {
        scan_guard_forget_skips(&guard);
    }
    scan_guard_begin(&guard, stops);
    save_guard();
}

static void end_guard(bool retry)
{
    guard.running = retry ? 1 : 0;
    save_guard();
    hal_file_close(&guard_file);
}

static bool guard_allows(uint32_t mark)
{
    ScanGuardStep step = scan_guard_open(&guard, mark);
    if (step == SCAN_GUARD_SAVE) {
        save_guard();
    } else if (step == SCAN_GUARD_SKIP) {
        debug_loop_event(DEBUG_EVENT_STORAGE, guard.seen);
    }
    return step != SCAN_GUARD_SKIP;
}

static bool read_handle(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const HalFile *file = context;
    hal_system_keep_alive();
    uint32_t since = hal_clock_microseconds();
    bool read = hal_file_read(*file, offset, buffer, length);
    spend(TIME_READ, since);
    return read;
}

static bool read_file_handle(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    RescanFiles *files = context;
    bool read = read_handle(&files->file, offset, buffer, length);
    files->file_read_failed |= !read;
    return read;
}

static bool file_skipped(void *context)
{
    return ((const RescanFiles *)context)->file_skipped;
}
static bool file_pre_skipped(void *context)
{
    return ((const RescanFiles *)context)->file_pre_skipped;
}

static bool open_file(void *context, const char *path, ByteSource *source, uint32_t *size)
{
    RescanFiles *files = context;
    files->file.handle = -1;
    files->file_read_failed = false;
    files->file_skipped = false;
    files->file_pre_skipped = false;
    files->file_mark = 0;
    files->failed_mark = 0;
    uint32_t open_mark = scan_guard_promote(scan_guard_mark(path, 0, pass == 1));
    files->open_mark = open_mark;
    if (scan_guard_is_skipped(&guard, open_mark) ||
        scan_guard_session_has(&session_skips, open_mark)) {
        files->file_skipped = true;
        files->file_pre_skipped = true;
        return false;
    }
    uint32_t since = hal_clock_microseconds();
    bool opened = hal_file_open(&files->file, path);
    spend(TIME_OPEN, since);
    if (!opened) {
        files->failed_mark = open_mark;
        if (recovering && scan_guard_recovery_skip(&guard) &&
            scan_guard_session_add(&session_skips, open_mark)) {
            files->file_skipped = true;
        }
        return false;
    }
    uint32_t mark = scan_guard_mark(path, files->file.size, pass == 1);
    if (!guard_allows(mark) || scan_guard_session_has(&session_skips, mark)) {
        files->file_skipped = true;
        files->file_pre_skipped = true;
        hal_file_close(&files->file);
        return false;
    }
    files->file_mark = mark;
    *source = (ByteSource){.read = read_file_handle, .context = files};
    *size = files->file.size;
    return true;
}

static bool on_card(void *context, const char *card_path)
{
    (void)context;
    HalFile file;
    bool found = hal_file_open(&file, card_path);
    hal_file_close(&file);
    return found;
}

static void close_file(void *context)
{
    RescanFiles *files = context;
    hal_file_close(&files->file);
    if (files->file_read_failed) {
        uint32_t mark = scan_guard_promote(files->file_mark);
        files->failed_mark = mark;
        if (recovering && scan_guard_recovery_skip(&guard) &&
            scan_guard_session_add_pair(&session_skips, mark, files->open_mark)) {
            files->file_skipped = true;
        }
    }
    scan_guard_close(&guard);
}

static const ScanFileSystem RESCAN_FS = {
    open_dir,      next_entry, close_dir,    open_file,        close_file,
    &rescan_files, dir_failed, file_skipped, file_pre_skipped,
};

static bool write_handle(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    const HalFile *file = context;
    hal_system_keep_alive();
    uint32_t since = hal_clock_microseconds();
    bool written = hal_file_write_open(*file, offset, bytes, length);
    spend(TIME_WRITE, since);
    return written;
}

static BuilderResult ensure_library(void *context, uint32_t size)
{
    HalFile *library = context;
    if (rescan_files.hidden.failed || !hal_file_open(library, LIBRARY_STORE_PATH)) {
        return BUILDER_WRITE_FAILED;
    }
    if (library->size >= size) {
        return BUILDER_OK;
    }
    hal_file_close(library);
    hal_system_keep_alive();
    uint32_t since = hal_clock_microseconds();
    HalReserveResult grown = hal_file_grow(LIBRARY_STORE_PATH, size);
    spend(TIME_WRITE, since);
    return grown == HAL_RESERVE_NO_SPACE ? BUILDER_NO_ROOM
           : grown != HAL_RESERVE_FAILED && hal_file_open(library, LIBRARY_STORE_PATH) &&
                   library->size >= size
               ? BUILDER_OK
               : BUILDER_WRITE_FAILED;
}

static void report(void *context, uint32_t files, uint32_t tracks)
{
    hal_system_keep_alive();
    ((RescanFiles *)context)->progress.tracks(files, tracks);
}

static void report_phase(void *context, uint32_t phase, uint32_t percent)
{
    RescanFiles *files = context;
    files->failed_mark = 0;
    hal_system_keep_alive();
    if (percent == 0) {
        save_guard();
    }
    files->progress.phase(phase, percent);
}

static void report_font_progress(void *context, uint32_t done, uint32_t total)
{
    RescanFiles *rescan = context;
    hal_system_keep_alive();
    if (rescan->progress.phase != NULL && total != 0) {
        uint32_t percent = done * 99u / total;
        rescan->progress.phase(3u, done > 0 && percent == 0 ? 1u : percent);
    }
}

static bool cable_at_start;

static bool covers_interrupted(void *context)
{
    (void)context;
    return hal_input_waiting() || hal_power_cable() != cable_at_start;
}
static void report_cover(void *context, uint32_t done, uint32_t total)
{
    hal_system_keep_alive();
    const RescanFiles *files = context;
    if (files->cover_progress != NULL) {
        files->cover_progress(done, total);
    }
}

static bool ensure_covers_room(HalFile *covers, uint32_t entries)
{
    uint64_t slot = (uint64_t)COVERS_ENTRY_SIZE + 4u + COVER_BUILD_RECORD_BYTES;
    uint64_t needed = COVERS_HEADER_SIZE + (uint64_t)entries * slot;
    if (needed <= covers->size) {
        return true;
    }
    if (needed > 512ull * 1024ull * 1024ull) {
        return false;
    }
    hal_file_close(covers);
    (void)hal_file_grow(COVER_CACHE_PATH, (uint32_t)needed);
    return hal_file_open(covers, COVER_CACHE_PATH) && covers->size >= needed;
}

static ScanResult build_into(const ScanJob *scan, RescanFiles *files, CoverStats *stats)
{
    if (!hal_file_open(&files->library, LIBRARY_STORE_PATH)) {
        return SCAN_WRITE_FAILED;
    }
    uint8_t header[32];
    if (hal_file_read(files->library, 0, header, sizeof header) && header[0] == 'D' &&
        header[1] == 'S' && header[2] == 'D' && header[3] == 'B') {
        (void)ensure_covers_room(&files->covers, bytes_le32(header + 24));
    }
    uint32_t shortage = 0;
    CoverJob job = {
        .files = scan->files,
        .library = {read_handle, &files->library},
        .library_size = files->library.size,
        .sink = {write_handle, &files->covers},
        .previous = {read_handle, &files->covers},
        .capacity = files->covers.size,
        .memory = scan->memory,
        .size = scan->size,
        .progress = {report_cover, files},
        .stop = {covers_interrupted, NULL},
        .first_album = files->first_album,
        .shortage = &shortage,
    };
    ScanResult result = cover_build(&job, stats);
    if (result == SCAN_OK && shortage && !covers_interrupted(NULL) &&
        ensure_covers_room(&files->covers, stats->covers + shortage)) {
        job.capacity = files->covers.size;
        job.first_album = 0;
        result = cover_build(&job, stats);
    }
    hal_file_close(&files->library);
    return result;
}

static ScanResult build_covers(const ScanJob *scan, CoverStats *stats)
{
    RescanFiles *files = scan->files.context;
    *stats = (CoverStats){.albums = 0, .covers = 0, .reused = 0, .missing = 0};
    if (!hal_file_open(&files->covers, COVER_CACHE_PATH)) {
        return SCAN_NO_ROOM;
    }
    ScanResult result = files->covers.size > 0 ? build_into(scan, files, stats) : SCAN_NO_ROOM;
    hal_file_close(&files->covers);
    return result;
}

static void run_passes(const ScanJob *job, RescanOutcome *outcome)
{
    __builtin_memset(spent, 0, sizeof spent);
    pass = 0;
    uint32_t since = hal_clock_microseconds();
    outcome->result = job->memory != NULL ? library_scan(job, &outcome->stats) : SCAN_NO_SCRATCH;
    spend(TIME_TOTAL, since);
    if (outcome->result == SCAN_OK) {
        guard.covers_pending = SCAN_GUARD_COVERS_PENDING | SCAN_GUARD_REFRESH_FONTS;
    } else if (outcome->result == SCAN_READ_FAILED && guard.mark == 0) {
        guard.mark = rescan_files.failed_mark;
    }
    (void)hal_file_write(RESCAN_TIMES_PATH, spent, sizeof spent);
}

static BuilderScratch open_tag_cache(HalFile *file)
{
    if (!hal_file_open(file, SCAN_TAG_CACHE_PATH) &&
        hal_file_reserve(SCAN_TAG_CACHE_PATH, SCAN_TAG_CACHE_BYTES) == HAL_RESERVE_CREATED) {
        (void)hal_file_open(file, SCAN_TAG_CACHE_PATH);
    }
    return (BuilderScratch){read_handle, write_handle, file, file->size};
}

static void attach_legacy(HalFile *file)
{
#ifdef ECHO_CJK_LEGACY
    static const char PATH[] = CJK_TABLE_PATH;
    if (hal_file_open(file, PATH) || hal_file_open(file, PATH + CJK_TABLE_CARD_PATH_SKIP)) {
        (void)cjk_table_attach((ByteSource){read_handle, file}, file->size);
    }
#else
    *file = (HalFile){.handle = -1, .size = 0};
#endif
}

static void detach_legacy(HalFile *file)
{
#ifdef ECHO_CJK_LEGACY
    cjk_table_detach();
    hal_file_close(file);
#else
    (void)file;
#endif
}

static RescanOutcome rescan_run(uint32_t capacity, HalFile scratch, RescanProgress progress,
                                uint32_t stops)
{
    RescanOutcome outcome = {.result = SCAN_NO_MUSIC_ROOT, .cover_result = SCAN_OK};
    bool full = (stops & SCAN_FULL_REQUEST) != 0;
    stops &= ~SCAN_FULL_REQUEST;
    start_guard(stops, full);
    rescan_files.scratch = scratch;
    rescan_files.library.handle = -1;
    rescan_files.progress = progress;
    rescan_files.combined = hal_file_combined();
    uint32_t size = 0;
    void *memory = hal_system_borrow_scratch(&size);
    uint32_t listing_size = 0;
    void *listing = memory != NULL ? hal_system_borrow_listing(&listing_size) : NULL;
    HalFile cache;
    ScanJob job = {
        .files = RESCAN_FS,
        .memory = memory,
        .size = size,
        .listing = listing,
        .listing_size = listing_size,
        .scratch = {read_handle, write_handle, &rescan_files.scratch, rescan_files.scratch.size},
        .sink = {write_handle, &rescan_files.library},
        .capacity = capacity,
        .ensure_capacity = ensure_library,
        .progress = {report, &rescan_files, report_phase},
        .filter = {hidden_scan_skips, &rescan_files.hidden, on_card},
        .tag_cache = open_tag_cache(&cache),
        .full = full || stops != 0 || guard.next_skip != 0,
    };
    HalFile legacy;
    attach_legacy(&legacy);
    if (hidden_scan_load(&rescan_files.hidden)) {
        run_passes(&job, &outcome);
    } else {
        outcome.result = SCAN_WRITE_FAILED;
    }
    detach_legacy(&legacy);
    hal_file_close(&rescan_files.library);
    hal_file_close(&cache);
    if (outcome.result == SCAN_OK) {
        hidden_scan_forget_runtime();
        MissingFontsOptions options = {
            .progress = report_font_progress,
            .progress_context = &rescan_files,
            .include_embedded = false,
        };
        outcome.missing_names = missing_fonts_record_with(memory, size, app_theme()->fonts.body,
                                                          &job.files, &options, NULL);
    }
    end_guard(outcome.result == SCAN_WRITE_FAILED || outcome.result == SCAN_READ_FAILED);
    hal_file_close(&rescan_files.scratch);
    return outcome;
}

static void note_firmware(void)
{
    uint8_t stored[MUSIC_CHECK_RECORD_BYTES];
    uint8_t current[MUSIC_CHECK_VERSION_BYTES];
    if (!music_check_read_at(0, stored, sizeof stored) ||
        bytes_le32(stored) != MUSIC_CHECK_RECORD_MAGIC) {
        return;
    }
    music_check_put_version(current);
    if (__builtin_memcmp(stored + MUSIC_CHECK_PRINT_BYTES, current, sizeof current) != 0) {
        (void)hal_file_write_at(MUSIC_CHECK_PATH, MUSIC_CHECK_PRINT_BYTES, current, sizeof current);
    }
}

static RescanOutcome covers_run(uint32_t stops, uint32_t first_album,
                                void (*progress)(uint32_t done, uint32_t total))
{
    RescanOutcome outcome = {.result = SCAN_OK, .cover_result = SCAN_NO_SCRATCH};
    read_guard();
    recovering = false;
    session_skips.count = 0;
    bool known = guard.magic == SCAN_GUARD_MAGIC && guard.attempts > 0;
    scan_guard_begin(&guard, known ? guard.attempts - 1u : stops);
    save_guard();
    rescan_files.first_album = first_album;
    rescan_files.cover_progress = progress;
    rescan_files.combined = false;
    cable_at_start = hal_power_cable();
    uint32_t size = 0;
    ScanJob job = {.files = RESCAN_FS, .memory = hal_system_borrow_scratch(&size)};
    job.size = size;
    pass = 1;
    bool need_covers = (guard.covers_pending & SCAN_GUARD_COVERS_PENDING) != 0 ||
                       guard.covers_pending == 0 || progress != NULL;
    bool refresh_fonts = (guard.covers_pending & SCAN_GUARD_REFRESH_FONTS) != 0;
    if (job.memory != NULL) {
        if (!scan_guard_covers_allowed(&guard)) {
            outcome.cover_result = SCAN_NO_ROOM;
            need_covers = false;
            refresh_fonts = false;
        } else {
            outcome.cover_result = need_covers ? build_covers(&job, &outcome.covers) : SCAN_OK;
            if (outcome.cover_result != SCAN_STOPPED) {
                need_covers = false;
                if (refresh_fonts) {
                    bool fonts_stopped = false;
                    MissingFontsOptions options = {.stop = covers_interrupted,
                                                   .include_embedded = true};
                    outcome.missing_names =
                        missing_fonts_record_with(job.memory, job.size, app_theme()->fonts.body,
                                                  &job.files, &options, &fonts_stopped);
                    refresh_fonts = fonts_stopped;
                    if (fonts_stopped) {
                        outcome.cover_result = SCAN_STOPPED;
                    }
                }
            }
        }
    }
    guard.covers_pending = outcome.cover_result == SCAN_STOPPED
                               ? (uint8_t)((need_covers ? SCAN_GUARD_COVERS_PENDING : 0u) |
                                           (refresh_fonts ? SCAN_GUARD_REFRESH_FONTS : 0u))
                               : 0;
    end_guard(false);
    note_firmware();
    return outcome;
}

const RescanModuleEntry RESCAN_MODULE_ENTRY = {
    .magic = RESCAN_MODULE_MAGIC,
    .run = rescan_run,
    .covers = covers_run,
    .format = library_rescan_text,
};
