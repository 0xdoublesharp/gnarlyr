#include "cover_flow_screen.h"

#include <stddef.h>

#include "board_layout.h"
#include "core/deadline.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/random.h"
#include "core/string_builder.h"
#include "cover_placeholders.h"
#include "cover_sharpen.h"
#include "cover_tint.h"
#include "draw_profile.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "library/library_browse.h"
#include "library/sort_key.h"
#include "playing_work.h"
#include "ui/cover_flow.h"
#include "ui/footer_hints.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/marquee.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

enum {
    NO_POSITION = -1,
    DETAIL_ALPHA = 10,
    TEXT_MIN_LUMA_DELTA = 128,
    RANDOM_POSITION = 0,
    RANDOM_SLOTS = 1,
    FAR = 4096,
    ENTER_REACH = 2,
    VIEW_REACH = 2 * COVER_FLOW_ONE + COVER_FLOW_ONE / 2,
    FULL_REACH = COVER_FLOW_ONE / 32,
    FAST_MS = 160,
    QUIET_MS = 40,
    STILL_MS = 250,
    ROOM_LEAD_MS = 120,
    ROOM_REST_MS = 400,
    ROOM_FADE_MS = 480,
    FADE_STEPS = 64,
    STILL_LOAD_US = 20000,
    MOVING_LOAD_US = 6000,
    TITLE_FADE = 10,
    COUNT_HEIGHT = 20,
    COUNT_ROOM = 22,
    COUNT_ROWS = BOARD_COMPACT_DISPLAY ? 2 : 1,
    COUNT_LINE = 36,
    LINE_GAP = 4
};

typedef enum RoomStage {
    ROOM_SHOWN,
    ROOM_WAITS,
    ROOM_DUE,
    ROOM_OPENS
} RoomStage;

static const Color BACKDROP = COLOR_RGB(0, 0, 0);

static const char STAR_PREFIX[] = "\xE2\x98\x85 ";
static const Color SHUFFLE_BACKGROUND = COLOR_RGB(44, 46, 58);
static const Color SHUFFLE_MARK = COLOR_RGB(255, 255, 255);

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static int max_of(int first, int second)
{
    return first > second ? first : second;
}

CoverFlowOrder cover_flow_order_make(const Library *library)
{
    uint32_t groups = library_music_count(library, LIBRARY_ALBUM_ARTISTS);
    CoverFlowOrder order = {.first_link = 0, .count = 0, .linked = groups > 0};
    uint32_t next = 0;
    for (uint32_t index = 0; index < groups && order.linked; index++) {
        if (index % 16 == 0) {
            hal_audio_service();
        }
        LibraryGroup group;
        if (!library_read_group(library, LIBRARY_ALBUM_ARTISTS, index, &group) ||
            (index > 0 && group.first_link != next)) {
            order.linked = false;
            break;
        }
        order.first_link = index == 0 ? group.first_link : order.first_link;
        next = group.first_link + group.link_count;
    }
    order.count =
        order.linked ? next - order.first_link : library_music_count(library, LIBRARY_ALBUMS);
    return order;
}

bool cover_flow_order_album(const Library *library, CoverFlowOrder order, uint32_t position,
                            uint16_t *album)
{
    if (position >= order.count) {
        return false;
    }
    if (!order.linked) {
        *album = (uint16_t)position;
        return true;
    }
    return library_read_index(library, LIBRARY_LINKS, order.first_link + position, album);
}

bool cover_flow_order_find(const Library *library, CoverFlowOrder order, uint16_t album,
                           uint32_t *position)
{
    LibraryAlbum record;
    LibraryGroup group;
    if (!library_read_album(library, album, &record) || album >= order.count) {
        return false;
    }
    if (!order.linked) {
        *position = album;
        return true;
    }
    if (!library_read_group(library, LIBRARY_ALBUM_ARTISTS, record.album_artist, &group)) {
        return false;
    }
    for (uint32_t link = 0; link < group.link_count; link++) {
        if (link % 16 == 0) {
            hal_audio_service();
        }
        uint16_t value = 0;
        if (library_read_index(library, LIBRARY_LINKS, group.first_link + link, &value) &&
            value == album) {
            *position = group.first_link + link - order.first_link;
            return true;
        }
    }
    return false;
}

static bool is_artist(const CoverFlowScreen *flow)
{
    return flow->config.artist_keys != NULL;
}

static bool is_random(const CoverFlowScreen *flow, int position)
{
    return position >= RANDOM_POSITION && position < flow->first;
}

static uint16_t album_of(const CoverFlowScreen *flow, int position)
{
    uint16_t album = LIBRARY_NONE;
    if (position < flow->first ||
        !cover_flow_order_album(flow->config.library, flow->order,
                                (uint32_t)(position - flow->first), &album)) {
        return LIBRARY_NONE;
    }
    return album;
}

static int center_of(const CoverFlowScreen *flow)
{
    return (int)((flow->position + COVER_FLOW_ONE / 2) / COVER_FLOW_ONE);
}

static void load_year(CoverFlowScreen *flow, uint16_t year)
{
    StringBuilder builder = string_builder_make(flow->year, sizeof flow->year);
    if (year > 0) {
        string_builder_append_unsigned(&builder, year);
    }
}

