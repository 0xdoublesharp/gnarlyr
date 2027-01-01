#include <string.h>

#include "browse_screen.h"
#include "browse_sections.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/display.h"
#include "screens/playing_work.h"
#include "settings/settings.h"
#include "tape_fixture.h"
#include "test_pack.h"
#include "text_spy.h"

static FixtureLibrary fixture;
static BrowsePool pool;

static BrowseScreen *open_with_theme(BrowseQuery query, const Theme *theme)
{
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &fixture.library,
                                               .theme = theme,
                                               .section = browse_sections_at,
                                               .sections = browse_sections_range});
    Screen *screen = browse_pool_open(&pool, 0, query);
    screen->enter(screen->context, 0);
    return screen->context;
}

static BrowseScreen *opened(BrowseQuery query)
{
    fixture_library_open(&fixture);
    return open_with_theme(query, &BOARD_THEME);
}

static void add_song_rows(uint16_t count)
{
    Library *library = fixture_library_open(&fixture);
    LibrarySectionInfo *order = &library->sections[LIBRARY_TITLE_ORDER];
    order->offset = fixture.size;
    order->count = order->music = count;
    for (uint16_t row = 0; row < count; row++) {
        fixture.bytes[fixture.size + 2u * row] = (uint8_t)(row % FIXTURE_TRACKS);
        fixture.bytes[fixture.size + 2u * row + 1u] = 0;
    }
    fixture.memory.size += 2u * count;
    library->size = fixture.memory.size;
}

static bool song_row_has_ink(Canvas *canvas, const Theme *theme, int row)
{
    int height = theme->metrics.row_height;
    int top = theme->metrics.header_height + row * height;
    for (int y = top + 2; y < top + height - 2; y++) {
        for (int x = theme->metrics.padding; x < 100; x++) {
            if (canvas_pixel_at(canvas, x, y) == theme->colors.text) {
                return true;
            }
        }
    }
    return false;
}

static void small_portrait_draws_fourteen_cached_song_rows(void)
{
    static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    default_theme_set_text_size(&theme, TEXT_SIZE_SMALL);
    add_song_rows(20);
    BrowseScreen *browse = open_with_theme(browse_root_query(BROWSE_ALL_SONGS), &theme);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    browse->screen.draw(browse, &canvas);
    CHECK_EQUAL(14, browse->list.visible_rows);
    CHECK(song_row_has_ink(&canvas, &theme, 13));
    CHECK(!song_row_has_ink(&canvas, &theme, 14));
}

static int section_at(const BrowseScreen *browse, int index)
{
    return browse->model.section(browse->model.context, index);
}

static void all_songs_sections_follow_stored_initials_and_hidden_positions(void)
{
    add_song_rows(2);
    LibrarySectionInfo tracks = fixture.library.sections[LIBRARY_TRACKS];
    fixture.bytes[tracks.offset + 22] = 'l';
    fixture.bytes[tracks.offset + tracks.record_size + 22] = 'z';
    BrowseScreen *songs = open_with_theme(browse_root_query(BROWSE_ALL_SONGS), &BOARD_THEME);
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'l' - 'a', section_at(songs, 0));
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'z' - 'a', section_at(songs, 1));
    LibraryHidden hidden = {.count = 1, .tracks = {0}, .titles = {0}};
    fixture.library.hidden = &hidden;
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'z' - 'a', section_at(songs, 0));
    fixture.library.hidden = NULL;
}

static void genre_album_rows_reuse_the_cursor_without_reusing_an_artist_row(void)
{
    BrowseQuery artists = browse_root_query(BROWSE_ARTISTS);
    artists.genre_plus_one = 2;
    BrowseScreen *browse = opened(artists);
    BrowseItem artist;
    CHECK(browse_screen_item(browse, 0, &artist));
    CHECK_EQUAL(BROWSE_ITEM_GROUP, artist.kind);
    BrowseQuery albums;
    CHECK(browse_child(artists, artist, &albums));
    browse->query = albums;
    browse->count = browse_count(&fixture.library, albums);
    CHECK_EQUAL(2, browse->count);
    BrowseItem item;
    CHECK(browse_screen_item(browse, 0, &item));
    CHECK_EQUAL(BROWSE_ITEM_ALBUM, item.kind);
    CHECK(browse_screen_item(browse, 1, &item));
    int reads = fixture.memory.reads;
    CHECK(browse_screen_item(browse, 1, &item));
    CHECK_EQUAL(reads, fixture.memory.reads);
    CHECK(!browse_screen_item(browse, 2, &item));
}

