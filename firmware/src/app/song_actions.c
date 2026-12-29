#include <stdbool.h>
#include <stddef.h>

#include "app_screens.h"
#include "browse_screen.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "favorite_playlist.h"
#include "hal/storage.h"
#include "screens/now_playing_internal.h"
#include "ui/icons.h"

enum {
    ACTION_ALWAYS,
    ACTION_INFO,
    ACTION_TAGS,
    ACTION_MANAGE
};

typedef struct SongAction {
    StringId label;
    ScreenAction (*select)(void *context);
    uint8_t needs;
    bool opens;
    ListRowRole role;
    IconId icon;
    const char *(*value)(const void *context);
} SongAction;

static const SongAction SONG_ACTIONS[] = {
    {STR_PLAY_NEXT, browse_song_play_next, ACTION_ALWAYS, false, LIST_ROW_PLAIN, ICON_NEXT, NULL},
    {STR_ADD_TO_UP_NEXT, browse_song_add_to_up_next, ACTION_ALWAYS, false, LIST_ROW_PLAIN,
     ICON_QUEUE, NULL},
    [SONG_ACTION_FAVORITE] = {STR_ADD_TO_FAVORITE_PLAYLIST, browse_song_add_to_favorites,
                              ACTION_MANAGE, false, LIST_ROW_PLAIN, ICON_FAVORITE, NULL},
    {STR_ADD_TO_TAPE, browse_song_add_to_tape, ACTION_MANAGE, true, LIST_ROW_PLAIN, ICON_MIXTAPE,
     NULL},
    {STR_TRACK_INFO, browse_song_open_info, ACTION_INFO, true, LIST_ROW_PLAIN, ICON_INFO, NULL},
    {STR_PERSONAL_TAGS, browse_song_open_tags, ACTION_TAGS, true, LIST_ROW_PLAIN, ICON_TAG, NULL},
    {STR_HIDE_TRACK, browse_song_manage, ACTION_MANAGE, false, LIST_ROW_PLAIN, ICON_HIDE,
     browse_song_keep_file},
    {STR_DELETE_FILE_ASK, browse_song_manage, ACTION_MANAGE, false, LIST_ROW_DANGER_DIVIDED,
     ICON_DELETE, BOARD_COMPACT_DISPLAY ? NULL : browse_song_erase_from_storage},
};

Screen *browse_pool_song_actions(BrowsePool *pool, uint16_t track, const char *name,
                                 uint32_t now_ms)
{
    SongActions *actions = &pool->song_actions;
    actions->track = track;
    actions->remove_favorite = false;
    StringBuilder title = string_builder_make(actions->title, sizeof actions->title);
    string_builder_append(&title, name);
    const bool offered[] = {true, pool->config.info != NULL, pool->config.tags != NULL,
                            pool->config.manage != NULL};
    int count = 0;
    for (size_t index = 0; index < sizeof SONG_ACTIONS / sizeof SONG_ACTIONS[0]; index++) {
        const SongAction *action = &SONG_ACTIONS[index];
        if (offered[action->needs]) {
            actions->items[count++] = (MenuItem){.label = i18n_text(action->label),
                                                 .select = action->select,
                                                 .context = pool,
                                                 .opens = action->opens,
                                                 .role = (uint8_t)action->role,
                                                 .icon = (uint8_t)action->icon,
                                                 .value = action->value};
        }
    }
    MenuConfig config = {.title = actions->title,
                         .items = actions->items,
                         .item_count = count,
                         .theme = pool->config.theme};
    Screen *screen = menu_screen_init(&actions->menu, config);
    actions->menu.list.compact_portrait = true;
    actions->menu.now_ms = now_ms;
    return screen;
}

static ScreenAction skip_song(const BrowsePool *pool, Key key)
{
    Screen *playing = pool->config.now_playing;
    KeyEvent event = {.key = key, .chord = KEY_CHORD_PLAY};
    (void)playing->handle_key(playing->context, event, pool->song_actions.menu.now_ms);
    return screen_action_pop();
}