static void load_text(CoverFlowScreen *flow, uint16_t album_index)
{
    const Library *library = flow->config.library;
    LibraryAlbum album;
    LibraryGroup artist;
    char title[COVER_FLOW_TEXT_CAPACITY];
    flow->title[0] = '\0';
    flow->year[0] = '\0';
    flow->artist[0] = is_artist(flow) ? flow->artist[0] : '\0';
    if (!library_read_album(library, album_index, &album) ||
        !library_read_string(library, album.title, title, sizeof title)) {
        return;
    }
    StringBuilder builder = string_builder_make(flow->title, sizeof flow->title);
    if (favorites_store_contains_album(flow->config.favorites, album_index)) {
        string_builder_append(&builder, STAR_PREFIX);
    }
    string_builder_append(&builder, title);
    if (is_artist(flow)) {
        load_year(flow, album.year);
    } else if (library_read_group(library, LIBRARY_ALBUM_ARTISTS, album.album_artist, &artist)) {
        library_read_string(library, artist.name, flow->artist, sizeof flow->artist);
    }
}

static bool takes_color(const CoverFlowScreen *flow)
{
    return flow->config.theme->appearance == APPEARANCE_SLEEVE;
}

static bool centre_rested(const CoverFlowScreen *flow)
{
    return flow->now_ms - flow->text_changed_ms >= ROOM_REST_MS;
}

static void load_center_text(CoverFlowScreen *flow, bool force)
{
    int center = center_of(flow);
    if (flow->count == 0 || (!force && center == flow->text_position)) {
        return;
    }
    if (is_random(flow, center)) {
        StringBuilder title = string_builder_make(flow->title, sizeof flow->title);
        string_builder_append(&title, i18n_text(STR_RANDOM_ALBUM));
        StringBuilder hint = string_builder_make(flow->artist, sizeof flow->artist);
        string_builder_append(&hint, i18n_text(STR_RANDOM_ALBUM_HINT));
    } else {
        load_text(flow, album_of(flow, center));
    }
    if (center != flow->text_position) {
        flow->room = center == flow->target && centre_rested(flow) ? ROOM_DUE : ROOM_WAITS;
    }
    flow->text_position = center;
    flow->text_changed_ms = flow->now_ms;
}

static const CoverHeroLayout *hero_layout(const CoverFlowScreen *flow)
{
    const Theme *theme = flow->config.theme;
    int place = theme_is_portrait(theme) ? theme->covers_across : COVER_HERO_BESIDE;
    return &BOARD_COVER_LAYOUT.cover_hero[place];
}

static uint8_t title_cut(const CoverFlowScreen *flow)
{
    const Theme *theme = flow->config.theme;
    const Font *font = theme->fonts.title;
    const char *title = flow->title;
    int left = hero_layout(flow)->text_left;
    int width = theme->metrics.screen_width - theme->metrics.padding - left;
    size_t cut = label_wrap_line(font, title, width);
    bool star_alone = title[0] == STAR_PREFIX[0] && cut < sizeof STAR_PREFIX - 1;
    bool splits = left > 0 && title[cut] != '\0' && !star_alone &&
                  text_width_until(font, title, title + cut) <= width;
    return splits ? (uint8_t)cut : 0;
}

static void refresh_text(CoverFlowScreen *flow, bool force)
{
    load_center_text(flow, force);
    if (flow->text_changed_ms == flow->now_ms) {
        flow->title_cut = title_cut(flow);
    }
}

static bool in_view(const CoverFlowScreen *flow, int position)
{
    int32_t relative = position * COVER_FLOW_ONE - flow->position;
    return relative < VIEW_REACH && relative > -VIEW_REACH;
}

static bool load_half_at(CoverFlowScreen *flow, int position)
{
    CoverCache *covers = flow->config.covers;
    if (position < flow->first || position >= flow->count) {
        return false;
    }
    int held = covers->halves[position % COVER_CACHE_SLOTS].position;
    if (held == position || (held >= 0 && in_view(flow, held))) {
        return false;
    }
    return cover_cache_load_half(covers, position, album_of(flow, position));
}

static bool far_from(const CoverFlowScreen *flow, int32_t reach)
{
    int32_t left = flow->target * COVER_FLOW_ONE - flow->position;
    return left >= reach || left <= -reach;
}

static bool sharpen_at(CoverFlowScreen *flow, int position)
{
    if (position < flow->first || (position != flow->target && far_from(flow, 1))) {
        return false;
    }
    CoverCache *covers = flow->config.covers;
    CoverSlot *slot = &covers->halves[position % COVER_CACHE_SLOTS];
    return slot->position == position &&
           ((position == flow->target && cover_sharpen_target(covers, slot->album)) ||
            cover_sharpen_slot(covers, slot));
}

static bool load_nearest(CoverFlowScreen *flow, bool (*load)(CoverFlowScreen *, int))
{
    int direction = flow->position > flow->target * COVER_FLOW_ONE ? -1 : 1;
    for (int distance = 0; distance <= COVER_CACHE_SLOTS / 2; distance++) {
        if (load(flow, flow->target + direction * distance) ||
            load(flow, flow->target - direction * distance)) {
            return true;
        }
    }
    return false;
}

static bool is_fast(const CoverFlowScreen *flow)
{
    return flow->fast && far_from(flow, 1) && flow->now_ms - flow->moved_ms < FAST_MS;
}

static bool sharpen_covers(CoverFlowScreen *flow)
{
    uint32_t started_us = hal_clock_microseconds();
    uint32_t since_ms = flow->now_ms - flow->moved_ms;
    uint32_t room_us = since_ms < STILL_MS ? MOVING_LOAD_US : STILL_LOAD_US;
    if (is_fast(flow) || since_ms < QUIET_MS) {
        return true;
    }
    bool worked = false;
    while (load_nearest(flow, sharpen_at)) {
        worked = true;
        if (deadline_elapsed(hal_clock_microseconds(), started_us, room_us)) {
            break;
        }
    }
    return worked;
}