static void albums_are_lettered_by_their_sort_key(void)
{
    BrowseScreen *albums = opened(browse_root_query(BROWSE_ALBUMS));
    CHECK(albums->model.section != NULL);
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'b' - 'a', section_at(albums, 0));
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'b' - 'a', section_at(albums, 1));
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 'h' - 'a', section_at(albums, 2));
    CHECK_EQUAL(LIST_SECTION_FIRST_LETTER + 't' - 'a', section_at(albums, 4));
}

static void lettered_lists_never_go_backwards(void)
{
    static const BrowseKind LETTERED[] = {BROWSE_ARTISTS, BROWSE_ALBUM_ARTISTS, BROWSE_GENRES,
                                          BROWSE_ALBUMS, BROWSE_ALL_SONGS};
    for (size_t kind = 0; kind < sizeof LETTERED / sizeof LETTERED[0]; kind++) {
        BrowseScreen *browse = opened(browse_root_query(LETTERED[kind]));
        CHECK(browse->model.section != NULL);
        for (int index = 1; index < (int)browse->count; index++) {
            CHECK(section_at(browse, index - 1) <= section_at(browse, index));
        }
    }
}

static void album_tracks_have_no_letters(void)
{
    BrowseQuery tracks = {.kind = BROWSE_ALBUM_TRACKS,
                          .group = LIBRARY_ARTISTS,
                          .subject = 0,
                          .artist = LIBRARY_NONE};
    CHECK_EQUAL(0, browse_sections_range(opened(tracks), 0).end);
}

static void folder_names_offer_sections_without_reordering_tracks(void)
{
    BrowseScreen *folders = opened(browse_root_query(BROWSE_FOLDER));
    ListSections sections = browse_sections_range(folders, 0);
    CHECK_EQUAL(0, sections.first);
    CHECK(sections.end > 0);
    for (int index = 1; index < sections.end; index++) {
        CHECK(section_at(folders, index - 1) <= section_at(folders, index));
    }
}

static void an_appended_favorite_playlist_has_its_own_sorted_run(void)
{
    BrowseScreen *playlists = opened(browse_root_query(BROWSE_PLAYLISTS));
    uint32_t stored = playlists->count;
    LibraryExtraPlaylist extra = {.name = "A favorite", .playlist = (uint16_t)stored, .count = 1};
    fixture.library.extra = &extra;
    playlists->count = browse_count(&fixture.library, playlists->query);
    CHECK_EQUAL(stored + 1, playlists->count);
    CHECK_EQUAL(stored, browse_sections_range(playlists, 0).end);
    CHECK_EQUAL(stored, browse_sections_range(playlists, (int)stored).first);
}

static void numbered_files_do_not_become_single_item_letter_runs(void)
{
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = 2;
    BrowseScreen *files = opened(query);
    CHECK_EQUAL(0, browse_sections_range(files, 0).end);
}

static void name_ordered_files_are_one_letter_run(void)
{
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = 2;
    BrowseScreen *files = opened(query);
    LibrarySectionInfo folders = fixture.library.sections[LIBRARY_FOLDERS];
    fixture.bytes[folders.offset + 2 * folders.record_size + 14] = LIBRARY_FOLDER_NAMED;
    CHECK_EQUAL(LIBRARY_OK,
                library_open(&fixture.library, memory_source(&fixture.memory), fixture.size));
    LibraryFolder folder;
    CHECK(library_read_folder(&fixture.library, 2, &folder));
    CHECK(folder.track_count > 1);
    int last = folder.subfolder_count + folder.track_count - 1;
    ListSections sections = browse_sections_range(files, last);
    CHECK_EQUAL(folder.subfolder_count, sections.first);
    CHECK_EQUAL(last + 1, sections.end);
}

