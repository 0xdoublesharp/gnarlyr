#include <stdio.h>
#include <string.h>

#include "app/extension.h"
#include "app_state.h"
#include "card_files.h"
#include "check.h"
#include "cover_cache.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "library_rescan.h"
#include "library_store.h"
#include "missing_fonts.h"
#include "music_check.h"
#include "scan_guard.h"

static void ignore_tracks(uint32_t files, uint32_t tracks)
{
    (void)files;
    (void)tracks;
}

static void ignore_phase(uint32_t phase, uint32_t percent)
{
    (void)phase;
    (void)percent;
}

static RescanProgress empty_progress(void)
{
    return (RescanProgress){.tracks = ignore_tracks, .phase = ignore_phase};
}

static RescanOutcome rescan(uint32_t stops)
{
    static char text[64];
    return library_rescan_run(empty_progress(), stops, text, sizeof text);
}

static void check_message(RescanOutcome outcome, const char *expected)
{
    char text[64];
    CHECK(strcmp(expected, library_rescan_format(&outcome, false, text, sizeof text)) == 0);
    CHECK(outcome.message == NULL || strcmp(expected, outcome.message) == 0);
}

static void missing_library_file_is_reserved_on_demand_and_scan_succeeds(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_OK, outcome.result);
    CHECK_EQUAL(LIBRARY_FILE_BYTES, fake_hal_reserved_size(LIBRARY_STORE_PATH));
    CHECK_EQUAL(0u, fake_hal_reserved_size(LIBRARY_SCRATCH_PATH));
    CHECK_EQUAL(1, fake_hal_rescan_loads());
}

static void missing_scratch_file_is_reserved_on_demand_and_scan_succeeds(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_OK, outcome.result);
    CHECK_EQUAL(0u, fake_hal_reserved_size(LIBRARY_STORE_PATH));
    CHECK_EQUAL(SCRATCH_FILE_BYTES, fake_hal_reserved_size(LIBRARY_SCRATCH_PATH));
    CHECK_EQUAL(1, fake_hal_rescan_loads());
}

static void missing_library_and_scratch_files_are_both_reserved_on_demand(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_OK, outcome.result);
    CHECK_EQUAL(LIBRARY_FILE_BYTES, fake_hal_reserved_size(LIBRARY_STORE_PATH));
    CHECK_EQUAL(SCRATCH_FILE_BYTES, fake_hal_reserved_size(LIBRARY_SCRATCH_PATH));
    CHECK_EQUAL(1, fake_hal_rescan_loads());
}

static void small_internal_drive_keeps_room_for_the_stock_restore(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_internal_volume(true);
    fake_hal_set_small_internal(true);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    CHECK_EQUAL(SCAN_OK, rescan(0).result);
    CHECK_EQUAL(10 * 1024 * 1024, fake_hal_reserved_size(LIBRARY_SCRATCH_PATH));
    CHECK_EQUAL(0, fake_hal_reserved_size(SCAN_TAG_CACHE_PATH));
    CardFilesReport report = {0};
    for (size_t i = 0; i < card_files_count(); i++) {
        if (card_files_path(i) == COVER_CACHE_PATH) {
            card_files_reserve(&report, i);
        }
    }
    CHECK_EQUAL(4 * 1024 * 1024, fake_hal_reserved_size(COVER_CACHE_PATH));
}

static void no_space_distinguishes_the_library_from_the_scratch_file(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_NO_ROOM, outcome.result);
    check_message(outcome, "No room for library");
    CHECK_EQUAL(0, fake_hal_rescan_loads());

    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    outcome = rescan(0);
    CHECK_EQUAL(SCAN_SCRATCH_NO_ROOM, outcome.result);
    check_message(outcome, "No room for scan files");
    CHECK_EQUAL(0, fake_hal_rescan_loads());
}

static void write_failure_when_reserving_library_or_scratch_reports_write_failed(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_WRITE_FAILED, outcome.result);
    check_message(outcome, "Couldn't write library");
    CHECK_EQUAL(0, fake_hal_rescan_loads());

    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    outcome = rescan(0);
    CHECK_EQUAL(SCAN_WRITE_FAILED, outcome.result);
    check_message(outcome, "Couldn't write library");
    CHECK_EQUAL(0, fake_hal_rescan_loads());
}

