#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "favorites_store.h"
#include "fixture_library.h"
#include "listening_fixture.h"
#include "screen_snapshot.h"
#include "screens/listening_export_file.h"
#include "screens/listening_screen.h"
#include "screens/listening_work.h"
#include "test_pack.h"
#include "text_spy.h"
#include "theme_sweep.h"
#include "ui/footer_hints.h"

static FixtureLibrary fixture;
static ListeningDisk disk;
static ListeningStore store;
static ListeningScreen screen;
static Theme theme;
static uint32_t clock_ms;
static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];

static void add_play(uint16_t index, bool known)
{
    ListeningTrack track;
    CHECK_EQUAL(STORE_READY, listening_track_read(&fixture.library, index, &track));
    if (!known) {
        track.key ^= 1;
    }
    ListeningPlay play = {.track = track,
                          .length_ms = 60000,
                          .listened_ms = 60000,
                          .end_ms = 60000,
                          .end = LISTENING_FINISHED,
                          .output = LISTENING_OUTPUT_SINGLE_ENDED,
                          .format = LISTENING_FORMAT_LOSSLESS};
    CHECK_EQUAL(STORE_DONE, listening_log_append(&store.log, &play));
}

static WireMotion motion;
static Toast toast;
static bool scanning;

static void start(bool populated)
{
    fake_hal_reset();
    fixture_library_open(&fixture);
    listening_disk_reset(&disk);
    listening_store_attach(&store, &fixture.library, listening_disk_file(&disk, sizeof disk.bytes));
    if (populated) {
        add_play(0, true);
        add_play(4, true);
    }
    theme = BOARD_THEME;
    clock_ms = 0;
    toast = (Toast){0};
    scanning = false;
    listening_screen_init(
        &screen, (ListeningScreenConfig){&store, &theme, &motion, &toast, &scanning, NULL, NULL});
    screen.screen.enter(&screen, clock_ms);
}

static bool saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool saw_whole(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->rest, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool saw_cut(void)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strstr(text_spy_entry(index)->shown, "\xE2\x80\xA6") != NULL) {
            return true;
        }
    }
    return false;
}

static Canvas draw(void)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    screen.screen.draw(&screen, &canvas);
    return canvas;
}

static ScreenAction key(Key button, KeyGesture gesture)
{
    return screen.screen.handle_key(&screen, (KeyEvent){.key = button, .gesture = gesture},
                                    ++clock_ms);
}