static void section_ranges_cover_each_root_list_contract(void)
{
    static const BrowseKind WHOLE_LIST[] = {BROWSE_ARTISTS, BROWSE_ALBUM_ARTISTS, BROWSE_ALBUMS,
                                            BROWSE_ALL_SONGS, BROWSE_GENRES};
    for (size_t index = 0; index < sizeof WHOLE_LIST / sizeof WHOLE_LIST[0]; index++) {
        BrowseScreen *browse = opened(browse_root_query(WHOLE_LIST[index]));
        ListSections sections = browse_sections_range(browse, (int)browse->count);
        CHECK_EQUAL(0, sections.first);
        CHECK_EQUAL(browse->count, sections.end);
    }

    BrowseQuery grouped = {.kind = BROWSE_GROUP_ALBUMS, .group = LIBRARY_GENRES};
    BrowseScreen *genres = opened(grouped);
    CHECK_EQUAL(genres->count, browse_sections_range(genres, 0).end);
    grouped.group = LIBRARY_ARTISTS;
    CHECK_EQUAL(0, browse_sections_range(opened(grouped), 0).end);

    BrowseScreen *favorites = opened(browse_root_query(BROWSE_ALBUMS));
    favorites->favorites_only = true;
    CHECK_EQUAL(favorites->count, browse_sections_range(favorites, 0).end);
}

static void missing_and_spoken_folders_have_no_false_ranges(void)
{
    BrowseQuery missing = browse_root_query(BROWSE_FOLDER);
    missing.subject = LIBRARY_NONE;
    CHECK_EQUAL(0, browse_sections_range(opened(missing), 0).end);

    BrowseScreen *folders = opened(browse_root_query(BROWSE_FOLDER));
    CHECK_EQUAL(0, browse_sections_range(folders, 100000).end);
    folders->shelf_root = true;
    folders->shelf = SPOKEN_AUDIOBOOK;
    CHECK_EQUAL(0, browse_sections_range(folders, 100000).end);
}

static void invalid_levels_and_missing_favorites_return_no_screen(void)
{
    const Library *library = fixture_library_open(&fixture);
    BrowsePoolConfig config = {.library = library, .theme = &BOARD_THEME};
    browse_pool_init(&pool, config);
    BrowseQuery query = browse_root_query(BROWSE_ALBUMS);
    CHECK(browse_pool_open(&pool, -1, query) == NULL);
    CHECK(browse_pool_open(&pool, BROWSE_DEPTH, query) == NULL);
    CHECK(browse_pool_open_favorites(&pool, 0) == NULL);

    FavoritesStore favorites = {.library = library};
    config.favorites = &favorites;
    browse_pool_init(&pool, config);
    CHECK(browse_pool_open_favorites(&pool, -1) == NULL);
    CHECK(browse_pool_open_shelf(&pool, BROWSE_DEPTH, SPOKEN_AUDIOBOOK) == NULL);
}

static int song_action_row(StringId label)
{
    for (int index = 0; index < pool.song_actions.menu.config.item_count; index++) {
        if (strcmp(pool.song_actions.items[index].label, i18n_text(label)) == 0) {
            return index;
        }
    }
    return -1;
}

static Screen *manage_nothing(void *context, uint16_t track, SongManage manage)
{
    (void)context;
    (void)track;
    (void)manage;
    return NULL;
}

static void the_favourite_playlist_row_needs_a_manage_handler(void)
{
    BrowsePoolConfig config = {.library = fixture_library_open(&fixture), .theme = &BOARD_THEME};
    browse_pool_init(&pool, config);
    CHECK(browse_pool_song_actions(&pool, 0, "Song", 0) != NULL);
    CHECK(song_action_row(STR_ADD_TO_UP_NEXT) >= 0);
    CHECK_EQUAL(-1, song_action_row(STR_ADD_TO_FAVORITE_PLAYLIST));
    config.manage = manage_nothing;
    browse_pool_init(&pool, config);
    CHECK(browse_pool_song_actions(&pool, 0, "Song", 0) != NULL);
    int row = song_action_row(STR_ADD_TO_FAVORITE_PLAYLIST);
    CHECK(row >= 0);
    pool.config.manage = NULL;
    MenuItem item = pool.song_actions.items[row];
    CHECK_EQUAL(SCREEN_ACTION_POP, item.select(item.context).type);
}