static ScreenAction next_song(void *context)
{
    return skip_song(context, KEY_VOLUME_UP);
}

static ScreenAction previous_song(void *context)
{
    return skip_song(context, KEY_VOLUME_DOWN);
}

void browse_offer_skipping(BrowsePool *pool)
{
    MenuItem *items = pool->song_actions.items;
    items[0].label = i18n_text(STR_BUTTON_NEXT);
    items[0].select = next_song;
    items[1].label = i18n_text(STR_BUTTON_PREVIOUS);
    items[1].select = previous_song;
    items[1].icon = ICON_PREVIOUS;
}

static MenuItem *repeat_action(BrowsePool *pool, int row)
{
    SongActions *actions = &pool->song_actions;
    for (int last = actions->menu.config.item_count++; last > row; last--) {
        actions->items[last] = actions->items[last - 1];
    }
    return &actions->items[row + 1];
}

void browse_offer_folder(BrowsePool *pool)
{
    const Library *library = pool->config.library;
    uint16_t track = pool->song_actions.track;
    LibraryTrack song;
    LibraryFolder folder;
    if (!library_hidden(library, track) && library_read_track(library, track, &song) &&
        library_read_folder(library, song.folder, &folder)) {
        MenuItem *item = repeat_action(pool, SONG_ACTION_FOLDER - 1);
        item->label = i18n_text(STR_SHOW_IN_FOLDER);
        item->select = browse_song_manage;
        item->icon = ICON_FOLDER;
    }
}

#if BOARD_INPUT_HAS_WHEEL
static ScreenAction leave_now_playing(void *context)
{
    return screen_action_push(context);
}

static ScreenAction replace_now_playing_menu(void *context)
{
    return context != NULL ? screen_action_replace(context) : screen_action_none();
}

static void insert_front(BrowsePool *pool, StringId label, ScreenAction (*select)(void *context),
                         void *context, IconId icon, bool opens)
{
    MenuItem *item = repeat_action(pool, 0) - 1;
    *item = (MenuItem){.label = i18n_text(label),
                       .select = select,
                       .context = context,
                       .opens = opens,
                       .role = LIST_ROW_PLAIN,
                       .icon = (uint8_t)icon};
}

void browse_offer_leaving(BrowsePool *pool, Screen *below, Screen *quick_settings, Screen *lyrics)
{
    if (lyrics != NULL) {
        insert_front(pool, STR_LYRICS, replace_now_playing_menu, lyrics, ICON_KEY_MENU, true);
    }
    if (quick_settings != NULL) {
        insert_front(pool, STR_QUICK_SETTINGS, replace_now_playing_menu, quick_settings,
                     ICON_SETTINGS, true);
    }
    insert_front(pool, STR_LEAVE_NOW_PLAYING, leave_now_playing, below, ICON_TURN_CCW, false);
}
#endif

static bool editable_favorites(const Library *library, uint16_t track)
{
    LibraryTrack record;
    char prefix[3];
    if (!library_read_track(library, track, &record) ||
        !library_read_string(library, record.path, prefix, sizeof prefix)) {
        return false;
    }
    bool internal = prefix[0] == DRIVE_PATH_INTERNAL && prefix[1] == '/';
    HalFile file;
    if (!hal_file_open(&file, internal ? FAVORITE_PLAYLIST_INTERNAL : FAVORITE_PLAYLIST_PATH)) {
        return false;
    }
    char signature[sizeof FAVORITE_PLAYLIST_SIGNATURE - 1];
    bool owned = file.size == FAVORITE_PLAYLIST_BYTES &&
                 hal_file_read(file, FAVORITE_PLAYLIST_BYTES - sizeof signature, signature,
                               sizeof signature) &&
                 __builtin_memcmp(signature, FAVORITE_PLAYLIST_SIGNATURE, sizeof signature) == 0;
    hal_file_close(&file);
    return owned;
}

