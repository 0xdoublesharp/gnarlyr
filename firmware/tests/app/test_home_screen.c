#include <stddef.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_screens.h"
#include "card_files.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "home_art.h"
#include "modules/modules.h"
#include "music_check.h"
#include "music_menu.h"
#include "music_record.h"
#include "screen_snapshot.h"
#include "settings_store.h"
#include "spoken_library.h"
#include "ui/slide.h"
#include "wheel_tap.h"

enum {
    START_MS = 1000,
    KEY_HOLD_MS = 30,
    LONG_HOLD_MS = 700,
    MUSIC = 0,
    AUDIOBOOKS = 1,
    PODCASTS = 2,
    SETTINGS = SETTINGS_HOME_SETTINGS_ITEM,
    NOW_PLAYING = 4,
    UP_NEXT = 5,
    MIXTAPES = 6,
    LISTENING = 7,
    USB_MODE = 8,
    CLOCK = 9,
    SHUFFLE_ALL = SETTINGS_HOME_SHUFFLE_ITEM,
    BOOKS = SETTINGS_HOME_BOOKS_ITEM,
    HOME_SETTINGS_ROW = 6,
    SETTINGS_EDITOR_ROW = 9,
    EDITOR_RESET_ROW = HOME_EDITOR_ROWS - 1,
    EDITOR_RESET_ITEM = SETTINGS_HOME_ITEM_COUNT
};

static AppScreens screens;
static LibraryStore store;
static Player player;
static CoverCache covers;
static FavoritesStore favorites;
static Toast toast;
static SettingsStore settings;
static PowerPolicy power;
static BluetoothLink bluetooth;
static AppOptions options;
static Theme styled;
static bool rescan_requested;
static bool language_requested;
static uint32_t now_ms;

static void use_order(Settings *chosen, const uint8_t order[SETTINGS_HOME_ITEM_COUNT],
                      uint16_t hidden)
{
    unsigned seen = 0;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        seen |= 1u << order[index];
    }
    CHECK_EQUAL((1u << SETTINGS_HOME_ITEM_COUNT) - 1, seen);
    memcpy(chosen->home_order, order, SETTINGS_HOME_ITEM_COUNT);
    chosen->home_hidden = hidden;
}

static void build(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    fake_hal_reset();
    fake_hal_add_file(LIBRARY_STORE_PATH, bytes, size);
    library_store_open(&store);
    styled = BOARD_THEME;
    player = (Player){.library = &store.library};
    screens = (AppScreens){.context = {.options = &options,
                                       .theme = &BOARD_THEME,
                                       .styled_theme = &styled,
                                       .store = &store,
                                       .player = &player,
                                       .settings = &settings,
                                       .favorites = &favorites,
                                       .power = &power,
                                       .toast = &toast,
                                       .covers = &covers,
                                       .rescan_requested = &rescan_requested,
                                       .language_requested = &language_requested,
                                       .bluetooth = &bluetooth}};
    app_screens_init(&screens, screens.context);
}

static void build_with(const uint8_t order[SETTINGS_HOME_ITEM_COUNT], uint16_t hidden)
{
    settings.settings = settings_defaults();
    use_order(&settings.settings, order, hidden);
    build();
}

static int home_rows(void)
{
    return screens.home.model.count(&screens.home);
}

static bool home_row_is(int row, int item)
{
    const char *label = screens.home.model.label(&screens.home, row);
    return strcmp(label, i18n_text(APP_HOME_ITEMS[item].label)) == 0;
}

static bool selected_home_item_is(int item)
{
    return home_row_is(screens.home.list.selected, item);
}

static void the_default_home_shows_playback_destinations_only_with_a_track(void)
{
    static const int IDLE[] = {MUSIC, MIXTAPES, LISTENING, USB_MODE, CLOCK, BOOKS, SETTINGS};
    static const int PLAYING[] = {NOW_PLAYING, MUSIC, MIXTAPES, UP_NEXT, LISTENING,
                                  USB_MODE,    CLOCK, BOOKS,    SETTINGS};
    settings.settings = settings_defaults();
    build();
    CHECK_EQUAL(7, home_rows());
    for (int row = 0; row < 7; row++) {
        CHECK(home_row_is(row, IDLE[row]));
    }
    player.has_track = true;
    CHECK_EQUAL(9, home_rows());
    for (int row = 0; row < 9; row++) {
        CHECK(home_row_is(row, PLAYING[row]));
    }
    player.has_track = false;
    CHECK_EQUAL(7, home_rows());
    CHECK(home_row_is(0, MUSIC));
}

static void selected_now_playing_stays_readable_in_large_portrait(void)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    settings.settings = settings_defaults();
    build();
    default_theme_set_orientation(&styled, ORIENTATION_PORTRAIT);
    default_theme_set_text_size(&styled, TEXT_SIZE_LARGE);
    MenuScreen *home = &screens.home;
    home->config.theme = &styled;
    home->list.theme = &styled;
    player.has_track = true;
    home->screen.enter(home, START_MS);
    list_view_select(&home->list, 0, START_MS);
    CHECK(selected_home_item_is(NOW_PLAYING));
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, styled.metrics.screen_width, styled.metrics.screen_height});
    marquee_watch_start();
    home->screen.draw(home, &canvas);
    CHECK_EQUAL(LIST_LINES_ONE, home->list.lines);
    CHECK(HAL_DISPLAY_SHORT_SIDE == 170 || marquee_watch_wait_ms() == MARQUEE_STILL);
    screen_snapshot_write(&canvas, "home-large-portrait", 0);
}

static void scrolling_home_moves_the_scrollbar_and_keeps_the_artwork_still(void)
{
    static Color top_pixels[480 * 222];
    static Color bottom_pixels[480 * 222];
    settings.settings = settings_defaults();
    settings.settings.home_hidden = 0;
    build();
    MenuScreen *home = &screens.home;
    if (HAL_DISPLAY_SHORT_SIDE == 240) {
        default_theme_set_text_size(&styled, TEXT_SIZE_LARGE);
        home->config.theme = &styled;
        home->list.theme = &styled;
    }
    player.has_track = true;
    home->screen.enter(home, START_MS);
    cover_cache_open(&covers, &store.library);
    home->screen.update(home, START_MS);
    CHECK(home->config.panel.draw != NULL);
    CHECK(home_rows() > home->list.visible_rows);

    const Theme *theme = home->config.theme;
    Rect display = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    Rect list = theme_content_area(theme);
    int art_left = list.x + list.width - home->config.panel.width;
    int inset = theme->metrics.scrollbar_inset;
    int bar_x = art_left - inset - 1;
    int bar_top = list.y + inset;
    int bar_bottom = list.y + list.height - inset - 1;
    Color thumb = color_between(theme->colors.scrollbar_thumb, theme->colors.text, 1, 3);
    Color track = color_between(theme->colors.background, theme->colors.scrollbar_thumb, 1, 3);

    Canvas top = canvas_make(top_pixels, display);
    home->screen.draw(home, &top);
    CHECK_EQUAL(thumb, canvas_pixel_at(&top, bar_x, bar_top));
    CHECK_EQUAL(track, canvas_pixel_at(&top, bar_x, bar_bottom));

    list_view_select(&home->list, home_rows() - 1, START_MS);
    Canvas bottom = canvas_make(bottom_pixels, display);
    home->screen.draw(home, &bottom);
    CHECK_EQUAL(track, canvas_pixel_at(&bottom, bar_x, bar_top));
    CHECK_EQUAL(thumb, canvas_pixel_at(&bottom, bar_x, bar_bottom));

    bool artwork_is_still = true;
    for (int y = list.y; y < list.y + list.height; y++) {
        int first = y * display.width + art_left;
        artwork_is_still &= memcmp(top_pixels + first, bottom_pixels + first,
                                   (size_t)home->config.panel.width * sizeof(Color)) == 0;
    }
    CHECK(artwork_is_still);
}

