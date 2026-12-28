#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "player.h"
#include "screens/playing_work.h"
#include "screens/up_next_screen.h"
#include "tape_fixture.h"
#include "test_pack.h"
#include "ui/marquee.h"

enum {
    BACK_IN_BLACK = 0,
    HELP = 2,
    ARMY_OF_ME = 3,
    SEED = 7
};

static const char ARMY_OF_ME_PATH[] = "/Various Artists/The Best of Something/02 - Army of Me.flac";
static const char SHOOT_TO_THRILL_PATH[] = "/AC DC/Back In Black/1-02 - Shoot to Thrill.flac";

static FixtureLibrary fixture;
static Player player;
static UpNextScreen up_next;
static Screen *screen;
static Toast toast;

static BrowseQuery back_in_black(void)
{
    return (BrowseQuery){.kind = BROWSE_ALBUM_TRACKS,
                         .group = LIBRARY_ARTISTS,
                         .subject = BACK_IN_BLACK,
                         .artist = LIBRARY_NONE};
}

static void play_album_from(uint32_t position)
{
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, back_in_black(), position, SEED));
}

static void open_up_next(void)
{
    toast = (Toast){0};
    screen = up_next_screen_init(&up_next, (UpNextConfig){.library = &fixture.library,
                                                          .theme = &BOARD_THEME,
                                                          .player = &player,
                                                          .toast = &toast});
    screen->enter(screen->context, 100);
}

static int row_count(void)
{
    return up_next.count;
}

static bool row_is(int index, const char *label, const char *detail)
{
    const char *shown_label = up_next.model.label(up_next.model.context, index);
    const char *shown_detail =
        index == 0 ? up_next_screen_badge(&up_next, index) : up_next_screen_artist(&up_next, index);
    return strcmp(label, shown_label) == 0 && shown_detail != NULL &&
           strcmp(detail, shown_detail) == 0;
}

static ScreenAction press(Key key)
{
    return screen->handle_key(screen->context, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS},
                              200);
}

static ScreenAction choose_row(int index)
{
    for (int step = 0; step < index; step++) {
        press(KEY_VOLUME_UP);
    }
    return press(KEY_PLAY);
}

static bool playing_path_is(const char *expected)
{
    const char *path = fake_hal_audio_playing_path();
    return path != NULL && strcmp(expected, path) == 0;
}

static void the_playing_song_comes_first_then_the_list(void)
{
    play_album_from(0);
    open_up_next();
    CHECK_EQUAL(2, row_count());
    CHECK(row_is(0, "Hells Bells", "Playing"));
    CHECK(row_is(1, "Shoot to Thrill", "AC/DC"));
}

static void the_rows_show_the_artist_and_mark_the_next_song(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    CHECK(strcmp("AC/DC", up_next_screen_artist(&up_next, 0)) == 0);
    CHECK(strcmp("Next", up_next_screen_badge(&up_next, 1)) == 0);
    CHECK(up_next_screen_badge(&up_next, 2) == NULL);
}

#if BOARD_COMPACT_DISPLAY
static void the_mini_queue_fits_three_tracks_and_keeps_the_selected_artist(void)
{
    static Color pixels[480 * 480];
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    CHECK(up_next.list.visible_rows >= 3);
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, BOARD_THEME.metrics.screen_width, BOARD_THEME.metrics.screen_height});
    screen->draw(screen->context, &canvas);
    int second_artist_y = BOARD_THEME.metrics.header_height + BOARD_THEME.metrics.row_height +
                          font_line_height(BOARD_THEME.fonts.small) - 3 +
                          BOARD_THEME.metrics.row_height;
    int inked = 0;
    for (int y = second_artist_y; y < second_artist_y + font_line_height(BOARD_THEME.fonts.small);
         y++) {
        for (int x = 0; x < BOARD_THEME.metrics.screen_width / 2; x++) {
            inked += canvas_pixel_at(&canvas, x, y) != BOARD_THEME.colors.background ? 1 : 0;
        }
    }
    CHECK(inked > 0);
    press(KEY_VOLUME_UP);
    press(KEY_VOLUME_UP);
    CHECK_EQUAL(2, up_next.list.selected);
    CHECK_EQUAL(0, up_next.list.top);
    CHECK(row_is(2, "Army of Me", "Björk"));
}
#endif

static Screen music;