static StringId favorite_label(const Library *library, uint16_t track)
{
    if (library->extra == NULL || !favorite_playlist_contains(library->extra, track)) {
        return STR_ADD_TO_FAVORITE_PLAYLIST;
    }
    return editable_favorites(library, track) ? STR_REMOVE_FROM_FAVORITE_PLAYLIST
                                              : STR_FAVORITE_ALREADY;
}

void browse_offer_favorite_removal(BrowsePool *pool)
{
    SongActions *menu = &pool->song_actions;
    if (pool->config.manage == NULL) {
        return;
    }
    StringId label = favorite_label(pool->config.library, menu->track);
    MenuItem *favorite = &menu->items[SONG_ACTION_FAVORITE];
    favorite->label = i18n_text(label);
    menu->remove_favorite = label == STR_REMOVE_FROM_FAVORITE_PLAYLIST;
    if (label == STR_FAVORITE_ALREADY) {
        favorite->select = NULL;
    }
}

Screen *browse_track_actions(BrowseScreen *browse, uint16_t track, const char *name)
{
    BrowsePool *pool = browse->pool;
    Screen *screen = browse_pool_song_actions(pool, track, name, browse->now_ms);
    const LibraryExtraPlaylist *extra = pool->config.library->extra;
    if (browse->query.kind == BROWSE_PLAYLIST_TRACKS && extra != NULL &&
        browse->query.subject == extra->playlist) {
        browse_offer_favorite_removal(pool);
    }
    return screen;
}

enum {
    QUICK_TIMEOUT_MS = 4000,
    QUICK_ICON_SIZE = 12
};

static void open_quick(NowPlayingScreen *playing, uint32_t now_ms)
{
    Player *player = playing->config.player;
    playing->quick = (PlaybackMenu){
        .action = QUICK_PLAY,
        .token = player_token(player),
        .touched_ms = now_ms,
        .favorite = (uint16_t)favorite_label(playing->config.library, player->track)};
    playing->screen.redraw = true;
}

#if !BOARD_INPUT_HAS_WHEEL
static ScreenAction open_quick_from_actions(void *context)
{
    BrowsePool *pool = context;
    open_quick(pool->config.now_playing->context, pool->song_actions.menu.now_ms);
    return screen_action_pop();
}
#endif

static BrowsePool *playing_pool(NowPlayingScreen *playing)
{
    AppScreens *screens = (AppScreens *)((char *)playing - offsetof(AppScreens, now_playing));
    return &screens->browse;
}

ScreenAction now_playing_actions(NowPlayingScreen *playing, uint32_t now_ms)
{
    if (!playing->status.has_track) {
        return screen_action_none();
    }
    BrowsePool *pool = playing_pool(playing);
    Screen *actions = browse_pool_song_actions(pool, playing->status.track, playing->title, now_ms);
    browse_offer_favorite_removal(pool);
    browse_offer_skipping(pool);
    browse_offer_folder(pool);
#if BOARD_INPUT_HAS_WHEEL
    browse_offer_leaving(pool, playing->below, playing->config.quick_settings,
                         playing->config.lyrics);
#else
    // Management actions are addressed from the end of the menu.
    int after = pool->config.manage != NULL ? SONG_ACTION_FAVORITE : 1;
    *repeat_action(pool, after) = (MenuItem){.label = i18n_text(STR_QUICK_MENU),
                                             .select = open_quick_from_actions,
                                             .context = pool,
                                             .icon = ICON_CONTROLS};
#endif
    return screen_action_push(actions);
}

void now_playing_quick_update(NowPlayingScreen *playing, uint32_t now_ms)
{
    PlaybackMenu *menu = &playing->quick;
    if (menu->action != QUICK_CLOSED &&
        (deadline_elapsed(now_ms, menu->touched_ms, QUICK_TIMEOUT_MS) ||
         !playing->config.player->has_track ||
         menu->token != player_token(playing->config.player))) {
        menu->action = QUICK_CLOSED;
        playing->screen.redraw = true;
    }
}