static bool selected_row_is_visible(const ListView *list)
{
    return list->selected >= list->top && list->selected < list->top + list->visible_rows;
}

static unsigned items_reached_by_scrolling(MenuScreen *home)
{
    unsigned reached = 0;
    list_view_select(&home->list, 0, START_MS);
    for (int row = 0; row < home_rows(); row++) {
        CHECK_EQUAL(row, home->list.selected);
        CHECK(selected_row_is_visible(&home->list));
        for (int item = 0; item < SETTINGS_HOME_ITEM_COUNT; item++) {
            reached |= selected_home_item_is(item) ? 1u << item : 0;
        }
        list_view_move(&home->list, 1, true, START_MS);
    }
    CHECK_EQUAL(0, home->list.selected);
    return reached;
}

static void all_twelve_home_rows_scroll_into_view_in_both_orientations(void)
{
    settings.settings = settings_defaults();
    settings.settings.home_hidden = 0;
    build();
    SpokenLibrary spoken;
    store.library = *spoken_library_open(&spoken);
    store.available = true;
    player.has_track = true;
    app_screens_init(&screens, screens.context);
    MenuScreen *home = &screens.home;
    home->config.theme = &styled;
    home->list.theme = &styled;
    CHECK_EQUAL(SETTINGS_HOME_ITEM_COUNT, home_rows());
    for (int shape = 0; shape < 2 * TEXT_SIZE_COUNT; shape++) {
        default_theme_set_orientation(&styled, shape % 2 == 0 ? ORIENTATION_LANDSCAPE
                                                              : ORIENTATION_PORTRAIT);
        default_theme_set_text_size(&styled, (TextSize)(shape / 2));
        home->screen.enter(home, START_MS);
        CHECK(home->list.visible_rows * list_view_row_height(&home->list) <=
              theme_content_area(&styled).height);
        CHECK_EQUAL((1u << SETTINGS_HOME_ITEM_COUNT) - 1, items_reached_by_scrolling(home));
    }
    spoken_library_close(&spoken);
}

static void portrait_home_cover_stays_above_the_menu(void)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    Color cover_color = COLOR_RGB(240, 32, 128);
    settings.settings = settings_defaults();
    build();
    default_theme_set_orientation(&styled, ORIENTATION_PORTRAIT);
    MenuScreen *home = &screens.home;
    home->config.theme = &styled;
    home->list.theme = &styled;
    screens.home_art.theme = &styled;
    home->config.panel.draw = home_art_draw;
    player.has_track = true;
    covers.full_state = COVER_LOADED;
    covers.full_album = screens.home_art.album;
    screens.home_art.has_album = true;
    for (int index = 0; index < COVER_FULL_PIXELS; index++) {
        covers.full[index] = cover_color;
    }
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, styled.metrics.screen_width, styled.metrics.screen_height});
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        default_theme_set_text_size(&styled, (TextSize)size);
        home->screen.enter(home, START_MS);
        home->screen.draw(home, &canvas);
        int menu_start = styled.metrics.screen_height -
                         home->list.visible_rows * list_view_row_height(&home->list);
        int cover_pixels = 0;
        int x = canvas.bounds.width / 2;
        for (int y = 0; y < canvas.bounds.height; y++) {
            if (canvas_pixel_at(&canvas, x, y) == cover_color) {
                CHECK(y >= styled.metrics.header_height && y < menu_start);
                cover_pixels++;
            }
        }
        CHECK(cover_pixels >= 32);
    }
    covers.full_state = COVER_EMPTY;
}

static void now_playing_ignores_a_saved_hide_bit_and_opens_the_existing_screen(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << NOW_PLAYING | 1u << SHUFFLE_ALL);
    player.has_track = true;
    player.state = PLAYER_PAUSED;
    CHECK(home_row_is(0, NOW_PLAYING));
    ScreenAction action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, START_MS);
    CHECK(action.target == &screens.now_playing.screen);
    player.has_track = false;
    CHECK(home_row_is(0, MUSIC));
}

static void spoken_shelves_are_reachable_from_music_when_present(void)
{
    settings.settings = settings_defaults();
    build();
    CHECK_EQUAL(MUSIC_ITEM_COUNT, screens.music.model.count(&screens.music));
    SpokenLibrary spoken;
    store.library = *spoken_library_open(&spoken);
    store.available = true;
    app_screens_init(&screens, screens.context);
    CHECK_EQUAL(MUSIC_MENU_ITEM_COUNT, screens.music.model.count(&screens.music));
    CHECK_EQUAL(7, home_rows());
    for (int shelf = 0; shelf < 2; shelf++) {
        int row = music_row(MUSIC_FOLDERS) + 1 + shelf;
        StringId label = shelf == 0 ? STR_AUDIOBOOKS : STR_PODCASTS;
        CHECK(strcmp(i18n_text(label), screens.music.model.label(&screens.music, row)) == 0);
        list_view_select(&screens.music.list, row, 0);
        ScreenAction action = screens.music.screen.handle_key(
            &screens.music, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, START_MS);
        CHECK(action.target != NULL);
        CHECK(strcmp(i18n_text(label), action.target->title) == 0);
    }
    spoken_library_close(&spoken);
}

static void music_opens_on_cover_flow_and_lists_the_default_order(void)
{
    settings.settings = settings_defaults();
    build();
    static const StringId ORDER[] = {STR_COVER_FLOW, STR_ALBUMS,        STR_ARTISTS,
                                     STR_ALL_SONGS,  STR_PLAYLISTS,     STR_FAVORITES,
                                     STR_SEARCH,     STR_GENRES,        STR_SMART_LISTS,
                                     STR_FOLDERS,    STR_ALBUM_ARTISTS, STR_PERSONAL_TAGS};
    MenuScreen *music = &screens.music;
    CHECK_EQUAL(0, music->list.selected);
    CHECK_EQUAL((int)(sizeof ORDER / sizeof *ORDER), music->model.count(music));
    for (int row = 0; row < MUSIC_ITEM_COUNT; row++) {
        CHECK(strcmp(i18n_text(ORDER[row]), music->model.label(music, row)) == 0);
    }
    CHECK_EQUAL(ICON_TAG, music->model.icon(music, MUSIC_ITEM_COUNT - 1));
}