static void choose(int row)
{
    int rows = screen.model.count(&screen);
    for (int step = 0; step < rows && screen.list.selected != row; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    CHECK_EQUAL(row, screen.list.selected);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
}

static void tick(void)
{
    screen.screen.update(&screen, ++clock_ms);
}

static void finish_top(void)
{
    for (int step = 0; step < 1000; step++) {
        tick();
        if (screen.model.count(&screen) > 0 && screen.model.label(&screen, 0)[0] != '\0') {
            return;
        }
    }
    CHECK(false);
}

static bool saw_export_state(void)
{
    return saw(i18n_text(STR_EXPORT_DONE)) || saw(i18n_text(STR_EXPORT_FAILED)) ||
           saw(i18n_text(STR_EXPORT_NONE));
}

static int finish_export(void)
{
    for (int step = 1; step <= 2000; step++) {
        tick();
        draw();
        if (saw_export_state()) {
            return step;
        }
    }
    CHECK(false);
    return 0;
}

static const char *formatted(StringId pattern, uint32_t count, const char *path)
{
    static char shown[256];
    char number[16];
    StringBuilder digits = string_builder_make(number, sizeof number);
    string_builder_append_unsigned(&digits, count);
    const char *arguments[] = {pattern == STR_EXPORT_WRITE_FAILED ? path : number,
                               path == NULL ? LISTENING_EXPORT_PATH : path};
    StringBuilder builder = string_builder_make(shown, sizeof shown);
    i18n_format(&builder, pattern, arguments, 2);
    return shown;
}

static const char *saved_text(uint32_t plays)
{
    return formatted(plays == 1 ? STR_EXPORT_ONE_SAVED : STR_EXPORT_SAVED, plays, NULL);
}

static bool saw_progress_between_the_ends(void)
{
    for (uint32_t percent = 1; percent < 100; percent++) {
        if (saw(formatted(STR_EXPORT_PROGRESS, percent, NULL))) {
            return true;
        }
    }
    return false;
}

static bool valid_utf8(const uint8_t *text, size_t length)
{
    size_t index = 0;
    while (index < length) {
        uint8_t lead = text[index];
        size_t extra = lead < 0x80             ? 0
                       : (lead & 0xe0) == 0xc0 ? 1
                       : (lead & 0xf0) == 0xe0 ? 2
                       : (lead & 0xf8) == 0xf0 ? 3
                                               : 4;
        if (extra == 4 || (lead >= 0x80 && lead < 0xc2) || index + extra >= length + (extra == 0)) {
            return false;
        }
        for (size_t next = 1; next <= extra; next++) {
            if ((text[index + next] & 0xc0) != 0x80) {
                return false;
            }
        }
        index += extra + 1;
    }
    return true;
}

static bool digits_only(const char *field, size_t length, bool may_be_empty)
{
    if (length == 0) {
        return may_be_empty;
    }
    for (size_t index = 0; index < length; index++) {
        if (field[index] < '0' || field[index] > '9') {
            return false;
        }
    }
    return true;
}

static size_t check_record(const char *line, size_t left)
{
    const char *fields[8];
    size_t lengths[8];
    size_t count = 0;
    size_t at = 0;
    fields[0] = line;
    while (at < left && line[at] != '\n' && count < 8) {
        if (line[at] == '\t') {
            lengths[count] = (size_t)(line + at - fields[count]);
            count++;
            fields[count < 8 ? count : 7] = line + at + 1;
        }
        CHECK(line[at] != '\0' && line[at] != '\r');
        at++;
    }
    CHECK(at < left && line[at] == '\n');
    CHECK_EQUAL(7, (int)count);
    lengths[7] = (size_t)(line + at - fields[7]);
    CHECK(line[0] != '#' && lengths[0] > 0 && lengths[2] > 0);
    CHECK(digits_only(fields[3], lengths[3], true));
    CHECK(digits_only(fields[4], lengths[4], false));
    CHECK(lengths[5] == 1 && (fields[5][0] == 'L' || fields[5][0] == 'S'));
    CHECK(digits_only(fields[6], lengths[6], false));
    CHECK(lengths[7] == 0 || lengths[7] == 36);
    return at + 1;
}

static void check_export_at(const char *path, uint32_t plays)
{
    static const char *const HEADERS[] = {"#AUDIOSCROBBLER/1.1\n", "#TZ/UTC\n",
                                          "#CLIENT/" FIRMWARE_NAME " " FIRMWARE_VERSION "\n"};
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes(path, &size);
    const char *text = (const char *)bytes;
    CHECK(text != NULL && size > 0);
    if (text == NULL) {
        return;
    }
    CHECK(valid_utf8(bytes, size));
    size_t at = 0;
    for (size_t index = 0; index < 3; index++) {
        size_t length = strlen(HEADERS[index]);
        CHECK(memcmp(text + at, HEADERS[index], length) == 0);
        at += length;
    }
    uint32_t lines = 0;
    while (at < size) {
        at += check_record(text + at, size - at);
        lines++;
    }
    CHECK_EQUAL(size, (uint32_t)at);
    CHECK_EQUAL(plays, lines);
}

static void check_scrobbler_file(uint32_t plays)
{
    check_export_at(LISTENING_EXPORT_PATH, plays);
}

static bool export_file_exists(void)
{
    uint32_t size = 0;
    return fake_hal_file_bytes(LISTENING_EXPORT_PATH, &size) != NULL || size != 0;
}

static bool temp_export_exists(void)
{
    uint32_t size = 0;
    return fake_hal_file_bytes("/" FIRMWARE_DATA_DIRECTORY "/scrobbler.tmp", &size) != NULL ||
           size != 0;
}

static void fill_history(void)
{
    for (uint32_t play = 0; play < LISTENING_LOG_CAPACITY; play++) {
        add_play(play % 2 == 0 ? 0 : 4, true);
    }
}

static void tick_until_writing(void)
{
    for (int step = 0; step < 200 && !listening_module_work.as.listening.export_commit.staged_open;
         step++) {
        tick();
    }
    CHECK(listening_module_work.as.listening.export_commit.staged_open);
    CHECK_EQUAL(1, fake_hal_open_files());
    CHECK_EQUAL(0, fake_hal_reserve_count());
    tick();
}

static void ranking_and_export_close_a_shared_history_handle_every_tick(void)
{
    start(false);
    fake_hal_add_file(LISTENING_LOG_PATH, disk.bytes, sizeof disk.bytes);
    listening_store_load(&store, &fixture.library);
    for (int play = 0; play < LISTENING_SEARCH_WINDOW; play++) {
        add_play((uint16_t)(play % 3), true);
    }
    for (int row = 3; row <= 4; row++) {
        choose(row);
        int opened = fake_hal_file_open_count();
        int reads = fake_hal_file_read_count();
        tick();
        CHECK_EQUAL(1, fake_hal_file_open_count() - opened);
        CHECK(fake_hal_file_read_count() - reads > 1);
        CHECK_EQUAL(0, fake_hal_open_files());
        key(KEY_BACK, KEY_GESTURE_PRESS);
    }
    add_play(0, true);
}

static void every_top_group_resolves_names_without_starting_playback(void)
{
    for (int group = 0; group < 3; group++) {
        start(true);
        choose(group + 1);
        draw();
        CHECK(saw(i18n_text(STR_LISTENING_WORKING)));
        finish_top();
        CHECK(screen.model.count(&screen) > 0);
        CHECK(screen.model.label(&screen, 0)[0] != '\0');
        CHECK(screen.model.detail(&screen, 0)[0] != '\0');
        CHECK(!screen.model.opens(&screen, 0));
        CHECK_EQUAL(0, fake_hal_audio_play_count());
        CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
        CHECK_EQUAL(group + 1, screen.list.selected);
        CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    }
}

static bool read_slowly(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    fake_hal_set_milliseconds(++clock_ms);
    return memory_source(context).read(context, offset, buffer, length);
}

static void names_from_a_slow_card_never_hold_up_an_update(void)
{
    start(true);
    for (uint16_t track = 1; track < FIXTURE_TRACKS; track++) {
        add_play(track, true);
    }
    choose(3);
    fixture.library.source.read = read_slowly;
    uint32_t longest = 0;
    for (int step = 0; step < 1000 && !listening_module_work.as.listening.named; step++) {
        uint32_t before = clock_ms;
        tick();
        longest = clock_ms - before > longest ? clock_ms - before : longest;
    }
    CHECK_EQUAL(FIXTURE_TRACKS, screen.model.count(&screen));
    CHECK(screen.model.label(&screen, FIXTURE_TRACKS - 1)[0] != '\0');
    CHECK(longest < 30);
}

static void empty_recap_explains_how_to_start_before_offering_clear(void)
{
    start(false);
    draw();
    CHECK(saw_whole(i18n_text(STR_LISTENING_EMPTY)));
    CHECK(saw_whole(i18n_text(STR_LISTENING_HINT)));
    CHECK(!saw(i18n_text(STR_CLEAR_HISTORY)));
    add_play(0, true);
    draw();
    CHECK(saw(i18n_text(STR_LISTENING_PLAYS)));
    CHECK(saw(i18n_text(STR_CLEAR_HISTORY)));
}

static void empty_history_and_unknown_track_identities_are_distinct(void)
{
    start(false);
    choose(1);
    for (int step = 0; step < 8; step++) {
        tick();
    }
    draw();
    CHECK(saw(i18n_text(STR_LISTENING_EMPTY)));
    start(false);
    add_play(0, false);
    choose(1);
    finish_top();
    CHECK_EQUAL(1, screen.model.count(&screen));
    CHECK(strcmp(i18n_text(STR_HISTORY_UNAVAILABLE), screen.model.label(&screen, 0)) == 0);
}

static void a_history_read_error_is_visible_and_a_fresh_job_can_recover(void)
{
    start(true);
    disk.refuse_reads = true;
    choose(1);
    tick();
    draw();
    CHECK(saw(i18n_text(STR_HISTORY_UNAVAILABLE)));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    disk.refuse_reads = false;
    choose(1);
    finish_top();
    CHECK(strcmp(i18n_text(STR_HISTORY_UNAVAILABLE), screen.model.label(&screen, 0)) != 0);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
}

static void an_empty_history_says_there_is_nothing_to_export_and_writes_no_file(void)
{
    start(false);
    choose(4);
    CHECK(finish_export() <= 2);
    CHECK(saw(i18n_text(STR_EXPORT_NONE)));
    CHECK(saw_whole(i18n_text(STR_LISTENING_HINT)));
    CHECK(!saw(i18n_text(STR_BACK_CANCELS)));
    CHECK_EQUAL(0, fake_hal_reserve_count());
    CHECK(!export_file_exists());
}

static void plays_of_songs_gone_from_the_library_are_explained_instead_of_exported(void)
{
    start(false);
    add_play(0, false);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_NONE)));
    CHECK(saw_whole(i18n_text(STR_EXPORT_UNKNOWN)));
    CHECK(!export_file_exists());
}

static void the_exported_file_ends_after_its_last_play_and_follows_the_scrobbler_format(void)
{
    start(true);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK(saw_whole(saved_text(2)));
    CHECK(!saw(i18n_text(STR_BACK_CANCELS)));
    check_scrobbler_file(2);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
    int reserves = fake_hal_reserve_count();
    for (int step = 0; step < 20; step++) {
        tick();
    }
    CHECK_EQUAL(reserves, fake_hal_reserve_count());
    CHECK(!temp_export_exists());
    start(false);
    add_play(0, true);
    choose(4);
    finish_export();
    CHECK(saw_whole(saved_text(1)));
    check_scrobbler_file(1);
}