static void move_quick(NowPlayingScreen *playing, int step)
{
    PlaybackMenu *menu = &playing->quick;
    if (menu->action != QUICK_PREVIEW) {
        int row = (int)menu->action - 1 + step % QUICK_FAVORITE;
        menu->action = (uint8_t)(1 + (row + QUICK_FAVORITE) % QUICK_FAVORITE);
        return;
    }
    uint32_t duration = playing->status.duration_ms;
    uint32_t jump = duration / NOW_PLAYING_TURN_DIVISOR;
    jump = jump < NOW_PLAYING_TURN_MIN_MS ? NOW_PLAYING_TURN_MIN_MS : jump;
    jump = jump > NOW_PLAYING_TURN_MAX_MS ? NOW_PLAYING_TURN_MAX_MS : jump;
    menu->position_ms = now_playing_scrub_target(menu->position_ms, duration, step * (int32_t)jump);
}

static void apply_quick(NowPlayingScreen *playing, uint8_t action, uint32_t now_ms)
{
    PlaybackMenu *menu = &playing->quick;
    if (action == QUICK_SEEK) {
        PlayerStatus status;
        if (now_playing_scrub_status(playing, &status, now_ms)) {
            menu->action = QUICK_PREVIEW;
            menu->position_ms = menu->base_ms = status.position_ms;
        }
    } else if (action == QUICK_PREVIEW && menu->position_ms != menu->base_ms) {
        player_seek_on(playing->config.player, menu->token, menu->position_ms);
    } else if (action == QUICK_FAVORITE && menu->favorite != STR_FAVORITE_ALREADY) {
        SongActions *actions = &playing_pool(playing)->song_actions;
        actions->track = playing->config.player->track;
        actions->remove_favorite = menu->favorite == STR_REMOVE_FROM_FAVORITE_PLAYLIST;
        // The resident dispatcher can safely load Views after this overlay returns.
        menu->action = QUICK_SAVE_FAVORITE;
    }
}

static bool choose_quick(NowPlayingScreen *playing, KeyEvent *event, uint32_t now_ms)
{
    PlaybackMenu *menu = &playing->quick;
    uint8_t action = menu->action;
    menu->action = QUICK_CLOSED;
    if (action == QUICK_PLAY) {
        return false;
    }
    if (action == QUICK_PREVIOUS || action == QUICK_NEXT) {
        event->key = action == QUICK_NEXT ? KEY_VOLUME_UP : KEY_VOLUME_DOWN;
        event->chord = KEY_CHORD_PLAY;
        return false;
    }
    apply_quick(playing, action, now_ms);
    return true;
}

static bool quick_control(NowPlayingScreen *playing, KeyEvent *event, uint32_t now_ms)
{
    bool open = event->chord == KEY_CHORD_QUICK_MENU;
    if (open && event->key == KEY_PLAY) {
        return true;
    }
    if (event->key <= KEY_VOLUME_DOWN && (open || (!BOARD_INPUT_HAS_WHEEL && !event->chord))) {
        int count = open && event->repeats > 0 ? event->repeats : 1;
        move_quick(playing, event->key == KEY_VOLUME_UP ? count : -count);
        return true;
    }
    if (event->key == KEY_PLAY && event->gesture == KEY_GESTURE_PRESS && !event->chord) {
        return choose_quick(playing, event, now_ms);
    }
    playing->quick.action = QUICK_CLOSED;
    return event->key == KEY_BACK;
}

bool now_playing_quick_key(NowPlayingScreen *playing, KeyEvent *event, uint32_t now_ms)
{
    PlaybackMenu *menu = &playing->quick;
    bool open = event->chord == KEY_CHORD_QUICK_MENU;
    bool active = menu->action != QUICK_CLOSED;
    if (!active && !open) {
        return false;
    }
    now_playing_quick_update(playing, now_ms);
    if (menu->action == QUICK_CLOSED) {
        if (!open || !playing->config.player->has_track || playing->scrub.active) {
            return true;
        }
        open_quick(playing, now_ms);
    }
    playing->screen.redraw = true;
    menu->touched_ms = now_ms;
    return quick_control(playing, event, now_ms);
}