static void the_editor_omits_now_playing_and_marks_the_default_hidden_items(void)
{
    settings.settings = settings_defaults();
    build();
    HomeEditor *editor = &screens.modules.settings.settings.home_editor;
    Screen *screen = home_editor_init(editor, (HomeEditorConfig){.settings = &settings.settings,
                                                                 .items = APP_HOME_ITEMS,
                                                                 .theme = &BOARD_THEME});
    screen->enter(editor, START_MS);
    CHECK_EQUAL(HOME_EDITOR_ROWS, editor->model.count(editor));
    for (int row = 0; row < HOME_EDITOR_ITEM_COUNT; row++) {
        CHECK(strcmp(editor->model.label(editor, row), i18n_text(STR_NOW_PLAYING)) != 0);
        int item = editor->order[row];
        StringId detail = item == SETTINGS ? STR_HOME_ALWAYS
                          : item == AUDIOBOOKS || item == PODCASTS || item == SHUFFLE_ALL
                              ? STR_HOME_HIDDEN
                              : STR_HOME_SHOWN;
        CHECK(strcmp(i18n_text(detail), editor->model.detail(editor, row)) == 0);
    }
}

static void home_lists_the_saved_order_without_the_hidden_items(void)
{
    static const uint8_t ORDER[] = {USB_MODE, LISTENING,  SETTINGS,    MIXTAPES,
                                    MUSIC,    AUDIOBOOKS, PODCASTS,    NOW_PLAYING,
                                    UP_NEXT,  CLOCK,      SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << LISTENING | 1u << MUSIC | 1u << SHUFFLE_ALL);
    CHECK_EQUAL(5, home_rows());
    CHECK(home_row_is(0, USB_MODE));
    CHECK(home_row_is(1, SETTINGS));
    CHECK(home_row_is(2, MIXTAPES));
    CHECK(home_row_is(3, CLOCK));
    CHECK(home_row_is(4, BOOKS));
    settings.settings.home_hidden |= 1u << BOOKS;
    app_screens_arrange_home(&screens);
    CHECK_EQUAL(4, home_rows());
    CHECK(home_row_is(3, CLOCK));
}

static void now_playing_and_up_next_still_appear_only_with_a_track(void)
{
    static const uint8_t ORDER[] = {UP_NEXT,  NOW_PLAYING, MUSIC,       AUDIOBOOKS,
                                    PODCASTS, SETTINGS,    MIXTAPES,    LISTENING,
                                    USB_MODE, CLOCK,       SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << SHUFFLE_ALL);
    CHECK(home_row_is(0, MUSIC));
    player.has_track = true;
    CHECK(home_row_is(0, NOW_PLAYING));
    CHECK(home_row_is(1, UP_NEXT));
    CHECK(home_row_is(2, MUSIC));
}

static void a_shown_shelf_item_still_needs_its_shelf(void)
{
    static const uint8_t ORDER[] = {PODCASTS, AUDIOBOOKS, MUSIC,    SETTINGS, NOW_PLAYING, UP_NEXT,
                                    MIXTAPES, LISTENING,  USB_MODE, CLOCK,    SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << SHUFFLE_ALL);
    CHECK(!screens.shelf_entries[0].present && !screens.shelf_entries[1].present);
    CHECK(home_row_is(0, MUSIC));
    CHECK_EQUAL(7, home_rows());
}

static void settings_stays_on_home_even_when_the_mask_names_it(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, SHUFFLE_ALL, BOOKS};
    build_with(ORDER, (1u << SETTINGS_HOME_ITEM_COUNT) - 1);
    CHECK_EQUAL(1, home_rows());
    CHECK(home_row_is(0, SETTINGS));
}

static void the_selected_item_keeps_the_selection_when_home_is_rearranged(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, SHUFFLE_ALL, BOOKS};
    static const uint8_t MOVED[] = {MIXTAPES, USB_MODE,   LISTENING,   MUSIC,
                                    SETTINGS, AUDIOBOOKS, PODCASTS,    NOW_PLAYING,
                                    UP_NEXT,  CLOCK,      SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << SHUFFLE_ALL);
    list_view_select(&screens.home.list, 1, 0);
    CHECK(selected_home_item_is(SETTINGS));
    use_order(&settings.settings, MOVED, 1u << MUSIC | 1u << SHUFFLE_ALL);
    app_screens_arrange_home(&screens);
    CHECK_EQUAL(6, home_rows());
    CHECK_EQUAL(3, screens.home.list.selected);
    CHECK(selected_home_item_is(SETTINGS));
}

static void a_selected_item_that_is_hidden_gives_the_selection_to_the_first_row(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << SHUFFLE_ALL);
    list_view_select(&screens.home.list, 2, 0);
    CHECK(selected_home_item_is(MIXTAPES));
    settings.settings.home_hidden = 1u << MIXTAPES | 1u << SHUFFLE_ALL;
    app_screens_arrange_home(&screens);
    CHECK_EQUAL(0, screens.home.list.selected);
}

static void the_now_playing_start_screen_selects_now_playing_wherever_it_is(void)
{
    static const uint8_t ORDER[] = {MUSIC,      MIXTAPES, LISTENING,   SETTINGS,
                                    AUDIOBOOKS, PODCASTS, USB_MODE,    NOW_PLAYING,
                                    UP_NEXT,    CLOCK,    SHUFFLE_ALL, BOOKS};
    build_with(ORDER, 1u << LISTENING | 1u << SHUFFLE_ALL);
    player.has_track = true;
    Screen *path[4];
    CHECK_EQUAL(1, app_screens_start_path(&screens, START_NOW_PLAYING, path));
    CHECK(path[0] == &screens.now_playing.screen);
    CHECK(selected_home_item_is(NOW_PLAYING));
}

static void every_saved_music_start_screen_builds_its_path(void)
{
    settings.settings = settings_defaults();
    build();
    static const StartScreen starts[] = {START_ALBUMS, START_ARTISTS, START_FAVORITES,
                                         START_PLAYLISTS, START_COVER_FLOW};
    Screen *path[START_PATH_CAPACITY];
    for (unsigned index = 0; index < sizeof starts / sizeof starts[0]; index++) {
        CHECK_EQUAL(START_PATH_CAPACITY, app_screens_start_path(&screens, starts[index], path));
        CHECK(path[0] == &screens.music.screen);
        CHECK(path[1] != NULL);
    }
    store.available = false;
    CHECK_EQUAL(0, app_screens_start_path(&screens, START_ARTISTS, path));
}