static void load_covers(CoverFlowScreen *flow)
{
    CoverCache *covers = flow->config.covers;
    if (flow->count == 0 || covers->dark || covers->flow_position == flow->target) {
        return;
    }
    covers->flow_position = NO_POSITION;
    if (!load_nearest(flow, load_half_at) && !sharpen_covers(flow) && !far_from(flow, 1)) {
        covers->flow_position = flow->target;
    }
}

static void fill_window(CoverFlowScreen *flow)
{
    int start = max_of(flow->target - ENTER_REACH, flow->first);
    int end = min_of(flow->target + ENTER_REACH, flow->count - 1);
    for (int position = start; position <= end && !flow->config.covers->dark; position++) {
        uint16_t album = album_of(flow, position);
        cover_cache_load_half(flow->config.covers, position, album);
    }
    cover_placeholders_paint(flow->config.covers, flow->config.theme, COVER_MISSING);
}

static int artist_position(const CoverFlowScreen *flow, uint16_t album)
{
    for (int position = 0; position < flow->count; position++) {
        if (position % 16 == 0) {
            hal_audio_service();
        }
        if (album_of(flow, position) == album) {
            return position;
        }
    }
    return NO_POSITION;
}

static int playing_position(const CoverFlowScreen *flow)
{
    PlayerStatus status = player_status(flow->config.player);
    LibraryTrack track;
    if (!status.has_track || !library_read_track(flow->config.library, status.track, &track)) {
        return NO_POSITION;
    }
    if (is_artist(flow)) {
        return artist_position(flow, track.album);
    }
    uint32_t position = 0;
    if (!cover_flow_order_find(flow->config.library, flow->order, track.album, &position)) {
        return NO_POSITION;
    }
    return (int)position + flow->first;
}

static int scroll_count(const void *context)
{
    const CoverFlowScreen *flow = context;
    return flow->count;
}