static ListView *remove_action_selected(const Theme *theme, const char *label)
{
    browse_pool_init(&pool, (BrowsePoolConfig){.library = fixture_library_open(&fixture),
                                               .theme = theme,
                                               .manage = manage_nothing});
    Screen *screen = browse_pool_song_actions(&pool, 0, "Song", 0);
    int row = song_action_row(STR_ADD_TO_FAVORITE_PLAYLIST);
    CHECK(row >= 0);
    pool.song_actions.items[row].label = label;
    pool.song_actions.items[row].value = NULL;
    screen->enter(screen->context, 0);
    ListView *list = &pool.song_actions.menu.list;
    list_view_select(list, row, 0);
    return list;
}

typedef Color RowPixels[HAL_DISPLAY_SHORT_SIDE * HAL_DISPLAY_LONG_SIDE];

static void draw_action_row(RowPixels pixels, ListView *list, Rect row, uint32_t now_ms)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, list->theme->metrics.screen_width, row.height});
    list_view_draw_row(list, &canvas, list->selected, row, now_ms);
}

static bool same_pixels(const RowPixels left, const RowPixels right, Rect row, int stride)
{
    bool same = true;
    for (int y = 0; y < row.height; y++) {
        same &=
            memcmp(&left[y * stride], &right[y * stride], (size_t)row.width * sizeof left[0]) == 0;
    }
    return same;
}

static void the_remove_action_is_whole_or_scrolls_beside_a_scrollbar(const char *label)
{
    enum {
        SCROLLED_MS = 3000
    };
    static RowPixels whole, start, later;
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    ListView *list = remove_action_selected(&theme, label);
    int width = theme.metrics.screen_width;
    Rect wide = {0, 0, width, list_view_row_height(list)};
    Rect narrow = list_view_row_area(list, wide);
    draw_action_row(whole, list, wide, 0);
    draw_action_row(start, list, narrow, 0);
    draw_action_row(later, list, narrow, SCROLLED_MS);
    CHECK(same_pixels(whole, start, narrow, width) || !same_pixels(start, later, narrow, width));
}

static void large_portrait_keeps_the_whole_remove_action_readable_with_a_scrollbar(void)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return;
    }
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        i18n_detach();
        CHECK(i18n_attach(pack, size));
        the_remove_action_is_whole_or_scrolls_beside_a_scrollbar(
            test_pack_text(pack, STR_REMOVE_FROM_FAVORITE_PLAYLIST));
    }
    i18n_detach();
}

static void every_track_action_has_an_icon_and_the_file_rows_say_what_happens(void)
{
    BrowsePoolConfig config = {
        .library = fixture_library_open(&fixture), .theme = &BOARD_THEME, .manage = manage_nothing};
    browse_pool_init(&pool, config);
    CHECK(browse_pool_song_actions(&pool, 0, "Song", 0) != NULL);
    int count = pool.song_actions.menu.config.item_count;
    for (int index = 0; index < count; index++) {
        CHECK(pool.song_actions.items[index].icon != ICON_NONE);
    }
    MenuItem hide = pool.song_actions.items[song_action_row(STR_HIDE_TRACK)];
    MenuItem erase = pool.song_actions.items[count - 1];
    CHECK(strcmp(i18n_text(STR_KEEP_FILE), hide.value(hide.context)) == 0);
    CHECK(strcmp(i18n_text(STR_DELETE_FILE_ASK), erase.label) == 0);
    if (BOARD_COMPACT_DISPLAY) {
        CHECK(erase.value == NULL);
    } else {
        CHECK(erase.value != NULL);
        CHECK(strcmp(i18n_text(STR_ERASE_FROM_STORAGE), erase.value(erase.context)) == 0);
    }
    CHECK_EQUAL(LIST_ROW_DANGER_DIVIDED, erase.role);
    CHECK_EQUAL(LIST_ROW_PLAIN, hide.role);
}