static void missing_screen_modules_return_safe_fallbacks(void)
{
    settings.settings = settings_defaults();
    settings_set_now_playing_style(&settings.settings, NOW_PLAYING_COVER);
    build();
    Screen *opened = browse_pool_open(&screens.browse, 0, browse_root_query(BROWSE_ALL_SONGS));
    BrowseScreen *browse = opened->context;
    fake_hal_break_module(SCREEN_MODULE_LIBRARY, true);
    CHECK(screens.browse.config.options(screens.browse.config.tools_context, browse) == NULL);
    fake_hal_set_restart_pending(true);
    CHECK(screens.browse.config.play_group(screens.browse.config.tools_context, browse) == NULL);
    CHECK(screens.browse.config.info(screens.browse.config.tools_context, 0) == NULL);
    CHECK(screens.browse.config.tags(screens.browse.config.tools_context, 0) == NULL);
    CHECK_EQUAL(SCREEN_ACTION_NONE,
                screens.music_items[music_slot(MUSIC_PERSONAL_TAGS)].select(&screens).type);
    CHECK_EQUAL(SCREEN_ACTION_NONE,
                screens.music_items[music_slot(MUSIC_SEARCH)].select(&screens).type);
    screens.context.toast = NULL;
    CHECK(screens.browse.config.info(screens.browse.config.tools_context, 0) == NULL);
    ScreenAction artist =
        app_screens_artist_keys(&screens.modules.playing.cover_flow,
                                (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, artist.type);
    fake_hal_break_module(SCREEN_MODULE_LIBRARY, false);
    fake_hal_break_module(SCREEN_MODULE_VIEWS, true);
    CHECK(screens.browse.config.manage(screens.browse.config.tools_context, 0, SONG_MANAGE_HIDE) ==
          NULL);
    fake_hal_break_module(SCREEN_MODULE_VIEWS, false);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, true);
    CHECK_EQUAL(LIST_SECTION_BEFORE_LETTERS, screens.browse.config.section(browse, 0));
    ListSections sections = screens.browse.config.sections(browse, 0);
    CHECK_EQUAL(0, sections.first);
    CHECK_EQUAL(0, sections.end);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, false);
    fake_hal_break_module(SCREEN_MODULE_SETTINGS, true);
    CHECK(app_screens_usb_modes(&screens, false) == NULL);
    list_view_select(&screens.home.list, 3, 0);
    ScreenAction usb = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 0);
    CHECK_EQUAL(SCREEN_ACTION_NONE, usb.type);
}

static void add_player_files(void)
{
    uint32_t size = 0;
    uint32_t covers_size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    const uint8_t *cover_bytes = fixture_covers_bytes(&covers_size);
    fake_hal_add_file(LIBRARY_STORE_PATH, bytes, size);
    fake_hal_add_file(COVER_CACHE_PATH, cover_bytes, covers_size);
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        if (card_files_slow(index) && !hal_file_open(&file, card_files_path(index))) {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, 4096);
    music_record_write(
        &(MusicRecord){.card = {.complete = true}, .folder_order = MUSIC_FOLDER_ORDER_REVISION});
}

static void start_app(void)
{
    fake_hal_reset();
    add_player_files();
    Settings defaults = settings_defaults();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&defaults, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void step(void)
{
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void press(Key key, uint32_t duration_ms)
{
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + duration_ms);
    now_ms += duration_ms + 10;
    step();
    now_ms += SLIDE_DURATION_MS;
    step();
}

static void tap(Key key)
{
    if (wheel_tap(key, &now_ms)) {
        return;
    }
    press(key, KEY_HOLD_MS);
}

static void taps(Key key, int times)
{
    for (int count = 0; count < times; count++) {
        tap(key);
    }
}

static bool title_is(StringId title)
{
    return strcmp(i18n_text(title), app_screen_title()) == 0;
}

static bool toast_is(const char *expected)
{
    return app_toast_text() != NULL && strcmp(expected, app_toast_text()) == 0;
}

static Settings saved_settings(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size);
    Settings saved = settings_defaults();
    CHECK(bytes != NULL && settings_decode(bytes, size, &saved));
    return saved;
}

static void open_editor_row(int row)
{
    taps(KEY_VOLUME_UP, HOME_SETTINGS_ROW);
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS));
    taps(KEY_VOLUME_UP, SETTINGS_GROUP_DISPLAY);
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS_DISPLAY_TEXT));
    int hidden_rows = orientation_is_portrait((Orientation)fake_hal_display_rotation()) ? 1 : 2;
    taps(KEY_VOLUME_UP, SETTINGS_HOME_ITEM - SETTINGS_DISPLAY_FIRST - hidden_rows);
    tap(KEY_PLAY);
    CHECK(title_is(STR_HOME_SCREEN));
    if (row == EDITOR_RESET_ITEM) {
        taps(KEY_VOLUME_UP, EDITOR_RESET_ROW);
        return;
    }
    Settings chosen = saved_settings();
    int visible = 0;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        if (chosen.home_order[index] == NOW_PLAYING) {
            continue;
        }
        if (chosen.home_order[index] == row) {
            taps(KEY_VOLUME_UP, visible);
            return;
        }
        visible++;
    }
}

static void go_home(void)
{
    press(KEY_BACK, LONG_HOLD_MS);
    CHECK_EQUAL(1, app_screen_depth());
}

static void hiding_an_item_in_the_editor_takes_it_off_home_and_saves(void)
{
    start_app();
    open_editor_row(MUSIC);
    tap(KEY_PLAY);
    CHECK(title_is(STR_HOME_SCREEN));
    CHECK(toast_is("Music hidden from Home"));
    CHECK_EQUAL(settings_defaults().home_hidden | 1u << MUSIC, saved_settings().home_hidden);
    go_home();
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS));
}

static void a_hidden_item_offers_show_and_comes_back(void)
{
    start_app();
    open_editor_row(MIXTAPES);
    tap(KEY_PLAY);
    CHECK(toast_is("My Mixes hidden from Home"));
    tap(KEY_PLAY);
    CHECK(title_is(STR_HOME_SCREEN));
    CHECK(toast_is("My Mixes shown on Home"));
    CHECK_EQUAL(settings_defaults().home_hidden, saved_settings().home_hidden);
}

static void holding_play_picks_an_item_up_and_volume_moves_it(void)
{
    static const uint8_t EXPECTED[] = {SETTINGS,  MUSIC,    MIXTAPES,    UP_NEXT,
                                       LISTENING, USB_MODE, CLOCK,       AUDIOBOOKS,
                                       PODCASTS,  BOOKS,    SHUFFLE_ALL, NOW_PLAYING};
    start_app();
    open_editor_row(SETTINGS);
    press(KEY_PLAY, LONG_HOLD_MS);
    CHECK(title_is(STR_HOME_SCREEN));
    taps(KEY_VOLUME_DOWN, SETTINGS_EDITOR_ROW);
    tap(KEY_PLAY);
    CHECK(toast_is("Settings placed"));
    Settings saved = saved_settings();
    CHECK(memcmp(EXPECTED, saved.home_order, sizeof EXPECTED) == 0);
    tap(KEY_BACK);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK_EQUAL(1, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS));
}

static void books_can_be_hidden_in_the_editor_and_stays_hidden(void)
{
    start_app();
    open_editor_row(BOOKS);
    tap(KEY_PLAY);
    CHECK(toast_is("Books hidden from Home"));
    CHECK_EQUAL(settings_defaults().home_hidden | 1u << BOOKS, saved_settings().home_hidden);
    app_start();
    taps(KEY_VOLUME_UP, HOME_SETTINGS_ROW - 1);
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS));
}

static void move_books_to(Screen *screen, int row)
{
    HomeEditor *editor = screen->context;
    int from = 0;
    while (editor->order[from] != BOOKS) {
        from++;
    }
    list_view_select(&editor->list, from, START_MS);
    screen->handle_key(editor, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS},
                       START_MS);
    KeyEvent step = {.key = from > row ? KEY_VOLUME_DOWN : KEY_VOLUME_UP,
                     .gesture = KEY_GESTURE_PRESS};
    for (int left = from > row ? from - row : row - from; left > 0; left--) {
        screen->handle_key(editor, step, START_MS);
    }
    screen->handle_key(editor, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, START_MS);
}

