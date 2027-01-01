#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "discovery_playback.h"
#include "discovery_screen.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "gfx/text_bidi.h"
#include "player_storage.h"
#include "screen_snapshot.h"
#include "settings/settings.h"
#include "spoken_library.h"
#include "tape_fixture.h"
#include "test_pack.h"
#include "ui/footer_hints.h"
#include "ui/label.h"
#include "ui/toast.h"

static FixtureLibrary fixture;
static DiscoveryScreen discovery;
static Player playback_player;
static Theme theme;
static WireMotion motion;
static uint8_t scratch_bytes[LIBRARY_VIEW_WORK_BYTES];
static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static Color expected_pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static bool refuse_writes;
static int scratch_reads;
static uint32_t clock_ms;

static bool scratch_read(void *context, uint32_t offset, void *bytes, uint32_t count)
{
    (void)context;
    scratch_reads++;
    if (offset > sizeof scratch_bytes || count > sizeof scratch_bytes - offset) {
        return false;
    }
    memcpy(bytes, scratch_bytes + offset, count);
    return true;
}

static bool scratch_write(void *context, uint32_t offset, const void *bytes, uint32_t count)
{
    (void)context;
    if (refuse_writes || offset > sizeof scratch_bytes || count > sizeof scratch_bytes - offset) {
        return false;
    }
    memcpy(scratch_bytes + offset, bytes, count);
    return true;
}

static void start(void)
{
    fake_hal_reset();
    fixture_library_open(&fixture);
    theme = BOARD_THEME;
    refuse_writes = false;
    clock_ms = 0;
    discovery_screen_init(&discovery,
                          (DiscoveryScreenConfig){.library = &fixture.library,
                                                  .theme = &theme,
                                                  .motion = &motion,
                                                  .scratch = {scratch_read, scratch_write, NULL,
                                                              sizeof scratch_bytes}});
}

static ScreenAction key(Key button, KeyGesture gesture)
{
    return discovery.screen.handle_key(&discovery, (KeyEvent){.key = button, .gesture = gesture},
                                       ++clock_ms);
}

static void tick(void)
{
    discovery.screen.update(&discovery, ++clock_ms);
}

static void complete(void)
{
    for (int step = 0; step < 20000; step++) {
        tick();
        LibraryViewState state = discovery_screen_state(&discovery);
        if (state != LIBRARY_VIEW_SCANNING && state != LIBRARY_VIEW_SORTING) {
            return;
        }
    }
    CHECK(false);
}

static void explore(void)
{
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
}