static void check_queueing_says(void (*load)(Player *player), StringId refusal)
{
    static Player player;
    static const StringId ACTIONS[] = {STR_PLAY_NEXT, STR_ADD_TO_UP_NEXT};
    Toast toast = {0};
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    load(&player);
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &fixture.library,
                                               .theme = &BOARD_THEME,
                                               .player = &player,
                                               .toast = &toast});
    for (int action = 0; action < 2; action++) {
        CHECK(browse_pool_song_actions(&pool, 2, "Song", 0) != NULL);
        MenuItem item = pool.song_actions.items[song_action_row(ACTIONS[action])];
        CHECK_EQUAL(SCREEN_ACTION_POP, item.select(item.context).type);
        CHECK(strcmp(i18n_text(refusal), toast.text) == 0);
    }
}

static void queueing_a_song_with_a_two_sided_mixtape_loaded_says_it_is_not_available(void)
{
    check_queueing_says(tape_fixture_load, STR_TAPE_QUEUE_LOCKED);
}

static void queueing_a_song_with_a_cd_r_loaded_says_it_is_not_available(void)
{
    check_queueing_says(tape_fixture_load_disc, STR_DISC_QUEUE_LOCKED);
}

static Screen group_menu_stub = {.title = "Group"};
static int play_group_calls;

static Screen *record_play_group(void *context, BrowseScreen *browse)
{
    (void)context;
    (void)browse;
    play_group_calls++;
    return &group_menu_stub;
}

static void holding_an_album_or_folder_routes_to_the_group_menu_without_side_effects(void)
{
    static Player player;
    fake_hal_reset();
    fake_hal_add_file(FAVORITES_STORE_PATH, NULL, FAVORITES_FILE_CAPACITY);
    const Library *library = fixture_library_open(&fixture);
    player_init(&player, library);
    FavoritesStore favorites = {0};
    favorites_store_load(&favorites, library);
    play_group_calls = 0;

    browse_pool_init(&pool, (BrowsePoolConfig){.library = library,
                                               .theme = &BOARD_THEME,
                                               .player = &player,
                                               .favorites = &favorites,
                                               .play_group = record_play_group});
    Screen *albums = browse_pool_open(&pool, 0, browse_root_query(BROWSE_ALBUMS));
    albums->enter(albums->context, 0);
    KeyEvent hold_play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS};
    ScreenAction action = albums->handle_key(albums->context, hold_play, 10);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &group_menu_stub);
    CHECK_EQUAL(1, play_group_calls);
    CHECK(!favorites_store_contains_album(&favorites, 0));

    pool.config.play_group = NULL;
    action = albums->handle_key(albums->context, hold_play, 20);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK(!favorites_store_contains_album(&favorites, 0));

    pool.config.play_group = record_play_group;
    Screen *folders = browse_pool_open(&pool, 0, browse_root_query(BROWSE_FOLDER));
    folders->enter(folders->context, 0);
    action = folders->handle_key(folders->context, hold_play, 30);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &group_menu_stub);
    CHECK_EQUAL(2, play_group_calls);
    CHECK(!player_status(&player).has_track);
}

#if BOARD_INPUT_HAS_WHEEL
static SongManage recorded_manage;
static int recorded_manage_calls;

static Screen *record_manage(void *context, uint16_t track, SongManage manage)
{
    (void)context;
    (void)track;
    recorded_manage = manage;
    recorded_manage_calls++;
    return NULL;
}

static Screen *stub_track_screen(void *context, uint16_t track)
{
    (void)context;
    (void)track;
    return &group_menu_stub;
}