static void a_lone_song_offers_to_add_tracks_from_music(void)
{
    play_album_from(1);
    open_up_next();
    up_next.config.music = &music;
    CHECK_EQUAL(1, row_count());
    CHECK_EQUAL(2, up_next.model.count(up_next.model.context));
    CHECK(strcmp("Add tracks from Music", up_next.model.label(up_next.model.context, 1)) == 0);
    CHECK(up_next.model.opens(up_next.model.context, 1));
    CHECK(up_next_screen_badge(&up_next, 1) == NULL);
    ScreenAction action = choose_row(1);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &music);
}

static void nothing_playing_shows_no_rows_and_draws(void)
{
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    open_up_next();
    CHECK_EQUAL(0, row_count());
    CHECK_EQUAL(0, up_next.model.count(up_next.model.context));
    CHECK(up_next.model.detail == NULL);
    CHECK(strcmp("", up_next_screen_artist(&up_next, 0)) == 0);
    static Color pixels[480 * 480];
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, BOARD_THEME.metrics.screen_width, BOARD_THEME.metrics.screen_height});
    screen->draw(screen->context, &canvas);
}

static void a_paused_song_says_so(void)
{
    play_album_from(0);
    player_toggle_pause(&player);
    open_up_next();
    CHECK(row_is(0, "Hells Bells", "Paused"));
}

static void added_songs_come_before_the_list(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    CHECK_EQUAL(3, row_count());
    CHECK(row_is(1, "Help!", "The Beatles"));
    CHECK(row_is(2, "Shoot to Thrill", "AC/DC"));
}

static void the_last_song_has_nothing_after_it(void)
{
    play_album_from(1);
    open_up_next();
    CHECK_EQUAL(1, row_count());
}

static void repeat_all_shows_the_list_wrapping_round(void)
{
    play_album_from(1);
    player_set_repeat(&player, REPEAT_ALL);
    open_up_next();
    CHECK_EQUAL(2, row_count());
    CHECK(row_is(1, "Hells Bells", "AC/DC"));
}

static void choosing_an_added_song_plays_it_and_returns(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    ScreenAction action = choose_row(2);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK(playing_path_is(ARMY_OF_ME_PATH));
    CHECK_EQUAL(0, player.up_next.count);
}

static void choosing_a_list_song_skips_the_added_ones(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    ScreenAction action = choose_row(2);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(0, player.up_next.count);
}

static void choosing_the_playing_song_just_returns(void)
{
    play_album_from(0);
    open_up_next();
    int plays = fake_hal_audio_play_count();
    ScreenAction action = choose_row(0);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void back_returns_to_now_playing(void)
{
    play_album_from(0);
    open_up_next();
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void holding_an_added_song_opens_edit_actions(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    press(KEY_VOLUME_UP);
    ScreenAction action = screen->handle_key(
        screen->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 250);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
}

static Screen *open_actions_on(int row)
{
    list_view_select(&up_next.list, row, 200);
    ScreenAction action = screen->handle_key(
        screen->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 250);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target != NULL);
    action.target->enter(action.target->context, 250);
    return action.target;
}

static int action_count(void)
{
    return up_next.actions.model.count(up_next.actions.model.context);
}

static const char *action_label(int row)
{
    return up_next.actions.model.label(up_next.actions.model.context, row);
}

static ScreenAction choose_action(Screen *actions, const char *label)
{
    int count = action_count();
    for (int row = 0; row < count; row++) {
        if (strcmp(action_label(row), label) != 0) {
            continue;
        }
        list_view_select(&up_next.actions.list, row, 300);
        actions->update(actions->context, 300);
        return actions->handle_key(actions->context,
                                   (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 300);
    }
    CHECK(false);
    return screen_action_none();
}

static void moving_a_song_returns_to_its_new_row(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    Screen *actions = open_actions_on(2);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Play next").type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(1, up_next.list.selected);
    CHECK(row_is(1, "Army of Me", "Björk"));
    CHECK(row_is(2, "Help!", "The Beatles"));
    CHECK_EQUAL(ARMY_OF_ME, player.up_next.tracks[0]);
}

static void moving_a_song_later_then_earlier_keeps_it_selected(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    Screen *actions = open_actions_on(1);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Move later").type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(2, up_next.list.selected);
    actions = open_actions_on(2);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Move earlier").type);
    screen->enter(screen->context, 400);
    CHECK_EQUAL(1, up_next.list.selected);
    CHECK_EQUAL(HELP, player.up_next.tracks[0]);
}

static void removing_the_last_added_song_clamps_selection(void)
{
    play_album_from(1);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    Screen *actions = open_actions_on(1);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Remove").type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(1, row_count());
    CHECK_EQUAL(0, up_next.list.selected);
    CHECK_EQUAL(0, player.up_next.count);
}

static void holding_the_playing_song_can_clear_only_added_songs(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    Screen *actions = open_actions_on(0);
    CHECK_EQUAL(2, action_count());
    CHECK(strcmp("Clear added", action_label(0)) == 0);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Clear added").type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(2, row_count());
    CHECK_EQUAL(0, up_next.list.selected);
    CHECK(row_is(1, "Shoot to Thrill", "AC/DC"));
}

static void generated_rows_offer_editing_with_unavailable_moves_hidden(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    open_actions_on(1);
    CHECK_EQUAL(3, action_count());
    CHECK(strcmp("Move later", action_label(0)) == 0);
    CHECK(strcmp("Remove", action_label(1)) == 0);
    list_view_select(&up_next.list, 3, 300);
    ScreenAction action = screen->handle_key(
        screen->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_LONG_PRESS}, 350);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
}

static void a_failed_save_keeps_the_actions_open_for_retry(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    Screen *actions = open_actions_on(1);
    fake_hal_fail_music_writes(true);
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose_action(actions, "Remove").type);
    CHECK_EQUAL(1, player.up_next.count);
    CHECK(toast.visible);
    CHECK(strcmp("Couldn't save queue", toast.text) == 0);
    fake_hal_fail_music_writes(false);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Remove").type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(0, player.up_next.count);
}