static void books_can_be_moved_to_every_editor_row(void)
{
    settings = (SettingsStore){.settings = settings_defaults()};
    build();
    CHECK(settings_store_save(&settings));
    CHECK(screen_modules_use(&screens, SCREEN_MODULE_SETTINGS) != NULL);
    MenuItem item = screens.modules.settings.settings.items[SETTINGS_HOME_ITEM];
    Screen *screen = item.select(item.context).target;
    HomeEditor *editor = screen->context;
    for (int row = 0; row < HOME_EDITOR_ITEM_COUNT; row++) {
        screen->enter(editor, START_MS);
        move_books_to(screen, row);
        CHECK_EQUAL(row, editor->list.selected);
        CHECK_EQUAL(BOOKS, editor->order[row]);
        CHECK(memcmp(editor->order, saved_settings().home_order, HOME_EDITOR_ITEM_COUNT) == 0);
        CHECK_EQUAL(settings_defaults().home_hidden, saved_settings().home_hidden);
        CHECK_EQUAL(7, home_rows());
    }
}

static void music_hold_edits_the_selected_row_and_survives_restart(void)
{
    start_app();
    tap(KEY_PLAY);
    CHECK(title_is(STR_MUSIC));
    tap(KEY_VOLUME_UP);
    press(KEY_PLAY, LONG_HOLD_MS);
    CHECK_EQUAL(3, app_screen_depth());
    press(KEY_PLAY, LONG_HOLD_MS);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK_EQUAL(MUSIC_ALBUMS, saved_settings().music_order[0]);
    CHECK_EQUAL(MUSIC_COVER_FLOW, saved_settings().music_order[1]);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK(title_is(STR_ALBUMS));
    app_start();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is(STR_ALBUMS));
    tap(KEY_BACK);
    press(KEY_PLAY, LONG_HOLD_MS);
    tap(KEY_PLAY);
    CHECK_EQUAL(1u << MUSIC_ALBUMS, saved_settings().music_hidden);
    CHECK_EQUAL(settings_defaults().home_hidden, saved_settings().home_hidden);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK(title_is(STR_COVER_FLOW));
}

static void music_editor_observes_shelves_and_uses_saved_order_for_start_paths(void)
{
    Settings defaults = settings_defaults();
    settings = (SettingsStore){.settings = defaults};
    settings.settings.music_custom = true;
    for (int item = 0; item < MUSIC_MENU_ITEM_COUNT; item++) {
        settings.settings.music_order[item] = (uint8_t)item;
    }
    settings.settings.music_order[0] = MUSIC_ITEM_COUNT;
    settings.settings.music_order[MUSIC_ITEM_COUNT] = 0;
    settings.settings.music_hidden = 1u << 1;
    build();
    CHECK(settings_store_save(&settings));
    MenuScreen *music = &screens.music;
    CHECK_EQUAL(MUSIC_ITEM_COUNT - 1, music->model.count(music));
    CHECK_EQUAL(ICON_FAVORITE, music->model.icon(music, 0));
    Screen *path[START_PATH_CAPACITY];
    CHECK_EQUAL(START_PATH_CAPACITY, app_screens_start_path(&screens, START_ALBUMS, path));
    CHECK_EQUAL(MUSIC_ITEM_COUNT - 2, music->list.selected);
    CHECK_EQUAL(START_PATH_CAPACITY, app_screens_start_path(&screens, START_ARTISTS, path));
    CHECK_EQUAL(0, music->list.selected);
    path[1]->enter(path[1]->context, START_MS);
    CHECK(strcmp(path[1]->title, i18n_text(STR_ARTISTS)) == 0);
    KeyEvent hold = {.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS};
    Screen *screen = music->screen.handle_key(music, hold, START_MS).target;
    CHECK(screen != NULL);
    HomeEditor *editor = screen->context;
    screen->enter(editor, START_MS);
    CHECK_EQUAL(2, editor->list.selected);
    CHECK_EQUAL(MUSIC_MENU_ITEM_COUNT + 1, editor->model.count(editor));
    screen->handle_key(editor, hold, START_MS);
    screen->handle_key(
        editor, (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS, .wheel = true},
        START_MS);
    CHECK_EQUAL(3, editor->list.selected);
    screen->handle_key(editor, (KeyEvent){.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS}, START_MS);
    CHECK_EQUAL(2, editor->list.selected);
    CHECK_EQUAL(2, editor->order[2]);
    MenuItem item = screens.modules.settings.settings.items[SETTINGS_MUSIC_ITEM];
    CHECK(item.select(item.context).target == screen);
    screen->enter(editor, START_MS);
    list_view_select(&editor->list, MUSIC_MENU_ITEM_COUNT, START_MS);
    KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    screen->handle_key(editor, play, START_MS);
    Settings saved = saved_settings();
    CHECK_EQUAL(0, saved.music_hidden);
    CHECK(memcmp(saved.music_order, defaults.music_order, sizeof saved.music_order) == 0);
    CHECK_EQUAL(MUSIC_ITEM_COUNT, music->model.count(music));
    CHECK_EQUAL(ICON_COVER_FLOW, music->model.icon(music, 0));
}

static void music_editor_guards_the_last_regular_row_and_rolls_back_failed_saves(void)
{
    settings = (SettingsStore){.settings = settings_defaults()};
    settings.settings.music_custom = true;
    settings.settings.music_hidden = SETTINGS_MUSIC_CORE_MASK ^ 1u;
    build();
    CHECK(settings_store_save(&settings));
    CHECK(screen_modules_use(&screens, SCREEN_MODULE_SETTINGS) != NULL);
    MenuItem item = screens.modules.settings.settings.items[SETTINGS_MUSIC_ITEM];
    Screen *screen = item.select(item.context).target;
    HomeEditor *editor = screen->context;
    screen->enter(editor, START_MS);
    KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    list_view_select(&editor->list, music_slot(MUSIC_ALBUMS), START_MS);
    screen->handle_key(editor, play, START_MS);
    CHECK_EQUAL(1, screens.music.model.count(&screens.music));
    CHECK_EQUAL(SETTINGS_MUSIC_CORE_MASK ^ 1u, saved_settings().music_hidden);
    list_view_select(&editor->list, music_slot(MUSIC_ARTISTS), START_MS);
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    screen->handle_key(editor, play, START_MS);
    CHECK_EQUAL(1, screens.music.model.count(&screens.music));
    CHECK_EQUAL(SETTINGS_MUSIC_CORE_MASK ^ 1u, settings.settings.music_hidden);
    fake_hal_fail_internal_writes(NULL);
    screen->handle_key(editor, play, START_MS);
    CHECK_EQUAL(2, screens.music.model.count(&screens.music));
    CHECK_EQUAL(SETTINGS_MUSIC_CORE_MASK ^ 3u, saved_settings().music_hidden);
}