static void an_owned_export_file_is_replaced_while_foreign_files_stay_untouched(void)
{
    static uint8_t stale[64 * 1024];
    static const uint32_t SIZES[] = {10, sizeof stale, LISTENING_EXPORT_FILE_BYTES};
    memset(stale, 'x', sizeof stale);
    for (size_t index = 0; index < sizeof SIZES / sizeof SIZES[0]; index++) {
        start(true);
        fake_hal_add_file(LISTENING_EXPORT_PATH, SIZES[index] <= sizeof stale ? stale : NULL,
                          SIZES[index]);
        choose(4);
        finish_export();
        CHECK(saw(i18n_text(STR_EXPORT_DONE)));
        CHECK(saw_whole(formatted(STR_EXPORT_SAVED, 2, "/.scrobbler-1-2.log")));
        check_export_at("/.scrobbler-1-2.log", 2);
        uint32_t size = 0;
        const uint8_t *kept = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &size);
        CHECK_EQUAL(SIZES[index], size);
        CHECK(SIZES[index] > sizeof stale || (kept != NULL && kept[0] == 'x'));
    }
    /* An earlier export from a previous firmware version with matching plays is updated. */
    start(false);
    add_play(0, true);
    choose(4);
    finish_export();
    uint32_t first_size = 0;
    const uint8_t *first_bytes = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &first_size);
    const char *first_play = strstr((const char *)first_bytes, "#CLIENT/");
    CHECK(first_play != NULL);
    first_play = strchr(first_play, '\n') + 1;
    char older[512];
    int older_length = snprintf(
        older, sizeof older, "#AUDIOSCROBBLER/1.1\n#TZ/UTC\n#CLIENT/" FIRMWARE_NAME " 1.0.2\n%.*s",
        (int)(first_size - (uint32_t)(first_play - (const char *)first_bytes)), first_play);
    CHECK(older_length > 0);
    CHECK(hal_file_remove(LISTENING_EXPORT_PATH));
    fake_hal_add_file(LISTENING_EXPORT_PATH, (const uint8_t *)older, (uint32_t)older_length);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(4, true);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK(saw_whole(saved_text(2)));
    check_scrobbler_file(2);
    uint32_t side_size = 0;
    CHECK(fake_hal_file_bytes("/.scrobbler-1-2.log", &side_size) == NULL);
    /* A trailing play line whose artist starts with '#' is not mistaken for padding. */
    char hash_artist[512];
    int hash_length =
        snprintf(hash_artist, sizeof hash_artist,
                 "%.*s#1 Dads\tAlbum\tOther\t1\t200\tL\t1700000100\t\n", older_length, older);
    CHECK(hash_length > 0);
    CHECK(hal_file_remove(LISTENING_EXPORT_PATH));
    fake_hal_add_file(LISTENING_EXPORT_PATH, (const uint8_t *)hash_artist, (uint32_t)hash_length);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK(saw_whole(formatted(STR_EXPORT_SAVED, 2, "/.scrobbler-1-2.log")));
    check_export_at("/.scrobbler-1-2.log", 2);
    uint32_t kept_size = 0;
    const uint8_t *kept = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &kept_size);
    CHECK_EQUAL((uint32_t)hash_length, kept_size);
    CHECK(kept != NULL && memcmp(kept, hash_artist, (size_t)hash_length) == 0);
    /* An owned export ending in a 1-byte '#' pad followed by a '#' play is still replaced. */
    char one_byte_pad[512];
    int pad_length = snprintf(one_byte_pad, sizeof one_byte_pad, "%.*s#", older_length, older);
    CHECK(pad_length > 0);
    CHECK(hal_file_remove(LISTENING_EXPORT_PATH));
    CHECK(hal_file_remove("/.scrobbler-1-2.log"));
    fake_hal_add_file(LISTENING_EXPORT_PATH, (const uint8_t *)one_byte_pad, (uint32_t)pad_length);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    int audio_before = fake_hal_audio_service_count();
    int open_before = fake_hal_open_files();
    choose(4);
    finish_export();
    CHECK(fake_hal_audio_service_count() > audio_before);
    CHECK_EQUAL(open_before, fake_hal_open_files());
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK(saw_whole(saved_text(2)));
    check_scrobbler_file(2);
    CHECK(fake_hal_file_bytes("/.scrobbler-1-2.log", &side_size) == NULL);

    /* Cancelling with Back mid-compare closes handles without creating .tmp and preserves export.
     */
    start(false);
    fill_history();
    choose(4);
    finish_export();
    uint32_t saved_size = 0;
    const uint8_t *saved_before = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &saved_size);
    CHECK(saved_before != NULL && saved_size > 4096);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    int handles_before = fake_hal_open_files();
    choose(4);
    /* Advance until comparison opens the candidate handle, then cancel with Back. */
    bool saw_compare_open = false;
    for (int step = 0; step < 500; step++) {
        tick();
        if (fake_hal_open_files() > handles_before) {
            saw_compare_open = true;
            key(KEY_BACK, KEY_GESTURE_PRESS);
            break;
        }
    }
    CHECK(saw_compare_open);
    CHECK_EQUAL(handles_before, fake_hal_open_files());
    CHECK(!temp_export_exists());
    uint32_t saved_after = 0;
    CHECK(fake_hal_file_bytes(LISTENING_EXPORT_PATH, &saved_after) != NULL);
    CHECK_EQUAL(saved_size, saved_after);
}

static void a_failed_stage_open_replace_allocates_and_writes_nothing(void)
{
    start(false);
    add_play(0, true);
    choose(4);
    finish_export();
    uint32_t before_size = 0;
    const uint8_t *before_bytes = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &before_size);
    CHECK(before_bytes != NULL && before_size > 0);
    uint8_t snapshot[512];
    CHECK(before_size <= sizeof snapshot);
    memcpy(snapshot, before_bytes, before_size);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(4, true);
    int reserves_before = fake_hal_reserve_count();
    int writes_before = fake_hal_write_count();
    int discards_before = fake_hal_stage_discards();
    CHECK(writes_before > 0);
    /* Model HAL_STAGE_OPEN_REPLACE failing target validation (e.g. damaged exFAT bitmap bit). */
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
    CHECK(saw_whole(formatted(STR_EXPORT_WRITE_FAILED, 0, LISTENING_EXPORT_PATH)));
    CHECK_EQUAL(reserves_before, fake_hal_reserve_count());
    CHECK_EQUAL(writes_before, fake_hal_write_count());
    CHECK_EQUAL(discards_before, fake_hal_stage_discards());
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK(!temp_export_exists());
    uint32_t after_size = 0;
    const uint8_t *after_bytes = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &after_size);
    CHECK_EQUAL(before_size, after_size);
    CHECK(after_bytes != NULL && memcmp(snapshot, after_bytes, before_size) == 0);
}