static void playback_during_an_action_menu_rejects_the_stale_selection(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    Screen *actions = open_actions_on(1);
    int count = action_count();
    fake_hal_audio_finish_track();
    player_update(&player, 275);
    CHECK_EQUAL(count, action_count());
    CHECK(strcmp("Move later", action_label(0)) == 0);
    int writes = fake_hal_write_count();
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Remove").type);
    CHECK_EQUAL(writes, fake_hal_write_count());
    CHECK(toast.visible);
    CHECK(strcmp("Queue changed; try again", toast.text) == 0);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(1, player.up_next.count);
    CHECK_EQUAL(ARMY_OF_ME, player.up_next.tracks[0]);
    CHECK(row_is(0, "Help!", "Playing"));
}

static void check_editing_says(void (*load)(Player *player), StringId refusal)
{
    play_album_from(0);
    load(&player);
    open_up_next();
    open_actions_on(1);
    int count = action_count();
    CHECK(count > 0);
    for (int row = 0; row < count; row++) {
        Screen *actions = open_actions_on(1);
        toast = (Toast){0};
        CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, action_label(row)).type);
        CHECK(strcmp(i18n_text(refusal), toast.text) == 0);
        screen->enter(screen->context, 350);
    }
}

static void editing_with_a_two_sided_mixtape_loaded_says_it_is_not_available(void)
{
    check_editing_says(tape_fixture_load, STR_TAPE_QUEUE_LOCKED);
}

static void editing_with_a_cd_r_loaded_says_it_is_not_available(void)
{
    check_editing_says(tape_fixture_load_disc, STR_DISC_QUEUE_LOCKED);
}

static void playback_refreshes_rows_without_scrolling(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    open_up_next();
    player_toggle_pause(&player);
    screen->update(screen->context, 200);
    CHECK(row_is(0, "Hells Bells", "Paused"));
    player_toggle_pause(&player);
    fake_hal_audio_finish_track();
    player_update(&player, 300);
    screen->update(screen->context, 300);
    CHECK_EQUAL(2, row_count());
    CHECK(row_is(0, "Help!", "Playing"));
    CHECK(row_is(1, "Shoot to Thrill", "AC/DC"));
}

static void backing_out_of_actions_preserves_the_selected_row(void)
{
    play_album_from(0);
    player_add_to_up_next(&player, HELP);
    player_add_to_up_next(&player, ARMY_OF_ME);
    open_up_next();
    Screen *actions = open_actions_on(2);
    ScreenAction action = actions->handle_key(
        actions->context, (KeyEvent){.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS}, 300);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    screen->enter(screen->context, 350);
    CHECK_EQUAL(2, up_next.list.selected);
    CHECK_EQUAL(2, player.up_next.count);
}