static void wheel_now_playing_actions_offer_quick_settings_and_lyrics_via_replace(void)
{
    Screen below = {.title = "Below"};
    Screen quick = {.title = "Quick Settings"};
    Screen lyrics = {.title = "Lyrics"};
    browse_pool_init(&pool, (BrowsePoolConfig){.library = fixture_library_open(&fixture),
                                               .theme = &BOARD_THEME,
                                               .info = stub_track_screen,
                                               .tags = stub_track_screen,
                                               .manage = record_manage});
    CHECK(browse_pool_song_actions(&pool, 0, "Song", 0) != NULL);
    browse_offer_skipping(&pool);
    browse_offer_folder(&pool);
    browse_offer_leaving(&pool, &below, &quick, &lyrics);

    SongActions *actions = &pool.song_actions;
    CHECK_EQUAL(SONG_ACTION_COUNT, actions->menu.config.item_count);
    CHECK(strcmp(i18n_text(STR_LEAVE_NOW_PLAYING), actions->items[0].label) == 0);
    CHECK(strcmp(i18n_text(STR_QUICK_SETTINGS), actions->items[1].label) == 0);
    CHECK(strcmp(i18n_text(STR_LYRICS), actions->items[2].label) == 0);
    CHECK(strcmp(i18n_text(STR_BUTTON_NEXT), actions->items[3].label) == 0);
    CHECK(strcmp(i18n_text(STR_BUTTON_PREVIOUS), actions->items[4].label) == 0);
    const StringId rest[] = {STR_ADD_TO_FAVORITE_PLAYLIST, STR_ADD_TO_TAPE,   STR_TRACK_INFO,
                             STR_SHOW_IN_FOLDER,           STR_PERSONAL_TAGS, STR_HIDE_TRACK,
                             STR_DELETE_FILE_ASK};
    for (size_t index = 0; index < sizeof rest / sizeof rest[0]; index++) {
        CHECK(strcmp(i18n_text(rest[index]), actions->items[5 + index].label) == 0);
    }
    CHECK(!actions->items[0].opens);
    CHECK(actions->items[1].opens);
    CHECK(actions->items[2].opens);
    for (int index = 0; index < actions->menu.config.item_count; index++) {
        CHECK(actions->items[index].icon != ICON_NONE);
    }

    ScreenAction leave = actions->items[0].select(actions->items[0].context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, leave.type);
    CHECK(leave.target == &below);
    ScreenAction open_quick = actions->items[1].select(actions->items[1].context);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, open_quick.type);
    CHECK(open_quick.target == &quick);
    ScreenAction open_lyrics = actions->items[2].select(actions->items[2].context);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, open_lyrics.type);
    CHECK(open_lyrics.target == &lyrics);

    recorded_manage_calls = 0;
    actions->menu.list.selected = SONG_ACTION_FOLDER + SONG_ACTION_WHEEL_ROWS;
    (void)browse_song_manage(&pool);
    CHECK_EQUAL(SONG_MANAGE_FOLDER, recorded_manage);

    actions->menu.list.selected = actions->menu.config.item_count - 2;
    (void)browse_song_manage(&pool);
    CHECK_EQUAL(SONG_MANAGE_HIDE, recorded_manage);

    actions->menu.list.selected = actions->menu.config.item_count - 1;
    (void)browse_song_manage(&pool);
    CHECK_EQUAL(SONG_MANAGE_ASK, recorded_manage);
    CHECK_EQUAL(3, recorded_manage_calls);

    CHECK(browse_pool_song_actions(&pool, 0, "Song", 0) != NULL);
    browse_offer_leaving(&pool, &below, NULL, NULL);
    CHECK_EQUAL(0, song_action_row(STR_LEAVE_NOW_PLAYING));
    CHECK_EQUAL(-1, song_action_row(STR_QUICK_SETTINGS));
    CHECK_EQUAL(-1, song_action_row(STR_LYRICS));
    actions->menu.list.selected = actions->menu.config.item_count - 2;
    (void)browse_song_manage(&pool);
    CHECK_EQUAL(SONG_MANAGE_HIDE, recorded_manage);
}
#endif

static BrowseScreen *open_with_settings(BrowseQuery query, const Theme *theme,
                                        const Settings *settings)
{
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &fixture.library,
                                               .theme = theme,
                                               .settings = settings,
                                               .section = browse_sections_at,
                                               .sections = browse_sections_range});
    Screen *screen = browse_pool_open(&pool, 0, query);
    screen->enter(screen->context, 0);
    return screen->context;
}

static void folders_switch_between_song_titles_and_file_names(void)
{
    fixture_library_open(&fixture);
    Settings settings = settings_defaults();
    BrowseQuery folder = browse_root_query(BROWSE_FOLDER);
    folder.subject = 2;

    BrowseScreen *titles = open_with_settings(folder, &BOARD_THEME, &settings);
    CHECK(strcmp("Hells Bells", titles->model.label(titles, 0)) == 0);
    CHECK_EQUAL(0, browse_sections_range(titles, 0).end);

    settings.folder_titles = false;
    BrowseScreen *files = open_with_settings(folder, &BOARD_THEME, &settings);
    CHECK(strcmp("1-01 - Hells Bells.flac", files->model.label(files, 0)) == 0);

    fixture_cue_library_open(&fixture);
    settings.folder_titles = true;
    BrowseQuery cue_dir = browse_root_query(BROWSE_FOLDER);
    cue_dir.subject = 2;
    BrowseScreen *cue = open_with_settings(cue_dir, &BOARD_THEME, &settings);
    CHECK(strcmp("Cue Album.flac", cue->model.label(cue, 1)) == 0);
}