static void a_changed_write_pass_fails_prefix_verification_and_keeps_the_earlier_export(void)
{
    static uint8_t snapshot[8192];
    start(false);
    for (int index = 0; index < 80; index++) {
        add_play((uint16_t)(index % FIXTURE_TRACKS), true);
    }
    choose(4);
    finish_export();
    uint32_t before_size = 0;
    const uint8_t *before_bytes = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &before_size);
    CHECK(before_bytes != NULL && before_size > 0 && before_size <= sizeof snapshot);
    memcpy(snapshot, before_bytes, before_size);
    LibraryTrack track0;
    char title[64];
    CHECK(library_read_track(&fixture.library, 0, &track0));
    CHECK(library_read_string(&fixture.library, track0.title, title, sizeof title));
    size_t title_len = strlen(title);
    CHECK(title_len > 0);
    uint8_t *title_slot = NULL;
    for (uint32_t offset = 0; offset + title_len <= fixture.size; offset++) {
        if (memcmp(fixture.bytes + offset, title, title_len) == 0) {
            title_slot = fixture.bytes + offset;
            break;
        }
    }
    CHECK(title_slot != NULL);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(4, true);
    int discards_before = fake_hal_stage_discards();
    choose(4);
    for (int step = 0; step < 500 && !listening_module_work.as.listening.export_commit.staged_open;
         step++) {
        tick();
    }
    CHECK(listening_module_work.as.listening.export_commit.staged_open);
    title_slot[0] = title_slot[0] == 'Z' ? 'Y' : 'Z';
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
    CHECK(!listening_module_work.as.listening.export_commit.staged_open);
    CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
    CHECK_EQUAL(0, fake_hal_open_files());
    uint32_t after_size = 0;
    const uint8_t *after_bytes = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &after_size);
    CHECK_EQUAL(before_size, after_size);
    CHECK(after_bytes != NULL && memcmp(snapshot, after_bytes, before_size) == 0);
}

static void a_damaged_foreign_candidate_fails_export_without_allocating_a_suffix(void)
{
    static const uint8_t foreign[] = "foreign log\n";
    start(true);
    fake_hal_add_file(LISTENING_EXPORT_PATH, foreign, sizeof foreign - 1);
    fake_hal_fail_stage_check(LISTENING_EXPORT_PATH);
    int reserves_before = fake_hal_reserve_count();
    int writes_before = fake_hal_write_count();
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
    CHECK_EQUAL(reserves_before, fake_hal_reserve_count());
    CHECK_EQUAL(writes_before, fake_hal_write_count());
    CHECK_EQUAL(0, fake_hal_open_files());
    uint32_t side_size = 0;
    CHECK(fake_hal_file_bytes("/.scrobbler-1-2.log", &side_size) == NULL);
    uint32_t kept_size = 0;
    const uint8_t *kept = fake_hal_file_bytes(LISTENING_EXPORT_PATH, &kept_size);
    CHECK_EQUAL(sizeof foreign - 1, kept_size);
    CHECK(kept != NULL && memcmp(kept, foreign, kept_size) == 0);
}

static void a_full_history_exports_in_few_updates_and_shows_its_progress(void)
{
    start(false);
    fill_history();
    choose(4);
    draw();
    CHECK(saw(i18n_text(STR_EXPORT_WORKING)));
    CHECK(saw(i18n_text(STR_BACK_CANCELS)));
    tick();
    draw();
    CHECK(saw_progress_between_the_ends());
    CHECK(finish_export() < 160);
    CHECK(saw_whole(saved_text(store.log.root.kept)));
    check_scrobbler_file(store.log.root.kept);
}

static void both_export_passes_resolve_the_same_songs_across_search_windows(void)
{
    start(false);
    for (uint32_t play = 0; play < LISTENING_SEARCH_WINDOW + 18; play++) {
        add_play((uint16_t)(play % FIXTURE_TRACKS), play % 2 == 0);
    }
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK_EQUAL((LISTENING_SEARCH_WINDOW + 18) / 2,
                listening_module_work.as.listening.export_job.unknown);
    check_scrobbler_file((LISTENING_SEARCH_WINDOW + 18) / 2);
}

static void storage_and_write_failures_say_what_went_wrong_without_changing_history(void)
{
    for (int failure = 0; failure < 4; failure++) {
        start(failure != 2);
        if (failure == 0) {
            fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
        } else if (failure == 1) {
            fake_hal_fail_file_writes(LISTENING_EXPORT_PATH);
        } else if (failure == 2) {
            add_play(0, true);
            choose(4);
            finish_export();
            key(KEY_BACK, KEY_GESTURE_PRESS);
            add_play(4, true);
            fake_hal_fail_file_writes(LISTENING_EXPORT_PATH);
        } else {
            disk.refuse_reads = true;
        }
        choose(4);
        finish_export();
        disk.refuse_reads = false;
        CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
        StringId reason = failure == 0 ? STR_STORAGE_FULL : STR_HISTORY_UNAVAILABLE;
        CHECK(failure == 1 || failure == 2
                  ? saw_whole(formatted(STR_EXPORT_WRITE_FAILED, 0, LISTENING_EXPORT_PATH))
                  : saw_whole(i18n_text(reason)));
        CHECK_EQUAL(2, store.log.root.counters.totals.plays);
        CHECK(fake_hal_audio_service_count() > 0);
        CHECK(!temp_export_exists());
        if (failure == 2) {
            check_scrobbler_file(1);
        } else {
            CHECK(!export_file_exists());
        }
    }
}

static void backing_out_before_export_measurement_does_not_create_a_file(void)
{
    start(false);
    fill_history();
    choose(4);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    for (int step = 0; step < 20; step++) {
        tick();
    }
    CHECK_EQUAL(0, fake_hal_reserve_count());
    CHECK_EQUAL(4, screen.list.selected);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, key(KEY_BACK, KEY_GESTURE_LONG_PRESS).type);
}

static void leaving_while_the_file_is_written_removes_the_partial_file(void)
{
    for (int home = 0; home < 2; home++) {
        start(true);
        choose(4);
        finish_export();
        check_scrobbler_file(2);
        key(KEY_BACK, KEY_GESTURE_PRESS);
        fill_history();
        choose(4);
        int reserves_before = fake_hal_reserve_count();
        int discards_before = fake_hal_stage_discards();
        int writes_before = fake_hal_write_count();
        for (int step = 0;
             step < 200 && !listening_module_work.as.listening.export_commit.staged_open; step++) {
            tick();
        }
        CHECK(listening_module_work.as.listening.export_commit.staged_open);
        tick();
        CHECK(fake_hal_write_count() > writes_before);
        CHECK_EQUAL(1, fake_hal_open_files());
        CHECK_EQUAL(reserves_before, fake_hal_reserve_count());
        CHECK(!temp_export_exists());
        ScreenAction action = key(KEY_BACK, home ? KEY_GESTURE_LONG_PRESS : KEY_GESTURE_PRESS);
        CHECK_EQUAL(home ? SCREEN_ACTION_POP_TO_ROOT : SCREEN_ACTION_NONE, action.type);
        CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
        CHECK_EQUAL(0, fake_hal_open_files());
        CHECK(!temp_export_exists());
        check_scrobbler_file(2);
        if (!home) {
            CHECK_EQUAL(4, screen.list.selected);
            CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
        }
    }
}