static void finish_edit(void)
{
    for (uint32_t step = 0; step < 100 && player_queue_busy(&player); step++) {
        player_update(&player, step);
    }
    CHECK(!player_queue_busy(&player));
    screen->update(screen->context, 500);
}

static void generated_row_removal_is_reachable_without_starting_a_song(void)
{
    play_album_from(0);
    open_up_next();
    int plays = fake_hal_audio_play_count();
    Screen *actions = open_actions_on(1);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Remove").type);
    screen->enter(screen->context, 350);
    CHECK(player_queue_busy(&player));
    finish_edit();
    CHECK_EQUAL(PLAYER_QUEUE_EDITED, player.editing.result);
    CHECK_EQUAL(1, row_count());
    CHECK_EQUAL(0, up_next.list.selected);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK(row_is(0, "Hells Bells", "Playing"));
}

static void the_current_song_menu_can_snapshot_then_keep_only_the_current_song(void)
{
    play_album_from(0);
    open_up_next();
    Screen *actions = open_actions_on(0);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Edit full queue").type);
    screen->enter(screen->context, 350);
    finish_edit();
    CHECK_EQUAL(2, row_count());
    CHECK(player.queue.stored_order != NULL);
    actions = open_actions_on(0);
    CHECK_EQUAL(SCREEN_ACTION_POP, choose_action(actions, "Keep current").type);
    screen->enter(screen->context, 400);
    finish_edit();
    CHECK_EQUAL(1, row_count());
    CHECK_EQUAL(0, player.track);
    open_actions_on(0);
    CHECK_EQUAL(1, action_count());
    CHECK(strcmp("Keep current", action_label(0)) == 0);
}

static void selected_up_next_artist_scrolls_when_longer_than_its_row(void)
{
    static Color first[480 * 480];
    static Color later[480 * 480];
    play_album_from(0);
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    toast = (Toast){0};
    screen = up_next_screen_init(&up_next, (UpNextConfig){.library = &fixture.library,
                                                          .theme = &theme,
                                                          .player = &player,
                                                          .toast = &toast});
    screen->enter(screen->context, 100);
    strcpy(playing_work_up_next()->details[0],
           "An Extraordinarily Long Artist Name For The Up Next Row");
    Canvas canvas_a =
        canvas_make(first, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    Canvas canvas_b =
        canvas_make(later, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    up_next.now_ms = 100;
    marquee_watch_start();
    screen->draw(screen->context, &canvas_a);
    CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
    CHECK(!rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
    up_next.now_ms = 3000;
    screen->draw(screen->context, &canvas_b);
    CHECK(memcmp(first, later, sizeof first) != 0);
}

static void attach_right_to_left(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ar", "Arabic", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));
}

static bool has_ink(const Canvas *canvas, Rect area, Color ink)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (canvas_pixel_at(canvas, x, y) == ink) {
                return true;
            }
        }
    }
    return false;
}

static void check_next_row_reads_from_the_right(const Canvas *canvas, const Theme *theme,
                                                const char *artist)
{
    const Font *font = theme->fonts.small;
    Rect rows = theme_content_area(theme);
    if (up_next.count > up_next.list.visible_rows) {
        rows = list_view_row_area(&up_next.list, rows);
    }
    int height = theme->metrics.row_height + font_line_height(font);
    int pad = theme->metrics.padding;
    int wide = text_width(font, artist);
    int top = rows.y + height;
    Rect badge = {rows.x + pad, top, text_width(font, up_next_screen_badge(&up_next, 1)), height};
    Rect name = {rows.x + rows.width - pad - wide, top, wide, height};
    int gap = badge.x + badge.width + 1;
    CHECK(has_ink(canvas, badge, theme->colors.text_secondary));
    CHECK(has_ink(canvas, name, theme->colors.text_secondary));
    CHECK(
        !has_ink(canvas, (Rect){gap, top, name.x - 1 - gap, height}, theme->colors.text_secondary));
}

static void draw_next_row(Orientation orientation, const char *artist)
{
    static Color pixels[480 * 480];
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, orientation);
    theme.colors.text_secondary = COLOR_RGB(0, 255, 0);
    screen = up_next_screen_init(&up_next, (UpNextConfig){.theme = &theme,
                                                          .library = &fixture.library,
                                                          .player = &player,
                                                          .toast = &toast});
    screen->enter(screen->context, 100);
    strcpy(playing_work_up_next()->details[1], artist);
    Rect whole = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, whole);
    screen->draw(screen->context, &canvas);
    check_next_row_reads_from_the_right(&canvas, &theme, artist);
}