static int scroll_section(const void *context, int position)
{
    const CoverFlowScreen *flow = context;
    const Library *library = flow->config.library;
    LibraryAlbum album;
    LibraryGroup artist;
    if (!library_read_album(library, album_of(flow, position), &album)) {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    uint32_t name = album.title;
    if (flow->order.linked) {
        if (!library_read_group(library, LIBRARY_ALBUM_ARTISTS, album.album_artist, &artist)) {
            return LIST_SECTION_BEFORE_LETTERS;
        }
        name = artist.name;
    }
    char text[COVER_FLOW_TEXT_CAPACITY];
    if (!library_read_string(library, name, text, sizeof text)) {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    char initial[2] = {sort_key_initial(text), '\0'};
    return list_section_of_key(initial);
}

static void take_scroll(CoverFlowScreen *flow, const ListView *scroll)
{
    flow->target = scroll->selected;
    flow->fast = flow->now_ms - flow->moved_ms < FAST_MS;
    flow->moved_ms = flow->now_ms;
    flow->scroll_started_ms = scroll->scroll_started_ms;
    flow->section_shown_until_ms = scroll->section_shown_until_ms;
    flow->section = scroll->section;
}

static void move_target(CoverFlowScreen *flow, Navigation navigation)
{
    if (flow->count == 0) {
        return;
    }
    ListModel model = {
        .context = flow, .count = scroll_count, .section = is_artist(flow) ? NULL : scroll_section};
    ListView scroll = {.model = &model,
                       .selected = flow->target,
                       .visible_rows = 1,
                       .scroll_started_ms = flow->scroll_started_ms,
                       .section_shown_until_ms = flow->section_shown_until_ms,
                       .section = flow->section};
    int direction = navigation.intent == NAVIGATION_NEXT ? 1 : -1;
    if (navigation.repeated) {
        list_view_keep_scrolling(&scroll, direction, flow->now_ms);
    } else {
        scroll.scroll_started_ms = flow->now_ms;
        list_view_move(&scroll, direction, false, flow->now_ms);
    }
    take_scroll(flow, &scroll);
}

static ScreenAction play_random(CoverFlowScreen *flow)
{
    Random random = random_seeded(hal_clock_microseconds());
    uint32_t pick = random_below(&random, flow->order.count);
    uint16_t album = LIBRARY_NONE;
    BrowseQuery child;
    BrowseItem item = {.kind = BROWSE_ITEM_ALBUM, .group = LIBRARY_ALBUMS, .index = 0};
    if (!cover_flow_order_album(flow->config.library, flow->order, pick, &album)) {
        return screen_action_none();
    }
    item.index = album;
    PlayerListStart start = {.position = 0, .seed = random_next(&random), .in_order = true};
    if (!browse_child(browse_root_query(BROWSE_ALBUMS), item, &child)) {
        return screen_action_none();
    }
    start.source = child;
    if (!player_play_from(flow->config.player, start)) {
        return screen_action_none();
    }
    flow->target = (int)pick + flow->first;
    return screen_action_push(flow->config.browse->config.now_playing);
}

static ScreenAction open_album(CoverFlowScreen *flow)
{
    if (flow->count > 0 && is_random(flow, flow->target)) {
        return play_random(flow);
    }
    bool artist = is_artist(flow);
    BrowseQuery parent = artist ? flow->albums : browse_root_query(BROWSE_ALBUMS);
    BrowseQuery child;
    BrowseItem item = {
        .kind = BROWSE_ITEM_ALBUM, .group = LIBRARY_ALBUMS, .index = album_of(flow, flow->target)};
    if (flow->count == 0 || !browse_child(parent, item, &child)) {
        return screen_action_none();
    }
    int level = artist ? flow->parent->level + 1 : 0;
    Screen *album = browse_pool_open(flow->config.browse, level, child);
    return album != NULL ? screen_action_push(album) : screen_action_none();
}

static ScreenAction toggle_favorite(CoverFlowScreen *flow)
{
    uint16_t album = album_of(flow, flow->target);
    if (flow->count == 0 || album == LIBRARY_NONE) {
        return screen_action_none();
    }
    FavoriteResult result = favorites_store_toggle_album(flow->config.favorites, album);
    toast_show(flow->config.toast, favorites_store_message(result), flow->now_ms);
    refresh_text(flow, true);
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    CoverFlowScreen *flow = context;
    flow->now_ms = now_ms;
    Navigation navigation = navigation_from_key(event);
    if (navigation.intent == NAVIGATION_PREVIOUS || navigation.intent == NAVIGATION_NEXT) {
        move_target(flow, navigation);
        return screen_action_none();
    }
    if (navigation.intent == NAVIGATION_SELECT) {
        return open_album(flow);
    }
    if (navigation.intent == NAVIGATION_OPTIONS) {
        return toggle_favorite(flow);
    }
    return navigation_exit_action(event);
}

static void repaint_placeholders(CoverFlowScreen *flow)
{
    const Theme *theme = flow->config.theme;
    uint32_t palette = hash_update(HASH_START, &theme->colors, sizeof theme->colors);
    if (flow->art_palette != palette) {
        cover_placeholders_paint(flow->config.covers, theme, COVER_PLACEHOLDER);
        flow->art_palette = palette;
    }
}

static void choose_albums(CoverFlowScreen *flow)
{
    const Library *library = flow->config.library;
    LibraryGroup group;
    flow->order = (CoverFlowOrder){.first_link = 0, .count = 0, .linked = true};
    if (library_read_group(library, flow->albums.group, flow->albums.subject, &group)) {
        flow->order.first_link = group.first_link;
        flow->order.count = group.link_count;
    }
    flow->count = (int)flow->order.count;
    flow->artist[0] = '\0';
    browse_title(library, flow->albums, flow->artist, sizeof flow->artist);
}

static void choose_all_albums(CoverFlowScreen *flow)
{
    flow->first = RANDOM_SLOTS;
    flow->order = cover_flow_order_make(flow->config.library);
    flow->count = flow->order.count > 0 ? (int)flow->order.count + flow->first : 0;
}

static void take_color(CoverFlowScreen *flow, const CoverSlot *slot)
{
    const ThemeColors *base = &flow->config.theme->colors;
    cover_tint.room_goal = *base;
    if (slot != NULL && slot->state == COVER_LOADED) {
        Image cover = cover_slot_sample(flow->config.covers, slot);
        cover_tint_pick(&cover, base, &cover_tint.room_goal);
    }
    cover_tint.room_from = cover_tint.room;
    cover_tint.room_turned_ms = flow->now_ms;
    flow->fading = true;
    flow->room = ROOM_SHOWN;
}

static void fade_color(CoverFlowScreen *flow)
{
    uint32_t elapsed = flow->now_ms - cover_tint.room_turned_ms;
    flow->fading = elapsed < ROOM_FADE_MS;
    int part = flow->fading ? (int)elapsed * FADE_STEPS / ROOM_FADE_MS : FADE_STEPS;
    int eased = part * part * (3 * FADE_STEPS - 2 * part) / (FADE_STEPS * FADE_STEPS);
    const Color *from = &cover_tint.room_from.background;
    const Color *goal = &cover_tint.room_goal.background;
    Color *shown = &cover_tint.room.background;
    for (size_t index = 0; index < sizeof cover_tint.room / sizeof *shown; index++) {
        shown[index] = color_between(from[index], goal[index], eased, FADE_STEPS);
    }
    flow->backdrop = cover_tint.room.background;
    flow->screen.redraw = true;
}

static bool color_due(const CoverFlowScreen *flow)
{
    static const uint16_t WAIT_MS[] = {
        [ROOM_WAITS] = ROOM_REST_MS, [ROOM_DUE] = ROOM_LEAD_MS, [ROOM_OPENS] = 0};
    return flow->room != ROOM_SHOWN && flow->now_ms - flow->text_changed_ms >= WAIT_MS[flow->room];
}

static void follow_color(CoverFlowScreen *flow)
{
    if (!takes_color(flow)) {
        flow->backdrop = BACKDROP;
        flow->room = ROOM_SHOWN;
        flow->fading = false;
        return;
    }
    if (flow->fading) {
        fade_color(flow);
    }
    const CoverSlot *slot = NULL;
    if (flow->text_position >= flow->first) {
        slot = &flow->config.covers->halves[flow->text_position % COVER_CACHE_SLOTS];
        if (slot->position != flow->text_position || slot->state == COVER_EMPTY) {
            flow->room = flow->room == ROOM_SHOWN ? ROOM_DUE : flow->room;
            return;
        }
    }
    if (color_due(flow)) {
        take_color(flow, slot);
    }
}

static void show_hint(CoverFlowScreen *flow, uint32_t now_ms)
{
    if (flow->hinted || flow->count == 0 || flow->config.toast == NULL) {
        return;
    }
#if BOARD_INPUT_HAS_WHEEL
    if (!is_artist(flow)) {
        return;
    }
    StringId hint = STR_ARTIST_ALBUMS_CENTER_HINT;
#else
    StringId hint = is_artist(flow) ? STR_ARTIST_ALBUMS_HINT : STR_COVER_FLOW_HINT;
#endif
    toast_show(flow->config.toast, i18n_text(hint), now_ms);
    flow->hinted = true;
}

static void choose_start(CoverFlowScreen *flow, uint32_t now_ms)
{
    if (is_artist(flow)) {
        choose_albums(flow);
    } else {
        choose_all_albums(flow);
    }
    int playing = playing_position(flow);
    flow->target = playing != NO_POSITION ? playing : min_of(flow->first, flow->count - 1);
    flow->positioned = true;
    flow->screen.fast_list = flow->count > 1;
    show_hint(flow, now_ms);
}

static void enter(void *context, uint32_t now_ms)
{
    CoverFlowScreen *flow = context;
    if (!flow->positioned) {
        choose_start(flow, now_ms);
    }
    flow->section_shown_until_ms = 0;
    flow->screen.rests = false;
    flow->config.covers->flow_position = NO_POSITION;
    flow->config.covers->full_album = LIBRARY_NONE;
    flow->config.covers->full_state = COVER_EMPTY;
    flow->position = (int32_t)flow->target * COVER_FLOW_ONE;
    flow->last_ms = now_ms;
    flow->now_ms = now_ms;
    refresh_text(flow, true);
    fill_window(flow);
    repaint_placeholders(flow);
    flow->room = ROOM_OPENS;
    flow->fading = false;
    flow->hero_drawn = false;
    follow_color(flow);
    if (flow->fading) {
        cover_tint.room_turned_ms -= ROOM_FADE_MS;
        fade_color(flow);
    }
}

static bool shows_section(const CoverFlowScreen *flow)
{
    return flow->section_shown_until_ms != 0 &&
           !deadline_reached(flow->now_ms, flow->section_shown_until_ms);
}

static uint32_t hero_look(const CoverFlowScreen *flow)
{
    const CoverCache *covers = flow->config.covers;
    const CoverSlot *slot = cover_cache_any(covers, flow->target);
    uint16_t album = slot != NULL ? slot->album : LIBRARY_NONE;
    Image image;
    const uint32_t values[] = {
        (uint32_t)flow->target,
        (uint32_t)flow->position,
        slot != NULL ? (uint32_t)slot->position : UINT32_MAX,
        slot != NULL ? (uint32_t)slot->state << 8 | slot->packed : 0,
        cover_cache_full(covers, album, &image),
        cover_target_stored(covers, album),
    };
    return hash_update(HASH_START, values, sizeof values);
}

static Rect hero_area(const CoverFlowScreen *flow)
{
    const CoverHeroLayout *layout = hero_layout(flow);
    CoverHeroPose pose = cover_flow_hero_pose(layout, 0);
    int along = (pose.first + 1) & ~1;
    int across = (layout->still - pose.size / 2 + 1) & ~1;
    int length = (min_of(pose.first + pose.length, layout->clear) - along) & ~1;
    int size = (layout->still + pose.size / 2 - across) & ~1;
    Rect area =
        layout->across ? (Rect){along, across, length, size} : (Rect){across, along, size, length};
    int header = flow->config.theme->metrics.header_height;
    int hidden = max_of(header - area.y, 0);
    area.y += hidden;
    area.height -= hidden;
    return area;
}

static void keep_hero(CoverFlowScreen *flow, bool settles)
{
    bool still = flow->position == (int32_t)flow->target * COVER_FLOW_ONE;
    uint32_t look = hero_look(flow);
    if (!still || look != flow->hero_look) {
        flow->hero_drawn = false;
    }
    flow->hero_look = look;
    bool kept = flow->hero_drawn && !settles && !shows_section(flow) &&
                !is_random(flow, flow->target) && flow->count > 0;
    cover_tint.kept_screen = kept ? &flow->screen : NULL;
    cover_tint.kept = hero_area(flow);
}

static void update(void *context, uint32_t now_ms)
{
    CoverFlowScreen *flow = context;
    int32_t target = (int32_t)flow->target * COVER_FLOW_ONE;
    flow->position = cover_flow_approach(flow->position, target, now_ms - flow->last_ms);
    flow->last_ms = now_ms;
    flow->now_ms = now_ms;
    refresh_text(flow, false);
    load_covers(flow);
    cover_placeholders_paint(flow->config.covers, flow->config.theme, COVER_MISSING);
    follow_color(flow);
    bool rests = flow->config.covers->flow_position == flow->target && !shows_section(flow) &&
                 flow->room == ROOM_SHOWN && !flow->fading;
    bool settles = rests && !flow->screen.rests;
    flow->screen.redraw |= settles;
    flow->screen.rests = rests;
    keep_hero(flow, settles);
}

typedef struct HeroPart {
    int position;
    int first;
    int last;
} HeroPart;

static void draw_shuffle_tile(Canvas *canvas, const ImageTile *tile)
{
    Rect area = tile->area;
    int inset = area.width / 4;
    Rect mark = {area.x + inset, area.y + inset, area.width - 2 * inset, area.height - 2 * inset};
    Color behind = tile->light->background;
    uint8_t alpha = (uint8_t)(COLOR_ALPHA_OPAQUE * tile->light->level / COLOR_LIGHT_FULL);
    Color ink = color_blend(behind, SHUFFLE_MARK, alpha);
    canvas_fill_rect(canvas, area, color_blend(behind, SHUFFLE_BACKGROUND, alpha));
    icon_draw(canvas, ICON_SHUFFLE, mark, (IconInk){ink, ink});
}

static void take_rows(const CoverFlowScreen *flow, const CoverSlot *slot, ImageTile *tile,
                      bool full)
{
    CoverCache *covers = flow->config.covers;
    StoredRows *stored = playing_work_stored(covers, full ? NULL : slot->blocks);
    tile->rows = cover_sharp_rows;
    tile->context = stored;
    tile->source = full ? COVER_LARGE_SIZE : COVER_SLOT_SIDE;
    stored->side = (uint8_t)tile->source;
    stored->packed = slot->packed;
    if (!full) {
        stored->first = COVER_LARGE_SIZE;
    }
}

static int last_row(const ImageTile *tile, Rect part)
{
    int below = part.y + part.height - tile->area.y;
    return min_of(below * tile->source / tile->area.height + 2, tile->source);
}

static void draw_cover(const CoverFlowScreen *flow, Canvas *canvas, ImageTile *tile, int position)
{
    CoverCache *covers = flow->config.covers;
    const CoverSlot *slot = cover_cache_any(covers, position);
    if (slot == NULL) {
        return;
    }
    Image image = {slot->pixels, COVER_HALF_SIZE, COVER_HALF_SIZE};
    bool target = position == flow->target && slot->position == position;
    bool whole = target && cover_cache_full(covers, slot->album, &image) != COVER_EMPTY;
    bool full = target && !far_from(flow, FULL_REACH) && cover_target_stored(covers, slot->album);
    tile->rows = image_tile_rows;
    tile->context = &image;
    tile->source = image.width;
    if (full || (!whole && slot->packed > 0)) {
        take_rows(flow, slot, tile, full);
        ((StoredRows *)tile->context)->last = (uint8_t)last_row(tile, canvas->clip);
    }
    if (!image_draw_tile(canvas, tile, canvas->clip)) {
        covers->full_record = 0;
        draw_cover(flow, canvas, tile, position);
    }
}

static void draw_part(const CoverFlowScreen *flow, Canvas *canvas, ImageTile *tile, HeroPart part)
{
    int length = min_of(part.last, tile->light->dark) - part.first;
    Rect area = tile->light->across ? (Rect){part.first, 0, length, FAR}
                                    : (Rect){0, part.first, FAR, length};
    Canvas clipped = canvas_clipped(canvas, rect_intersection(tile->area, area));
    if (rect_is_empty(clipped.clip)) {
        return;
    }
    if (is_random(flow, part.position)) {
        draw_shuffle_tile(&clipped, tile);
    } else {
        draw_cover(flow, &clipped, tile, part.position);
    }
}

static void draw_hero(const CoverFlowScreen *flow, Canvas *canvas, int position, TileLight *light)
{
    const CoverHeroLayout *layout = hero_layout(flow);
    CoverHeroPose pose = cover_flow_hero_pose(layout, position * COVER_FLOW_ONE - flow->position);
    if (pose.light == 0) {
        return;
    }
    int side = layout->still - pose.size / 2;
    ImageTile tile = {.area = {side, pose.first, pose.size, pose.length},
                      .light = light,
                      .coarse = is_fast(flow)};
    if (light->across) {
        tile.area = (Rect){pose.first, side, pose.length, pose.size};
    }
    light->level = pose.light;
    draw_part(flow, canvas, &tile, (HeroPart){position, -FAR, light->hidden_first});
    draw_part(flow, canvas, &tile,
              (HeroPart){position, max_of(light->hidden_first, light->hidden_last), FAR});
    light->hidden_first = min_of(light->hidden_first, pose.first);
    light->hidden_last = max_of(light->hidden_last, pose.first + pose.length);
}

static void draw_heroes(const CoverFlowScreen *flow, Canvas *canvas, const int *order, int visible)
{
    const CoverHeroLayout *layout = hero_layout(flow);
    int title = board_cover_flow_text_layout(flow->config.theme)->title_top;
    int dark = layout->text_left > 0 ? layout->text_left : title + TITLE_FADE;
    TileLight light = {.clear = layout->clear,
                       .dark = max_of(dark, layout->clear + 1),
                       .background = flow->backdrop,
                       .hidden_first = FAR,
                       .hidden_last = -FAR,
                       .across = layout->across};
    for (int index = visible - 1; index >= 0; index--) {
        draw_hero(flow, canvas, order[index], &light);
    }
}

typedef struct FlowText {
    Rect title;
    Rect artist;
    bool beside;
} FlowText;

static const ThemeColors *flow_colors(const CoverFlowScreen *flow)
{
    return takes_color(flow) ? &cover_tint.room : &flow->config.theme->colors;
}

static bool stands_out(const CoverFlowScreen *flow, Color ink)
{
    return color_luma(ink) - color_luma(flow->backdrop) >= TEXT_MIN_LUMA_DELTA;
}

static Color backdrop_ink(const CoverFlowScreen *flow)
{
    Color ink = flow_colors(flow)->header_text;
    return takes_color(flow) || stands_out(flow, ink) ? ink : SHUFFLE_MARK;
}

static Color detail_ink(const CoverFlowScreen *flow)
{
    if (takes_color(flow)) {
        return cover_tint.room.text_secondary;
    }
    Color ink = backdrop_ink(flow);
    Color soft = color_blend(flow->backdrop, ink, DETAIL_ALPHA);
    return stands_out(flow, soft) ? soft : ink;
}

static int beside_top(const CoverFlowScreen *flow, int block)
{
    int height = flow->config.theme->metrics.screen_height;
    int lowest = height - COUNT_ROWS * COUNT_ROOM - 3 * LINE_GAP - block;
    return min_of(hero_layout(flow)->still - block / 2, lowest);
}

static FlowText text_place(const CoverFlowScreen *flow)
{
    const Theme *theme = flow->config.theme;
    const CoverFlowTextLayout *layout = board_cover_flow_text_layout(theme);
    const CoverHeroLayout *hero = hero_layout(flow);
    int padding = theme->metrics.padding;
    int line = layout->line_height;
    bool beside = hero->text_left > 0;
    int left = beside ? hero->text_left : padding;
    int width = theme->metrics.screen_width - padding - left;
    int height = beside && flow->title_cut > 0 ? 2 * line : line;
    int block = height + LINE_GAP + line;
    int top = beside ? beside_top(flow, block) : layout->title_top;
    int under = beside ? top + height + LINE_GAP : layout->artist_top;
    return (FlowText){{left, top, width, height}, {left, under, width, line}, beside};
}

static void draw_line(const CoverFlowScreen *flow, Canvas *canvas, Label label, TextStyle style)
{
    bool beside = hero_layout(flow)->text_left > 0;
    label_draw_marquee(canvas, style, label, &flow->config.theme->marquee,
                       flow->now_ms - flow->text_changed_ms, 0, beside ? 0 : MARQUEE_DRAW_CENTERED);
}

static const char *draw_first_row(const CoverFlowScreen *flow, Canvas *canvas, FlowText text,
                                  TextStyle style)
{
    Canvas row = canvas_clipped(canvas, text.title);
    int line = font_line_height(style.font);
    Rect both = {text.title.x, label_baseline(style.font, text.title) - style.font->ascent,
                 text.title.width, 2 * line};
    label_draw_paragraph(&row, style, (Label){both, flow->title});
    const char *rest = flow->title + flow->title_cut;
    return rest + (*rest == ' ' ? 1 : 0);
}

static void draw_title(const CoverFlowScreen *flow, Canvas *canvas, FlowText text, TextStyle style)
{
    const char *rest = flow->title;
    if (text.beside && flow->title_cut > 0) {
        text.title.height /= 2;
        rest = draw_first_row(flow, canvas, text, style);
        text.title.y += text.title.height;
    }
    draw_line(flow, canvas, (Label){text.title, rest}, style);
}

static bool shows_text(const CoverFlowScreen *flow, const Canvas *canvas)
{
    const CoverFlowTextLayout *layout = board_cover_flow_text_layout(flow->config.theme);
    const CoverHeroLayout *hero = hero_layout(flow);
    int line = layout->line_height;
    Rect lines = {0, layout->title_top, FAR, layout->artist_top + line - layout->title_top};
    if (hero->text_left > 0) {
        int top = beside_top(flow, 3 * line + LINE_GAP);
        bool random = is_random(flow, flow->text_position);
        lines = (Rect){0, top, FAR, random ? FAR : hero->still + 2 * line - top};
    }
    return !rect_is_empty(rect_intersection(canvas->clip, lines));
}

static void draw_random_hint(Canvas *canvas, TextStyle style, Label label)
{
    int rows = label.area.height / font_line_height(style.font);
    const char *line = label.text;
    while (*line != '\0') {
        const char *end = line + label_wrap_line(style.font, line, label.area.width);
        if (rows-- == 0 || text_width_until(style.font, line, end) > label.area.width) {
            return;
        }
        line = end + (*end == ' ' ? 1 : 0);
    }
    label_draw_paragraph(canvas, style, label);
}

static void draw_text(const CoverFlowScreen *flow, Canvas *canvas)
{
    if (!shows_text(flow, canvas)) {
        return;
    }
    const Theme *theme = flow->config.theme;
    FlowText text = text_place(flow);
    TextStyle title = {.font = theme->fonts.title, .color = backdrop_ink(flow)};
    TextStyle detail = {.font = theme->fonts.body, .color = detail_ink(flow)};
    draw_title(flow, canvas, text, title);
    if (text.beside && is_random(flow, flow->text_position)) {
        text.artist.height = theme->metrics.screen_height - LINE_GAP - text.artist.y;
        draw_random_hint(canvas, detail, (Label){text.artist, flow->artist});
        return;
    }
    draw_line(flow, canvas, (Label){text.artist, is_artist(flow) ? flow->year : flow->artist},
              detail);
}

typedef struct OpenHint {
    const char *key;
    const char *verb;
    int chip;
    int width;
} OpenHint;

static OpenHint open_hint(const Theme *theme)
{
    const Font *font = theme->fonts.small;
    const char *key = footer_hints_key_name(FOOTER_KEY_PLAY);
    const char *verb = i18n_text(STR_HINT_OPEN);
    if (theme->hide_hints || key[0] == '\0') {
        return (OpenHint){0};
    }
    int chip = text_width(font, key) + 2 * FOOTER_CHIP_PADDING;
    return (OpenHint){key, verb, chip, chip + FOOTER_CHIP_GAP + text_width(font, verb)};
}

static void draw_hint(Canvas *canvas, TextStyle style, OpenHint hint, Rect room)
{
    if (hint.width == 0 || hint.width > room.width) {
        return;
    }
    int x = room.x + room.width - hint.width;
    int line = font_line_height(style.font);
    Rect box = {x, room.y + (room.height - line) / 2, hint.chip, line};
    Rect key = {x + FOOTER_CHIP_PADDING, room.y, hint.chip - 2 * FOOTER_CHIP_PADDING, room.height};
    int left = hint.chip + FOOTER_CHIP_GAP;
    Rect verb = {x + left, room.y, hint.width - left, room.height};
    canvas_outline_rect(canvas, box, style.color);
    label_draw(canvas, style, (Label){key, hint.key});
    label_draw(canvas, style, (Label){verb, hint.verb});
}

static Color rule_ink(const CoverFlowScreen *flow)
{
    return takes_color(flow) ? cover_tint.room.accent : flow->config.theme->colors.accent_alt;
}

static void draw_count(const CoverFlowScreen *flow, Canvas *canvas, Rect area, TextStyle style)
{
    char text[24];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, STR_COVER_FLOW_POSITION,
                       (uint32_t)(flow->text_position - flow->first + 1),
                       (uint32_t)(flow->count - flow->first));
    const Theme *theme = flow->config.theme;
    bool beside = hero_layout(flow)->text_left > 0;
    OpenHint hint = open_hint(theme);
    Rect count = label_centered_area(style.font, area, text);
    count.x = beside ? area.x : count.x;
    int left = count.x + count.width + theme->metrics.padding;
    Rect room = {left, area.y, area.x + area.width - left, area.height};
    if (beside && hint.width > room.width) {
        room = (Rect){area.x, area.y, hint.width, area.height};
        count.y -= COUNT_ROOM;
    }
    int line = beside ? area.x : area.x + (area.width - COUNT_LINE) / 2;
    canvas_fill_rect(canvas, (Rect){line, count.y, COUNT_LINE, 1}, rule_ink(flow));
    label_draw(canvas, style, (Label){count, text});
    draw_hint(canvas, style, hint, room);
}

static void draw_position(const CoverFlowScreen *flow, Canvas *canvas)
{
    const Theme *theme = flow->config.theme;
    const ThemeMetrics *metrics = &theme->metrics;
    int text_left = hero_layout(flow)->text_left;
    int left = text_left > 0 ? text_left : metrics->padding;
    int top = metrics->screen_height - COUNT_ROOM;
    Rect area = {left, top, metrics->screen_width - metrics->padding - left, COUNT_HEIGHT};
    Rect rows = {left, top - COUNT_ROOM, area.width, 2 * COUNT_ROOM};
    if (flow->text_position >= flow->first &&
        !rect_is_empty(rect_intersection(canvas->clip, rows))) {
        TextStyle style = {theme->fonts.small, backdrop_ink(flow), false};
        draw_count(flow, canvas, area, style);
    }
}

static void draw_section(const CoverFlowScreen *flow, Canvas *canvas)
{
    if (!shows_section(flow)) {
        return;
    }
    const Theme *theme = flow->config.theme;
    int padding = theme->metrics.padding;
    int height = font_line_height(theme->fonts.title);
    Rect badge = {padding, padding, height + 2 * padding, height + padding};
    const char *letter = list_section_label(flow->section);
    const ThemeColors *colors = flow_colors(flow);
    canvas_fill_rect(canvas, badge, colors->selection_background);
    label_draw(canvas, (TextStyle){theme->fonts.title, colors->selection_text, false},
               (Label){label_centered_area(theme->fonts.title, badge, letter), letter});
}

static void draw_empty(const Theme *theme, Canvas *canvas)
{
    Rect screen = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    message_draw(canvas, theme, screen, i18n_text(STR_NOTHING_HERE));
}

static void color_header(const CoverFlowScreen *flow)
{
    cover_tint.header_screen = takes_color(flow) ? &flow->screen : NULL;
    cover_tint.header = &cover_tint.room;
}

static bool ends_frame(const CoverFlowScreen *flow, const Canvas *canvas)
{
    return canvas->clip.y + canvas->clip.height == flow->config.theme->metrics.screen_height;
}

static void draw(void *context, Canvas *canvas)
{
    CoverFlowScreen *flow = context;
    color_header(flow);
    uint32_t backdrop_started_us = hal_clock_microseconds();
    canvas_fill_rect(canvas, canvas->clip, flow->backdrop);
    draw_profile_add(DRAW_PART_BACKDROP, hal_clock_microseconds() - backdrop_started_us);
    if (flow->count == 0) {
        draw_empty(flow->config.theme, canvas);
        return;
    }
    int order[COVER_FLOW_MAX_VISIBLE];
    int visible = cover_flow_draw_order(flow->position, flow->count, order);
    uint32_t covers_started_us = hal_clock_microseconds();
    draw_heroes(flow, canvas, order, visible);
    uint32_t text_started_us = hal_clock_microseconds();
    draw_profile_add(DRAW_PART_COVERS, text_started_us - covers_started_us);
    draw_text(flow, canvas);
    draw_position(flow, canvas);
    draw_section(flow, canvas);
    draw_profile_add(DRAW_PART_TEXT, hal_clock_microseconds() - text_started_us);
    flow->hero_drawn |= ends_frame(flow, canvas);
}

__attribute__((noinline)) Screen *cover_flow_screen_init(CoverFlowScreen *flow,
                                                         CoverFlowConfig config)
{
    bool artist = config.artist_keys != NULL;
    flow->config = config;
    flow->order = (CoverFlowOrder){0};
    flow->first = 0;
    flow->count = 0;
    flow->keys = handle_key;
    flow->target = 0;
    flow->position = 0;
    flow->positioned = false;
    flow->hinted = false;
    flow->text_position = NO_POSITION;
    flow->art_palette = 0;
    flow->backdrop = BACKDROP;
    flow->fading = false;
    flow->scroll_started_ms = 0;
    flow->moved_ms = 0;
    flow->fast = false;
    flow->section_shown_until_ms = 0;
    flow->title[0] = '\0';
    flow->artist[0] = '\0';
    flow->year[0] = '\0';
    flow->screen = (Screen){
        .title = artist ? flow->artist : i18n_text(STR_COVER_FLOW),
        .context = flow,
        .full_screen = true,
        .fast_list = flow->count > 1,
        .paints_every_pixel = true,
        .enter = enter,
        .handle_key = artist ? config.artist_keys : handle_key,
        .update = update,
        .draw = draw,
    };
    return &flow->screen;
}