static void check_loose_folder(const Settings *settings, const char *const *labels,
                               const char *letters)
{
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = FIXTURE_LOOSE_FOLDER;
    BrowseScreen *folder = open_with_settings(query, &BOARD_THEME, settings);
    ListSections sections = browse_sections_range(folder, 1);
    CHECK_EQUAL(0, sections.first);
    CHECK_EQUAL(FIXTURE_LOOSE_SONGS, sections.end);
    for (int row = 0; row < FIXTURE_LOOSE_SONGS; row++) {
        CHECK(strcmp(labels[row], folder->model.label(folder, row)) == 0);
        CHECK_EQUAL(list_section_of_key((char[]){letters[row], 0}),
                    browse_sections_at(folder, row));
    }
}

static void loose_songs_are_sorted_by_the_names_on_show(void)
{
    const char *const titles[] = {"Believe", "Hunter", "Song 2", "Waterloo"};
    const char *const files[] = {"Abba - Waterloo.mp3", "Blur - Song 2.mp3", "Cher - Believe.mp3",
                                 "Dido - Hunter.mp3"};
    fixture_loose_library_open(&fixture);
    Settings settings = settings_defaults();
    check_loose_folder(&settings, titles, "bhsw");
    settings.folder_titles = false;
    fixture.library.folder_files = true;
    check_loose_folder(&settings, files, "abcd");
}

static void loose_song_letter_jumps_stop_at_the_last_visible_title(void)
{
    Library *library = fixture_loose_library_open(&fixture);
    Settings settings = settings_defaults();
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = FIXTURE_LOOSE_FOLDER;
    BrowseItem first;
    CHECK(browse_item(library, query, 0, &first));
    LibraryHidden hidden = {.count = 1, .tracks = {first.index}, .folders = {query.subject}};
    library->hidden = &hidden;
    BrowseScreen *folder = open_with_settings(query, &BOARD_THEME, &settings);
    CHECK_EQUAL(3, folder->count);
    CHECK_EQUAL(3, browse_sections_range(folder, 1).end);
    CHECK_EQUAL(list_section_of_key("h"), browse_sections_at(folder, 0));
    CHECK_EQUAL(list_section_of_key("w"), browse_sections_at(folder, 2));
    library->hidden = NULL;
}

static bool text_spy_saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static void song_lists_draw_artist_on_second_line_when_enabled(void)
{
    static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
    fixture_library_open(&fixture);
    Settings settings = settings_defaults();
    BrowseQuery playlist = {
        .kind = BROWSE_PLAYLIST_TRACKS, .group = LIBRARY_PLAYLISTS, .subject = 0};
    BrowseQuery queries[] = {browse_root_query(BROWSE_ALL_SONGS), playlist};
    Orientation orientations[] = {ORIENTATION_LANDSCAPE, ORIENTATION_PORTRAIT};

    for (size_t o = 0; o < sizeof orientations / sizeof orientations[0]; o++) {
        Theme theme = BOARD_THEME;
        default_theme_set_orientation(&theme, orientations[o]);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        for (size_t q = 0; q < sizeof queries / sizeof queries[0]; q++) {
            settings.song_list_artists = true;
            BrowseScreen *two_line = open_with_settings(queries[q], &theme, &settings);
            int two_line_rows = two_line->list.visible_rows;
            text_spy_reset();
            two_line->screen.draw(two_line, &canvas);
            CHECK(text_spy_saw("AC/DC"));

            settings.song_list_artists = false;
            BrowseScreen *one_line = open_with_settings(queries[q], &theme, &settings);
            CHECK(one_line->list.visible_rows > two_line_rows);
            text_spy_reset();
            one_line->screen.draw(one_line, &canvas);
            CHECK(!text_spy_saw("AC/DC"));
        }
    }

    settings.song_list_artists = true;
    BrowseQuery album = {.kind = BROWSE_ALBUM_TRACKS,
                         .group = LIBRARY_ARTISTS,
                         .subject = 0,
                         .artist = LIBRARY_NONE};
    BrowseScreen *album_tracks = open_with_settings(album, &BOARD_THEME, &settings);
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, BOARD_THEME.metrics.screen_width, BOARD_THEME.metrics.screen_height});
    text_spy_reset();
    album_tracks->screen.draw(album_tracks, &canvas);
    CHECK(!text_spy_saw("AC/DC"));
}

