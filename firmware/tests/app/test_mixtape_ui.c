#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "library/playlist_reader.h"
#include "mixtape_ui.h"
#include "mixtape_ui_private.h"

static FixtureLibrary fixture;
static Player player;
static MixtapeUi ui;
static Toast toast;
static Screen now_playing;
static Screen up_next;
static Screen *screen;
static WireMotion motion;

static Theme screen_theme;
static Color pixels[222 * 480];

static void open_ui(void)
{
    screen = mixtape_ui_api()->init(&ui, (MixtapeUiConfig){.player = &player,
                                                           .theme = &screen_theme,
                                                           .toast = &toast,
                                                           .now_playing = &now_playing,
                                                           .up_next = &up_next,
                                                           .motion = &motion});
    screen->enter(screen->context, 100);
}

static void reset(void)
{
    screen_theme = BOARD_THEME;
    fake_hal_reset();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    toast = (Toast){0};
    player_init(&player, fixture_library_open(&fixture));
    open_ui();
}

static ScreenAction key(Key key, KeyGesture gesture)
{
    return screen->handle_key(screen->context, (KeyEvent){.key = key, .gesture = gesture}, 200);
}

static ScreenAction choose(int row)
{
    list_view_select(&ui.list, row, 200);
    return key(KEY_PLAY, KEY_GESTURE_PRESS);
}

static void finish(void)
{
    for (int step = 0; step < 1000 && mixtape_ui_api()->busy(&ui); step++) {
        CHECK(ui.destination == NULL);
        mixtape_ui_api()->step(&ui, 300);
    }
    CHECK(!mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(0, fake_hal_scratch_outstanding());
}

static void save_album(void)
{
    reset();
    CHECK(player_play_list(&player,
                           (BrowseQuery){.kind = BROWSE_ALBUM_TRACKS,
                                         .group = LIBRARY_ARTISTS,
                                         .subject = 0,
                                         .artist = LIBRARY_NONE},
                           0, 7));
    choose(1);
    CHECK(strcmp(screen->title, "Mix name") == 0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(mixtape_ui_api()->busy(&ui));
    finish();
    CHECK(strcmp(toast.text, "Mix saved") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(1, ui.count);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Mix 1") == 0);
    CHECK_EQUAL(2, entry.count);
}

static void saved_mixtapes_load_as_editable_queues_and_resume_after_restart(void)
{
    save_album();
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 3, 8));
    open_ui();
    choose(2);
    ScreenAction action = choose(0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK(ui.destination == NULL);
    finish();
    CHECK(ui.destination == &now_playing);
    CHECK_EQUAL(0, player.track);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(player.queue.stored_order != NULL);
    CHECK_EQUAL(2, player.queue.count);
    player_init(&player, &fixture.library);
    CHECK(player_restore(&player, true));
    CHECK_EQUAL(0, player.track);
    CHECK_EQUAL(2, player.queue.count);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
}

static void a_saved_mix_can_create_a_playlist_without_replacing_the_current_queue(void)
{
    save_album();
    open_ui();
    choose(2);
    CHECK_EQUAL(7, ui.model.count(ui.model.context));
    CHECK(strcmp(ui.model.label(&ui, 4), i18n_text(STR_SAVE_M3U8)) == 0);
    CHECK(strcmp(ui.model.label(&ui, 6), i18n_text(STR_DELETE)) == 0);
    choose(4);
    finish();
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes("/Mix 1.m3u8", &size);
    CHECK(bytes != NULL && size > 8 && memcmp(bytes, "#EXTM3U\n", 8) == 0);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
}

static bool export_identity(void *context, uint16_t index, MixIdentity *identity)
{
    *identity = ((MixIdentity *)context)[index];
    return true;
}

static void open_export_fixture(const char *name, MixIdentity *tracks, uint16_t count)
{
    reset();
    MixtapeChange change = {
        .operation = MIXTAPE_SAVE, .name = name, .source = {export_identity, tracks, count}};
    CHECK(mixtape_store_change(&ui.store, change));
    StoreResult result;
    do {
        result = mixtape_store_step(&ui.store);
    } while (result == STORE_WORKING);
    CHECK_EQUAL(STORE_DONE, result);
    open_ui();
    choose(2);
}

static bool read_playlist(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    return hal_file_read(*(HalFile *)context, offset, bytes, length);
}

static void playlist_export_keeps_unicode_order_repeats_and_cue_starts(void)
{
    const MixIdentity phrase[] = {{.path = "Music/Caf\xc3\xa9.flac", .end_ms = 1200},
                                  {.path = "#Encore.flac", .start_ms = 400},
                                  {.path = "Music/Caf\xc3\xa9.flac", .start_ms = 1200}};
    MixIdentity tracks[18];
    for (int index = 0; index < 18; index++) {
        tracks[index] = phrase[index % 3];
    }
    open_export_fixture("Evening", tracks, 18);
    choose(4);
    finish();
    CHECK(strcmp(toast.text, "Playlist saved") == 0);
    HalFile file;
    CHECK(hal_file_open(&file, "/Evening.m3u8"));
    CHECK(file.size > PLAYLIST_CHUNK);
    PlaylistReader reader;
    CHECK(playlist_reader_open(&reader, (ByteSource){read_playlist, &file}, file.size));
    for (int index = 0; index < 18; index++) {
        char entry[PLAYLIST_ENTRY_CAPACITY];
        CHECK(playlist_reader_next(&reader, entry, sizeof entry));
        CHECK(strncmp(entry, "./", 2) == 0);
        CHECK(strcmp(entry + 2, tracks[index].path) == 0);
        CHECK_EQUAL(tracks[index].start_ms, reader.start_ms);
    }
    char last[PLAYLIST_ENTRY_CAPACITY];
    CHECK(!playlist_reader_next(&reader, last, sizeof last));
    hal_file_close(&file);
}

static void playlist_export_routes_internal_paths_and_refuses_mixed_drives(void)
{
    MixIdentity tracks[] = {{.path = "\"/Music/Echo.flac"}, {.path = "Music/Card.flac"}};
    open_export_fixture("Internal", tracks, 1);
    fake_hal_set_combined(true);
    choose(4);
    finish();
    static const char expected[] = "#EXTM3U\n./Music/Echo.flac\n";
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes("/\"/Internal.m3u8", &size);
    CHECK(bytes != NULL && size == sizeof expected - 1 && memcmp(bytes, expected, size) == 0);
    open_export_fixture("Both", tracks, 2);
    fake_hal_set_combined(true);
    choose(4);
    finish();
    CHECK(strcmp(toast.text, "Mix uses both drives") == 0);
    CHECK(fake_hal_file_bytes("/\"/Both.m3u8", &size) == NULL);
    CHECK(fake_hal_file_bytes("/Both.m3u8", &size) == NULL);
}

static void playlist_export_preserves_existing_files_and_reports_write_failure(void)
{
    MixIdentity track = {.path = "Music/Track.flac"};
    static const uint8_t existing[] = "#EXTM3U\n./Other.flac\n";
    open_export_fixture("Existing", &track, 1);
    fake_hal_add_file("/Existing.m3u8", existing, sizeof existing - 1);
    choose(4);
    finish();
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes("/Existing.m3u8", &size);
    CHECK(bytes != NULL && size == sizeof existing - 1 && memcmp(bytes, existing, size) == 0);
    CHECK(strcmp(toast.text, "Playlist file exists") == 0);
    open_export_fixture("Failed", &track, 1);
    fake_hal_fail_file_writes("/Failed.m3u8");
    choose(4);
    finish();
    CHECK(strcmp(toast.text, "Couldn't save playlist") == 0);
    CHECK(fake_hal_file_bytes("/Failed.m3u8", &size) == NULL);
}

static void edit_opens_up_next_and_keeps_the_new_queue_paused(void)
{
    save_album();
    open_ui();
    choose(2);
    ScreenAction action = choose(5);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK(ui.destination == NULL);
    finish();
    CHECK(ui.destination == &up_next);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK_EQUAL(0, player.track);
    CHECK_EQUAL(2, player.queue.count);
}

static void a_failed_root_commit_preserves_the_old_queue_and_releases_scratch(void)
{
    save_album();
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 3, 8));
    uint16_t previous = player.track;
    fake_hal_audio_set_position(4321);
    fake_hal_set_microseconds_per_read(9000);
    open_ui();
    choose(2);
    choose(0);
    for (int step = 0; step < 100 && fake_hal_scratch_outstanding() == 0; step++) {
        mixtape_ui_api()->step(&ui, 300);
    }
    CHECK_EQUAL(1, fake_hal_scratch_outstanding());
    fake_hal_fail_file_writes(PLAYER_SESSION_PATH);
    finish();
    CHECK(ui.destination == NULL);
    CHECK_EQUAL(previous, player.track);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(4321, player_status(&player).position_ms);
    fake_hal_fail_file_writes(NULL);
    player_init(&player, &fixture.library);
    CHECK(player_restore(&player, true));
    CHECK_EQUAL(previous, player.track);
    CHECK_EQUAL(4321, player_status(&player).position_ms);
}