static void unreadable_file_after_reserve_reports_write_failed(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_EXISTS);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_WRITE_FAILED, outcome.result);
    check_message(outcome, "Couldn't write library");

    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_set_reserve_result(HAL_RESERVE_EXISTS);
    outcome = rescan(0);
    CHECK_EQUAL(SCAN_WRITE_FAILED, outcome.result);
    check_message(outcome, "Couldn't write library");
}

static void a_scan_that_could_not_write_the_library_runs_again_at_the_next_start(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, 4096);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_fail_file_writes(LIBRARY_STORE_PATH);
    CHECK_EQUAL(SCAN_WRITE_FAILED, rescan(0).result);
    CHECK_EQUAL(1u, music_check_interrupted_scans());
    fake_hal_fail_file_writes(NULL);
    CHECK_EQUAL(SCAN_OK, rescan(1).result);
    CHECK_EQUAL(0u, music_check_interrupted_scans());
}

static void unreadable_hidden_records_do_not_replace_the_library(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(HIDDEN_TRACKS_PATH, NULL, HIDDEN_TRACKS_FILE_BYTES);
    HiddenTracksHead head = {.magic = HIDDEN_TRACKS_MAGIC, .records = 1};
    CHECK(hal_file_write_at(HIDDEN_TRACKS_PATH, 0, &head, sizeof head));
    CHECK_EQUAL(SCAN_WRITE_FAILED, rescan(0).result);
    CHECK_EQUAL(0, fake_hal_library_writes());
}

static void read_failure_reports_card_read_message_rather_than_write_failed(void)
{
    RescanOutcome outcome = {.result = SCAN_READ_FAILED};
    check_message(outcome, "Couldn't read music");
}

static void missing_extension2_refuses_rescan_without_writing_library(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_break_module(EXTENSION2_MODULE_NUMBER, true);
    RescanOutcome outcome = rescan(0);
    CHECK_EQUAL(SCAN_NO_CODE, outcome.result);
    CHECK_EQUAL(0, fake_hal_rescan_loads());
    CHECK_EQUAL(0, fake_hal_library_writes());
}

static void write_guard_record(const ScanGuard *guard)
{
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, guard, SCAN_GUARD_BYTES));
}

static ScanGuard read_guard_record(void)
{
    ScanGuard guard = {0};
    CHECK(music_check_read_at(SCAN_GUARD_OFFSET, (uint8_t *)&guard, SCAN_GUARD_BYTES));
    return guard;
}

static void interrupted_font_refresh_during_covers_keeps_flag_and_resumes(void)
{
    fake_hal_reset();
    app.theme = ECHO_THEME;
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(COVER_CACHE_PATH, NULL, 65536);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    CHECK_EQUAL(SCAN_OK, rescan(0).result);
    CHECK_EQUAL(SCAN_GUARD_COVERS_PENDING | SCAN_GUARD_REFRESH_FONTS,
                read_guard_record().covers_pending);
    fake_hal_queue_transition(KEY_PLAY, true, 10);
    char text[64];
    RescanOutcome stopped = library_rescan_covers(0, NULL, text, sizeof text);
    CHECK_EQUAL(SCAN_STOPPED, stopped.cover_result);
    CHECK_EQUAL(SCAN_GUARD_COVERS_PENDING | SCAN_GUARD_REFRESH_FONTS,
                read_guard_record().covers_pending);
    HalKeyTransition ignored;
    CHECK(hal_input_next_transition(&ignored));
    RescanOutcome resumed = library_rescan_covers(0, NULL, text, sizeof text);
    CHECK_EQUAL(SCAN_OK, resumed.cover_result);
    CHECK_EQUAL(0, read_guard_record().covers_pending);
}

static void font_only_refresh_skips_rewriting_covers_and_survives_interruption(void)
{
    fake_hal_reset();
    app.theme = ECHO_THEME;
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(COVER_CACHE_PATH, NULL, 65536);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    CHECK_EQUAL(SCAN_OK, rescan(0).result);
    ScanGuard fonts_only = {.magic = SCAN_GUARD_MAGIC, .covers_pending = SCAN_GUARD_REFRESH_FONTS};
    write_guard_record(&fonts_only);
    int writes = fake_hal_covers_writes();
    fake_hal_queue_transition(KEY_PLAY, true, 10);
    char text[64];
    RescanOutcome stopped = library_rescan_covers(0, NULL, text, sizeof text);
    CHECK_EQUAL(SCAN_STOPPED, stopped.cover_result);
    CHECK_EQUAL(SCAN_GUARD_REFRESH_FONTS, read_guard_record().covers_pending);
    CHECK_EQUAL(writes, fake_hal_covers_writes());
    HalKeyTransition ignored;
    CHECK(hal_input_next_transition(&ignored));
    RescanOutcome resumed = library_rescan_covers(0, NULL, text, sizeof text);
    CHECK_EQUAL(SCAN_OK, resumed.cover_result);
    CHECK_EQUAL(0, read_guard_record().covers_pending);
    CHECK_EQUAL(writes, fake_hal_covers_writes());
}