static void search_owns_menu_and_wake_without_changing_playback(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
    CHECK_EQUAL(SCREEN_KEYS_ALL, discovery.screen.keys);
    CHECK(discovery.screen.stays_on_wake);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(strcmp(discovery.editor.text, "a") == 0);
    key(KEY_MENU, KEY_GESTURE_PRESS);
    CHECK(strcmp(discovery.editor.text, "") == 0);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void playing_results_exposes_the_exact_transformed_order(void)
{
    start();
    explore();
    int count = discovery.model.count(&discovery);
    CHECK(count > 1);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    uint16_t expected;
    TrackOrderSource source = discovery_screen_order(&discovery);
    CHECK(source.read(source.context, 1, 1, &expected));
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    CHECK_EQUAL(1, discovery.play_position);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(DISCOVERY_REQUEST_CANCEL_PLAY, discovery.request);
    discovery_screen_playback_done(&discovery, false);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
}

static void selecting_a_sort_rebuilds_and_keeps_the_original_selected_track(void)
{
    start();
    explore();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    uint16_t selected;
    TrackOrderSource source = discovery_screen_order(&discovery);
    CHECK(source.read(source.context, 1, 1, &selected));
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_SORT, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(LIBRARY_VIEW_SORT_TITLE, discovery.query.sort);
    complete();
    source = discovery_screen_order(&discovery);
    uint16_t restored;
    CHECK(source.read(source.context, (uint16_t)discovery.list.selected, 1, &restored));
    CHECK_EQUAL(selected, restored);
}

static void sort_by_title_from_options(void)
{
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
}

static void a_menu_open_when_a_search_ends_keeps_its_highlight(void)
{
    start();
    explore();
    for (int step = 0; step < 4; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    uint16_t selected;
    TrackOrderSource source = discovery_screen_order(&discovery);
    CHECK(source.read(source.context, 4, 1, &selected));
    sort_by_title_from_options();
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
    complete();
    tick();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery.list.selected);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    tick();
    source = discovery_screen_order(&discovery);
    uint16_t restored = LIBRARY_NONE;
    CHECK(source.read(source.context, (uint16_t)discovery.list.selected, 1, &restored));
    CHECK_EQUAL(selected, restored);
}

static void scrolling_results_reads_each_page_of_rows_once(void)
{
    start();
    explore();
    tick();
    discovery.list.visible_rows = 3;
    for (int step = 0; step < 5; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    CHECK_EQUAL(3, discovery.list.top);
    int reads = scratch_reads;
    discovery.list.top = 0;
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    tick();
    CHECK(scratch_reads <= reads + 1);
    CHECK(discovery.model.label(&discovery, discovery.list.selected)[0] != 0);
}

static void a_letter_jump_keeps_one_file_open_and_feeds_the_audio(void)
{
    start();
    discovery.config.scratch = (BuilderScratch){0};
    discovery.query.sort = LIBRARY_VIEW_SORT_TITLE;
    explore();
    tick();
    discovery.list.visible_rows = 3;
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    clock_ms += LIST_SECTION_JUMP_AFTER_MS + 100;
    int opens = fake_hal_file_open_count();
    int services = fake_hal_audio_service_count();
    int selected = discovery.list.selected;
    key(KEY_VOLUME_UP, KEY_GESTURE_REPEAT);
    CHECK(discovery.list.selected != selected);
    CHECK(fake_hal_file_open_count() <= opens + 1);
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK(fake_hal_audio_service_count() > services + 1);
}

static void filter_choices_change_the_query_and_reset_removes_every_constraint(void)
{
    start();
    explore();
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_PICKER, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(0, discovery.query.artist);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    complete();
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    for (int step = 0; step < 3; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(LIBRARY_NONE, discovery.query.artist);
    CHECK_EQUAL(0, discovery.required_tags);
    CHECK_EQUAL(0, discovery.query.text[0]);
    CHECK_EQUAL(LIBRARY_VIEW_SORT_ORIGINAL, discovery.query.sort);
}

static void cancellation_and_failed_reads_do_not_offer_a_playable_partial_list(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(LIBRARY_VIEW_CANCELLED, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    refuse_writes = true;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_WRITE_FAILED, discovery_screen_state(&discovery));
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
}

static void options_back_and_background_cancellation_keep_a_completed_selection(void)
{
    start();
    explore();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(1, discovery.list.selected);
    uint16_t count = discovery_screen_order(&discovery).count;
    discovery_screen_cancel(&discovery);
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(count, discovery_screen_order(&discovery).count);
}

static void results_left_open_under_options_come_back_after_a_reload(void)
{
    start();
    explore();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    uint16_t count = discovery_screen_order(&discovery).count;
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
    static DiscoveryScreen other;
    discovery_screen_init(&other, discovery.config);
    discovery_screen_reload(&discovery);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(count, discovery_screen_order(&discovery).count);
    CHECK_EQUAL(1, discovery.list.selected);
}

static void deferred_tag_initialization_remains_a_pending_search(void)
{
    start();
    PersonalTags opening = {.load = STORE_EMPTY, .result = STORE_WORKING};
    DiscoveryScreenConfig config = discovery.config;
    config.tags = &opening;
    discovery_screen_init(&discovery, config);
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    discovery_screen_cancel(&discovery);
    CHECK_EQUAL(LIBRARY_VIEW_CANCELLED, discovery_screen_state(&discovery));
}

static void search_work_stops_at_the_clock_budget_and_services_audio(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    fake_hal_set_microseconds_per_read(13000);
    int services = fake_hal_audio_service_count();
    tick();
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    CHECK(fake_hal_audio_service_count() > services);
    fake_hal_set_microseconds_per_read(1);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
}

static LibraryViewAcceptance album_scope(void *context, uint16_t track, const LibraryTrack *record)
{
    (void)track;
    return record->album == *(const uint16_t *)context ? LIBRARY_VIEW_ACCEPT : LIBRARY_VIEW_REJECT;
}

static void source_scope_is_combined_with_filters_and_survives_reset(void)
{
    start();
    LibraryTrack track;
    CHECK(library_read_track(&fixture.library, 0, &track));
    uint16_t album = track.album;
    discovery.config.scope_accept = album_scope;
    discovery.config.scope_context = &album;
    discovery.config.scope_title = i18n_text(STR_FAVORITES);
    explore();
    CHECK(strcmp(discovery.screen.title, i18n_text(STR_FAVORITES)) == 0);
    TrackOrderSource source = discovery_screen_order(&discovery);
    uint16_t count = source.count;
    CHECK(count > 0);
    CHECK(count < browse_count(&fixture.library, browse_root_query(BROWSE_ALL_SONGS)));
    for (uint16_t index = 0; index < count; index++) {
        uint16_t id;
        CHECK(source.read(source.context, index, 1, &id));
        CHECK(library_read_track(&fixture.library, id, &track));
        CHECK_EQUAL(album, track.album);
    }
    discovery.query.year_min = UINT16_MAX;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    for (int index = 0; index < 3; index++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    complete();
    CHECK_EQUAL(count, discovery_screen_order(&discovery).count);
    CHECK(discovery.config.scope_accept == album_scope);
}

static void personal_tag_filters_are_intersected_with_the_source_scope(void)
{
    start();
    discovery_screen_tags(&discovery, 0);
    tick();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    for (int step = 0; step < 2000; step++) {
        tick();
    }
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    for (int step = 0; step < 2000; step++) {
        tick();
    }
    CHECK(discovery.model.detail(&discovery, 1) != NULL);
    LibraryTrack track;
    CHECK(library_read_track(&fixture.library, 0, &track));
    uint16_t album = track.album;
    discovery.config.scope_accept = album_scope;
    discovery.config.scope_context = &album;
    explore();
    discovery.required_tags = 1;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    TrackOrderSource source = discovery_screen_order(&discovery);
    CHECK_EQUAL(1, source.count);
    uint16_t id = LIBRARY_NONE;
    CHECK(source.read(source.context, 0, 1, &id));
    CHECK_EQUAL(0, id);
    album++;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
}

static bool matches_expected_pixels(Rect area)
{
    for (int row = 0; row < area.height; row++) {
        int offset = (area.y + row) * theme.metrics.screen_width + area.x;
        if (memcmp(expected_pixels + row * area.width, pixels + offset,
                   (size_t)area.width * sizeof pixels[0]) != 0) {
            return false;
        }
    }
    return true;
}

static void a_view_save_failure_keeps_the_options_hint_and_results_available(void)
{
    start();
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    explore();
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    discovery.screen.draw(&discovery, &canvas);
    if (!BOARD_INPUT_HAS_WHEEL) {
        const FooterHint hint[] = {{FOOTER_KEY_HOLD_MENU, STR_VIEW_OPTIONS}};
        FooterHints hints = {.items = hint, .count = 1, .align = FOOTER_ALIGN_START};
        Rect footer = footer_hints_area(&theme, theme_content_area(&theme), hints);
        Canvas expected = canvas_make(expected_pixels, footer);
        canvas_fill_rect(&expected, footer, theme.colors.background);
        footer_hints_draw(&expected, &theme, footer, hints);
        CHECK(matches_expected_pixels(footer));
    }
    CHECK(discovery_screen_order(&discovery).count > 0);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
}

static void metadata_rows_expose_fields_and_a_full_width_path(void)
{
    start();
    discovery_screen_info(&discovery, 0);
    tick();
    CHECK_EQUAL(DISCOVERY_INFO, discovery.mode);
    CHECK(strstr(discovery.model.label(&discovery, 0), i18n_text(STR_TITLE)) != NULL);
    discovery.list.top = 8;
    tick();
    CHECK(strstr(discovery.model.label(&discovery, 8), i18n_text(STR_FILE_PATH)) != NULL);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void results_under_track_info_opened_from_elsewhere_come_back_when_it_is_left(void)
{
    start();
    explore();
    CHECK(discovery_screen_info(&discovery, 0) != &discovery.screen);
    CHECK_EQUAL(DISCOVERY_INFO, discovery.mode);
    discovery.screen.enter(&discovery, ++clock_ms);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
}

static void the_path_of_an_internal_song_is_shown_without_the_drive_marker(void)
{
    start();
    SpokenLibrary internal;
    Library *library = spoken_library_open_internal(&internal);
    discovery.config.library = library;
    char marked[300];
    snprintf(marked, sizeof marked, "\"/%s", SPOKEN_CHAPTER_ONE_PATH);
    discovery_screen_info(&discovery, spoken_library_track(library, marked));
    tick();
    discovery.list.top = 8;
    tick();
    const char *row = discovery.model.label(&discovery, 8);
    CHECK(strstr(row, SPOKEN_CHAPTER_ONE_PATH) != NULL);
    CHECK(strchr(row, '"') == NULL);
    spoken_library_close(&internal);
}

static void title_in_hebrew(const char *english, char *text, size_t capacity)
{
    bool title = strcmp(english, "Title") == 0;
    snprintf(text, capacity, "%s", title ? "\xD7\xA9\xD7\x9D" : english);
}

static void a_title_that_starts_with_a_number_stays_in_order_after_a_right_to_left_label(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", title_in_hebrew});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));
    uint32_t segment = test_pack_segment_of(STR_TITLE);
    CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
    start();
    uint8_t *name = fixture.bytes;
    while (memcmp(name, "Hunter", 6) != 0) {
        name++;
    }
    memcpy(name, "09 Hun", 6);
    for (uint16_t track = 0; track < FIXTURE_TRACKS; track++) {
        discovery_screen_info(&discovery, track);
        tick();
        const char *row = discovery.model.label(&discovery, 0);
        if (strstr(row, "09 Hun") == NULL) {
            continue;
        }
        uint32_t visual[64];
        size_t count = text_bidi_visual(row, strlen(row), true, visual, 64);
        char shown[65] = "";
        for (size_t index = 0; index < count; index++) {
            shown[index] = visual[index] < 0x80 ? (char)visual[index] : '*';
        }
        CHECK(strstr(shown, "09 Hun") != NULL);
        CHECK(shown[count - 1] == '*');
        i18n_detach();
        return;
    }
    CHECK(false);
}

static void personal_tag_management_does_not_assign_a_nonexistent_track(void)
{
    start();
    discovery_screen_tags(&discovery, LIBRARY_NONE);
    tick();
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    for (int step = 0; step < 2000 && discovery.mode != DISCOVERY_TAGS; step++) {
        tick();
    }
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
    CHECK_EQUAL(2, discovery.model.count(&discovery));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_ACTIONS, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_DELETE, discovery.mode);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
}

static void reinitializing_the_same_screen_discards_the_previous_volume_work(void)
{
    start();
    discovery_screen_tags(&discovery, LIBRARY_NONE);
    tick();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    for (int step = 0; step < 2000; step++) {
        tick();
    }
    CHECK_EQUAL(2, discovery.model.count(&discovery));
    start();
    discovery_screen_tags(&discovery, LIBRARY_NONE);
    for (int step = 0; step < 20; step++) {
        tick();
    }
    CHECK_EQUAL(1, discovery.model.count(&discovery));
    CHECK_EQUAL(LIBRARY_VIEW_IDLE, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
}

static void cancelling_a_search_entry_returns_to_its_caller(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void text_entry_rejects_overflow_and_erases_whole_utf8_characters(void)
{
    DiscoveryText editor;
    discovery_text_begin(&editor, "4294967296", true);
    uint32_t number = 7;
    CHECK(!discovery_text_number(&editor, UINT32_MAX, &number));
    CHECK_EQUAL(7, number);
    discovery_text_begin(&editor, "4294967295", true);
    CHECK(discovery_text_number(&editor, UINT32_MAX, &number));
    CHECK_EQUAL(UINT32_MAX, number);
    discovery_text_begin(&editor, "caf\xc3\xa9", false);
    discovery_text_key(&editor, (KeyEvent){.key = KEY_MENU, .gesture = KEY_GESTURE_PRESS});
    CHECK(strcmp(editor.text, "caf") == 0);
}

static void native_layouts_keep_editor_hints_and_rows_inside_every_orientation(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            start();
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            discovery.screen.draw(&discovery, &canvas);
            screen_snapshot_write(&canvas, "search-entry", size + orientation * TEXT_SIZE_COUNT);
            const FooterHint hints[] = {{FOOTER_KEY_PLAY, STR_HINT_ADD},
                                        {FOOTER_KEY_MENU, STR_HINT_ERASE},
                                        {FOOTER_KEY_HOLD_PLAY, STR_HINT_SHOW_RESULTS}};
            FooterHints footer = {.items = hints, .count = 3, .align = FOOTER_ALIGN_START};
            int bottom = theme.metrics.header_height + theme.metrics.padding +
                         2 * theme.metrics.row_height + footer_hints_height(&theme, footer);
            CHECK(bottom <= theme.metrics.screen_height);
            key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
            complete();
            discovery.screen.draw(&discovery, &canvas);
            CHECK(discovery.list.visible_rows > 0);
            CHECK(discovery.list.visible_rows * list_view_row_height(&discovery.list) +
                      theme.metrics.header_height + (BOARD_INPUT_HAS_WHEEL ? 20 : 40) <=
                  theme.metrics.screen_height);
        }
    }
}

static void begin_deferred_replacement(PersonalTags *tags)
{
    start();
    *tags = (PersonalTags){.load = STORE_EMPTY, .result = STORE_DONE};
    DiscoveryScreenConfig config = discovery.config;
    config.tags = tags;
    discovery_screen_init(&discovery, config);
    explore();
    CHECK(discovery_screen_order(&discovery).count > 0);
    tags->result = STORE_WORKING;
    discovery.query.year_min = UINT16_MAX;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
}

static void backing_out_of_a_deferred_replacement_never_restores_stale_results(void)
{
    PersonalTags tags;
    begin_deferred_replacement(&tags);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    CHECK(discovery_screen_state(&discovery) != LIBRARY_VIEW_READY);
}

static void cancelling_a_deferred_replacement_never_exposes_the_previous_order(void)
{
    PersonalTags tags;
    begin_deferred_replacement(&tags);
    discovery_screen_cancel(&discovery);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    CHECK(discovery_screen_state(&discovery) != LIBRARY_VIEW_READY);
}

static void leaving_home_during_tag_loading_cannot_republish_an_old_order(void)
{
    PersonalTags tags;
    begin_deferred_replacement(&tags);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, key(KEY_BACK, KEY_GESTURE_LONG_PRESS).type);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    CHECK(discovery.destination == NULL);
}

static void a_cancelled_deferred_replacement_can_start_a_fresh_search(void)
{
    PersonalTags tags;
    begin_deferred_replacement(&tags);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    tags.result = STORE_DONE;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    discovery.query.year_min = 0;
    explore();
    CHECK(discovery_screen_order(&discovery).count > 0);
}

static void finishing_tag_loading_applies_the_new_filters_without_publishing_old_results(void)
{
    PersonalTags tags;
    begin_deferred_replacement(&tags);
    tags.result = STORE_DONE;
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
}

static void pick_filters_from_options(void)
{
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
}

static void open_filters(void)
{
    explore();
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    pick_filters_from_options();
}

static void untouched_browse_options_pop_without_starting_a_search(void)
{
    start();
    discovery_screen_options(&discovery, browse_root_query(BROWSE_ALL_SONGS));
    CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
    CHECK_EQUAL(LIBRARY_VIEW_IDLE, discovery_screen_state(&discovery));
    tick();
    CHECK_EQUAL(LIBRARY_VIEW_IDLE, discovery_screen_state(&discovery));
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void browse_filters_search_only_when_the_selection_changes(void)
{
    start();
    discovery_screen_options(&discovery, browse_root_query(BROWSE_ALL_SONGS));
    pick_filters_from_options();
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
    CHECK_EQUAL(LIBRARY_VIEW_IDLE, discovery_screen_state(&discovery));

    pick_filters_from_options();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
    CHECK_EQUAL(0, discovery.query.artist);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    uint16_t count = discovery_screen_order(&discovery).count;
    CHECK(count > 0);
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(count, discovery_screen_order(&discovery).count);
}

static void artist_album_and_genre_filters_can_be_selected_and_cleared(void)
{
    for (int filter = 0; filter < 3; filter++) {
        start();
        open_filters();
        for (int step = 0; step < filter; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_PICKER, discovery.mode);
        CHECK(discovery.model.count(&discovery) > 1);
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
        uint16_t selected = filter == 0   ? discovery.query.artist
                            : filter == 1 ? discovery.query.album
                                          : discovery.query.genre;
        CHECK_EQUAL(0, selected);
        for (int step = 0; step < filter; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_PICKER, discovery.mode);
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        selected = filter == 0   ? discovery.query.artist
                   : filter == 1 ? discovery.query.album
                                 : discovery.query.genre;
        CHECK_EQUAL(LIBRARY_NONE, selected);
        key(KEY_BACK, KEY_GESTURE_PRESS);
        complete();
        CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    }
}

static void year_and_duration_filters_apply_numeric_entries(void)
{
    for (int filter = 3; filter <= 6; filter++) {
        start();
        open_filters();
        for (int step = 0; step < filter; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
        for (int step = 0; step < 4; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
        key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
        CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
        uint32_t actual = filter == 3   ? discovery.query.year_min
                          : filter == 4 ? discovery.query.year_max
                          : filter == 5 ? discovery.query.duration_min_ms
                                        : discovery.query.duration_max_ms;
        CHECK_EQUAL(filter <= 4 ? 42 : 42 * 60000, actual);
    }
}

static void every_sort_choice_and_direction_survives_a_rebuild(void)
{
    for (int sort = 0; sort <= 6; sort++) {
        start();
        explore();
        key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_SORT, discovery.mode);
        for (int step = 0; step < sort; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        complete();
        CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
        if (sort < 6) {
            CHECK_EQUAL(sort, discovery.query.sort);
        } else {
            CHECK(discovery.query.descending);
        }
    }
}

static void finish_tag_change(void)
{
    for (int step = 0; step < 2000 && discovery.mode != DISCOVERY_TAGS; step++) {
        tick();
    }
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
}

static void tag_creation_rename_and_deletion_update_the_list(void)
{
    start();
    discovery_screen_tags(&discovery, LIBRARY_NONE);
    tick();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish_tag_change();
    CHECK_EQUAL(2, discovery.model.count(&discovery));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_ACTIONS, discovery.mode);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    key(KEY_MENU, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish_tag_change();
    CHECK(strstr(discovery.model.label(&discovery, 1), "b") != NULL);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_ACTIONS, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_DELETE, discovery.mode);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    finish_tag_change();
    CHECK_EQUAL(1, discovery.model.count(&discovery));
}

static void personal_tag_filters_only_keep_assigned_tracks(void)
{
    start();
    discovery_screen_tags(&discovery, 0);
    tick();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    finish_tag_change();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    for (int step = 0; step < 2000; step++) {
        tick();
    }
    open_filters();
    for (int step = 0; step < 7; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_TAG_FILTER, discovery.mode);
    CHECK_EQUAL(2, discovery.model.count(&discovery));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(1, discovery.required_tags);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    complete();
    TrackOrderSource order = discovery_screen_order(&discovery);
    CHECK_EQUAL(1, order.count);
    uint16_t track = LIBRARY_NONE;
    CHECK(order.read(order.context, 0, 1, &track));
    CHECK_EQUAL(0, track);
}

static void result_actions_expose_the_selected_tracks_information(void)
{
    start();
    explore();
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    tick();
    CHECK_EQUAL(DISCOVERY_ACTIONS, discovery.mode);
    CHECK(strcmp(i18n_text(STR_BUTTON_TRACK_ACTIONS), discovery.screen.title) == 0);
    static const StringId actions[] = {STR_PLAY_NEXT, STR_ADD_TO_UP_NEXT, STR_TRACK_INFO,
                                       STR_PERSONAL_TAGS};
    CHECK_EQUAL(4, discovery.model.count(&discovery));
    for (int row = 0; row < 4; row++) {
        CHECK(strcmp(i18n_text(actions[row]), discovery.model.label(&discovery, row)) == 0);
    }
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_INFO, discovery.mode);
    CHECK_EQUAL(11, discovery.model.count(&discovery));
    for (int row = 0; row < 11; row++) {
        discovery.list.top = row;
        tick();
        CHECK(discovery.model.label(&discovery, row) != NULL);
    }
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
}

static void draw_current_screen(void)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    discovery.screen.draw(&discovery, &canvas);
}

static void check_toast_on(DiscoveryMode mode, StringId message)
{
    Toast toast = {0};
    toast_show(&toast, i18n_text(message), clock_ms);
    Rect area = toast_area(&toast, &theme);
    Canvas expected = canvas_make(expected_pixels, area);
    toast_draw(&toast, &expected, &theme);
    draw_current_screen();
    CHECK(matches_expected_pixels(area));

    clock_ms += TOAST_DURATION_MS;
    tick();
    draw_current_screen();
    CHECK(!matches_expected_pixels(area));
    CHECK_EQUAL(mode, discovery.mode);
}

static void check_results_toast(StringId message)
{
    check_toast_on(DISCOVERY_RESULTS, message);
}

static void track_actions_can_start_playback_and_return_to_results(void)
{
    for (int action = 0; action < 2; action++) {
        start();
        Player player;
        player_init(&player, &fixture.library);
        Screen now_playing = {0};
        discovery.config.player = &player;
        discovery.config.now_playing = &now_playing;
        explore();
        CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_MENU, KEY_GESTURE_PRESS).type);
        if (BOARD_INPUT_HAS_WHEEL) {
            CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
            key(KEY_BACK, KEY_GESTURE_PRESS);
        }
        CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
        uint16_t expected = LIBRARY_NONE;
        TrackOrderSource order = discovery_screen_order(&discovery);
        CHECK(order.read(order.context, 0, 1, &expected));
        key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
        CHECK_EQUAL(DISCOVERY_ACTIONS, discovery.mode);
        for (int step = 0; step < action; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
        CHECK(player_status(&player).has_track);
        CHECK_EQUAL(expected, player_status(&player).track);
        check_results_toast(STR_PLAYING);
        if (!BOARD_INPUT_HAS_WHEEL) {
            ScreenAction open_now_playing = key(KEY_MENU, KEY_GESTURE_PRESS);
            CHECK_EQUAL(SCREEN_ACTION_PUSH, open_now_playing.type);
            CHECK(open_now_playing.target == &now_playing);
            CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
        }
    }
}

static void out_of_range_year_is_rejected_without_changing_the_filter(void)
{
    start();
    open_filters();
    for (int step = 0; step < 3; step++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    for (int digit = 0; digit < 6; digit++) {
        key(KEY_PLAY, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(DISCOVERY_NOTICE, discovery.mode);
    CHECK_EQUAL(0, discovery.query.year_min);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_FILTERS, discovery.mode);
}

static void a_tag_write_failure_shows_a_notice_without_creating_the_tag(void)
{
    start();
    discovery_screen_tags(&discovery, LIBRARY_NONE);
    tick();
    fake_hal_fail_music_writes(true);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    for (int step = 0; step < 2000 && discovery.mode != DISCOVERY_NOTICE; step++) {
        tick();
    }
    CHECK_EQUAL(DISCOVERY_NOTICE, discovery.mode);
    fake_hal_fail_music_writes(false);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_TAGS, discovery.mode);
    CHECK_EQUAL(1, discovery.model.count(&discovery));
}

static void track_actions_enqueue_without_interrupting_current_playback(void)
{
    for (int action = 0; action < 2; action++) {
        start();
        Player player;
        player_init(&player, &fixture.library);
        BrowseQuery single = {.kind = BROWSE_SINGLE_TRACK,
                              .group = LIBRARY_ARTISTS,
                              .subject = 0,
                              .artist = LIBRARY_NONE};
        CHECK(player_play_list(&player, single, 0, 7));
        discovery.config.player = &player;
        explore();
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        TrackOrderSource order = discovery_screen_order(&discovery);
        uint16_t expected = LIBRARY_NONE;
        CHECK(order.read(order.context, 1, 1, &expected));
        key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
        for (int step = 0; step < action; step++) {
            key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
        }
        key(KEY_PLAY, KEY_GESTURE_PRESS);
        CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
        CHECK_EQUAL(1, discovery.list.selected);
        CHECK_EQUAL(0, player_status(&player).track);
        CHECK_EQUAL(1, player.up_next.count);
        CHECK_EQUAL(expected, player.up_next.tracks[0]);
        check_results_toast(action == 0 ? STR_PLAYING_NEXT : STR_ADDED_TO_UP_NEXT);
    }
}

static void a_queue_that_changed_while_adding_says_so(void)
{
    start();
    Player player;
    player_init(&player, &fixture.library);
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    discovery.config.player = &player;
    explore();
    player.editing.stage = 1;
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    check_results_toast(STR_QUEUE_CHANGED);
}

static void play_next_on_a_songs_track_info_stays_there_and_says_so(void)
{
    start();
    Player player;
    player_init(&player, &fixture.library);
    BrowseQuery single = {
        .kind = BROWSE_SINGLE_TRACK, .group = LIBRARY_ARTISTS, .artist = LIBRARY_NONE};
    CHECK(player_play_list(&player, single, 0, 7));
    discovery.config.player = &player;
    discovery_screen_info(&discovery, 1);
    tick();
    for (int row = 1; row < discovery.model.count(&discovery); row++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_INFO, discovery.mode);
    CHECK_EQUAL(1, player.up_next.count);
    CHECK_EQUAL(1, player.up_next.tracks[0]);
    check_toast_on(DISCOVERY_INFO, STR_PLAYING_NEXT);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
}

static void check_track_info_play_next_says(void (*load)(Player *player), StringId refusal)
{
    start();
    Player player;
    player_init(&player, &fixture.library);
    load(&player);
    discovery.config.player = &player;
    discovery_screen_info(&discovery, 1);
    tick();
    for (int row = 1; row < discovery.model.count(&discovery); row++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_INFO, discovery.mode);
    check_toast_on(DISCOVERY_INFO, refusal);
}

static void play_next_on_track_info_with_a_two_sided_mixtape_loaded_says_it_is_not_available(void)
{
    check_track_info_play_next_says(tape_fixture_load, STR_TAPE_QUEUE_LOCKED);
}

static void play_next_on_track_info_with_a_cd_r_loaded_says_it_is_not_available(void)
{
    check_track_info_play_next_says(tape_fixture_load_disc, STR_DISC_QUEUE_LOCKED);
}

static void check_editor_line(Rect area, const char *text)
{
    Canvas expected = canvas_make(expected_pixels, area);
    canvas_fill_rect(&expected, area, theme.colors.background);
    label_draw(&expected, (TextStyle){theme.fonts.small, theme.colors.text_secondary, false},
               (Label){area, text});
    draw_current_screen();
    CHECK(matches_expected_pixels(area));
}

static void search_preview_waits_for_text_then_stops_after_one_match(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
    Rect line = theme_content_area(&theme);
    line.x += theme.metrics.padding;
    line.width -= 2 * theme.metrics.padding;
    line.y += theme.metrics.padding;
    line.height = theme.metrics.row_height;
    check_editor_line(line, i18n_text(BOARD_INPUT_HAS_WHEEL ? STR_SEARCH_LETTERS_WHEEL
                                                            : STR_SEARCH_LETTERS_VOLUME));
    for (int i = 0; i < 50; i++) {
        tick();
    }
    int reads = fixture.memory.reads;
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    clock_ms += 200;
    tick();
    CHECK_EQUAL(reads, fixture.memory.reads);
    clock_ms += 200;
    int services = fake_hal_audio_service_count();
    tick();
    CHECK(fake_hal_audio_service_count() > services + 1);
    CHECK(fixture.memory.reads > reads);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    CHECK_EQUAL(0, discovery.query.text[0]);
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    line.height = font_line_height(theme.fonts.small);
    line.y += 2 * theme.metrics.row_height + line.height;
    check_editor_line(line, "Army of Me");
    reads = fixture.memory.reads;
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    clock_ms += 500;
    tick();
    CHECK_EQUAL(reads, fixture.memory.reads);
    key(KEY_MENU, KEY_GESTURE_PRESS);
    clock_ms += 500;
    tick();
    CHECK_EQUAL(reads, fixture.memory.reads);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void search_preview_respects_filters_and_preserves_previous_results(void)
{
    start();
    explore();
    TrackOrderSource original = discovery_screen_order(&discovery);
    uint16_t first;
    CHECK(original.read(original.context, 0, 1, &first));
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    uint16_t album = LIBRARY_NONE;
    discovery.config.scope_accept = album_scope;
    discovery.config.scope_context = &album;
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    clock_ms += 500;
    for (int i = 0; i < 20; i++) {
        tick();
    }
    Rect line = theme_content_area(&theme);
    line.x += theme.metrics.padding;
    line.width -= 2 * theme.metrics.padding;
    line.height = font_line_height(theme.fonts.small);
    line.y += theme.metrics.padding + 2 * theme.metrics.row_height + line.height;
    check_editor_line(line, i18n_text(STR_NO_MATCHES));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_RESULTS, discovery.mode);
    TrackOrderSource restored = discovery_screen_order(&discovery);
    CHECK_EQUAL(original.count, restored.count);
    uint16_t selected;
    CHECK(restored.read(restored.context, 0, 1, &selected));
    CHECK_EQUAL(first, selected);
}

static int redraws_while_resting(int ticks)
{
    int redraws = 0;
    for (int step = 0; step < ticks; step++) {
        discovery.screen.redraw = false;
        tick();
        redraws += discovery.screen.redraw;
    }
    return redraws;
}

static void a_search_preview_asks_for_a_frame_only_when_it_changes(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
    tick();
    CHECK_EQUAL(0, redraws_while_resting(5));
    CHECK(discovery.screen.rests);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    tick();
    clock_ms += 500;
    CHECK(redraws_while_resting(20) > 0);
    CHECK_EQUAL(0, redraws_while_resting(20));
    CHECK(discovery.screen.rests);
}

static void results_rest_after_the_search_and_its_toast_end(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    discovery.screen.redraw = false;
    tick();
    CHECK(discovery.screen.redraw);
    complete();
    tick();
    CHECK(discovery.screen.rests);
    CHECK_EQUAL(0, redraws_while_resting(20));
    Player player;
    player_init(&player, &fixture.library);
    discovery.config.player = &player;
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    tick();
    discovery.screen.redraw = false;
    clock_ms += TOAST_DURATION_MS;
    tick();
    CHECK(discovery.screen.redraw);
}

static void editing_the_search_text_pauses_the_search_it_replaces(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_EDITOR, discovery.mode);
    for (int step = 0; step < 100; step++) {
        tick();
    }
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_OPTIONS, discovery.mode);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
}

static int large_reads;

static bool read_large(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    (void)context;
    (void)offset;
    large_reads++;
    memset(bytes, 0, length);
    return true;
}

static void a_search_preview_without_a_match_gives_up_before_the_whole_library(void)
{
    start();
    Library large = {
        .source = {read_large, NULL}, .content_known = true, .content_fingerprint = 1234};
    large.sections[LIBRARY_TRACKS] = (LibrarySectionInfo){0, 60000, 32, 60000};
    large.sections[LIBRARY_TITLE_ORDER] = (LibrarySectionInfo){3000000, 60000, 2, 60000};
    DiscoveryScreenConfig config = discovery.config;
    config.library = &large;
    discovery_screen_init(&discovery, config);
    discovery.query.duration_min_ms = 60000;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), true);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    clock_ms += 500;
    large_reads = 0;
    for (int step = 0; step < 1000; step++) {
        tick();
    }
    CHECK(large_reads >= 2048);
    int reads = large_reads;
    for (int step = 0; step < 100; step++) {
        tick();
    }
    CHECK_EQUAL(reads, large_reads);
    Rect line = theme_content_area(&theme);
    line.x += theme.metrics.padding;
    line.width -= 2 * theme.metrics.padding;
    line.height = font_line_height(theme.fonts.small);
    line.y += theme.metrics.padding + 2 * theme.metrics.row_height + line.height;
    check_editor_line(line, "");
}