static void cancelling_a_load_resumes_the_old_track_at_its_position(void)
{
    save_album();
    fake_hal_audio_set_position(5432);
    fake_hal_set_microseconds_per_read(9000);
    open_ui();
    choose(2);
    choose(0);
    for (int step = 0; step < 100 && fake_hal_scratch_outstanding() == 0; step++) {
        mixtape_ui_api()->step(&ui, 300);
    }
    CHECK_EQUAL(1, fake_hal_scratch_outstanding());
    CHECK(ui.destination == NULL);
    ScreenAction action = key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK_EQUAL(1, fake_hal_scratch_outstanding());
    CHECK(ui.destination == NULL);
    mixtape_ui_api()->cancel(&ui);
    CHECK(ui.destination == NULL);
    CHECK(!mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(0, fake_hal_scratch_outstanding());
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(5432, player_status(&player).position_ms);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void backing_out_of_an_action_returns_to_its_immediate_parent(void)
{
    save_album();
    open_ui();
    choose(2);
    choose(3);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    choose(6);
    CHECK_EQUAL(MIXTAPE_CONFIRM_DELETE, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    choose(0);
    CHECK_EQUAL(MIXTAPE_FORMAT, ui.mode);
    choose(0);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(MIXTAPE_FORMAT, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void cancelling_a_delete_returns_to_the_list_without_deleting_the_mix(void)
{
    save_album();
    open_ui();
    choose(2);
    choose(6);
    choose(1);
    CHECK(mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK(!mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(1, ui.count);
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(entry.active);
    CHECK(ui.destination == NULL);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void cancelling_a_name_edit_restores_the_saved_name_in_parent_screens(void)
{
    save_album();
    open_ui();
    choose(2);
    choose(3);
    memcpy(ui.name, "Unsaved draft", sizeof "Unsaved draft");
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    CHECK(strcmp(ui.name, "Mix 1") == 0);
    CHECK(strcmp(screen->title, "Mix 1") == 0);
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Mix 1") == 0);
    choose(6);
    CHECK_EQUAL(MIXTAPE_CONFIRM_DELETE, ui.mode);
    CHECK(strcmp(screen->title, "Mix 1") == 0);
}

static void cancelling_a_save_or_rename_returns_to_the_list(void)
{
    reset();
    choose(0);
    choose(0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(mixtape_ui_api()->busy(&ui));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK(!mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(0, ui.count);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    save_album();
    open_ui();
    choose(2);
    choose(3);
    memcpy(ui.name, "Changed", sizeof "Changed");
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(mixtape_ui_api()->busy(&ui));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK(!mixtape_ui_api()->busy(&ui));
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Mix 1") == 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void editing_and_replacing_a_mixtape_preserves_duplicates_across_a_rescan(void)
{
    save_album();
    open_ui();
    choose(2);
    choose(5);
    finish();
    CHECK_EQUAL(PLAYER_UP_NEXT_WORKING, player_add_to_up_next(&player, 0));
    for (int step = 0; step < 100 && player_queue_busy(&player); step++) {
        player_update(&player, 400);
    }
    CHECK(!player_queue_busy(&player));
    CHECK_EQUAL(3, player.queue.count);
    open_ui();
    choose(2);
    choose(2);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK_EQUAL(3, entry.count);
    LibrarySectionInfo tracks = fixture.library.sections[LIBRARY_TRACKS];
    uint8_t temporary[32];
    CHECK_EQUAL(sizeof temporary, tracks.record_size);
    memcpy(temporary, fixture.bytes + tracks.offset, sizeof temporary);
    memcpy(fixture.bytes + tracks.offset, fixture.bytes + tracks.offset + tracks.record_size,
           sizeof temporary);
    memcpy(fixture.bytes + tracks.offset + tracks.record_size, temporary, sizeof temporary);
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&fixture.library, memory_source(&fixture.memory), fixture.size));
    player_init(&player, &fixture.library);
    CHECK(!player_restore(&player, true));
    open_ui();
    choose(2);
    choose(5);
    finish();
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK_EQUAL(1, player.track);
    uint16_t resolved[3];
    CHECK(track_order_read(&player.storage.order, 0, 3, resolved));
    CHECK_EQUAL(1, resolved[0]);
    CHECK_EQUAL(0, resolved[1]);
    CHECK_EQUAL(1, resolved[2]);
}

static void check_character_row(const char *expected)
{
    static Color reference[sizeof pixels / sizeof pixels[0]];
    Rect row = theme_content_area(&screen_theme);
    row.height = screen_theme.metrics.row_height;
    row.y += screen_theme.metrics.padding + row.height;
    row.x += screen_theme.metrics.padding;
    row.width -= 2 * screen_theme.metrics.padding;
    Canvas drawn = canvas_make(pixels, row);
    screen->draw(screen->context, &drawn);
    Canvas wanted = canvas_make(reference, row);
    canvas_clear(&wanted, screen_theme.colors.background);
    TextStyle style = {.font = screen_theme.fonts.body, .color = screen_theme.colors.text};
    label_draw(&wanted, style, (Label){row, expected});
    CHECK(memcmp(pixels, reference, (size_t)(row.width * row.height) * sizeof pixels[0]) == 0);
}

static void the_name_picker_starts_on_a_letter_and_marks_the_space_with_a_dot(void)
{
    reset();
    default_theme_set_orientation(&screen_theme, ORIENTATION_PORTRAIT);
    choose(0);
    choose(0);
    check_character_row(")   [A] B C");
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    check_character_row("( ) [·] A B");
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(strcmp(ui.name, "Mix 1 ") == 0);
}

static void saving_a_name_keeps_inner_spaces_but_drops_trailing_spaces(void)
{
    reset();
    choose(0);
    choose(0);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(strcmp(ui.name, "Mix 1A  ") == 0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Mix 1A") == 0);
    choose(2);
    choose(3);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(strcmp(ui.name, "Mix 1AA") == 0);
    strcpy(ui.name, "Björk  Live  ");
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Björk  Live") == 0);
}

static void an_empty_mixtape_can_be_named_renamed_and_deleted_without_playback(void)
{
    reset();
    choose(0);
    choose(0);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(strcmp(ui.name, "Mix 1A") == 0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    CHECK_EQUAL(1, ui.count);
    choose(2);
    choose(3);
    memcpy(ui.name, "Björk", sizeof "Björk");
    key(KEY_MENU, KEY_GESTURE_PRESS);
    key(KEY_MENU, KEY_GESTURE_PRESS);
    key(KEY_MENU, KEY_GESTURE_PRESS);
    CHECK(strcmp(ui.name, "Bj") == 0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK(strcmp(entry.name, "Bj") == 0);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    choose(2);
    choose(0);
    finish();
    CHECK(strcmp(toast.text, "Mix is empty") == 0);
    CHECK(!player.has_track);
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    open_ui();
    choose(2);
    choose(6);
    choose(0);
    CHECK_EQUAL(1, ui.count);
    choose(6);
    choose(1);
    finish();
    CHECK_EQUAL(0, ui.count);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK(strcmp(toast.text, "Mix deleted") == 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void a_long_name_keeps_its_tail_visible_without_cutting_a_character(void)
{
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    int width = theme.metrics.screen_width - 2 * theme.metrics.padding;
    const char name[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";
    const char *view = mixtape_ui_name_view(name, theme.fonts.body, width);
    CHECK(view > name);
    CHECK(text_width(theme.fonts.body, view) <= width);
    CHECK_EQUAL('5', view[strlen(view) - 1]);
    const char unicode[] = "BjörkBjörkBjörkBjörkBjörkBjörkBjörk";
    view = mixtape_ui_name_view(unicode, theme.fonts.body, width);
    CHECK(view > unicode);
    CHECK(((uint8_t)*view & 0xc0u) != 0x80u);
    CHECK(text_width(theme.fonts.body, view) <= width);
}

static void cancelling_after_completion_discards_only_the_pending_destination(void)
{
    save_album();
    open_ui();
    choose(2);
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose(5).type);
    finish();
    CHECK(ui.destination == &up_next);
    mixtape_ui_api()->cancel(&ui);
    CHECK(ui.destination == NULL);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK_EQUAL(2, player.queue.count);
    CHECK_EQUAL(0, fake_hal_scratch_outstanding());
}

static void state_machine_failures_return_to_a_safe_idle_screen(void)
{
    reset();
    ui.stage = MIXTAPE_SNAPSHOT;
    player.editing.result = PLAYER_QUEUE_EDIT_INVALID;
    mixtape_ui_step(&ui, 300);
    CHECK(!mixtape_ui_busy(&ui));
    CHECK(toast.text[0] != '\0');

    reset();
    ui.stage = MIXTAPE_SNAPSHOT;
    player.editing.result = PLAYER_QUEUE_EDITED;
    ui.store.result = STORE_WORKING;
    mixtape_ui_step(&ui, 300);
    CHECK(!mixtape_ui_busy(&ui));
    CHECK(toast.text[0] != '\0');

    static const uint8_t stages[] = {MIXTAPE_STORE, MIXTAPE_OPEN, MIXTAPE_RESOLVE, MIXTAPE_COPY};
    for (uint32_t index = 0; index < sizeof stages / sizeof stages[0]; index++) {
        reset();
        ui.stage = stages[index];
        ui.store.result = STORE_FAILED;
        ui.resolver.result = STORE_FAILED;
        ui.writer.write.result = STORE_FAILED;
        mixtape_ui_step(&ui, 300);
        CHECK(!mixtape_ui_busy(&ui));
        CHECK(ui.destination == NULL);
    }
}

static void completed_empty_or_unpublishable_work_fails_closed(void)
{
    reset();
    ui.stage = MIXTAPE_OPEN;
    ui.store.result = STORE_DONE;
    ui.store.tape.count = 0;
    mixtape_ui_step(&ui, 300);
    CHECK(!mixtape_ui_busy(&ui));
    CHECK(strcmp(toast.text, "Mix is empty") == 0);

    reset();
    ui.stage = MIXTAPE_RESOLVE;
    ui.resolver.result = STORE_DONE;
    ui.resolver.count = 0;
    mixtape_ui_step(&ui, 300);
    CHECK(!mixtape_ui_busy(&ui));
    CHECK(strcmp(toast.text, "Songs unavailable") == 0);

    reset();
    ui.stage = MIXTAPE_COPY;
    ui.writer.write.result = STORE_DONE;
    mixtape_ui_step(&ui, 300);
    CHECK(!mixtape_ui_busy(&ui));
    CHECK(toast.text[0] != '\0');
}

static void store_completion_messages_cover_each_operation(void)
{
    static const struct {
        uint8_t mode;
        bool appending;
        bool renaming;
        const char *message;
    } cases[] = {
        {MIXTAPE_CONFIRM_DELETE, false, false, "Mix deleted"},
        {MIXTAPE_LIST, true, false, "Songs added"},
        {MIXTAPE_LIST, false, true, "Mix renamed"},
        {MIXTAPE_LIST, false, false, "Mix saved"},
    };
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        reset();
        ui.stage = MIXTAPE_STORE;
        ui.store.result = STORE_DONE;
        ui.mode = cases[index].mode;
        ui.appending = cases[index].appending;
        ui.renaming = cases[index].renaming;
        mixtape_ui_step(&ui, 300);
        CHECK(!mixtape_ui_busy(&ui));
        CHECK(toast.text[0] != '\0');
    }
}

static void invalid_slots_and_busy_stores_refuse_new_work(void)
{
    reset();
    ui.slot = MIX_SLOT_COUNT;
    CHECK(!mixtape_ui_load(&ui));
    CHECK(!mixtape_ui_busy(&ui));
    ui.slot = 0;
    ui.save_queue = false;
    ui.store.result = STORE_WORKING;
    CHECK(!mixtape_ui_save(&ui));
    CHECK(!mixtape_ui_busy(&ui));
}

static void rows_opening_a_tape_or_picker_show_a_chevron(void)
{
    save_album();
    open_ui();
    CHECK(ui.model.wraps);
    CHECK(ui.model.icon != NULL);
    CHECK_EQUAL(ICON_MIXTAPE, ui.model.icon(&ui, 0));
    CHECK_EQUAL(ICON_QUEUE, ui.model.icon(&ui, 1));
    CHECK_EQUAL(ICON_PLAYLIST, ui.model.icon(&ui, 2));
    CHECK(ui.model.opens(&ui, 0));
    CHECK(ui.model.opens(&ui, ui.model.count(&ui) - 1));
    choose(2);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    CHECK(!ui.model.opens(&ui, 0));
    ui.mode = MIXTAPE_PICK;
    CHECK(ui.model.opens(&ui, 0));
    CHECK(ui.model.opens(&ui, ui.model.count(&ui) - 1));
    ui.mode = MIXTAPE_SIDE;
    CHECK(!ui.model.opens(&ui, 0));
}

static bool cassette_drawn(void)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, screen_theme.metrics.screen_width,
                                               screen_theme.metrics.screen_height});
    canvas_clear(&canvas, screen_theme.colors.background);
    screen->draw(screen->context, &canvas);
    Rect content = theme_content_area(&screen_theme);
    int rows = ui.model.count(&ui) - ui.list.top;
    rows = rows < ui.list.visible_rows ? rows : ui.list.visible_rows;
    int top = content.y + rows * list_view_row_height(&ui.list) + screen_theme.metrics.padding;
    int middle = content.x + content.width / 2;
    bool first = false;
    for (int y = top; y < screen_theme.metrics.screen_height; y++) {
        Color pixel = canvas_pixel_at(&canvas, middle, y);
        first |= pixel == screen_theme.colors.accent_alt;
        if (first && pixel == screen_theme.colors.accent) {
            return true;
        }
    }
    return false;
}

static void the_cassette_fits_below_short_lists_in_both_orientations(void)
{
    reset();
    default_theme_set_orientation(&screen_theme, ORIENTATION_PORTRAIT);
    screen_theme.colors.backdrop_top = COLOR_RGB(60, 80, 120);
    screen_theme.colors.backdrop_bottom = COLOR_RGB(40, 60, 100);
    open_ui();
    CHECK(cassette_drawn());
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, screen_theme.metrics.screen_width,
                                               screen_theme.metrics.screen_height});
    CHECK(canvas_pixel_at(&canvas, screen_theme.metrics.screen_width / 2,
                          screen_theme.metrics.screen_height - 1) !=
          screen_theme.colors.background);
    choose(0);
    choose(0);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK(cassette_drawn());
    default_theme_set_orientation(&screen_theme, ORIENTATION_LANDSCAPE);
    open_ui();
    CHECK(cassette_drawn());
    screen_theme.metrics.screen_height =
        screen_theme.metrics.header_height + 2 * screen_theme.metrics.row_height + 40;
    open_ui();
    CHECK(!cassette_drawn());
}

// While a name is typed, the DAP Neo keeps double-click Center for the editor.
static bool typing(void)
{
#if BOARD_INPUT_HAS_WHEEL
    return ui.screen.typing;
#else
    return ui.mode == MIXTAPE_NAME;
#endif
}

static void create_disc(int format, int gaps)
{
    reset();
    CHECK_EQUAL(2, ui.model.count(&ui));
    CHECK(strcmp(ui.model.label(&ui, 0), i18n_text(STR_MIX_NEW)) == 0);
    choose(0);
    CHECK_EQUAL(5, ui.model.count(&ui));
    CHECK_EQUAL(ICON_PLAYLIST, ui.model.icon(&ui, 0));
    CHECK_EQUAL(ICON_MIXTAPE, ui.model.icon(&ui, 1));
    CHECK_EQUAL(ICON_DISC, ui.model.icon(&ui, 3));
    CHECK(strcmp(ui.model.label(&ui, 0), i18n_text(STR_MIX_PLAIN)) == 0);
    choose(format);
    CHECK_EQUAL(MIXTAPE_FORMAT, ui.mode);
    CHECK(strcmp(toast.text, i18n_text(STR_DISC_PICK_TRACK)) == 0);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    screen = mixtape_ui_api()->add(&ui, 0);
    screen->enter(screen->context, 100);
    choose(0);
    CHECK_EQUAL(5, ui.model.count(&ui));
    choose(format);
    CHECK_EQUAL(MIXTAPE_DISC_GAPS, ui.mode);
    choose(gaps);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    CHECK(typing());
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    CHECK_EQUAL(1, ui.count);
    CHECK(!typing());
}

static void append_disc_track(uint16_t track)
{
    open_ui();
    screen = mixtape_ui_api()->add(&ui, track);
    screen->enter(screen->context, 100);
    choose(0);
    finish();
}

static void a_cdr_can_finalize_and_duplicate_its_original_order(void)
{
    create_disc(3, 1);
    append_disc_track(0);
    open_ui();
    CHECK(strcmp(ui.model.detail(&ui, 2), i18n_text(STR_DISC_CD74)) == 0);
    choose(2);
    choose(4);
    CHECK_EQUAL(MIXTAPE_CONFIRM_FINALIZE, ui.mode);
    choose(0);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    choose(4);
    choose(1);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, MIX_DISC_SLOT_BASE, &entry));
    CHECK_EQUAL(MIX_DISC_PREGAP | MIX_DISC_FINALIZED, entry.flags);
    CHECK_EQUAL(2, entry.count);

    open_ui();
    screen = mixtape_ui_api()->add(&ui, 1);
    screen->enter(screen->context, 100);
    CHECK_EQUAL(1, ui.model.count(&ui));
    CHECK(strcmp(ui.model.label(&ui, 0), i18n_text(STR_MIX_NEW)) == 0);
    open_ui();
    choose(2);
    CHECK(strcmp(ui.model.label(&ui, 3), i18n_text(STR_DISC_DUPLICATE)) == 0);
    choose(3);
    finish();
    CHECK(mixtape_store_read(&ui.store, MIX_DISC_SLOT_BASE + 1, &entry));
    CHECK_EQUAL(MIX_DISC_PREGAP, entry.flags);
    CHECK_EQUAL(2, entry.count);
    CHECK(mixtape_store_open(&ui.store, MIX_DISC_SLOT_BASE + 1));
    while (mixtape_store_step(&ui.store) == STORE_WORKING) {
    }
    MixTapeCursor cursor;
    mix_tape_cursor(&cursor, &ui.store.tape);
    MixIdentity expected;
    CHECK_EQUAL(STORE_READY, mix_identity_read(player.library, 0, &expected));
    for (int index = 0; index < 2; index++) {
        MixIdentity actual;
        CHECK_EQUAL(STORE_READY, mix_tape_next(&cursor, &actual));
        CHECK(mix_identity_equal(&expected, &actual));
    }
}

static void a_cdr80_switches_to_pregaps_and_plays_in_current_disc_mode(void)
{
    create_disc(4, 0);
    append_disc_track(1);
    open_ui();
    choose(2);
    choose(3);
    choose(1);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, MIX_DISC_SLOT_BASE, &entry));
    CHECK_EQUAL(80, entry.side_minutes);
    CHECK_EQUAL(MIX_DISC_PREGAP, entry.flags);
    choose(2);
    choose(1);
    finish();
    DiscPlayback disc = player_disc_status(&player);
    CHECK(disc.active);
    CHECK(disc.shuffled);
    CHECK_EQUAL(2, disc.track_count);
    CHECK(ui.destination == &now_playing);
}

static Screen playlists_screen;

static Screen *open_playlists_stub(void *context)
{
    (*(int *)context)++;
    return &playlists_screen;
}

static void adding_a_song_supports_plain_mixes_and_playlists_row_opens_playlists(void)
{
    reset();
    int opened = 0;
    screen = mixtape_ui_api()->init(&ui, (MixtapeUiConfig){.player = &player,
                                                           .theme = &screen_theme,
                                                           .toast = &toast,
                                                           .now_playing = &now_playing,
                                                           .up_next = &up_next,
                                                           .motion = &motion,
                                                           .open_playlists = open_playlists_stub,
                                                           .playlists_context = &opened});
    screen->enter(screen->context, 100);
    CHECK_EQUAL(4, ui.model.count(&ui));
    CHECK(strcmp(ui.model.label(&ui, 0), i18n_text(STR_PLAYLISTS)) == 0);
    CHECK(strcmp(ui.model.label(&ui, 1), i18n_text(STR_MIX_NEW)) == 0);
    CHECK(strcmp(ui.model.label(&ui, 2), i18n_text(STR_SAVE_QUEUE)) == 0);
    CHECK_EQUAL(ICON_PLAYLIST, ui.model.icon(&ui, 0));
    CHECK_EQUAL(ICON_MIXTAPE, ui.model.icon(&ui, 1));
    CHECK_EQUAL(ICON_QUEUE, ui.model.icon(&ui, 2));
    choose(1);
    CHECK_EQUAL(MIXTAPE_FORMAT, ui.mode);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    choose(2);
    CHECK(strcmp(toast.text, i18n_text(STR_NOTHING_IS_PLAYING)) == 0);
    ScreenAction push = choose(0);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, push.type);
    CHECK(push.target == &playlists_screen);
    CHECK_EQUAL(1, opened);

    screen = mixtape_ui_api()->add(&ui, 0);
    screen->enter(screen->context, 100);
    CHECK_EQUAL(2, ui.model.count(&ui));
    choose(0);
    CHECK_EQUAL(MIXTAPE_FORMAT, ui.mode);
    CHECK_EQUAL(5, ui.model.count(&ui));
    choose(0);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK_EQUAL(0, entry.side_minutes);
    CHECK_EQUAL(1, entry.count);

    screen = mixtape_ui_api()->add(&ui, 1);
    screen->enter(screen->context, 100);
    CHECK_EQUAL(3, ui.model.count(&ui));
    CHECK(strcmp(ui.model.label(&ui, 0), "Mix 1") == 0);
    choose(0);
    finish();
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK_EQUAL(2, entry.count);
    CHECK_EQUAL(0, entry.side_a_count);

    screen->enter(screen->context, 100);
    CHECK_EQUAL(5, ui.model.count(&ui));
    choose(3);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    CHECK(strcmp(screen->title, "Mix 1") == 0);
}

static void the_list_selects_the_mix_that_was_just_saved_or_changed(void)
{
    save_album();
    CHECK_EQUAL(2, ui.list.selected);
    open_ui();
    choose(0);
    choose(0);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    CHECK_EQUAL(2, ui.count);
    CHECK_EQUAL(3, ui.list.selected);

    screen = mixtape_ui_api()->add(&ui, 1);
    screen->enter(screen->context, 100);
    choose(1);
    finish();
    CHECK_EQUAL(MIXTAPE_LIST, ui.mode);
    CHECK_EQUAL(3, ui.list.selected);

    screen = mixtape_ui_api()->add(&ui, 1);
    screen->enter(screen->context, 100);
    choose(0);
    finish();
    CHECK_EQUAL(2, ui.list.selected);
}

static void editor_saves_copies_and_discards_changes_independently(void)
{
    MixIdentity items[] = {{.path = "missing.flac"},
                           {.path = "second.mp3"},
                           {.path = "missing.flac", .start_ms = 12000, .end_ms = 17000}};
    open_export_fixture("Original", items, 3);
    choose(1);
    finish();
    choose(3);
    choose(0);
    CHECK(strcmp(ui.model.label(&ui, 2), "second.mp3") == 0);
    choose(3);
    choose(2);
    choose(1);
    CHECK_EQUAL(MIXTAPE_NAME, ui.mode);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish();
    CHECK_EQUAL(2, ui.count);
    open_ui();
    choose(3);
    choose(1);
    finish();
    CHECK_EQUAL(4, ui.model.count(&ui));
    CHECK(strcmp(ui.model.label(&ui, 2), "second.mp3") == 0);
    MixTapeCursor cursor;
    mix_tape_cursor(&cursor, &ui.append_tape);
    MixIdentity row;
    CHECK_EQUAL(STORE_READY, mix_tape_next(&cursor, &row));
    CHECK_EQUAL(STORE_READY, mix_tape_next(&cursor, &row));
    CHECK_EQUAL(12000, row.start_ms);
    CHECK_EQUAL(17000, row.end_ms);
    choose(2);
    choose(1);
    choose(0);
    finish();
    open_ui();
    choose(3);
    choose(1);
    finish();
    CHECK(strcmp(ui.model.label(&ui, 2), "missing.flac") == 0);
    choose(2);
    choose(2);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(MIXTAPE_DISCARD, ui.mode);
    choose(1);
    CHECK_EQUAL(MIXTAPE_ACTIONS, ui.mode);
    MixEntry entry;
    CHECK(mixtape_store_read(&ui.store, 0, &entry));
    CHECK_EQUAL(3, entry.count);
    CHECK(mixtape_store_read(&ui.store, 1, &entry));
    CHECK_EQUAL(2, entry.count);
}

static void playlist_files_preserve_metadata_and_survive_failed_writes(void)
{
    static const char input[] =
        "\xef\xbb\xbf#EXTM3U\r\n#EXTINF:1,One\r\n../one.flac\r\n#cue\nmissing.mp3\n../one.flac";
    static const char expected[] = "\xef\xbb\xbf#EXTM3U\r\n../one.flac\n#cue\nmissing.mp3\n";
    const char *names[] = {"/List.M3U", "/List.m3u8"};
    for (unsigned i = 0; i < 2; i++) {
        save_album();
        fake_hal_set_list_root(true);
        fake_hal_add_file(names[i], (const uint8_t *)input, sizeof input - 1);
        ui.config.open_playlists = open_playlists_stub;
        screen->enter(screen->context, 100);
        choose(ui.model.count(&ui) - 1);
        CHECK_EQUAL(MIXTAPE_FILES, ui.mode);
        CHECK_EQUAL(1, ui.model.count(&ui));
        choose(0);
        CHECK_EQUAL(5, ui.model.count(&ui));
        CHECK(strcmp(ui.model.label(&ui, 3), "missing.mp3") == 0);
        choose(2);
        choose(2);
        choose(3);
        choose(0);
        fake_hal_fail_music_writes(true);
        choose(0);
        CHECK_EQUAL(MIXTAPE_EDIT, ui.mode);
        uint32_t size = 0;
        const uint8_t *bytes = fake_hal_file_bytes(names[i], &size);
        CHECK(size == sizeof input - 1 && !memcmp(bytes, input, size));
        fake_hal_fail_music_writes(false);
        choose(1);
        key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
        bytes = fake_hal_file_bytes("/Playlist 1.m3u8", &size);
        CHECK(bytes && size == sizeof expected - 1 && !memcmp(bytes, expected, size));
        bytes = fake_hal_file_bytes(names[i], &size);
        CHECK(size == sizeof input - 1 && !memcmp(bytes, input, size));
        choose(ui.model.count(&ui) - 1);
        choose(0);
        choose(2);
        choose(2);
        choose(3);
        choose(0);
        choose(0);
        bytes = fake_hal_file_bytes(names[i], &size);
        CHECK(size == sizeof expected - 1 && !memcmp(bytes, expected, size));
        CHECK_EQUAL(PLAYER_PLAYING, player.state);
        CHECK_EQUAL(2, player.queue.count);
    }
}

static void add_album_artist_and_folder_without_changing_playback(void)
{
    save_album();
    BrowseQuery groups[] = {{.kind = BROWSE_ALBUM_TRACKS, .subject = 0, .artist = LIBRARY_NONE},
                            {.kind = BROWSE_GROUP_ALBUMS,
                             .subject = 3,
                             .group = LIBRARY_ARTISTS,
                             .artist = LIBRARY_NONE},
                            {.kind = BROWSE_FOLDER_TREE, .subject = 6, .artist = LIBRARY_NONE}};
    const unsigned counts[] = {2, 5, 7};
    for (unsigned i = 0; i < 3; i++) {
        ui.group_requested = true;
        ui.group_query = groups[i];
        screen->enter(screen->context, 100);
        CHECK_EQUAL(MIXTAPE_PICK, ui.mode);
        choose(1);
        if (!i) {
            key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
        }
        finish();
        MixEntry entry;
        CHECK(mixtape_store_read(&ui.store, 1, &entry));
        CHECK_EQUAL(counts[i], entry.count);
        CHECK_EQUAL(PLAYER_PLAYING, player.state);
        CHECK_EQUAL(2, player.queue.count);
    }
}

static void additional_playlist_banks_keep_distinct_files(void)
{
    reset();
    uint16_t slots[] = {0, 32, 95};
    for (int i = 0; i < 3; i++) {
        ui.slot = slots[i];
        ui.adding = true;
        ui.add_identity = (MixIdentity){.path = "test.flac"};
        strcpy(ui.name, "Playlist");
        CHECK(mixtape_ui_save(&ui));
        finish();
    }
    open_ui();
    CHECK_EQUAL(3, ui.count);
    for (int i = 0; i < 3; i++) {
        CHECK_EQUAL(slots[i], ui.slots[i]);
        choose(2 + i);
        choose(1);
        finish();
        CHECK_EQUAL(MIXTAPE_EDIT, ui.mode);
        CHECK_EQUAL(3, ui.model.count(&ui));
        open_ui();
    }
}

static void a_track_can_cross_a_draft_page_and_survive_reopening(void)
{
    static MixIdentity tracks[130];
    for (int i = 0; i < 130; i++) {
        tracks[i] = (MixIdentity){.path = "album.flac", .start_ms = (uint32_t)i * 1000};
    }
    open_export_fixture("Concert", tracks, 130);
    choose(1);
    finish();
    choose(66);
    choose(0);
    choose(2);
    choose(2);
    choose(0);
    finish();
    open_ui();
    choose(2);
    choose(1);
    finish();
    CHECK_EQUAL(129, ui.append_tape.count);
    MixTapeCursor cursor;
    mix_tape_cursor(&cursor, &ui.append_tape);
    for (int i = 0; i < 129; i++) {
        MixIdentity item;
        CHECK_EQUAL(STORE_READY, mix_tape_next(&cursor, &item));
        int expected = i == 62 ? 64 : i == 63 ? 63 : i + 1;
        CHECK_EQUAL(expected * 1000, item.start_ms);
    }
}

static void playlist_editor_leaves_current_audio_alone(void)
{
    save_album();
    open_ui();
    choose(2);
    choose(1);
    finish();
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(ui.destination == NULL);
    CHECK(strcmp(ui.model.label(&ui, 0), "Save changes") == 0);
    CHECK(strcmp(ui.model.label(&ui, 1), "Save as new playlist") == 0);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(editor_saves_copies_and_discards_changes_independently),
        TEST_CASE(playlist_files_preserve_metadata_and_survive_failed_writes),
        TEST_CASE(add_album_artist_and_folder_without_changing_playback),
        TEST_CASE(additional_playlist_banks_keep_distinct_files),
        TEST_CASE(a_track_can_cross_a_draft_page_and_survive_reopening),
        TEST_CASE(playlist_editor_leaves_current_audio_alone),
        TEST_CASE(cancelling_after_completion_discards_only_the_pending_destination),
        TEST_CASE(state_machine_failures_return_to_a_safe_idle_screen),
        TEST_CASE(completed_empty_or_unpublishable_work_fails_closed),
        TEST_CASE(store_completion_messages_cover_each_operation),
        TEST_CASE(invalid_slots_and_busy_stores_refuse_new_work),
        TEST_CASE(a_long_name_keeps_its_tail_visible_without_cutting_a_character),
        TEST_CASE(saved_mixtapes_load_as_editable_queues_and_resume_after_restart),
        TEST_CASE(a_saved_mix_can_create_a_playlist_without_replacing_the_current_queue),
        TEST_CASE(playlist_export_keeps_unicode_order_repeats_and_cue_starts),
        TEST_CASE(playlist_export_routes_internal_paths_and_refuses_mixed_drives),
        TEST_CASE(playlist_export_preserves_existing_files_and_reports_write_failure),
        TEST_CASE(edit_opens_up_next_and_keeps_the_new_queue_paused),
        TEST_CASE(a_failed_root_commit_preserves_the_old_queue_and_releases_scratch),
        TEST_CASE(cancelling_a_load_resumes_the_old_track_at_its_position),
        TEST_CASE(backing_out_of_an_action_returns_to_its_immediate_parent),
        TEST_CASE(cancelling_a_delete_returns_to_the_list_without_deleting_the_mix),
        TEST_CASE(cancelling_a_name_edit_restores_the_saved_name_in_parent_screens),
        TEST_CASE(cancelling_a_save_or_rename_returns_to_the_list),
        TEST_CASE(the_name_picker_starts_on_a_letter_and_marks_the_space_with_a_dot),
        TEST_CASE(saving_a_name_keeps_inner_spaces_but_drops_trailing_spaces),
        TEST_CASE(an_empty_mixtape_can_be_named_renamed_and_deleted_without_playback),
        TEST_CASE(editing_and_replacing_a_mixtape_preserves_duplicates_across_a_rescan),
        TEST_CASE(rows_opening_a_tape_or_picker_show_a_chevron),
        TEST_CASE(the_cassette_fits_below_short_lists_in_both_orientations),
        TEST_CASE(a_cdr_can_finalize_and_duplicate_its_original_order),
        TEST_CASE(a_cdr80_switches_to_pregaps_and_plays_in_current_disc_mode),
        TEST_CASE(adding_a_song_supports_plain_mixes_and_playlists_row_opens_playlists),
        TEST_CASE(the_list_selects_the_mix_that_was_just_saved_or_changed),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