static void play_on_the_export_screen_neither_restarts_nor_stacks_it(void)
{
    start(true);
    choose(4);
    for (int press = 0; press < 4; press++) {
        CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_PLAY, KEY_GESTURE_PRESS).type);
    }
    finish_export();
    int reserves = fake_hal_reserve_count();
    for (int press = 0; press < 4; press++) {
        CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_PLAY, KEY_GESTURE_PRESS).type);
        tick();
    }
    draw();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK_EQUAL(reserves, fake_hal_reserve_count());
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(4, screen.list.selected);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void choosing_export_again_writes_the_current_history(void)
{
    start(true);
    choose(4);
    finish_export();
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(0, true);
    choose(4);
    finish_export();
    CHECK(saw_whole(saved_text(3)));
    check_scrobbler_file(3);
}

static void an_export_restarted_after_its_buffer_was_reused_still_writes_a_whole_file(void)
{
    start(false);
    fill_history();
    choose(4);
    tick_until_writing();
    ListeningScreen other;
    listening_screen_init(
        &other, (ListeningScreenConfig){&store, &theme, &motion, &toast, &scanning, NULL, NULL});
    other.screen.enter(&other, 0);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    check_scrobbler_file(store.log.root.kept);
}

static void a_job_rebuilds_after_another_screen_reuses_the_cold_work_buffer(void)
{
    start(true);
    choose(1);
    finish_top();
    int count = screen.model.count(&screen);
    ListeningScreen other;
    listening_screen_init(
        &other, (ListeningScreenConfig){&store, &theme, &motion, &toast, &scanning, NULL, NULL});
    other.screen.enter(&other, 0);
    finish_top();
    CHECK_EQUAL(count, screen.model.count(&screen));
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
}

static void totals_and_top_lists_render_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start(true);
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            Canvas canvas = draw();
            CHECK(saw(i18n_text(STR_TOTAL_LISTENING)));
            CHECK(saw(i18n_text(STR_LISTENING_PLAYS)));
            CHECK(saw(i18n_text(STR_LISTENING_SKIPS)));
            char time[32];
            listening_screen_format_time(time, sizeof time,
                                         listening_store_totals(&store).listened_ms);
            CHECK(saw(time));
            CHECK(!saw_cut());
            screen_snapshot_write(&canvas, "listening-totals",
                                  orientation * TEXT_SIZE_COUNT + size);
            choose(1);
            finish_top();
            canvas = draw();
            CHECK(!saw(i18n_text(STR_HISTORY_UNAVAILABLE)));
            screen_snapshot_write(&canvas, "listening-top", orientation * TEXT_SIZE_COUNT + size);
        }
    }
}

static void show_export_state(int state)
{
    start(state != 2);
    if (state == 0) {
        fill_history();
    } else if (state == 3) {
        fake_hal_fail_file_writes(LISTENING_EXPORT_PATH);
    }
    choose(4);
    if (state == 0) {
        tick();
        wire_motion_tick(&motion, motion.started_ms + WIRE_MOTION_DELAY_MS + 400);
    } else {
        finish_export();
    }
}

static void export_states_render_whole_at_every_size_and_orientation(void)
{
    static const char *const NAMES[] = {"working", "done", "none", "failed"};
    static const StringId HEADLINES[] = {STR_EXPORT_WORKING, STR_EXPORT_DONE, STR_EXPORT_NONE,
                                         STR_EXPORT_FAILED};
    for (int state = 0; state < 4; state++) {
        for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
            show_export_state(state);
            default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
            default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
            Canvas canvas = draw();
            CHECK(saw_whole(i18n_text(HEADLINES[state])));
            CHECK(!saw("\xE2\x80\xA6"));
            CHECK(state != 0 || saw(i18n_text(STR_BACK_CANCELS)));
            CHECK_EQUAL(state == 0, wire_motion_shown(&motion, &screen));
            CHECK(state != 0 || motion.area.width >= WIRE_MOTION_MIN_SIDE);
            char name[32];
            StringBuilder builder = string_builder_make(name, sizeof name);
            string_builder_append(&builder, "listening-export-");
            string_builder_append(&builder, NAMES[state]);
            screen_snapshot_write(&canvas, name, variant);
            if (state == 0) {
                default_theme_set_appearance(&theme, APPEARANCE_SUNSET);
                canvas = draw();
                CHECK(saw_whole(i18n_text(HEADLINES[state])));
                screen_snapshot_write(&canvas, name, variant + 2 * TEXT_SIZE_COUNT);
            }
        }
    }
}

static void open_clear(void)
{
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
}

static void confirm_choice(int row)
{
    list_view_select(&screen.confirm.list, row, clock_ms);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
}

static void clearing_without_export_empties_totals_and_rankings(void)
{
    start(true);
    open_clear();
    confirm_choice(2);
    CHECK_EQUAL(0, listening_store_totals(&store).plays);
    CHECK_EQUAL(0, listening_store_totals(&store).listened_ms);
    CHECK_EQUAL(0, store.log.session.plays);
    CHECK_EQUAL(0, store.log.root.kept);
    CHECK(!export_file_exists());
    ListeningLog recovered;
    CHECK_EQUAL(STORE_READY, listening_log_open(&recovered, listening_disk_config(&disk)));
    CHECK_EQUAL(0, recovered.root.kept);
    choose(1);
    for (int step = 0; step < 100; step++) {
        tick();
        draw();
        if (saw(i18n_text(STR_LISTENING_EMPTY))) {
            return;
        }
    }
    CHECK(false);
}

static void export_and_clear(void)
{
    open_clear();
    confirm_choice(1);
    for (int step = 0; step < 2000 && store.log.root.kept != 0; step++) {
        tick();
    }
    CHECK_EQUAL(0, store.log.root.kept);
}

static void export_first_keeps_a_complete_export_then_clears(void)
{
    start(true);
    export_and_clear();
    check_scrobbler_file(2);
}

static void exporting_after_a_clear_keeps_each_history_and_refreshes_only_the_current_one(void)
{
    start(true);
    export_and_clear();
    listening_store_attach(&store, &fixture.library, listening_disk_file(&disk, sizeof disk.bytes));
    add_play(4, true);
    choose(4);
    finish_export();
    CHECK(saw_whole(formatted(STR_EXPORT_ONE_SAVED, 1, "/.scrobbler-3.log")));
    check_scrobbler_file(2);
    check_export_at("/.scrobbler-3.log", 1);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(0, true);
    export_and_clear();
    add_play(4, true);
    export_and_clear();
    check_scrobbler_file(2);
    check_export_at("/.scrobbler-3.log", 2);
    check_export_at("/.scrobbler-5.log", 1);
    CHECK(fake_hal_reserved_size("/.scrobbler-3.log") > 0);
}