static void a_failed_reorder_leaves_the_editor_and_home_on_the_saved_order(void)
{
    Settings defaults = settings_defaults();
    settings = (SettingsStore){.settings = defaults};
    build();
    CHECK(settings_store_save(&settings));
    CHECK(screen_modules_use(&screens, SCREEN_MODULE_SETTINGS) != NULL);
    MenuItem item = screens.modules.settings.settings.items[SETTINGS_HOME_ITEM];
    Screen *screen = item.select(item.context).target;
    HomeEditor *editor = screen->context;
    screen->enter(editor, START_MS);
    list_view_select(&editor->list, HOME_EDITOR_ITEM_COUNT - 2, START_MS);
    CHECK_EQUAL(SETTINGS, editor->order[editor->list.selected]);

    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    screen->handle_key(editor, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS},
                       START_MS);
    for (int row = HOME_EDITOR_ITEM_COUNT - 2; row > 0; row--) {
        screen->handle_key(editor, (KeyEvent){.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS},
                           START_MS);
    }
    screen->handle_key(editor, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, START_MS);
    CHECK(strcmp(toast.text, i18n_text(STR_SETTINGS_NOT_SAVED)) == 0);
    Settings saved = saved_settings();
    CHECK(memcmp(defaults.home_order, saved.home_order, sizeof saved.home_order) == 0);
    CHECK(memcmp(defaults.home_order, settings.settings.home_order, sizeof saved.home_order) == 0);
    CHECK_EQUAL(SETTINGS, editor->order[editor->list.selected]);
    CHECK(home_row_is(0, MUSIC));
}

static void a_failed_visibility_toggle_keeps_the_saved_row_state(void)
{
    start_app();
    open_editor_row(MIXTAPES);
    for (int toggle = 0; toggle < 2; toggle++) {
        uint16_t hidden = saved_settings().home_hidden;
        fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
        tap(KEY_PLAY);
        CHECK(toast_is(i18n_text(STR_SETTINGS_NOT_SAVED)));
        CHECK_EQUAL(hidden, saved_settings().home_hidden);
        fake_hal_fail_internal_writes(NULL);
        tap(KEY_PLAY);
        CHECK_EQUAL(hidden ^ (1u << MIXTAPES), saved_settings().home_hidden);
    }
}

static void a_moved_order_survives_a_restart(void)
{
    start_app();
    open_editor_row(SETTINGS);
    press(KEY_PLAY, LONG_HOLD_MS);
    taps(KEY_VOLUME_DOWN, SETTINGS_EDITOR_ROW);
    tap(KEY_PLAY);
    app_start();
    CHECK_EQUAL(1, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is(STR_SETTINGS));
}

static void back_cancels_a_move_and_keeps_the_saved_order(void)
{
    start_app();
    open_editor_row(USB_MODE);
    press(KEY_PLAY, LONG_HOLD_MS);
    taps(KEY_VOLUME_DOWN, 4);
    tap(KEY_BACK);
    CHECK(title_is(STR_HOME_SCREEN));
    CHECK(toast_is("Move cancelled"));
    CHECK_EQUAL(4, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(toast_is("USB mode hidden from Home"));
}

static void settings_stays_visible_when_play_is_pressed(void)
{
    start_app();
    open_editor_row(SETTINGS);
    tap(KEY_PLAY);
    CHECK(title_is(STR_HOME_SCREEN));
    CHECK_EQUAL(settings_defaults().home_hidden, saved_settings().home_hidden);
}

static void leaving_during_a_move_discards_it(void)
{
    start_app();
    open_editor_row(MUSIC);
    press(KEY_PLAY, LONG_HOLD_MS);
    taps(KEY_VOLUME_UP, 3);
    go_home();
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is(STR_MUSIC));
}

static void reset_shows_every_item_in_the_default_order(void)
{
    start_app();
    open_editor_row(MUSIC);
    tap(KEY_PLAY);
    press(KEY_PLAY, LONG_HOLD_MS);
    taps(KEY_VOLUME_UP, 4);
    tap(KEY_PLAY);
    taps(KEY_VOLUME_UP, EDITOR_RESET_ROW - 4);
    tap(KEY_PLAY);
    CHECK(toast_is("Home screen reset"));
    Settings saved = saved_settings();
    Settings defaults = settings_defaults();
    CHECK(memcmp(defaults.home_order, saved.home_order, sizeof saved.home_order) == 0);
    CHECK_EQUAL(defaults.home_hidden, saved.home_hidden);
    go_home();
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is(STR_MUSIC));
}

static void the_reset_row_cannot_be_picked_up(void)
{
    start_app();
    open_editor_row(EDITOR_RESET_ITEM);
    press(KEY_PLAY, LONG_HOLD_MS);
    CHECK(title_is(STR_HOME_SCREEN));
    CHECK(!toast_is("Home screen reset"));
}

static void missing_cover_storage_does_not_walk_every_album(void)
{
    static FixtureLibrary fixture;
    Library *library = fixture_library_open(&fixture);
    LibraryStore library_store = {.library = *library, .available = true};
    CoverCache cache = {.library = &library_store.library};
    HomeArt art;
    Player idle = {0};
    home_art_init(&art, &cache, &library_store, &idle, &BOARD_THEME);
    int before = fixture.memory.reads;
    home_art_update(&art, 1000);
    CHECK(fixture.memory.reads - before <= 8);
}

typedef struct BlankSource {
    uint32_t reads;
} BlankSource;

static bool read_blank(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    BlankSource *source = context;
    (void)offset;
    source->reads++;
    memset(buffer, 0, length);
    return true;
}

static void home_looks_for_covers_in_small_steps_in_a_large_library(void)
{
    enum {
        ALBUMS = 2000,
        STEP_READS = 128
    };
    static CoverCache cache;
    BlankSource music = {0};
    BlankSource pictures = {0};
    LibraryStore library_store = {.library = {.source = {read_blank, &music}}, .available = true};
    LibrarySectionInfo *sections = library_store.library.sections;
    sections[LIBRARY_ALBUMS] =
        (LibrarySectionInfo){.count = ALBUMS, .music = ALBUMS, .record_size = 16};
    sections[LIBRARY_ALBUM_ARTISTS] =
        (LibrarySectionInfo){.count = 1, .music = 1, .record_size = 12};
    sections[LIBRARY_STRINGS] = (LibrarySectionInfo){.count = 16, .music = 16, .record_size = 1};
    cache = (CoverCache){.library = &library_store.library, .available = true};
    cache.covers = (Covers){.source = {read_blank, &pictures}, .count = 1, .size = 1 << 20};
    HomeArt art;
    Player idle = {0};
    home_art_init(&art, &cache, &library_store, &idle, &BOARD_THEME);
    for (uint32_t pass = 0; pass < ALBUMS; pass++) {
        uint32_t before = music.reads + pictures.reads;
        home_art_update(&art, 1000 + pass);
        CHECK(music.reads + pictures.reads - before <= STEP_READS);
    }
}

static void home_rests_when_no_album_has_a_cover(void)
{
    static FixtureLibrary fixture;
    LibraryStore library_store = {.library = *fixture_library_open(&fixture), .available = true};
    CoverCache cache = {.library = &library_store.library, .available = true};
    HomeArt art;
    Player idle = {0};
    home_art_init(&art, &cache, &library_store, &idle, &BOARD_THEME);
    home_art_update(&art, 1000);
    int reads = fixture.memory.reads;
    home_art_update(&art, 1000 + HOME_ART_CYCLE_MS);
    CHECK_EQUAL(reads, fixture.memory.reads);
    CHECK(!art.cycling);
}