static void draw_quick_row(const NowPlayingScreen *playing, Canvas *canvas, Rect row, int item)
{
    const Theme *theme = playing->config.theme;
    bool pause = playing->status.state == PLAYER_PLAYING;
    bool selected = playing->quick.action == item;
    Color ink = selected ? theme->colors.selection_text : theme->colors.text;
    static const uint8_t ICONS[] = {ICON_NONE, ICON_TIMEOUT, ICON_PREVIOUS,
                                    ICON_PLAY, ICON_NEXT,    ICON_FAVORITE};
    const StringId labels[] = {STR_QUICK_MENU,      STR_BUTTON_SEEK,
                               STR_BUTTON_PREVIOUS, pause ? STR_PAUSE : STR_PLAY,
                               STR_BUTTON_NEXT,     (StringId)playing->quick.favorite};
    if (selected) {
        canvas_fill_rect(canvas, row, theme->colors.selection_background);
    }
    Rect icon = {row.x + 5, row.y + (row.height - QUICK_ICON_SIZE) / 2, QUICK_ICON_SIZE,
                 QUICK_ICON_SIZE};
    icon_draw(canvas, item == QUICK_PLAY && pause ? ICON_PAUSE : (IconId)ICONS[item], icon,
              (IconInk){ink, ink});
    row.x += QUICK_ICON_SIZE + 10;
    row.width -= QUICK_ICON_SIZE + 14;
    label_draw(canvas, (TextStyle){theme->fonts.small, ink, false},
               (Label){row, i18n_text(labels[item])});
}

static void draw_seek_preview(const NowPlayingScreen *playing, Canvas *canvas, Rect row)
{
    const Theme *theme = playing->config.theme;
    uint32_t target = playing->quick.position_ms;
    char time[NOW_PLAYING_TIME_CAPACITY];
    format_duration(target, time, sizeof time);
    label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text, false},
               (Label){label_centered_area(theme->fonts.small, row, time), time});
    Rect bar = {row.x + 8, row.y + row.height - 4, row.width - 16, 3};
    canvas_fill_rect(canvas, bar, theme->colors.divider);
    bar.width = now_playing_progress_width(target, playing->status.duration_ms, bar.width);
    canvas_fill_rect(canvas, bar, theme->colors.text);
}

static Rect quick_panel(const Theme *theme, Canvas *canvas, int rows)
{
    Rect area = theme_content_area(theme);
    int height = font_line_height(theme->fonts.small) + 6;
    if (height * rows + 10 > area.height) {
        height = (area.height - 10) / rows;
    }
    int width = area.width - 2 * theme->metrics.padding;
    width = width > 232 ? 232 : width;
    Rect box = {area.x + (area.width - width) / 2, area.y + area.height - height * rows - 10, width,
                height * rows + 4};
    canvas_fill_rect(canvas, box, theme->colors.divider);
    Rect row = {box.x + 2, box.y + 2, width - 4, height};
    canvas_fill_rect(canvas, (Rect){row.x, row.y, row.width, height * rows},
                     theme->colors.background);
    return row;
}

void now_playing_quick_draw(const NowPlayingScreen *playing, Canvas *canvas)
{
    const Theme *theme = playing->config.theme;
    bool seek = playing->quick.action == QUICK_PREVIEW;
    Rect row = quick_panel(theme, canvas, seek ? 2 : QUICK_FAVORITE + 1);
    const char *title = i18n_text(seek ? STR_BUTTON_SEEK : STR_QUICK_MENU);
    label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
               (Label){label_centered_area(theme->fonts.small, row, title), title});
    row.y += row.height;
    canvas_fill_rect(canvas, (Rect){row.x, row.y - 1, row.width, 1}, theme->colors.divider);
    if (seek) {
        draw_seek_preview(playing, canvas, row);
        return;
    }
    for (int item = QUICK_SEEK; item <= QUICK_FAVORITE; item++, row.y += row.height) {
        draw_quick_row(playing, canvas, row, item);
    }
}