static void exhausted_cover_retries_skip_font_refresh(void)
{
    fake_hal_reset();
    app.theme = ECHO_THEME;
    fake_hal_set_empty_card(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(COVER_CACHE_PATH, NULL, 65536);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    CHECK_EQUAL(SCAN_OK, rescan(0).result);
    ScanGuard exhausted = {.magic = SCAN_GUARD_MAGIC,
                           .attempts = SCAN_GUARD_RETRIES + 1,
                           .covers_pending = 1 | SCAN_GUARD_REFRESH_FONTS};
    write_guard_record(&exhausted);
    fake_hal_queue_transition(KEY_PLAY, true, 10);
    char text[64];
    RescanOutcome outcome = library_rescan_covers(0, NULL, text, sizeof text);
    CHECK_EQUAL(SCAN_NO_ROOM, outcome.cover_result);
    CHECK_EQUAL(0, read_guard_record().covers_pending);
}

static void unreadable_cue_and_playlist_are_skipped_on_retry_so_scan_completes(void)
{
    static const char BAD_CUE[] =
        "FILE \"Song.mp3\" MP3\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"One\"\r\n    INDEX 01 00:00:00\r\n";
    static const char BAD_LIST[] = "Song.mp3\n";
    const char *paths[] = {"/bad.cue", "/bad.m3u"};
    const char *bodies[] = {BAD_CUE, BAD_LIST};
    for (int mode = 0; mode < 2; mode++) {
        uint32_t flag = mode == 1 ? SCAN_FULL_REQUEST : 0;
        for (int index = 0; index < 2; index++) {
            fake_hal_reset();
            fake_hal_set_list_root(true);
            fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
            fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
            fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
            fake_hal_add_file(paths[index], (const uint8_t *)bodies[index],
                              (uint32_t)strlen(bodies[index]));
            fake_hal_fail_file_reads(paths[index]);
            /* First attempt aborts cleanly rather than publishing an incomplete scan. */
            CHECK_EQUAL(SCAN_READ_FAILED, rescan(flag).result);
            ScanGuard after_first = read_guard_record();
            CHECK_EQUAL(1, after_first.running);
            CHECK(after_first.mark != 0);
            /* Next attempt (automatic or manual) records the bad file in skips[] and finishes. */
            CHECK_EQUAL(SCAN_OK, rescan(flag | 1u).result);
            ScanGuard after_second = read_guard_record();
            CHECK_EQUAL(0, after_second.running);
            CHECK(after_second.skips[0] != 0);
        }
    }

    /* Persistent open failure on a claimed audio file records an open mark and skips on retry. */
    fake_hal_reset();
    fake_hal_set_list_root(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    fake_hal_add_file("/album.cue", (const uint8_t *)BAD_CUE, (uint32_t)strlen(BAD_CUE));
    fake_hal_add_file("/Song.mp3", (const uint8_t *)"x", 1);
    fake_hal_fail_file_opens("/Song.mp3");
    CHECK_EQUAL(SCAN_READ_FAILED, rescan(0).result);
    CHECK(read_guard_record().mark != 0);
    CHECK_EQUAL(SCAN_OK, rescan(1).result);
    CHECK_EQUAL(0, read_guard_record().running);

    /* Six unreadable CUE-claimed audio files recover within automatic retries without looping. */
    fake_hal_reset();
    fake_hal_set_list_root(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    for (int index = 0; index < 6; index++) {
        char cue_path[24];
        char audio_path[32];
        char cue_body[128];
        snprintf(cue_path, sizeof cue_path, "/bad%d.cue", index);
        snprintf(audio_path, sizeof audio_path, "/unreadable%d.mp3", index);
        int len = snprintf(cue_body, sizeof cue_body,
                           "FILE \"unreadable%d.mp3\" MP3\r\n"
                           "  TRACK 01 AUDIO\r\n    TITLE \"T\"\r\n    INDEX 01 00:00:00\r\n",
                           index);
        fake_hal_add_file(cue_path, (const uint8_t *)cue_body, (uint32_t)len);
        fake_hal_add_file(audio_path, (const uint8_t *)"x", 1);
    }
    fake_hal_fail_file_opens("/unreadable*");
    ScanResult last = SCAN_READ_FAILED;
    for (uint32_t stops = 0; stops <= SCAN_GUARD_RETRIES && last != SCAN_OK; stops++) {
        last = rescan(stops).result;
    }
    CHECK_EQUAL(SCAN_OK, last);
    CHECK_EQUAL(0, read_guard_record().running);
    /* Manual rescan retries on 6 bad files also recover once skip slots fill. */
    fake_hal_reset();
    fake_hal_set_list_root(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    for (int index = 0; index < 6; index++) {
        char cue_path[24];
        char audio_path[32];
        char cue_body[128];
        snprintf(cue_path, sizeof cue_path, "/bad%d.cue", index);
        snprintf(audio_path, sizeof audio_path, "/unreadable%d.mp3", index);
        int len = snprintf(cue_body, sizeof cue_body,
                           "FILE \"unreadable%d.mp3\" MP3\r\n"
                           "  TRACK 01 AUDIO\r\n    TITLE \"T\"\r\n    INDEX 01 00:00:00\r\n",
                           index);
        fake_hal_add_file(cue_path, (const uint8_t *)cue_body, (uint32_t)len);
        fake_hal_add_file(audio_path, (const uint8_t *)"x", 1);
    }
    fake_hal_fail_file_opens("/unreadable*");
    last = SCAN_READ_FAILED;
    for (int attempt = 0; attempt <= SCAN_GUARD_SKIPS && last != SCAN_OK; attempt++) {
        last = rescan(SCAN_FULL_REQUEST).result;
    }
    CHECK_EQUAL(SCAN_OK, last);
    CHECK_EQUAL(0, read_guard_record().running);
    /* Once recovery finishes, a later normal scan must not stay in recovery skip mode. */
    fake_hal_add_file("/healthy.m3u", (const uint8_t *)"Song.mp3\n", 9);
    fake_hal_fail_file_reads("/healthy.m3u");
    CHECK_EQUAL(SCAN_READ_FAILED, rescan(0).result);
    CHECK_EQUAL(1, read_guard_record().running);

    /* Missing optional pinyin.bin must not leave a stale guard mark during sorting/saving. */
    fake_hal_reset();
    fake_hal_set_list_root(true);
    fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
    fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
    fake_hal_fail_file_writes(LIBRARY_STORE_PATH);
    CHECK_EQUAL(SCAN_WRITE_FAILED, rescan(0).result);
    CHECK_EQUAL(0u, read_guard_record().mark);

    /* Session skip table reports exhaustion cleanly instead of dropping skips silently. */
    ScanSessionSkips session = {.count = 0};
    for (uint32_t index = 1; index <= SCAN_SESSION_SKIPS; index++) {
        CHECK(scan_guard_session_add(&session, (index << 4) | SCAN_PHASE_CUE));
    }
    CHECK(scan_guard_session_add(&session, (1u << 4) | SCAN_PHASE_CUE));
    CHECK_EQUAL(SCAN_SESSION_SKIPS, session.count);
    CHECK(!scan_guard_session_add(&session, ((SCAN_SESSION_SKIPS + 1u) << 4) | SCAN_PHASE_CUE));
}

static void many_unreadable_tracks_and_cues_recover_without_exhausting_session_skips(void)
{
    static const uint8_t WAV[] = {
        'R', 'I', 'F', 'F', 68,  0,   0,   0,   'W',  'A',  'V', 'E', 'f',  'm',  't', ' ',
        16,  0,   0,   0,   1,   0,   2,   0,   0x44, 0xAC, 0,   0,   0x10, 0xB1, 2,   0,
        4,   0,   16,  0,   'd', 'a', 't', 'a', 4,    0,    0,   0,   0,    0,    0,   0,
        'L', 'I', 'S', 'T', 20,  0,   0,   0,   'I',  'N',  'F', 'O', 'I',  'N',  'A', 'M',
        8,   0,   0,   0,   'W', 'a', 'v', ' ', 'T',  'a',  'g', 0,
    };
    static const char BAD_CUE[] =
        "FILE \"missing.mp3\" MP3\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"T\"\r\n    INDEX 01 00:00:00\r\n";
    static const char CLAIMING_CUE[] =
        "FILE \"bad_z_audio.mp3\" MP3\r\n"
        "  TRACK 01 AUDIO\r\n    TITLE \"Z\"\r\n    INDEX 01 00:00:00\r\n";
    static const uint8_t DUMMY[16] = {0};

    for (int mode = 0; mode < 2; mode++) {
        fake_hal_reset();
        app.theme = ECHO_THEME;
        fake_hal_set_list_root(true);
        fake_hal_add_file(LIBRARY_STORE_PATH, NULL, LIBRARY_FILE_BYTES);
        fake_hal_add_file(LIBRARY_SCRATCH_PATH, NULL, SCRATCH_FILE_BYTES);
        fake_hal_add_file(MUSIC_CHECK_PATH, NULL, SCAN_GUARD_OFFSET + SCAN_GUARD_BYTES);
        for (int index = 0; index < 20; index++) {
            char path[32];
            snprintf(path, sizeof path, "/bad_track%02d.mp3", index);
            fake_hal_add_file(path, DUMMY, sizeof DUMMY);
            snprintf(path, sizeof path, "/bad_cue%02d.cue", index);
            fake_hal_add_file(path, (const uint8_t *)BAD_CUE, (uint32_t)strlen(BAD_CUE));
        }
        fake_hal_add_file("/bad_z_audio.mp3", DUMMY, sizeof DUMMY);
        fake_hal_add_file("/z_album.cue", (const uint8_t *)CLAIMING_CUE,
                          (uint32_t)strlen(CLAIMING_CUE));
        fake_hal_add_file("/good0.wav", WAV, sizeof WAV);
        fake_hal_add_file("/good1.wav", WAV, sizeof WAV);
        if (mode == 0) {
            fake_hal_fail_file_opens("/bad*");
        } else {
            fake_hal_fail_file_reads("/bad*");
        }
        RescanOutcome outcome = {.result = SCAN_READ_FAILED};
        for (uint32_t stops = 0; stops <= SCAN_GUARD_RETRIES && outcome.result != SCAN_OK;
             stops++) {
            outcome = rescan(stops);
        }
        CHECK_EQUAL(SCAN_OK, outcome.result);
        CHECK_EQUAL(2u, outcome.stats.tracks);
        CHECK_EQUAL(0, read_guard_record().running);
    }
}

static void a_scan_reports_both_tracks_and_names_missing_fonts(void)
{
    RescanOutcome result = {.result = SCAN_OK, .stats = {.tracks = 4}, .missing_names = 2};
    check_message(result, "Tracks 4 · Names needing fonts 2");
    result.missing_names = 0;
    check_message(result, "Library: 4 tracks");
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_scan_reports_both_tracks_and_names_missing_fonts),
        TEST_CASE(unreadable_cue_and_playlist_are_skipped_on_retry_so_scan_completes),
        TEST_CASE(many_unreadable_tracks_and_cues_recover_without_exhausting_session_skips),
        TEST_CASE(read_failure_reports_card_read_message_rather_than_write_failed),
        TEST_CASE(unreadable_hidden_records_do_not_replace_the_library),
        TEST_CASE(missing_library_file_is_reserved_on_demand_and_scan_succeeds),
        TEST_CASE(missing_scratch_file_is_reserved_on_demand_and_scan_succeeds),
        TEST_CASE(missing_library_and_scratch_files_are_both_reserved_on_demand),
        TEST_CASE(small_internal_drive_keeps_room_for_the_stock_restore),
        TEST_CASE(no_space_distinguishes_the_library_from_the_scratch_file),
        TEST_CASE(write_failure_when_reserving_library_or_scratch_reports_write_failed),
        TEST_CASE(unreadable_file_after_reserve_reports_write_failed),
        TEST_CASE(a_scan_that_could_not_write_the_library_runs_again_at_the_next_start),
        TEST_CASE(missing_extension2_refuses_rescan_without_writing_library),
        TEST_CASE(interrupted_font_refresh_during_covers_keeps_flag_and_resumes),
        TEST_CASE(font_only_refresh_skips_rewriting_covers_and_survives_interruption),
        TEST_CASE(exhausted_cover_retries_skip_font_refresh),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