static void search_progress_cancel_failure_and_results_draw_distinct_states(void)
{
    static Color previous[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    draw_current_screen();
    memcpy(previous, pixels, sizeof previous);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(LIBRARY_VIEW_CANCELLED, discovery_screen_state(&discovery));
    draw_current_screen();
    CHECK(memcmp(previous, pixels, sizeof previous) != 0);
    memcpy(previous, pixels, sizeof previous);
    refuse_writes = true;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_WRITE_FAILED, discovery_screen_state(&discovery));
    draw_current_screen();
    CHECK(memcmp(previous, pixels, sizeof previous) != 0);
    memcpy(previous, pixels, sizeof previous);
    refuse_writes = false;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    draw_current_screen();
    CHECK(memcmp(previous, pixels, sizeof previous) != 0);
    memcpy(previous, pixels, sizeof previous);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    draw_current_screen();
    CHECK(memcmp(previous, pixels, sizeof previous) != 0);
}

static void active_filters_change_the_results_summary(void)
{
    static Color unfiltered[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    start();
    explore();
    draw_current_screen();
    memcpy(unfiltered, pixels, sizeof unfiltered);
    key(KEY_MENU, KEY_GESTURE_LONG_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    complete();
    CHECK_EQUAL(0, discovery.query.artist);
    draw_current_screen();
    CHECK(memcmp(unfiltered, pixels, sizeof unfiltered) != 0);
}

static void every_active_constraint_is_visible_in_the_results_summary(void)
{
    static Color unfiltered[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    start();
    explore();
    draw_current_screen();
    memcpy(unfiltered, pixels, sizeof unfiltered);
    LibraryViewConfig original = discovery.query;
    for (int filter = 0; filter < 8; filter++) {
        discovery.query = original;
        discovery.required_tags = 0;
        switch (filter) {
        case 0:
            discovery.query.artist = 0;
            break;
        case 1:
            discovery.query.album = 0;
            break;
        case 2:
            discovery.query.genre = 0;
            break;
        case 3:
            discovery.query.year_min = 1;
            break;
        case 4:
            discovery.query.year_max = 2025;
            break;
        case 5:
            discovery.query.duration_min_ms = 60000;
            break;
        case 6:
            discovery.query.duration_max_ms = 120000;
            break;
        case 7:
            discovery.required_tags = 1;
            break;
        }
        draw_current_screen();
        CHECK(memcmp(unfiltered, pixels, sizeof unfiltered) != 0);
    }
    discovery.query = original;
    discovery.required_tags = 0;
    strcpy(discovery.query.text, "find");
    draw_current_screen();
    CHECK(memcmp(unfiltered, pixels, sizeof unfiltered) != 0);
}

static void a_search_with_no_matches_displays_an_empty_state(void)
{
    static Color results[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    start();
    explore();
    draw_current_screen();
    memcpy(results, pixels, sizeof results);
    discovery.query.year_min = UINT16_MAX;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    draw_current_screen();
    CHECK(memcmp(results, pixels, sizeof results) != 0);
}

static void playback_without_a_player_fails_without_losing_search_results(void)
{
    start();
    explore();
    uint16_t count = discovery_screen_order(&discovery).count;
    CHECK(count > 0);
    CHECK(discovery.config.player == NULL);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    discovery_playback_step(&discovery, 0);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(count, discovery_screen_order(&discovery).count);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void autoplay_of_an_empty_search_does_not_request_playback(void)
{
    start();
    discovery.query.year_min = UINT16_MAX;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    complete();
    CHECK_EQUAL(0, discovery_screen_order(&discovery).count);
    discovery.auto_play = true;
    discovery_playback_step(&discovery, 0);
    CHECK(!discovery.auto_play);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void autoplay_waits_for_a_search_and_stops_if_it_is_cancelled(void)
{
    start();
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    discovery.auto_play = true;
    discovery_playback_step(&discovery, 0);
    CHECK(discovery.auto_play);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    discovery_screen_cancel(&discovery);
    discovery_playback_step(&discovery, 0);
    CHECK(!discovery.auto_play);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void cancelling_a_play_request_clears_it_without_starting_audio(void)
{
    start();
    explore();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    discovery.auto_play = true;
    discovery_playback_cancel(&discovery);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK(!discovery.auto_play);
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, fake_hal_audio_play_count());
}

static void playing_a_discovery_result_starts_the_selected_track(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    discovery.config.player = &playback_player;
    explore();
    TrackOrderSource source = discovery_screen_order(&discovery);
    uint16_t selected = LIBRARY_NONE;
    CHECK(source.read(source.context, 1, 1, &selected));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    for (uint32_t step = 0; step < 10000 && discovery.request != DISCOVERY_REQUEST_NONE; step++) {
        discovery_playback_step(&discovery, step);
    }
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    PlayerStatus status = player_status(&playback_player);
    CHECK(status.has_track);
    CHECK_EQUAL(selected, status.track);
    CHECK_EQUAL(PLAYER_PLAYING, status.state);
    CHECK(fake_hal_audio_play_count() > 0);
}

static void the_highlight_is_on_the_played_result_when_the_list_is_built_again(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    discovery.config.player = &playback_player;
    explore();
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    key(KEY_BACK, KEY_GESTURE_PRESS);
    CHECK_EQUAL(0, discovery.list.selected);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    for (uint32_t step = 0; step < 10000 && discovery.request != DISCOVERY_REQUEST_NONE; step++) {
        discovery_playback_step(&discovery, step);
    }
    static DiscoveryScreen other;
    discovery_screen_init(&other, discovery.config);
    discovery_screen_reload(&discovery);
    complete();
    tick();
    CHECK_EQUAL(2, discovery.list.selected);
}

static void cancelling_a_stored_order_write_allows_a_later_retry(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    discovery.config.player = &playback_player;
    explore();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    fake_hal_set_microseconds_per_read(2100);
    discovery_playback_step(&discovery, 0);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery.request);
    discovery_playback_cancel(&discovery);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(0, fake_hal_audio_play_count());
    fake_hal_set_microseconds_per_read(0);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    for (uint32_t step = 0; step < 10000 && discovery.request != DISCOVERY_REQUEST_NONE; step++) {
        discovery_playback_step(&discovery, step);
    }
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK(player_status(&playback_player).has_track);
    CHECK(fake_hal_audio_play_count() > 0);
}

static void a_failed_order_write_keeps_the_current_track_playing(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    CHECK(player_play_list(&playback_player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    PlayerStatus before = player_status(&playback_player);
    CHECK(before.has_track);
    discovery.config.player = &playback_player;
    explore();
    fake_hal_fail_file_writes(PLAYER_ORDER_PATH);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    for (uint32_t step = 0; step < 10000 && discovery.request != DISCOVERY_REQUEST_NONE; step++) {
        discovery_playback_step(&discovery, step);
    }
    fake_hal_fail_file_writes(NULL);
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    PlayerStatus after = player_status(&playback_player);
    CHECK(after.has_track);
    CHECK_EQUAL(before.track, after.track);
    CHECK_EQUAL(PLAYER_PLAYING, after.state);
}

static void descending_all_songs_reverses_the_index_and_keeps_its_letters(void)
{
    start();
    LibrarySectionInfo titles = fixture.library.sections[LIBRARY_TITLE_ORDER];
    LibrarySectionInfo tracks = fixture.library.sections[LIBRARY_TRACKS];
    for (uint32_t i = 0; i < titles.count; i++) {
        fixture.bytes[titles.offset + i * titles.record_size] = (uint8_t)i;
        fixture.bytes[tracks.offset + i * tracks.record_size + 22] = (uint8_t)('a' + i);
    }
    discovery.query.sort = LIBRARY_VIEW_SORT_TITLE;
    discovery.query.descending = true;
    explore();
    TrackOrderSource source = discovery_screen_order(&discovery);
    uint16_t first;
    CHECK(source.read(source.context, 0, 1, &first));
    CHECK_EQUAL(titles.count - 1, first);
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + first, discovery.model.section(&discovery, 0));
}

static void name_sorted_results_and_pickers_offer_sections(void)
{
    start();
    discovery.query.sort = LIBRARY_VIEW_SORT_TITLE;
    explore();
    CHECK(discovery.model.section != NULL);
    if (discovery.model.section != NULL) {
        CHECK_EQUAL(LIST_SECTION_FIRST_LETTER, discovery.model.section(&discovery, 0));
    }
    CHECK(discovery.model.sections != NULL);
    if (discovery.model.sections != NULL) {
        CHECK_EQUAL(8, discovery.model.sections(&discovery, 0).end);
    }
}

static void play_all_stores_album_order_and_restores_the_same_queue(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    player_set_shuffle(&playback_player, SHUFFLE_SONGS, 17);
    discovery.config.player = &playback_player;
    BrowseQuery source = browse_root_query(BROWSE_GROUP_ALBUMS);
    source.subject = 3;
    discovery_screen_albums(&discovery, source);
    CHECK_EQUAL(2, discovery.model.count(&discovery));
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(DISCOVERY_REQUEST_ALBUMS, discovery.request);
    for (uint32_t step = 0; step < 1000 && discovery.request != DISCOVERY_REQUEST_NONE; step++) {
        discovery_playback_step(&discovery, step);
    }
    CHECK_EQUAL(DISCOVERY_REQUEST_NONE, discovery.request);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&playback_player).state);
    CHECK_EQUAL(5, player_status(&playback_player).track);
    CHECK(player_save(&playback_player));
    player_init(&playback_player, &fixture.library);
    CHECK(player_restore(&playback_player, true));
    CHECK_EQUAL(5, player_status(&playback_player).track);
    uint16_t tracks[4] = {0};
    CHECK(track_order_read(&playback_player.storage.order, 0, 4, tracks));
    static const uint16_t EXPECTED[] = {5, 6, 2, 3};
    for (int index = 0; index < 4; index++) {
        CHECK_EQUAL(EXPECTED[index], tracks[index]);
    }
}

static void cancelling_album_preparation_keeps_the_current_queue(void)
{
    start();
    fake_hal_add_file(PLAYER_SESSION_PATH, NULL, 4096);
    player_init(&playback_player, &fixture.library);
    player_restore(&playback_player, true);
    CHECK(player_play_list(&playback_player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    PlayerStatus before = player_status(&playback_player);
    discovery.config.player = &playback_player;
    BrowseQuery source = browse_root_query(BROWSE_GROUP_ALBUMS);
    source.subject = 3;
    discovery_screen_albums(&discovery, source);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK(discovery.shuffle_albums);
    discovery_playback_step(&discovery, 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    discovery_playback_cancel(&discovery);
    CHECK_EQUAL(before.track, player_status(&playback_player).track);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&playback_player).state);
}

static int group_options_opened;

static void record_group_options(DiscoveryScreen *screen)
{
    (void)screen;
    group_options_opened++;
}

static void group_actions_play_toggle_favorite_open_options_and_back_out_safely(void)
{
    start();
    fake_hal_add_file(FAVORITES_STORE_PATH, NULL, FAVORITES_FILE_CAPACITY);
    player_init(&playback_player, &fixture.library);
    FavoritesStore favorites = {0};
    favorites_store_load(&favorites, &fixture.library);
    Toast toast = {0};
    Screen now_playing = {.title = "Now Playing"};
    group_options_opened = 0;
    discovery.config.player = &playback_player;
    discovery.config.now_playing = &now_playing;
    discovery.config.favorites = &favorites;
    discovery.config.toast = &toast;
    discovery.config.open_group_options = record_group_options;
    discovery.config.scope_title = "Back In Black";

    BrowseQuery album_tracks;
    BrowseItem album = {.kind = BROWSE_ITEM_ALBUM, .group = LIBRARY_ALBUMS, .index = 0};
    CHECK(browse_child(browse_root_query(BROWSE_ALBUMS), album, &album_tracks));
    DiscoveryGroupMenu menu = {
        .query = album_tracks,
        .album = 0,
        .actions = {DISCOVERY_GROUP_PLAY_LIST, DISCOVERY_GROUP_FAVORITE, DISCOVERY_GROUP_OPTIONS},
        .count = 3};

    discovery_screen_group_actions(&discovery, menu);
    tick();
    CHECK_EQUAL(DISCOVERY_GROUP_ACTIONS, discovery.mode);
    CHECK_EQUAL(3, discovery.model.count(&discovery));
    CHECK(strcmp(i18n_text(STR_PLAY), discovery.model.label(&discovery, 0)) == 0);
    CHECK(strcmp(i18n_text(STR_ADD_TO_FAVORITE_PLAYLIST), discovery.model.label(&discovery, 1)) ==
          0);
    CHECK(strcmp(i18n_text(STR_VIEW_OPTIONS), discovery.model.label(&discovery, 2)) == 0);
    CHECK(!discovery.model.opens(&discovery, 0));
    CHECK(!discovery.model.opens(&discovery, 1));
    CHECK(discovery.model.opens(&discovery, 2));

    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK(!player_status(&playback_player).has_track);
    CHECK(!favorites_store_contains_album(&favorites, 0));
    CHECK_EQUAL(0, group_options_opened);

    discovery_screen_group_actions(&discovery, menu);
    tick();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_PLAY, KEY_GESTURE_PRESS).type);
    CHECK(favorites_store_contains_album(&favorites, 0));
    CHECK(strcmp(i18n_text(STR_FAVORITE_ADDED), toast.text) == 0);
    CHECK(!player_status(&playback_player).has_track);

    discovery_screen_group_actions(&discovery, menu);
    tick();
    CHECK(strcmp(i18n_text(STR_REMOVE_FROM_FAVORITE_PLAYLIST),
                 discovery.model.label(&discovery, 1)) == 0);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_NONE, key(KEY_PLAY, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(1, group_options_opened);
    CHECK(!player_status(&playback_player).has_track);

    discovery_screen_group_actions(&discovery, menu);
    tick();
    ScreenAction played = key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, played.type);
    CHECK(played.target == &now_playing);
    CHECK(player_status(&playback_player).has_track);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&playback_player).state);
}

static void working_search_holds_one_work_file_open_per_step_batch_and_closes_it(void)
{
    start();
    discovery.config.scratch = (BuilderScratch){0};
    discovery.query.sort = LIBRARY_VIEW_SORT_ARTIST;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    int opens = fake_hal_file_open_count();
    complete();
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK(fake_hal_file_open_count() <= opens + 4);
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    fake_hal_set_microseconds_per_read(3000);
    tick();
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, discovery_screen_state(&discovery));
    CHECK_EQUAL(0, fake_hal_open_files());
    discovery_screen_cancel(&discovery);
    CHECK_EQUAL(0, fake_hal_open_files());
    fake_hal_set_microseconds_per_read(1);
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(working_search_holds_one_work_file_open_per_step_batch_and_closes_it),
        TEST_CASE(name_sorted_results_and_pickers_offer_sections),
        TEST_CASE(group_actions_play_toggle_favorite_open_options_and_back_out_safely),
        TEST_CASE(descending_all_songs_reverses_the_index_and_keeps_its_letters),
        TEST_CASE(a_menu_open_when_a_search_ends_keeps_its_highlight),
        TEST_CASE(scrolling_results_reads_each_page_of_rows_once),
        TEST_CASE(a_letter_jump_keeps_one_file_open_and_feeds_the_audio),
        TEST_CASE(a_queue_that_changed_while_adding_says_so),
        TEST_CASE(a_search_preview_asks_for_a_frame_only_when_it_changes),
        TEST_CASE(results_rest_after_the_search_and_its_toast_end),
        TEST_CASE(editing_the_search_text_pauses_the_search_it_replaces),
        TEST_CASE(a_search_preview_without_a_match_gives_up_before_the_whole_library),
        TEST_CASE(play_all_stores_album_order_and_restores_the_same_queue),
        TEST_CASE(cancelling_album_preparation_keeps_the_current_queue),
        TEST_CASE(every_active_constraint_is_visible_in_the_results_summary),
        TEST_CASE(a_search_with_no_matches_displays_an_empty_state),
        TEST_CASE(playback_without_a_player_fails_without_losing_search_results),
        TEST_CASE(autoplay_of_an_empty_search_does_not_request_playback),
        TEST_CASE(autoplay_waits_for_a_search_and_stops_if_it_is_cancelled),
        TEST_CASE(cancelling_a_play_request_clears_it_without_starting_audio),
        TEST_CASE(playing_a_discovery_result_starts_the_selected_track),
        TEST_CASE(the_highlight_is_on_the_played_result_when_the_list_is_built_again),
        TEST_CASE(cancelling_a_stored_order_write_allows_a_later_retry),
        TEST_CASE(a_failed_order_write_keeps_the_current_track_playing),
        TEST_CASE(play_next_on_a_songs_track_info_stays_there_and_says_so),
        TEST_CASE(play_next_on_track_info_with_a_two_sided_mixtape_loaded_says_it_is_not_available),
        TEST_CASE(play_next_on_track_info_with_a_cd_r_loaded_says_it_is_not_available),
        TEST_CASE(search_preview_waits_for_text_then_stops_after_one_match),
        TEST_CASE(search_preview_respects_filters_and_preserves_previous_results),
        TEST_CASE(search_progress_cancel_failure_and_results_draw_distinct_states),
        TEST_CASE(active_filters_change_the_results_summary),
        TEST_CASE(track_actions_enqueue_without_interrupting_current_playback),
        TEST_CASE(track_actions_can_start_playback_and_return_to_results),
        TEST_CASE(out_of_range_year_is_rejected_without_changing_the_filter),
        TEST_CASE(a_tag_write_failure_shows_a_notice_without_creating_the_tag),
        TEST_CASE(tag_creation_rename_and_deletion_update_the_list),
        TEST_CASE(personal_tag_filters_only_keep_assigned_tracks),
        TEST_CASE(result_actions_expose_the_selected_tracks_information),
        TEST_CASE(untouched_browse_options_pop_without_starting_a_search),
        TEST_CASE(browse_filters_search_only_when_the_selection_changes),
        TEST_CASE(artist_album_and_genre_filters_can_be_selected_and_cleared),
        TEST_CASE(year_and_duration_filters_apply_numeric_entries),
        TEST_CASE(every_sort_choice_and_direction_survives_a_rebuild),
        TEST_CASE(backing_out_of_a_deferred_replacement_never_restores_stale_results),
        TEST_CASE(cancelling_a_deferred_replacement_never_exposes_the_previous_order),
        TEST_CASE(leaving_home_during_tag_loading_cannot_republish_an_old_order),
        TEST_CASE(a_cancelled_deferred_replacement_can_start_a_fresh_search),
        TEST_CASE(finishing_tag_loading_applies_the_new_filters_without_publishing_old_results),
        TEST_CASE(search_owns_menu_and_wake_without_changing_playback),
        TEST_CASE(playing_results_exposes_the_exact_transformed_order),
        TEST_CASE(selecting_a_sort_rebuilds_and_keeps_the_original_selected_track),
        TEST_CASE(filter_choices_change_the_query_and_reset_removes_every_constraint),
        TEST_CASE(cancellation_and_failed_reads_do_not_offer_a_playable_partial_list),
        TEST_CASE(options_back_and_background_cancellation_keep_a_completed_selection),
        TEST_CASE(results_left_open_under_options_come_back_after_a_reload),
        TEST_CASE(deferred_tag_initialization_remains_a_pending_search),
        TEST_CASE(search_work_stops_at_the_clock_budget_and_services_audio),
        TEST_CASE(source_scope_is_combined_with_filters_and_survives_reset),
        TEST_CASE(personal_tag_filters_are_intersected_with_the_source_scope),
        TEST_CASE(a_view_save_failure_keeps_the_options_hint_and_results_available),
        TEST_CASE(metadata_rows_expose_fields_and_a_full_width_path),
        TEST_CASE(results_under_track_info_opened_from_elsewhere_come_back_when_it_is_left),
        TEST_CASE(the_path_of_an_internal_song_is_shown_without_the_drive_marker),
        TEST_CASE(a_title_that_starts_with_a_number_stays_in_order_after_a_right_to_left_label),
        TEST_CASE(personal_tag_management_does_not_assign_a_nonexistent_track),
        TEST_CASE(reinitializing_the_same_screen_discards_the_previous_volume_work),
        TEST_CASE(cancelling_a_search_entry_returns_to_its_caller),
        TEST_CASE(text_entry_rejects_overflow_and_erases_whole_utf8_characters),
        TEST_CASE(native_layouts_keep_editor_hints_and_rows_inside_every_orientation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