static void a_song_list_sliding_in_leaves_the_leaving_screen_its_rows(void)
{
    static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
    static BrowsePool arriving;
    fixture_library_open(&fixture);
    Settings settings = settings_defaults();
    playing_work_styles()->meter.frame = 7;
    BrowseScreen *songs =
        open_with_settings(browse_root_query(BROWSE_ALL_SONGS), &BOARD_THEME, &settings);
    CHECK_EQUAL(PLAYING_WORK_STYLES, playing_module_work.owner);
    CHECK_EQUAL(7, playing_module_work.as.styles.meter.frame);

    BrowseQuery playlist = {
        .kind = BROWSE_PLAYLIST_TRACKS, .group = LIBRARY_PLAYLISTS, .subject = 0};
    browse_pool_init(&arriving, (BrowsePoolConfig){.library = &fixture.library,
                                                   .theme = &BOARD_THEME,
                                                   .settings = &settings});
    Screen *next = browse_pool_open(&arriving, 0, playlist);
    next->enter(next->context, 0);
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, BOARD_THEME.metrics.screen_width, BOARD_THEME.metrics.screen_height});
    const Screen *both[] = {&songs->screen, next};
    for (size_t index = 0; index < sizeof both / sizeof both[0]; index++) {
        text_spy_reset();
        both[index]->draw(both[index]->context, &canvas);
        CHECK(text_spy_saw("AC/DC"));
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(small_portrait_draws_fourteen_cached_song_rows),
        TEST_CASE(folders_switch_between_song_titles_and_file_names),
        TEST_CASE(loose_songs_are_sorted_by_the_names_on_show),
        TEST_CASE(loose_song_letter_jumps_stop_at_the_last_visible_title),
        TEST_CASE(song_lists_draw_artist_on_second_line_when_enabled),
        TEST_CASE(a_song_list_sliding_in_leaves_the_leaving_screen_its_rows),
        TEST_CASE(genre_album_rows_reuse_the_cursor_without_reusing_an_artist_row),
        TEST_CASE(albums_are_lettered_by_their_sort_key),
        TEST_CASE(all_songs_sections_follow_stored_initials_and_hidden_positions),
        TEST_CASE(folder_names_offer_sections_without_reordering_tracks),
        TEST_CASE(an_appended_favorite_playlist_has_its_own_sorted_run),
        TEST_CASE(numbered_files_do_not_become_single_item_letter_runs),
        TEST_CASE(name_ordered_files_are_one_letter_run),
        TEST_CASE(section_ranges_cover_each_root_list_contract),
        TEST_CASE(missing_and_spoken_folders_have_no_false_ranges),
        TEST_CASE(lettered_lists_never_go_backwards),
        TEST_CASE(album_tracks_have_no_letters),
        TEST_CASE(invalid_levels_and_missing_favorites_return_no_screen),
        TEST_CASE(the_favourite_playlist_row_needs_a_manage_handler),
        TEST_CASE(large_portrait_keeps_the_whole_remove_action_readable_with_a_scrollbar),
        TEST_CASE(every_track_action_has_an_icon_and_the_file_rows_say_what_happens),
        TEST_CASE(queueing_a_song_with_a_two_sided_mixtape_loaded_says_it_is_not_available),
        TEST_CASE(queueing_a_song_with_a_cd_r_loaded_says_it_is_not_available),
        TEST_CASE(holding_an_album_or_folder_routes_to_the_group_menu_without_side_effects),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(wheel_now_playing_actions_offer_quick_settings_and_lyrics_via_replace),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