static void a_failed_export_after_a_clear_keeps_the_file_and_the_new_history(void)
{
    start(true);
    export_and_clear();
    add_play(0, true);
    fake_hal_fail_file_writes("/.scrobbler-3.log");
    open_clear();
    confirm_choice(1);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
    CHECK(saw_whole(formatted(STR_EXPORT_WRITE_FAILED, 0, "/.scrobbler-3.log")));
    CHECK_EQUAL(1, store.log.root.kept);
    check_scrobbler_file(2);
}

static void an_incomplete_export_cannot_clear_history_or_replace_an_earlier_export(void)
{
    start(true);
    choose(4);
    finish_export();
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(0, false);
    open_clear();
    confirm_choice(1);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_FAILED)));
    CHECK_EQUAL(3, store.log.root.kept);
    check_scrobbler_file(2);
}

static void a_cancelled_export_after_a_clear_discards_only_the_new_partial_file(void)
{
    start(true);
    export_and_clear();
    fill_history();
    open_clear();
    confirm_choice(1);
    int reserves_before = fake_hal_reserve_count();
    int discards_before = fake_hal_stage_discards();
    for (int step = 0; step < 200 && !listening_module_work.as.listening.export_commit.staged_open;
         step++) {
        tick();
    }
    CHECK(listening_module_work.as.listening.export_commit.staged_open);
    CHECK_EQUAL(1, fake_hal_open_files());
    CHECK_EQUAL(reserves_before, fake_hal_reserve_count());
    CHECK(!temp_export_exists());
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
    CHECK_EQUAL(0, fake_hal_open_files());
    check_scrobbler_file(2);
    CHECK(!temp_export_exists());
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes("/.scrobbler-3.log", &size) == NULL && size == 0);
    CHECK_EQUAL(LISTENING_LOG_CAPACITY, store.log.root.kept);
}

static void cancelling_export_while_usb_busy_still_discards_stage_and_temp(void)
{
    start(true);
    fill_history();
    choose(4);
    int discards_before = fake_hal_stage_discards();
    int closes_before = fake_hal_stage_closes();
    /* Advance until export has opened the direct staged handle without creating scrobbler.tmp. */
    for (int step = 0; step < 2000 && !listening_module_work.as.listening.export_commit.staged_open;
         step++) {
        tick();
    }
    CHECK(listening_module_work.as.listening.export_commit.staged_open);
    CHECK(!temp_export_exists());
    CHECK_EQUAL(1, fake_hal_open_files());
    /* Simulate USB listening window (usb_busy true while player still owns volume), then cancel. */
    fake_hal_set_usb_session(true);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    fake_hal_set_usb_session(false);
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK_EQUAL(closes_before, fake_hal_stage_closes());
    CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
    CHECK(!temp_export_exists());
    CHECK(!export_file_exists());
}

static void a_restored_history_keeps_earlier_exports_and_uses_a_new_file(void)
{
    static ListeningDisk backup;
    start(true);
    export_and_clear();
    backup = disk;
    add_play(4, true);
    choose(4);
    finish_export();
    check_export_at("/.scrobbler-3.log", 1);
    key(KEY_BACK, KEY_GESTURE_PRESS);

    /* Restore the backup taken right after clear, then play a different song. */
    disk = backup;
    listening_store_attach(&store, &fixture.library, listening_disk_file(&disk, sizeof disk.bytes));
    add_play(0, true);
    choose(4);
    finish_export();
    CHECK(saw(i18n_text(STR_EXPORT_DONE)));
    CHECK(saw_whole(formatted(STR_EXPORT_ONE_SAVED, 1, "/.scrobbler-3-2.log")));
    check_export_at("/.scrobbler-3.log", 1);
    check_export_at("/.scrobbler-3-2.log", 1);
    uint32_t first_size = 0, second_size = 0;
    const uint8_t *first_bytes = fake_hal_file_bytes("/.scrobbler-3.log", &first_size);
    const uint8_t *second_bytes = fake_hal_file_bytes("/.scrobbler-3-2.log", &second_size);
    CHECK(first_size != second_size || memcmp(first_bytes, second_bytes, first_size) != 0);

    /* Continuing the restored history refreshes /.scrobbler-3-2.log without another suffix. */
    key(KEY_BACK, KEY_GESTURE_PRESS);
    add_play(4, true);
    choose(4);
    finish_export();
    CHECK(saw_whole(formatted(STR_EXPORT_SAVED, 2, "/.scrobbler-3-2.log")));
    check_export_at("/.scrobbler-3.log", 1);
    check_export_at("/.scrobbler-3-2.log", 2);
    uint32_t third_size = 0;
    CHECK(fake_hal_file_bytes("/.scrobbler-3-3.log", &third_size) == NULL);

    /* Restoring an older, shorter backup never truncates a longer /.scrobbler.log. */
    start(false);
    add_play(0, true);
    backup = disk;
    add_play(4, true);
    choose(4);
    finish_export();
    check_scrobbler_file(2);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    disk = backup;
    listening_store_attach(&store, &fixture.library, listening_disk_file(&disk, sizeof disk.bytes));
    choose(4);
    finish_export();
    CHECK(saw_whole(formatted(STR_EXPORT_ONE_SAVED, 1, "/.scrobbler-1-2.log")));
    check_scrobbler_file(2);
    check_export_at("/.scrobbler-1-2.log", 1);
}

static void failed_or_cancelled_export_first_preserves_history(void)
{
    start(true);
    fake_hal_fail_file_writes(LISTENING_EXPORT_PATH);
    open_clear();
    confirm_choice(1);
    finish_export();
    CHECK_EQUAL(2, store.log.root.kept);
    start(true);
    open_clear();
    confirm_choice(1);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    tick();
    CHECK_EQUAL(2, store.log.root.kept);
}

static void an_export_in_progress_cannot_open_clear_options(void)
{
    start(true);
    choose(4);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(2, store.log.root.kept);
    finish_export();
    CHECK_EQUAL(2, store.log.root.kept);
}

static void an_interrupted_clear_recovers_old_or_empty_history(void)
{
    for (uint32_t cut = 0; cut <= STORE_BLOCK_BYTES; cut++) {
        start(true);
        open_clear();
        disk.cut_write = disk.writes + 1;
        disk.cut_bytes = cut;
        confirm_choice(2);
        disk.cut_write = 0;
        ListeningLog recovered;
        CHECK_EQUAL(STORE_READY, listening_log_open(&recovered, listening_disk_config(&disk)));
        CHECK(recovered.root.kept == 0 || recovered.root.kept == 2);
        CHECK_EQUAL(recovered.root.kept, recovered.root.counters.totals.plays);
        ListeningSeen seen;
        CHECK_EQUAL(0, listening_fixture_read_all(&recovered, &seen));
        CHECK_EQUAL(recovered.root.kept, seen.count);
        CHECK_EQUAL(3, recovered.root.next);
    }
}