static void home_reuses_the_current_song_art_without_repeated_library_reads(void)
{
    static FixtureLibrary fixture;
    LibraryStore library_store = {.library = *fixture_library_open(&fixture), .available = true};
    CoverCache cache = {.library = &library_store.library};
    Player active = {.library = &library_store.library, .has_track = true, .track = 1};
    HomeArt art;
    home_art_init(&art, &cache, &library_store, &active, &BOARD_THEME);
    home_art_update(&art, 1000);
    CHECK_EQUAL(LIBRARY_NONE, cache.full_album);
    CHECK_EQUAL(active.track, cache.full_track);
    int reads = fixture.memory.reads;
    home_art_update(&art, 2000);
    CHECK_EQUAL(reads, fixture.memory.reads);
    active.has_track = false;
    home_art_update(&art, 3000);
    CHECK(cache.full_album != LIBRARY_NONE);
}

static void long_home_art_caption_scrolls_when_needed(void)
{
    static Color first[480 * 222];
    static Color later[480 * 222];
    settings.settings = settings_defaults();
    build();
    HomeArt *art = &screens.home_art;
    art->has_album = true;
    art->metadata_known = true;
    strcpy(art->title, "A Very Long Song Title For The Home Screen Art Panel Caption");
    strcpy(art->artist, "Short Artist");
    Rect area = {styled.metrics.screen_width - BOARD_LAYOUT.home_art_width,
                 styled.metrics.header_height, BOARD_LAYOUT.home_art_width,
                 styled.metrics.screen_height - styled.metrics.header_height};
    Canvas canvas_a =
        canvas_make(first, (Rect){0, 0, styled.metrics.screen_width, styled.metrics.screen_height});
    Canvas canvas_b =
        canvas_make(later, (Rect){0, 0, styled.metrics.screen_width, styled.metrics.screen_height});
    home_art_update(art, 1000);
    marquee_watch_start();
    home_art_draw(art, &canvas_a, area);
    CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
    CHECK(!rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
    home_art_update(art, 3500);
    home_art_draw(art, &canvas_b, area);
    CHECK(memcmp(first, later, sizeof first) != 0);
}

static void long_home_art_title_wraps_to_two_lines_above_artist(void)
{
    static FixtureLibrary fixture;
    static Color pixels[140 * 192];
    Library *library = fixture_library_open(&fixture);
    LibraryStore library_store = {.library = *library, .available = true};
    CoverCache cache = {.library = &library_store.library};
    HomeArt art;
    Player idle = {0};
    home_art_init(&art, &cache, &library_store, &idle, &BOARD_THEME);
    art.has_album = true;
    art.metadata_known = true;
    static const char TITLE[] = "SkiiTour - Bluetard Bliss Vol 1";
    static const char ARTIST[] = "SkiiTour";
    memcpy(art.title, TITLE, sizeof TITLE);
    memcpy(art.artist, ARTIST, sizeof ARTIST);
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 140, 192});
    home_art_draw(&art, &canvas, (Rect){0, 0, 140, 192});
    int line = font_line_height(BOARD_THEME.fonts.small);
    int top = BOARD_OPEN_REEL ? 192 - 3 * line - 2 : 8 + COVER_FULL_SIZE + 6;
    bool line1 = false;
    bool line2 = false;
    bool artist_line = false;
    for (int x = 6; x < 134; x++) {
        for (int y = top; y < top + line; y++) {
            line1 |= canvas_pixel_at(&canvas, x, y) == BOARD_THEME.colors.text;
        }
        for (int y = top + line; y < top + 2 * line; y++) {
            line2 |= canvas_pixel_at(&canvas, x, y) == BOARD_THEME.colors.text;
        }
        for (int y = top + 2 * line + 2; y < top + 3 * line + 2; y++) {
            artist_line |= canvas_pixel_at(&canvas, x, y) == BOARD_THEME.colors.accent;
        }
    }
    CHECK(line1);
    CHECK(line2);
    CHECK(artist_line);
}

static void shuffle_all_songs_can_be_shown_reordered_and_persisted(void)
{
    start_app();
    open_editor_row(SHUFFLE_ALL);
    tap(KEY_PLAY);
    CHECK(toast_is("Shuffle all songs shown on Home"));
    CHECK_EQUAL(0, saved_settings().home_hidden & (1u << SHUFFLE_ALL));
    press(KEY_PLAY, LONG_HOLD_MS);
    taps(KEY_VOLUME_DOWN, HOME_EDITOR_ITEM_COUNT - 1);
    tap(KEY_PLAY);
    CHECK(toast_is("Shuffle all songs placed"));
    CHECK_EQUAL(SHUFFLE_ALL, saved_settings().home_order[0]);
    app_start();
    CHECK_EQUAL(1, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is(STR_NOW_PLAYING));
    CHECK_EQUAL(SHUFFLE_SONGS, saved_settings().shuffle);
}

static void books_opened_from_home_forget_the_folder_left_with_a_held_back(void)
{
    static const uint8_t ORDER[] = {BOOKS,      MUSIC,    MIXTAPES,    UP_NEXT,
                                    LISTENING,  USB_MODE, CLOCK,       SETTINGS,
                                    AUDIOBOOKS, PODCASTS, NOW_PLAYING, SHUFFLE_ALL};
    build_with(ORDER, (1u << AUDIOBOOKS) | (1u << PODCASTS));
    BooksUi *books = &screens.modules.format.books;
    memcpy(books->path, "/Books/Old/", sizeof "/Books/Old/");
    ScreenAction action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 2000);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &books->books.screen);
    CHECK_EQUAL('\0', books->path[0]);
}

static void shuffle_all_songs_starts_shuffled_playback_from_idle_and_during_playback(void)
{
    static const uint8_t ORDER[] = {SHUFFLE_ALL, MUSIC,    MIXTAPES,    UP_NEXT,
                                    LISTENING,   USB_MODE, CLOCK,       SETTINGS,
                                    AUDIOBOOKS,  PODCASTS, NOW_PLAYING, BOOKS};
    build_with(ORDER, (1u << AUDIOBOOKS) | (1u << PODCASTS));
    player_init(&player, &store.library);
    CHECK(settings_store_save(&settings));
    CHECK(home_row_is(0, SHUFFLE_ALL));
    CHECK_EQUAL(ICON_SHUFFLE, screens.home.model.icon(&screens.home, 0));
    CHECK(screens.home_items[1].context != screens.home_items[6].context);

    fake_hal_set_milliseconds(2000);
    ScreenAction action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 2000);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &screens.now_playing.screen);
    CHECK(player.has_track);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(SHUFFLE_SONGS, player.shuffle);
    CHECK_EQUAL(BROWSE_ALL_SONGS, player.queue.plan.source.kind);
    CHECK_EQUAL(SHUFFLE_SONGS, player.queue.plan.shuffle);
    CHECK_EQUAL(SHUFFLE_SONGS, settings.settings.shuffle);
    CHECK_EQUAL(SHUFFLE_SONGS, saved_settings().shuffle);

    uint32_t first_token = player.current_token;
    uint32_t first_seed = player.queue.plan.seed;
    player_set_shuffle(&player, SHUFFLE_OFF, 1);
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);

    list_view_select(&screens.home.list, 1, 3000);
    CHECK(selected_home_item_is(SHUFFLE_ALL));
    fake_hal_set_milliseconds(3500);
    action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 3500);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &screens.now_playing.screen);
    CHECK(player.current_token != first_token);
    CHECK(player.queue.plan.seed != first_seed);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(SHUFFLE_SONGS, player.shuffle);
    CHECK_EQUAL(SHUFFLE_SONGS, player.queue.plan.shuffle);
    CHECK_EQUAL(BROWSE_ALL_SONGS, player.queue.plan.source.kind);
}