static void rtl_up_next_puts_the_artist_right_and_the_badge_left(void)
{
    play_album_from(0);
    attach_right_to_left();
    toast = (Toast){0};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        draw_next_row((Orientation)orientation, "An Artist");
    }
    i18n_detach();
}

static void rtl_up_next_scrollbar_stays_clear_of_rows(void)
{
    static Color pixels[480 * 480];
    attach_right_to_left();
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, SEED));
    Theme theme = BOARD_THEME;
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    theme.colors.accent = COLOR_RGB(0, 255, 255);
    theme.colors.scrollbar_thumb = COLOR_RGB(255, 255, 0);
    toast = (Toast){0};
    screen = up_next_screen_init(&up_next, (UpNextConfig){.theme = &theme,
                                                          .library = &fixture.library,
                                                          .player = &player,
                                                          .toast = &toast});
    screen->enter(screen->context, 100);
    CHECK(up_next.count > up_next.list.visible_rows);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    screen->draw(screen->context, &canvas);

    Rect content = theme_content_area(&theme);
    int inset = theme.metrics.scrollbar_inset;
    int bar_w = theme.metrics.scrollbar_width;
    bool thumb_on_left = false;
    bool focus_in_bar = false;
    for (int y = content.y + inset; y < content.y + theme.metrics.row_height; y++) {
        for (int x = inset; x < inset + bar_w; x++) {
            Color c = canvas_pixel_at(&canvas, x, y);
            thumb_on_left |=
                c == color_between(theme.colors.scrollbar_thumb, theme.colors.text, 1, 3);
            focus_in_bar |= c == theme.colors.accent;
        }
    }
    CHECK(thumb_on_left);
    CHECK(!focus_in_bar);

    i18n_detach();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(rtl_up_next_scrollbar_stays_clear_of_rows),
        TEST_CASE(rtl_up_next_puts_the_artist_right_and_the_badge_left),
        TEST_CASE(the_playing_song_comes_first_then_the_list),
        TEST_CASE(generated_row_removal_is_reachable_without_starting_a_song),
        TEST_CASE(the_current_song_menu_can_snapshot_then_keep_only_the_current_song),
        TEST_CASE(holding_an_added_song_opens_edit_actions),
        TEST_CASE(moving_a_song_returns_to_its_new_row),
        TEST_CASE(moving_a_song_later_then_earlier_keeps_it_selected),
        TEST_CASE(removing_the_last_added_song_clamps_selection),
        TEST_CASE(holding_the_playing_song_can_clear_only_added_songs),
        TEST_CASE(generated_rows_offer_editing_with_unavailable_moves_hidden),
        TEST_CASE(a_failed_save_keeps_the_actions_open_for_retry),
        TEST_CASE(playback_during_an_action_menu_rejects_the_stale_selection),
        TEST_CASE(editing_with_a_two_sided_mixtape_loaded_says_it_is_not_available),
        TEST_CASE(editing_with_a_cd_r_loaded_says_it_is_not_available),
        TEST_CASE(playback_refreshes_rows_without_scrolling),
        TEST_CASE(backing_out_of_actions_preserves_the_selected_row),
        TEST_CASE(nothing_playing_shows_no_rows_and_draws),
        TEST_CASE(a_paused_song_says_so),
        TEST_CASE(the_rows_show_the_artist_and_mark_the_next_song),
        TEST_CASE(selected_up_next_artist_scrolls_when_longer_than_its_row),
#if BOARD_COMPACT_DISPLAY
        TEST_CASE(the_mini_queue_fits_three_tracks_and_keeps_the_selected_artist),
#endif
        TEST_CASE(a_lone_song_offers_to_add_tracks_from_music),
        TEST_CASE(added_songs_come_before_the_list),
        TEST_CASE(the_last_song_has_nothing_after_it),
        TEST_CASE(repeat_all_shows_the_list_wrapping_round),
        TEST_CASE(choosing_an_added_song_plays_it_and_returns),
        TEST_CASE(choosing_a_list_song_skips_the_added_ones),
        TEST_CASE(choosing_the_playing_song_just_returns),
        TEST_CASE(back_returns_to_now_playing),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