static void clearing_discards_an_active_play_and_a_pending_retry(void)
{
    start(true);
    store.following = true;
    store.active.listened_ms = 5000;
    store.waiting = true;
    store.pending = store.active;
    store.retry_ms = UINT32_MAX / 2;
    open_clear();
    confirm_choice(2);
    CHECK(!store.following);
    CHECK(!store.waiting);
    CHECK_EQUAL(0, listening_store_totals(&store).listened_ms);
    listening_store_follow(&store, (ListeningObservation){0}, UINT32_MAX / 2);
    CHECK_EQUAL(0, store.log.root.kept);
    add_play(0, true);
    CHECK_EQUAL(1, store.log.root.kept);
    CHECK_EQUAL(1, store.log.root.counters.totals.plays);
}

static void moments_favorites_and_an_existing_export_are_untouched(void)
{
    static const char MOMENTS_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/moments.bin";
    static const uint8_t SAVED[] = {1, 9, 2, 7, 3, 5};
    start(true);
    fake_hal_add_file(MOMENTS_PATH, SAVED, sizeof SAVED);
    fake_hal_add_file(FAVORITES_STORE_PATH, SAVED, sizeof SAVED);
    fake_hal_add_file(LISTENING_EXPORT_PATH, SAVED, sizeof SAVED);
    open_clear();
    confirm_choice(2);
    const char *paths[] = {MOMENTS_PATH, FAVORITES_STORE_PATH, LISTENING_EXPORT_PATH};
    for (size_t index = 0; index < sizeof paths / sizeof paths[0]; index++) {
        uint32_t size = 0;
        const uint8_t *bytes = fake_hal_file_bytes(paths[index], &size);
        CHECK_EQUAL(sizeof SAVED, size);
        CHECK(bytes != NULL && memcmp(bytes, SAVED, sizeof SAVED) == 0);
    }
    CHECK(toast.visible);
    CHECK(strcmp(toast.text, i18n_text(STR_HISTORY_CLEARED)) == 0);
}

static void sharing_storage_blocks_both_clear_choices_until_confirmed_again(void)
{
    for (int choice = 1; choice <= 2; choice++) {
        start(true);
        open_clear();
        int writes = disk.writes;
        fake_hal_set_usb_session(true);
        confirm_choice(choice);
        tick();
        CHECK_EQUAL(writes, disk.writes);
        CHECK_EQUAL(2, store.log.root.kept);
        CHECK(!export_file_exists());
        CHECK(strcmp(toast.text, i18n_text(STR_HISTORY_UNAVAILABLE)) == 0);
        fake_hal_set_usb_session(false);
        tick();
        CHECK_EQUAL(writes, disk.writes);
        confirm_choice(2);
        CHECK_EQUAL(0, store.log.root.kept);
    }
}

static void usb_delays_a_confirmed_export_and_clear_until_storage_returns(void)
{
    start(true);
    open_clear();
    confirm_choice(1);
    fake_hal_set_usb_session(true);
    int writes = disk.writes;
    for (int step = 0; step < 100; step++) {
        tick();
    }
    CHECK_EQUAL(writes, disk.writes);
    CHECK_EQUAL(2, store.log.root.kept);
    CHECK(!export_file_exists());
    fake_hal_set_usb_session(false);
    for (int step = 0; step < 2000 && store.log.root.kept != 0; step++) {
        tick();
    }
    CHECK_EQUAL(0, store.log.root.kept);
    check_scrobbler_file(2);
}

static void a_pending_scan_refuses_clear_and_export_first(void)
{
    for (int choice = 0; choice < 2; choice++) {
        start(true);
        open_clear();
        scanning = true;
        confirm_choice(choice + 1);
        tick();
        CHECK_EQUAL(2, store.log.root.kept);
        CHECK(!export_file_exists());
        CHECK(toast.visible);
        CHECK(strcmp(toast.text, i18n_text(STR_SCANNING)) == 0);
    }
}

static void a_clear_with_unreadable_readback_can_be_retried_safely(void)
{
    start(true);
    disk.blind_from_write = disk.writes + 1;
    open_clear();
    confirm_choice(2);
    CHECK(store.log.needs_reload);
    CHECK(strcmp(toast.text, i18n_text(STR_HISTORY_UNAVAILABLE)) == 0);
    disk.blind_from_write = 0;
    confirm_choice(2);
    CHECK_EQUAL(0, store.log.root.kept);
    CHECK(!store.log.needs_reload);
    add_play(4, true);
    CHECK_EQUAL(1, store.log.root.kept);
}

static void confirmation_renders_whole_at_every_size_and_orientation(void)
{
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        start(true);
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
        open_clear();
        Canvas canvas = draw();
        CHECK(saw_whole(i18n_text(STR_CLEAR_HISTORY_QUESTION)));
        CHECK(saw_whole(i18n_text(STR_HISTORY_CLEARS)));
        CHECK(saw_whole(i18n_text(STR_HISTORY_KEEPS)));
        char shown[1024];
        StringBuilder builder = string_builder_make(shown, sizeof shown);
        for (int index = 0; index < text_spy_count(); index++) {
            string_builder_append(&builder, text_spy_entry(index)->shown);
            string_builder_append_char(&builder, ' ');
        }
        CHECK(strstr(shown, i18n_text(STR_HISTORY_CLEARS_TEXT)) != NULL);
        CHECK(strstr(shown, i18n_text(STR_HISTORY_KEEPS_TEXT)) != NULL);
        screen_snapshot_write(&canvas, "clear-listening-confirm", variant);
        static const StringId CHOICES[] = {STR_CANCEL, STR_EXPORT_AND_CLEAR, STR_CLEAR_NOW};
        for (int choice = 0; choice < 3; choice++) {
            list_view_select(&screen.confirm.list, choice, clock_ms);
            Canvas focused = draw();
            CHECK(saw_whole(i18n_text(CHOICES[choice])));
            CHECK(!saw_cut());
            screen_snapshot_write(&focused, "clear-listening-choice", variant * 3 + choice);
        }
    }
}

/* How far the letters of a text on a card of the totals end before the right edge of the card. */
static int room_right_of(const Canvas *canvas, const char *text)
{
    Color card = theme.colors.header_background;
    int least = theme.metrics.screen_width;
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        for (int row = 1; strcmp(entry->shown, text) == 0 && row < 8; row++) {
            int edge = theme.metrics.screen_width - 1;
            while (edge > 0 && canvas_pixel_at(canvas, edge, entry->baseline - row) != card) {
                edge--;
            }
            int ink = edge;
            while (ink > 0 && canvas_pixel_at(canvas, ink, entry->baseline - row) == card) {
                ink--;
            }
            least = edge - ink < least ? edge - ink : least;
        }
    }
    return least;
}

static void right_to_left_totals_stand_at_the_right_of_their_cards(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    start(true);
    Canvas canvas = draw();
    CHECK(room_right_of(&canvas, "2") > 40);
    CHECK(i18n_attach(pack, size));
    canvas = draw();
    CHECK(room_right_of(&canvas, "2") <= theme.metrics.padding);
    i18n_detach();
}