static void shuffle_all_songs_with_no_eligible_music_leaves_playback_untouched(void)
{
    static const uint8_t ORDER[] = {SHUFFLE_ALL, MUSIC,    MIXTAPES,    UP_NEXT,
                                    LISTENING,   USB_MODE, CLOCK,       SETTINGS,
                                    AUDIOBOOKS,  PODCASTS, NOW_PLAYING, BOOKS};
    build_with(ORDER, (1u << AUDIOBOOKS) | (1u << PODCASTS));
    SpokenLibrary spoken;
    Library spoken_lib = *spoken_library_open(&spoken);
    player_init(&player, &store.library);
    CHECK(settings_store_save(&settings));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    uint16_t playing_track = player.track;
    uint32_t playing_token = player.current_token;
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);

    store.available = false;
    list_view_select(&screens.home.list, 1, 4000);
    CHECK(selected_home_item_is(SHUFFLE_ALL));
    ScreenAction action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 4000);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &screens.no_library.screen);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(playing_track, player.track);
    CHECK_EQUAL(playing_token, player.current_token);
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);

    store.library = spoken_lib;
    store.available = true;
    player.library = &store.library;
    player.queue.library = &store.library;
    uint16_t only_song = spoken_library_track(&store.library, SPOKEN_SONG_PATH);
    LibraryHidden hidden = {.count = 1, .tracks = {only_song}};
    store.library.hidden = &hidden;
    action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 4100);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &screens.no_library.screen);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(playing_track, player.track);
    CHECK_EQUAL(playing_token, player.current_token);
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);

    store.library.hidden = NULL;
    action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 4200);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &screens.now_playing.screen);
    CHECK_EQUAL(only_song, player.track);
    CHECK(!player.spoken);
    CHECK_EQUAL(SHUFFLE_SONGS, player.shuffle);
    CHECK_EQUAL(SHUFFLE_SONGS, player.queue.plan.shuffle);
    spoken_library_close(&spoken);
}

static void shuffle_all_songs_services_playback_and_toasts_when_playback_fails(void)
{
    static const uint8_t ORDER[] = {SHUFFLE_ALL, MUSIC,    MIXTAPES,    UP_NEXT,
                                    LISTENING,   USB_MODE, CLOCK,       SETTINGS,
                                    AUDIOBOOKS,  PODCASTS, NOW_PLAYING, BOOKS};
    build_with(ORDER, (1u << AUDIOBOOKS) | (1u << PODCASTS));
    player_init(&player, &store.library);
    CHECK(settings_store_save(&settings));
    int audio_before = fake_hal_audio_service_count();
    int alive_before = fake_hal_keep_alive_count();
    fake_hal_audio_refuse_plays(100);
    toast = (Toast){0};
    ScreenAction action = screens.home.screen.handle_key(
        &screens.home, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 2000);
    CHECK(fake_hal_audio_service_count() > audio_before);
    CHECK(fake_hal_keep_alive_count() > alive_before);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);
    CHECK(toast.visible);
    CHECK(strcmp(toast.text, i18n_text(STR_SONG_FAILED)) == 0);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(shuffle_all_songs_services_playback_and_toasts_when_playback_fails),
        TEST_CASE(the_default_home_shows_playback_destinations_only_with_a_track),
        TEST_CASE(selected_now_playing_stays_readable_in_large_portrait),
        TEST_CASE(portrait_home_cover_stays_above_the_menu),
        TEST_CASE(scrolling_home_moves_the_scrollbar_and_keeps_the_artwork_still),
        TEST_CASE(long_home_art_caption_scrolls_when_needed),
        TEST_CASE(now_playing_ignores_a_saved_hide_bit_and_opens_the_existing_screen),
        TEST_CASE(all_twelve_home_rows_scroll_into_view_in_both_orientations),
        TEST_CASE(spoken_shelves_are_reachable_from_music_when_present),
        TEST_CASE(music_opens_on_cover_flow_and_lists_the_default_order),
        TEST_CASE(the_editor_omits_now_playing_and_marks_the_default_hidden_items),
        TEST_CASE(home_lists_the_saved_order_without_the_hidden_items),
        TEST_CASE(missing_cover_storage_does_not_walk_every_album),
        TEST_CASE(home_looks_for_covers_in_small_steps_in_a_large_library),
        TEST_CASE(home_rests_when_no_album_has_a_cover),
        TEST_CASE(home_reuses_the_current_song_art_without_repeated_library_reads),
        TEST_CASE(long_home_art_title_wraps_to_two_lines_above_artist),
        TEST_CASE(now_playing_and_up_next_still_appear_only_with_a_track),
        TEST_CASE(a_shown_shelf_item_still_needs_its_shelf),
        TEST_CASE(settings_stays_on_home_even_when_the_mask_names_it),
        TEST_CASE(the_selected_item_keeps_the_selection_when_home_is_rearranged),
        TEST_CASE(a_selected_item_that_is_hidden_gives_the_selection_to_the_first_row),
        TEST_CASE(the_now_playing_start_screen_selects_now_playing_wherever_it_is),
        TEST_CASE(every_saved_music_start_screen_builds_its_path),
        TEST_CASE(missing_screen_modules_return_safe_fallbacks),
        TEST_CASE(hiding_an_item_in_the_editor_takes_it_off_home_and_saves),
        TEST_CASE(a_hidden_item_offers_show_and_comes_back),
        TEST_CASE(holding_play_picks_an_item_up_and_volume_moves_it),
        TEST_CASE(books_can_be_hidden_in_the_editor_and_stays_hidden),
        TEST_CASE(books_can_be_moved_to_every_editor_row),
        TEST_CASE(music_hold_edits_the_selected_row_and_survives_restart),
        TEST_CASE(music_editor_observes_shelves_and_uses_saved_order_for_start_paths),
        TEST_CASE(music_editor_guards_the_last_regular_row_and_rolls_back_failed_saves),
        TEST_CASE(a_failed_reorder_leaves_the_editor_and_home_on_the_saved_order),
        TEST_CASE(a_failed_visibility_toggle_keeps_the_saved_row_state),
        TEST_CASE(a_moved_order_survives_a_restart),
        TEST_CASE(back_cancels_a_move_and_keeps_the_saved_order),
        TEST_CASE(settings_stays_visible_when_play_is_pressed),
        TEST_CASE(leaving_during_a_move_discards_it),
        TEST_CASE(reset_shows_every_item_in_the_default_order),
        TEST_CASE(the_reset_row_cannot_be_picked_up),
        TEST_CASE(shuffle_all_songs_can_be_shown_reordered_and_persisted),
        TEST_CASE(books_opened_from_home_forget_the_folder_left_with_a_held_back),
        TEST_CASE(shuffle_all_songs_starts_shuffled_playback_from_idle_and_during_playback),
        TEST_CASE(shuffle_all_songs_with_no_eligible_music_leaves_playback_untouched),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