static void all_clear_actions_are_visible_at_the_default_size(void)
{
    start(true);
    open_clear();
    draw();
    CHECK_EQUAL(CONFIRM_CANCEL, screen.confirm.list.selected);
    CHECK(saw(i18n_text(STR_CANCEL)));
    CHECK(saw(i18n_text(STR_EXPORT_AND_CLEAR)));
    CHECK(saw(i18n_text(STR_CLEAR_NOW)));
    CHECK_EQUAL(BOARD_INPUT_HAS_WHEEL, saw(i18n_text(STR_HINT_CHOOSE)));
}

static void a_scrolling_clear_dialog_shows_how_to_reach_its_actions(void)
{
    start(true);
    theme.metrics.screen_width = 320;
    theme.metrics.screen_height = 140;
    open_clear();
    draw();
    CHECK_EQUAL(CONFIRM_CANCEL, screen.confirm.list.selected);
    CHECK(!saw(i18n_text(STR_CLEAR_NOW)));
    CHECK(saw(footer_hints_key_name(FOOTER_KEY_VOL)));
    CHECK(saw(i18n_text(STR_HINT_CHOOSE)));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    draw();
    CHECK(saw(i18n_text(STR_CLEAR_NOW)));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(2, listening_store_totals(&store).plays);
}

static void holding_play_asks_to_clear_history_with_cancel_focused(void)
{
    start(true);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(strcmp(screen.screen.title, i18n_text(STR_CLEAR_HISTORY_QUESTION)) == 0);
    CHECK_EQUAL(0, screen.confirm.list.selected);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
    CHECK(strcmp(screen.screen.title, i18n_text(STR_LISTENING)) == 0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
    CHECK(strcmp(screen.screen.title, i18n_text(STR_LISTENING)) == 0);
}

static void sweep_themes(const char *screen_name, int variant, bool strict)
{
    text_spy_sample_backgrounds(true);
    for (int index = 0; index < theme_sweep_count(); index++) {
        theme_sweep_apply(&theme, index);
        Canvas canvas = draw();
        char name[96];
        snprintf(name, sizeof name, "%s-%s", screen_name, theme_sweep_name(index));
        screen_snapshot_write(&canvas, name, variant);
        ThemeSweepShot shot = {screen_name, index, variant};
        if (strict || !theme_sweep_synthetic(index)) {
            CHECK(theme_sweep_readable(shot));
        } else {
            theme_sweep_report(shot);
        }
    }
    text_spy_sample_backgrounds(false);
}

static void the_totals_panel_is_readable_in_every_theme(void)
{
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        start(true);
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
        sweep_themes("listening-menu", variant, true);
        choose(1);
        finish_top();
        sweep_themes("listening-top", variant, false);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(holding_play_asks_to_clear_history_with_cancel_focused),
        TEST_CASE(moments_favorites_and_an_existing_export_are_untouched),
        TEST_CASE(sharing_storage_blocks_both_clear_choices_until_confirmed_again),
        TEST_CASE(usb_delays_a_confirmed_export_and_clear_until_storage_returns),
        TEST_CASE(a_pending_scan_refuses_clear_and_export_first),
        TEST_CASE(a_clear_with_unreadable_readback_can_be_retried_safely),
        TEST_CASE(confirmation_renders_whole_at_every_size_and_orientation),
        TEST_CASE(all_clear_actions_are_visible_at_the_default_size),
        TEST_CASE(a_scrolling_clear_dialog_shows_how_to_reach_its_actions),
        TEST_CASE(an_interrupted_clear_recovers_old_or_empty_history),
        TEST_CASE(clearing_discards_an_active_play_and_a_pending_retry),
        TEST_CASE(clearing_without_export_empties_totals_and_rankings),
        TEST_CASE(export_first_keeps_a_complete_export_then_clears),
        TEST_CASE(exporting_after_a_clear_keeps_each_history_and_refreshes_only_the_current_one),
        TEST_CASE(a_failed_export_after_a_clear_keeps_the_file_and_the_new_history),
        TEST_CASE(an_incomplete_export_cannot_clear_history_or_replace_an_earlier_export),
        TEST_CASE(a_cancelled_export_after_a_clear_discards_only_the_new_partial_file),
        TEST_CASE(cancelling_export_while_usb_busy_still_discards_stage_and_temp),
        TEST_CASE(a_restored_history_keeps_earlier_exports_and_uses_a_new_file),
        TEST_CASE(failed_or_cancelled_export_first_preserves_history),
        TEST_CASE(an_export_in_progress_cannot_open_clear_options),
        TEST_CASE(ranking_and_export_close_a_shared_history_handle_every_tick),
        TEST_CASE(every_top_group_resolves_names_without_starting_playback),
        TEST_CASE(names_from_a_slow_card_never_hold_up_an_update),
        TEST_CASE(empty_recap_explains_how_to_start_before_offering_clear),
        TEST_CASE(empty_history_and_unknown_track_identities_are_distinct),
        TEST_CASE(a_history_read_error_is_visible_and_a_fresh_job_can_recover),
        TEST_CASE(an_empty_history_says_there_is_nothing_to_export_and_writes_no_file),
        TEST_CASE(plays_of_songs_gone_from_the_library_are_explained_instead_of_exported),
        TEST_CASE(the_exported_file_ends_after_its_last_play_and_follows_the_scrobbler_format),
        TEST_CASE(an_owned_export_file_is_replaced_while_foreign_files_stay_untouched),
        TEST_CASE(a_failed_stage_open_replace_allocates_and_writes_nothing),
        TEST_CASE(a_changed_write_pass_fails_prefix_verification_and_keeps_the_earlier_export),
        TEST_CASE(a_damaged_foreign_candidate_fails_export_without_allocating_a_suffix),
        TEST_CASE(both_export_passes_resolve_the_same_songs_across_search_windows),
        TEST_CASE(a_full_history_exports_in_few_updates_and_shows_its_progress),
        TEST_CASE(storage_and_write_failures_say_what_went_wrong_without_changing_history),
        TEST_CASE(backing_out_before_export_measurement_does_not_create_a_file),
        TEST_CASE(leaving_while_the_file_is_written_removes_the_partial_file),
        TEST_CASE(play_on_the_export_screen_neither_restarts_nor_stacks_it),
        TEST_CASE(choosing_export_again_writes_the_current_history),
        TEST_CASE(an_export_restarted_after_its_buffer_was_reused_still_writes_a_whole_file),
        TEST_CASE(a_job_rebuilds_after_another_screen_reuses_the_cold_work_buffer),
        TEST_CASE(the_totals_panel_is_readable_in_every_theme),
        TEST_CASE(right_to_left_totals_stand_at_the_right_of_their_cards),
        TEST_CASE(totals_and_top_lists_render_at_every_size_and_orientation),
        TEST_CASE(export_states_render_whole_at_every_size_and_orientation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
