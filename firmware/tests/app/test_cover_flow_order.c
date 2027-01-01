#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "big_library.h"
#include "board_layout.h"
#include "check.h"
#include "core/bytes.h"
#include "core/i18n.h"
#include "cover_sharpen.h"
#include "cover_tint.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "large_covers.h"
#include "screens/cover_flow_screen.h"
#include "test_pack.h"
#include "text_spy.h"
#include "ui/footer_hints.h"

enum {
    BIG_ALBUMS = 2500,
    GROUP_FIRST_LINK = 4,
    GROUP_LINK_COUNT = 8,
    STRIP_ACDC = 0,
    STRIP_BJORK = 3
};

static FixtureLibrary fixture;
static BigLibrary big;
static uint8_t seen[BIG_ALBUMS];
static CoverFlowScreen flow;
static CoverCache covers;
static FavoritesStore favorites;
static BrowsePool browse;
static Player player;
static Toast toast;
static Screen *screen;
static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];

static void start_flow(Library *library)
{
    fake_hal_reset();
    player_init(&player, library);
    favorites_store_load(&favorites, library);
    cover_cache_open(&covers, library);
    toast = (Toast){0};
    browse_pool_init(&browse, (BrowsePoolConfig){.library = library,
                                                 .theme = &BOARD_THEME,
                                                 .player = &player,
                                                 .favorites = &favorites,
                                                 .toast = &toast});
    screen = cover_flow_screen_init(&flow, (CoverFlowConfig){.library = library,
                                                             .theme = &BOARD_THEME,
                                                             .covers = &covers,
                                                             .favorites = &favorites,
                                                             .toast = &toast,
                                                             .browse = &browse,
                                                             .player = &player});
    screen->enter(screen->context, 0);
}

static void volume(Key key, KeyGesture gesture, uint32_t now_ms)
{
    screen->handle_key(screen->context, (KeyEvent){.key = key, .gesture = gesture}, now_ms);
}

static int album_at(const Library *library, CoverFlowOrder order, uint32_t position)
{
    uint16_t album = 0;
    return cover_flow_order_album(library, order, position, &album) ? album : -1;
}

static void albums_follow_their_album_artists(void)
{
    Library *library = fixture_library_open(&fixture);
    CoverFlowOrder order = cover_flow_order_make(library);
    CHECK_EQUAL(FIXTURE_ALBUMS, order.count);
    uint32_t position = 0;
    for (uint32_t index = 0; index < library_count(library, LIBRARY_ALBUM_ARTISTS); index++) {
        LibraryGroup group;
        CHECK(library_read_group(library, LIBRARY_ALBUM_ARTISTS, index, &group));
        for (uint32_t link = 0; link < group.link_count; link++) {
            uint16_t album = 0;
            CHECK(library_read_index(library, LIBRARY_LINKS, group.first_link + link, &album));
            CHECK_EQUAL(album, album_at(library, order, position++));
        }
    }
    CHECK_EQUAL(-1, album_at(library, order, position));
}

static void each_album_is_found_where_it_is_shown(void)
{
    Library *library = fixture_library_open(&fixture);
    CoverFlowOrder order = cover_flow_order_make(library);
    for (uint32_t position = 0; position < order.count; position++) {
        uint32_t found = 0;
        CHECK(cover_flow_order_find(library, order, (uint16_t)album_at(library, order, position),
                                    &found));
        CHECK_EQUAL(position, found);
    }
    uint32_t found = 0;
    CHECK(!cover_flow_order_find(library, order, FIXTURE_ALBUMS, &found));
}

static void every_album_of_a_big_library_is_shown_once(void)
{
    fake_hal_reset();
    Library *library = big_library_open(&big, BIG_ALBUMS * 2, 2);
    CoverFlowOrder order = cover_flow_order_make(library);
    CHECK_EQUAL(BIG_ALBUMS, order.count);
    CHECK(fake_hal_audio_service_count() > 0);
    for (uint32_t position = 0; position < order.count; position++) {
        int album = album_at(library, order, position);
        CHECK(album >= 0 && album < BIG_ALBUMS && seen[album] == 0);
        seen[album] = 1;
        uint32_t found = 0;
        CHECK(cover_flow_order_find(library, order, (uint16_t)album, &found));
        CHECK_EQUAL(position, found);
    }
    big_library_close(&big);
}

static void put_u32(uint8_t *bytes, uint32_t value)
{
    for (int shift = 0; shift < 4; shift++) {
        bytes[shift] = (uint8_t)(value >> (shift * 8));
    }
}

static void swap_first_two_album_artists(Library *library)
{
    LibrarySectionInfo info = library->sections[LIBRARY_ALBUM_ARTISTS];
    uint8_t *first = fixture.bytes + info.offset;
    uint8_t *second = first + info.record_size;
    uint32_t first_link = bytes_le32(first + GROUP_FIRST_LINK);
    uint32_t first_count = first[GROUP_LINK_COUNT] | (uint32_t)first[GROUP_LINK_COUNT + 1] << 8;
    uint32_t second_count = second[GROUP_LINK_COUNT] | (uint32_t)second[GROUP_LINK_COUNT + 1] << 8;
    put_u32(first + GROUP_FIRST_LINK, first_link + second_count);
    put_u32(second + GROUP_FIRST_LINK, first_link);
    first[GROUP_LINK_COUNT] = (uint8_t)second_count;
    second[GROUP_LINK_COUNT] = (uint8_t)first_count;
}

static void out_of_order_links_fall_back_to_album_order(void)
{
    Library *library = fixture_library_open(&fixture);
    swap_first_two_album_artists(library);
    CoverFlowOrder order = cover_flow_order_make(library);
    CHECK(!order.linked);
    CHECK_EQUAL(FIXTURE_ALBUMS, order.count);
    for (uint32_t position = 0; position < FIXTURE_ALBUMS; position++) {
        CHECK_EQUAL(position, album_at(library, order, position));
        uint32_t found = 0;
        CHECK(cover_flow_order_find(library, order, (uint16_t)position, &found));
        CHECK_EQUAL(position, found);
    }
}

static void holding_volume_accelerates_across_albums(void)
{
    start_flow(fixture_library_open(&fixture));
    CHECK_EQUAL(1, flow.target);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 100);
    CHECK_EQUAL(2, flow.target);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 100 + LIST_FAST_SCROLL_AFTER_MS);
    CHECK_EQUAL(4, flow.target);
}

static void a_long_hold_jumps_to_the_next_artist_letter(void)
{
    start_flow(fixture_library_open(&fixture));
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 100);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 200);
    CHECK_EQUAL(1, flow.target);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(4, flow.target);
}

static void backward_holds_return_to_the_start_of_the_previous_artist_letter(void)
{
    start_flow(fixture_library_open(&fixture));
    flow.target = 5;
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 100);
    CHECK_EQUAL(4, flow.target);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 100 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(1, flow.target);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 200 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(0, flow.target);
}

static void taps_and_holds_keep_the_existing_clamped_endpoints(void)
{
    start_flow(fixture_library_open(&fixture));
    for (int index = 0; index < 10; index++) {
        volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 100);
    }
    CHECK_EQUAL(0, flow.target);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 100 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(0, flow.target);
    for (int index = 0; index < 10; index++) {
        volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 4000);
    }
    CHECK_EQUAL(5, flow.target);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 4000 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(5, flow.target);
}

static void fallback_order_jumps_by_album_title_instead_of_unsorted_artists(void)
{
    Library *library = fixture_library_open(&fixture);
    swap_first_two_album_artists(library);
    start_flow(library);
    CHECK(!flow.order.linked);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 100);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 200);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(3, flow.target);
}

static void a_new_cover_flow_explains_holding_volume_once(void)
{
    start_flow(fixture_library_open(&fixture));
    CHECK_EQUAL(!BOARD_INPUT_HAS_WHEEL, toast.visible);
    CHECK(BOARD_INPUT_HAS_WHEEL || strcmp(toast.text, "Hold volume: A-Z") == 0);
    toast.visible = false;
    screen->enter(screen->context, 2000);
    CHECK(!toast.visible);
}

static bool in_view(int position)
{
    int distance = position * COVER_FLOW_ONE - flow.position;
    return position >= flow.first && position < flow.count && distance < 5 * COVER_FLOW_ONE / 2 &&
           distance > -5 * COVER_FLOW_ONE / 2;
}

static int covers_in_view(bool own)
{
    int wanting = 0;
    int center = (flow.position + COVER_FLOW_ONE / 2) / COVER_FLOW_ONE;
    for (int position = center - COVER_FLOW_REACH; position <= center + COVER_FLOW_REACH;
         position++) {
        if (in_view(position)) {
            wanting += own ? covers.halves[position % COVER_CACHE_SLOTS].position != position
                           : cover_cache_any(&covers, position) == NULL;
        }
    }
    return wanting;
}

static int covers_replaced_in_view(uint32_t now_ms)
{
    int held[COVER_CACHE_SLOTS];
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        held[slot] = covers.halves[slot].position;
    }
    screen->update(screen->context, now_ms);
    int replaced = 0;
    int changed = 0;
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        bool moved = held[slot] != covers.halves[slot].position;
        changed += moved;
        replaced += moved && held[slot] >= 0 && in_view(held[slot]);
    }
    CHECK(changed <= 1);
    return replaced;
}

static void every_cover_is_ready_when_the_flow_opens(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    CHECK_EQUAL(0, covers_in_view(true));
    flow.target = 40;
    screen->enter(screen->context, 100);
    CHECK_EQUAL(0, covers_in_view(true));
    big_library_close(&big);
}

static void entering_loads_only_visible_covers_and_fills_outer_slots_on_updates(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    cover_cache_open(&covers, &big.library);
    flow.target = 40;
    screen->enter(screen->context, 100);
    CHECK_EQUAL(0, covers_in_view(true));
    CHECK(covers.halves[37 % COVER_CACHE_SLOTS].position != 37);
    CHECK(covers.halves[43 % COVER_CACHE_SLOTS].position != 43);
    screen->update(screen->context, 120);
    screen->update(screen->context, 140);
    CHECK_EQUAL(37, covers.halves[37 % COVER_CACHE_SLOTS].position);
    CHECK_EQUAL(43, covers.halves[43 % COVER_CACHE_SLOTS].position);
    big_library_close(&big);
}

static void steady_scrolling_shows_every_cover_as_itself(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    for (int direction = 1; direction >= -1; direction -= 2) {
        for (uint32_t frame = 1; frame <= 60; frame++) {
            uint32_t now = (direction > 0 ? 0u : 4000u) + frame * 40;
            if (frame % 2 == 0) {
                volume(direction > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, now);
            }
            CHECK_EQUAL(0, covers_replaced_in_view(now));
            CHECK_EQUAL(0, covers_in_view(true));
        }
    }
    big_library_close(&big);
}

static void a_long_hold_never_shows_an_empty_cover(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 40);
    for (uint32_t frame = 2; frame <= 60; frame++) {
        uint32_t now = frame * 40;
        if (frame % 2 == 0) {
            volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, now);
        }
        CHECK_EQUAL(0, covers_replaced_in_view(now));
        CHECK_EQUAL(0, covers_in_view(false));
    }
    CHECK(flow.target > 40);
    for (uint32_t frame = 61; frame <= 80; frame++) {
        covers_replaced_in_view(frame * 40);
    }
    CHECK_EQUAL(0, covers_in_view(true));
    big_library_close(&big);
}

static void settle_flow(uint32_t now_ms)
{
    for (int frame = 0; frame < 60; frame++) {
        screen->update(screen->context, now_ms + (uint32_t)frame * 16);
    }
}

static void start_flow_on_art(void)
{
    Library *library = fixture_library_open(&fixture);
    start_flow(library);
    uint32_t size = 0;
    const uint8_t *bytes = fixture_covers_bytes(&size);
    fake_hal_add_file(COVER_CACHE_PATH, bytes, size);
    cover_cache_open(&covers, library);
    uint32_t position = 0;
    CHECK(cover_flow_order_find(library, flow.order, 0, &position));
    flow.target = flow.first + (int)position;
    screen->enter(screen->context, 0);
}

static void the_chosen_cover_is_sharp_on_the_frame_the_flow_stops(void)
{
    start_flow_on_art();
    flow.position = (flow.target + 1) * COVER_FLOW_ONE;
    uint32_t now = 0;
    while (flow.position != flow.target * COVER_FLOW_ONE) {
        CHECK(now >= 40 || !cover_target_stored(&covers, 0));
        now += 20;
        screen->update(screen->context, now);
    }
    CHECK(cover_target_stored(&covers, 0));
}

static void start_flow_on_large_art(void)
{
    Library *library = fixture_library_open(&fixture);
    start_flow(library);
    large_covers_add(library, library_music_count(library, LIBRARY_ALBUMS));
    cover_cache_open(&covers, library);
    flow.target = flow.first + 1;
    screen->enter(screen->context, 0);
}

static void draw_flow(void)
{
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, BOARD_THEME.metrics.screen_width, BOARD_THEME.metrics.screen_height});
    screen->draw(screen->context, &canvas);
}

static uint32_t glide_to_rest(uint32_t now_ms)
{
    while (flow.position != flow.target * COVER_FLOW_ONE) {
        now_ms += 20;
        screen->update(screen->context, now_ms);
        draw_flow();
    }
    return now_ms;
}

static void covers_beside_the_chosen_one_are_sharp_before_they_are_asked_for(void)
{
    start_flow_on_large_art();
    settle_flow(0);
    CHECK(flow.screen.rests);
    CHECK_EQUAL(COVER_SLOT_BLOCKS, covers.halves[(flow.target + 1) % COVER_CACHE_SLOTS].packed);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 2000);
    screen->update(screen->context, 2020);
    const CoverSlot *slot = cover_cache_any(&covers, flow.target);
    CHECK(slot != NULL && slot->position == flow.target);
    CHECK_EQUAL(COVER_SLOT_BLOCKS, slot->packed);
}

static void the_first_frame_at_rest_already_shows_the_whole_cover(void)
{
    static Color first[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    start_flow_on_large_art();
    screen->update(screen->context, 20);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 20);
    fake_hal_set_microseconds_per_read(12000);
    uint32_t now = glide_to_rest(20);
    CHECK(now > 120);
    fake_hal_set_microseconds_per_read(0);
    CHECK(!flow.screen.rests);
    memcpy(first, pixels, sizeof first);
    settle_flow(now);
    draw_flow();
    const CoverHeroLayout *hero =
        &BOARD_COVER_LAYOUT
             .cover_hero[theme_is_portrait(&BOARD_THEME) ? COVER_HERO_DOWN : COVER_HERO_BESIDE];
    int x = theme_is_portrait(&BOARD_THEME) ? hero->still : hero->middle;
    int y = theme_is_portrait(&BOARD_THEME) ? hero->middle : hero->still;
    for (int row = y - 40; row < y + 40; row++) {
        size_t at = (size_t)(row * BOARD_THEME.metrics.screen_width + x - 40);
        CHECK(memcmp(first + at, pixels + at, 80 * sizeof(Color)) == 0);
    }
}

static void fast_scrolling_leaves_sharpening_for_later(void)
{
    start_flow_on_large_art();
    int packed = 0;
    for (uint32_t now = 10; now < 300; now += 20) {
        if (now % 80 == 10) {
            volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, now);
        }
        screen->update(screen->context, now + 10);
    }
    CHECK(flow.fast);
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        packed += covers.halves[slot].packed;
    }
    CHECK_EQUAL(0, packed);
    settle_flow(320);
    CHECK_EQUAL(COVER_SLOT_BLOCKS, covers.halves[flow.target % COVER_CACHE_SLOTS].packed);
}

static void a_card_that_fails_at_rest_leaves_the_smaller_cover(void)
{
    start_flow_on_large_art();
    settle_flow(0);
    fake_hal_fail_file_reads(COVER_CACHE_PATH);
    draw_flow();
    CHECK_EQUAL(0u, covers.full_record);
    CHECK_EQUAL(COVER_LOADED, covers.halves[flow.target % COVER_CACHE_SLOTS].state);
    draw_flow();
    settle_flow(2000);
    CHECK(flow.screen.rests);
}

static void a_slow_card_spreads_the_large_cover_over_updates(void)
{
    start_flow_on_large_art();
    fake_hal_set_microseconds_per_read(12000);
    screen->update(screen->context, 60);
    int packed = covers.halves[flow.target % COVER_CACHE_SLOTS].packed;
    CHECK(packed <= 2);
    CHECK(!flow.screen.rests);
    fake_hal_set_microseconds_per_read(0);
    settle_flow(200);
    CHECK(flow.screen.rests);
}

static void a_settled_flow_asks_for_one_last_frame_and_rests(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 20);
    int asked = 0;
    for (uint32_t now = 40; now < 1500; now += 20) {
        bool resting = flow.screen.rests;
        flow.screen.redraw = false;
        screen->update(screen->context, now);
        asked += flow.screen.redraw;
        CHECK(!resting || flow.screen.rests);
        CHECK(!flow.screen.rests || flow.position == flow.target * COVER_FLOW_ONE);
    }
    CHECK(flow.screen.rests);
    CHECK_EQUAL(1, asked);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 1500);
    screen->update(screen->context, 1520);
    CHECK(!flow.screen.rests);
    big_library_close(&big);
}

static void hold_timing_survives_the_millisecond_clock_wrapping(void)
{
    start_flow(fixture_library_open(&fixture));
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, UINT32_MAX - 1000);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 500);
    CHECK_EQUAL(4, flow.target);
}

static void the_letter_badge_is_visible_then_expires_in_every_screen_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_flow(fixture_library_open(&fixture));
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            flow.config.theme = &theme;
            volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 100);
            volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 100 + LIST_FAST_SCROLL_AFTER_MS);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            screen->draw(screen->context, &canvas);
            CHECK_EQUAL(theme.colors.selection_background,
                        canvas_pixel_at(&canvas, theme.metrics.padding, theme.metrics.padding));
            screen->update(screen->context,
                           100 + LIST_FAST_SCROLL_AFTER_MS + LIST_SECTION_SHOWN_MS);
            screen->draw(screen->context, &canvas);
            CHECK(canvas_pixel_at(&canvas, theme.metrics.padding, theme.metrics.padding) !=
                  theme.colors.selection_background);
            Rect hint = toast_area(&toast, &theme);
            CHECK(hint.x >= 0 && hint.y >= 0);
            CHECK(hint.x + hint.width <= theme.metrics.screen_width);
            CHECK(hint.y + hint.height <= theme.metrics.screen_height);
        }
    }
}

static void settled_and_dark_cover_flow_updates_do_not_read_the_library(void)
{
    start_flow(fixture_library_open(&fixture));
    covers.dark = true;
    int initial = fixture.memory.reads;
    screen->update(screen->context, 10);
    CHECK_EQUAL(initial, fixture.memory.reads);
    covers.dark = false;
    for (uint32_t frame = 1; frame <= COVER_CACHE_SLOTS + 2; frame++) {
        screen->update(screen->context, 10 + frame * 16);
    }
    int ready = fixture.memory.reads;
    CHECK(ready > initial);
    for (uint32_t frame = 1; frame <= 100; frame++) {
        screen->update(screen->context, 200 + frame * 16);
    }
    CHECK_EQUAL(ready, fixture.memory.reads);
    screen->enter(screen->context, 2000);
    CHECK_EQUAL(-1, covers.flow_position);
}

static void preparing_cover_flow_does_not_walk_the_library_before_it_opens(void)
{
    Library *library = fixture_library_open(&fixture);
    int before = fixture.memory.reads;
    cover_flow_screen_init(&flow, (CoverFlowConfig){.library = library, .theme = &BOARD_THEME});
    CHECK_EQUAL(before, fixture.memory.reads);
}

static ScreenAction strip_keys(void *context, KeyEvent event, uint32_t now_ms)
{
    CoverFlowScreen *strip = context;
    return strip->keys(context, event, now_ms);
}

static void open_artist(Library *library, uint32_t position, uint32_t now_ms)
{
    BrowseItem artist;
    CHECK(browse_item(library, browse_root_query(BROWSE_ARTISTS), position, &artist));
    CHECK(browse_child(browse_root_query(BROWSE_ARTISTS), artist, &flow.albums));
    flow.parent = &browse.screens[0];
    flow.positioned = false;
    screen->enter(screen->context, now_ms);
}

static void start_strip(uint32_t artist)
{
    Library *library = fixture_library_open(&fixture);
    start_flow(library);
    toast = (Toast){0};
    CoverFlowConfig config = flow.config;
    config.artist_keys = strip_keys;
    screen = cover_flow_screen_init(&flow, config);
    open_artist(library, artist, 0);
}

static void an_artist_strip_shows_their_albums_by_year_with_title_and_year(void)
{
    start_strip(STRIP_BJORK);
    CHECK_EQUAL(2, flow.count);
    CHECK_EQUAL(0, flow.target);
    CHECK(strcmp(screen->title, "Björk") == 0);
    CHECK(strcmp(flow.title, "Homogenic") == 0);
    CHECK(strcmp(flow.year, "1997") == 0);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 100);
    settle_flow(100);
    CHECK(strcmp(flow.title, "The Best of Something") == 0);
    CHECK(strcmp(flow.year, "2001") == 0);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 2000);
    CHECK_EQUAL(1, flow.target);
}

static void an_artist_strip_has_no_random_album_or_letter_badge(void)
{
    start_strip(STRIP_BJORK);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 100);
    CHECK_EQUAL(0, flow.target);
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 200);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(1, flow.target);
    CHECK_EQUAL(0u, flow.section_shown_until_ms);
}

static void an_artist_strip_explains_holding_play_once(void)
{
    start_strip(STRIP_BJORK);
    CHECK(toast.visible);
    CHECK(strcmp(toast.text, i18n_text(BOARD_INPUT_HAS_WHEEL ? STR_ARTIST_ALBUMS_CENTER_HINT
                                                             : STR_ARTIST_ALBUMS_HINT)) == 0);
    toast.visible = false;
    open_artist(&fixture.library, STRIP_ACDC, 2000);
    CHECK(!toast.visible);
    CHECK(strcmp(screen->title, "AC/DC") == 0);
    CHECK(strcmp(flow.title, "High Voltage") == 0);
}

static void reopening_the_cache_refreshes_the_settled_cover_after_wake(void)
{
    Library *library = fixture_library_open(&fixture);
    start_flow(library);
    uint32_t position = 0;
    CHECK(cover_flow_order_find(library, flow.order, 0, &position));
    flow.target = flow.first + (int)position;
    settle_flow(0);
    CHECK_EQUAL(flow.target, covers.flow_position);
    uint32_t size = 0;
    const uint8_t *bytes = fixture_covers_bytes(&size);
    fake_hal_add_file(COVER_CACHE_PATH, bytes, size);
    for (uint32_t pass = 1; pass <= 2; pass++) {
        covers.dark = pass == 2;
        cover_cache_open(&covers, library);
        CHECK_EQUAL(COVER_EMPTY, covers.full_state);
        if (covers.dark) {
            int before = fixture.memory.reads;
            screen->update(screen->context, pass * 1000);
            CHECK_EQUAL(before, fixture.memory.reads);
            covers.dark = false;
        }
        settle_flow(pass * 1000 + 16);
        Image image;
        CHECK_EQUAL(COVER_LOADED, cover_cache_half(&covers, flow.target, 0, &image));
        CHECK(cover_target_stored(&covers, 0));
    }
}

typedef struct CoverSnapshot {
    int positions[COVER_CACHE_SLOTS];
    uint16_t albums[COVER_CACHE_SLOTS];
    uint16_t full_album;
    CoverState full_state;
} CoverSnapshot;

static CoverSnapshot snapshot(void)
{
    CoverSnapshot shot = {.full_album = covers.full_album, .full_state = covers.full_state};
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        shot.positions[slot] = covers.halves[slot].position;
        shot.albums[slot] = covers.halves[slot].album;
    }
    return shot;
}

static int covers_loaded(CoverSnapshot before)
{
    CoverSnapshot after = snapshot();
    int reads = 0;
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        reads += before.positions[slot] != after.positions[slot] ||
                         before.albums[slot] != after.albums[slot]
                     ? 1
                     : 0;
    }
    bool full_read = before.full_state == COVER_EMPTY && after.full_state != COVER_EMPTY;
    return reads + (full_read || before.full_album != after.full_album ? 1 : 0);
}

static void each_strip_frame_reads_at_most_one_new_cover(void)
{
    start_strip(STRIP_BJORK);
    int most = 0;
    int total = 0;
    for (int frame = 0; frame < 120; frame++) {
        uint32_t now = 100 + (uint32_t)frame * 16;
        if (frame % 20 == 0) {
            volume(frame % 40 == 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, now);
        }
        CoverSnapshot before = snapshot();
        screen->update(screen->context, now);
        int reads = covers_loaded(before);
        most = reads > most ? reads : most;
        total += reads;
    }
    CHECK_EQUAL(1, most);
    CHECK(total >= 2);
}

static void the_strip_draws_its_covers_and_text_in_every_screen_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_strip(STRIP_BJORK);
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            flow.config.theme = &theme;
            settle_flow(0);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            screen->draw(screen->context, &canvas);
            const CoverHeroLayout *hero =
                &BOARD_COVER_LAYOUT
                     .cover_hero[orientation == 0 ? COVER_HERO_BESIDE : COVER_HERO_DOWN];
            int x = orientation == 0 ? hero->middle : hero->still;
            int y = orientation == 0 ? hero->still : hero->middle;
            CHECK(canvas_pixel_at(&canvas, x, y) != canvas_pixel_at(&canvas, 0, 0));
            int left = orientation == 0 ? hero->text_left : theme.metrics.padding;
            int room = theme.metrics.screen_width - left - theme.metrics.padding;
            CHECK(text_width(theme.fonts.body, flow.year) <= room);
            Rect hint = toast_area(&toast, &theme);
            CHECK(hint.x >= 0 && hint.x + hint.width <= theme.metrics.screen_width);
            CHECK(hint.y >= 0 && hint.y + hint.height <= theme.metrics.screen_height);
        }
    }
}

static bool line_has_ink(const Canvas *canvas, int top, int height, Color ink)
{
    for (int y = top; y < top + height; y++) {
        for (int x = 0; x < canvas->bounds.width; x++) {
            if (canvas_pixel_at(canvas, x, y) == ink) {
                return true;
            }
        }
    }
    return false;
}

static Rect text_lines(const Theme *theme)
{
    const CoverFlowTextLayout *text = board_cover_flow_text_layout(theme);
    const CoverHeroLayout *hero = &BOARD_COVER_LAYOUT.cover_hero[COVER_HERO_BESIDE];
    int height = 2 * text->line_height + 4;
    return theme_is_portrait(theme) ? (Rect){0, text->title_top, theme->metrics.screen_width,
                                             text->artist_top + text->line_height - text->title_top}
                                    : (Rect){hero->text_left, hero->still - height / 2,
                                             theme->metrics.screen_width - hero->text_left, height};
}

static void cover_flow_draws_readable_ink_on_its_dark_backdrop(void)
{
    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    Theme theme = BOARD_THEME;
    flow.config.theme = &theme;
    Color black = COLOR_RGB(0, 0, 0);
    Color white = COLOR_RGB(255, 255, 255);
    Color light = COLOR_RGB(255, 240, 160);
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            Rect lines = text_lines(&theme);
            int line = lines.height / 2;
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            theme.colors.header_text = COLOR_RGB(32, 40, 64);
            screen->draw(screen->context, &canvas);
            CHECK(line_has_ink(&canvas, lines.y, line, white));
            CHECK(line_has_ink(&canvas, lines.y + lines.height - line, line,
                               color_blend(black, white, 10)));
            theme.colors.header_text = light;
            screen->draw(screen->context, &canvas);
            CHECK(line_has_ink(&canvas, lines.y, line, light));
            CHECK(line_has_ink(&canvas, lines.y + lines.height - line, line,
                               color_blend(black, light, 10)));
        }
    }
}

static int brightest(const Canvas *canvas, int top, int bottom)
{
    int most = 0;
    for (int y = top; y < bottom; y++) {
        for (int x = 0; x < canvas->bounds.width; x++) {
            int luma = color_luma(canvas_pixel_at(canvas, x, y));
            most = luma > most ? luma : most;
        }
    }
    return most;
}

static void hold_white_covers(void)
{
    covers.full_state = COVER_EMPTY;
    covers.full_record = 0;
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        covers.halves[slot].state = COVER_LOADED;
        covers.halves[slot].packed = 0;
        memset(covers.halves[slot].pixels, 0xFF, sizeof covers.halves[slot].pixels);
    }
    flow.title[0] = '\0';
    flow.title_cut = 0;
    flow.artist[0] = '\0';
}

static void white_covers_stay_dim_behind_the_title_as_they_pass(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    flow.target = BIG_ALBUMS;
    settle_flow(0);
    hold_white_covers();
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)size);
        default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
        flow.config.theme = &theme;
        const CoverFlowTextLayout *text = board_cover_flow_text_layout(&theme);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        for (int moved = 0; moved < COVER_FLOW_ONE; moved += COVER_FLOW_ONE / 8) {
            flow.position = BIG_ALBUMS * COVER_FLOW_ONE - moved;
            screen->draw(screen->context, &canvas);
            CHECK(brightest(&canvas, 0, text->title_top) > 128);
            CHECK(brightest(&canvas, text->title_top + 6, text->artist_top) < 96);
            CHECK_EQUAL(0, brightest(&canvas, text->artist_top, text->artist_top + 20));
        }
    }
    big_library_close(&big);
}

static Canvas landscape_canvas(Theme *theme, int size)
{
    *theme = BOARD_THEME;
    default_theme_set_text_size(theme, (TextSize)size);
    flow.config.theme = theme;
    return canvas_make(pixels,
                       (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
}

static Rect ink_box(const Canvas *canvas, Rect area)
{
    Rect box = {area.x + area.width, area.y + area.height, 0, 0};
    int right = area.x;
    int bottom = area.y;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (color_luma(canvas_pixel_at(canvas, x, y)) > 40) {
                box.x = x < box.x ? x : box.x;
                box.y = y < box.y ? y : box.y;
                right = x + 1 > right ? x + 1 : right;
                bottom = y + 1;
            }
        }
    }
    return (Rect){box.x, box.y, right - box.x, bottom - box.y};
}

static Rect text_column(const Theme *theme)
{
    int left = BOARD_COVER_LAYOUT.cover_hero[COVER_HERO_BESIDE].text_left;
    return (Rect){left, 0, theme->metrics.screen_width - left, theme->metrics.screen_height - 22};
}

static void white_covers_never_reach_the_landscape_text(void)
{
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    flow.target = BIG_ALBUMS;
    settle_flow(0);
    hold_white_covers();
    Theme theme;
    Canvas canvas = landscape_canvas(&theme, TEXT_SIZE_SMALL);
    theme.hide_hints = true;
    const CoverHeroLayout *hero = &BOARD_COVER_LAYOUT.cover_hero[COVER_HERO_BESIDE];
    for (int moved = -COVER_FLOW_ONE; moved < COVER_FLOW_ONE; moved += COVER_FLOW_ONE / 8) {
        flow.position = BIG_ALBUMS * COVER_FLOW_ONE - moved;
        screen->draw(screen->context, &canvas);
        CHECK(color_luma(canvas_pixel_at(&canvas, hero->middle, hero->still)) > 100);
        CHECK(rect_is_empty(ink_box(&canvas, text_column(&theme))));
    }
    big_library_close(&big);
}

static Rect title_drawn(const char *title, int size)
{
    Theme theme;
    Canvas canvas = landscape_canvas(&theme, size);
    snprintf(flow.title, sizeof flow.title, "%s", title);
    flow.artist[0] = '\0';
    flow.text_changed_ms = flow.now_ms;
    theme.hide_hints = true;
    screen->update(screen->context, flow.now_ms);
    screen->draw(screen->context, &canvas);
    return ink_box(&canvas, text_column(&theme));
}

static void a_long_landscape_title_takes_a_second_line(void)
{
    static const char *const LONG[] = {
        "The Complete Nocturnes and Impromptus of Frederic Chopin",
        "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D "
        "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D "
        "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D",
    };
    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        int single = title_drawn("Low", size).height;
        for (size_t index = 0; index < sizeof LONG / sizeof LONG[0]; index++) {
            Theme theme;
            landscape_canvas(&theme, size);
            Rect column = text_column(&theme);
            Rect ink = title_drawn(LONG[index], size);
            CHECK(ink.height > board_cover_flow_text_layout(&theme)->line_height + single / 2);
            CHECK(ink.x >= column.x - 1);
            CHECK(ink.x + ink.width <= theme.metrics.screen_width - theme.metrics.padding + 1);
        }
        CHECK(title_drawn("Supercalifragilisticexpialidocious", size).height < 2 * single);
    }
}

static void landscape_text_is_whole_in_strips_of_any_height(void)
{
    static const int HEIGHTS[] = {1, 7, 23, 29};
    static Color whole[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT];
    static const char *const TITLES[] = {"\xC3\x85lborg",
                                         "\xC3\x89tudes \xC3\x89tudes \xC3\x89tudes"};
    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    for (int index = 0; index < TEXT_SIZE_COUNT * 2; index++) {
        title_drawn(TITLES[index % 2], index / 2);
        memcpy(whole, pixels, sizeof whole);
        Theme theme;
        Rect all = landscape_canvas(&theme, index / 2).bounds;
        theme.hide_hints = true;
        for (size_t step = 0; step < sizeof HEIGHTS / sizeof HEIGHTS[0]; step++) {
            for (int y = 0; y < all.height; y += HEIGHTS[step]) {
                Rect strip = rect_intersection(all, (Rect){0, y, all.width, HEIGHTS[step]});
                Canvas canvas = canvas_make(pixels + y * all.width, strip);
                screen->draw(screen->context, &canvas);
            }
            CHECK(memcmp(whole, pixels, sizeof whole) == 0);
        }
    }
}

static void covers_fade_into_the_background_the_screen_was_given(void)
{
    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    hold_white_covers();
    flow.backdrop = COLOR_RGB(40, 24, 72);
    Theme theme;
    Canvas canvas = landscape_canvas(&theme, TEXT_SIZE_SMALL);
    int left = BOARD_COVER_LAYOUT.cover_hero[COVER_HERO_BESIDE].text_left;
    for (int portrait = 0; portrait < 2; portrait++) {
        default_theme_set_orientation(&theme, (Orientation)portrait);
        canvas = canvas_make(pixels,
                             (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
        flow.position = flow.target * COVER_FLOW_ONE - COVER_FLOW_ONE / 4;
        screen->draw(screen->context, &canvas);
        CHECK_EQUAL(flow.backdrop, canvas_pixel_at(&canvas, 0, 0));
        CHECK_EQUAL(flow.backdrop, canvas_pixel_at(&canvas, portrait ? 0 : left - 1,
                                                   portrait ? theme.metrics.screen_height - 1
                                                            : theme.metrics.screen_height / 2));
        for (int index = 0; index < canvas.bounds.width * canvas.bounds.height; index++) {
            CHECK(color_luma(pixels[index]) >= color_luma(flow.backdrop) - 8);
        }
    }
}

static void single_stepping_after_fast_scroll_never_clobbers_the_section_letter(void)
{
    start_flow(fixture_library_open(&fixture));
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 100);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 100 + LIST_SECTION_JUMP_AFTER_MS);
    volume(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK(flow.section > LIST_SECTION_BEFORE_LETTERS);
    CHECK(flow.section_shown_until_ms != 0);
    uint8_t letter = flow.section;
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 250 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(letter, flow.section);
    volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 300 + LIST_SECTION_JUMP_AFTER_MS);
    CHECK_EQUAL(0u, flow.section_shown_until_ms);
}

static const uint8_t RTL_FLOW_BITMAP[] = {0xFF, 0xFF, 0xFF, 0xFF};

static const Glyph RTL_FLOW_GLYPHS[] = {
    {' ', 0, 0, 0, 0, 0, 2},    {'/', 0, 2, 2, 0, 5, 4},    {'0', 0, 2, 2, 0, 5, 4},
    {'1', 0, 2, 2, 0, 5, 4},    {'2', 0, 2, 2, 0, 5, 4},    {'3', 0, 2, 2, 0, 5, 4},
    {'4', 0, 2, 2, 0, 5, 4},    {'5', 0, 2, 2, 0, 5, 4},    {'6', 0, 2, 2, 0, 5, 4},
    {'7', 0, 2, 2, 0, 5, 4},    {'8', 0, 2, 2, 0, 5, 4},    {'9', 0, 2, 2, 0, 5, 4},
    {'A', 0, 2, 2, 0, 5, 4},    {'C', 0, 2, 2, 0, 5, 4},    {'P', 0, 2, 2, 0, 5, 4},
    {'a', 0, 2, 2, 0, 5, 4},    {'e', 0, 2, 2, 0, 5, 4},    {'l', 0, 2, 2, 0, 5, 4},
    {'n', 0, 2, 2, 0, 5, 4},    {'r', 0, 2, 2, 0, 5, 4},    {'t', 0, 2, 2, 0, 5, 4},
    {'y', 0, 2, 2, 0, 5, 4},    {0x05D7, 0, 3, 2, 0, 5, 5}, {0x05E4, 0, 3, 2, 0, 5, 5},
    {0x05EA, 0, 3, 2, 0, 5, 5}, {0x2026, 0, 2, 1, 0, 1, 3},
};

static const Font RTL_FLOW_FONT = {
    .glyphs = RTL_FLOW_GLYPHS,
    .bitmap = RTL_FLOW_BITMAP,
    .glyph_count = sizeof RTL_FLOW_GLYPHS / sizeof RTL_FLOW_GLYPHS[0],
    .bitmap_size = sizeof RTL_FLOW_BITMAP,
    .ascent = 7,
    .descent = 3,
};

static void hebrew_open_text(const char *english, char *text, size_t capacity)
{
    if (strcmp(english, "Open") == 0) {
        snprintf(text, capacity, "\xD7\xA4\xD7\xAA\xD7\x97");
        return;
    }
    snprintf(text, capacity, "%s", english);
}

static void rtl_cover_flow_open_hint_draws_inside_the_screen_edge(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", hebrew_open_text});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));

    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    Theme theme = BOARD_THEME;
    theme.fonts.small = &RTL_FLOW_FONT;
    theme.colors.header_text = COLOR_RGB(255, 255, 255);
    flow.config.theme = &theme;

    int wide = theme.metrics.screen_width;
    int top = theme.metrics.screen_height - 22;
    int padding = theme.metrics.padding;
    const char *key = footer_hints_key_name(FOOTER_KEY_PLAY);
    const char *verb = i18n_text(STR_HINT_OPEN);
    int key_w = text_width(theme.fonts.small, key);
    int verb_w = text_width(theme.fonts.small, verb);
    int chip = key_w + 2 * FOOTER_CHIP_PADDING;
    int hint_x = wide - padding - (chip + FOOTER_CHIP_GAP + verb_w);
    int verb_x = hint_x + chip + FOOTER_CHIP_GAP;

    Canvas canvas = canvas_make(pixels, (Rect){0, 0, wide, theme.metrics.screen_height});
    screen->draw(screen->context, &canvas);
    int ink = 0;
    for (int y = top; y < top + 20; y++) {
        for (int x = verb_x; x < verb_x + verb_w; x++) {
            ink += canvas_pixel_at(&canvas, x, y) == theme.colors.header_text ? 1 : 0;
        }
    }
    CHECK(ink >= 6);

    i18n_detach();
}

static int chip_ink(const Canvas *canvas, const Theme *theme)
{
    int width = theme->metrics.screen_width;
    int left = width * 3 / 4;
    int top = theme->metrics.screen_height - 22;
    int ink = 0;
    for (int y = top; y < theme->metrics.screen_height; y++) {
        for (int x = left; x < width; x++) {
            ink += canvas_pixel_at(canvas, x, y) == theme->colors.header_text ? 1 : 0;
        }
    }
    return ink;
}

static void hiding_hints_omits_the_cover_flow_open_chip(void)
{
    start_flow(fixture_library_open(&fixture));
    settle_flow(0);
    Theme theme = BOARD_THEME;
    theme.colors.header_text = COLOR_RGB(255, 255, 255);
    flow.config.theme = &theme;
    Rect whole = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, whole);
    screen->draw(screen->context, &canvas);
    CHECK(chip_ink(&canvas, &theme) >= 6);
    theme.hide_hints = true;
    screen->draw(screen->context, &canvas);
    CHECK_EQUAL(0, chip_ink(&canvas, &theme));
}

static Theme room_theme;

static void start_sleeve_art(void)
{
    room_theme = BOARD_THEME;
    default_theme_set_appearance(&room_theme, APPEARANCE_SLEEVE);
    start_flow_on_art();
    flow.config.theme = &room_theme;
    flow.target = 1;
    screen->enter(screen->context, 1000);
}

static int color_gap(Color first, Color second)
{
    int red = abs((first >> 11) - (second >> 11));
    int green = abs((first >> 6 & 31) - (second >> 6 & 31));
    int blue = abs((first & 31) - (second & 31));
    return red > green ? (red > blue ? red : blue) : (green > blue ? green : blue);
}

static void step_once(Key key, uint32_t now_ms)
{
    volume(key, KEY_GESTURE_PRESS, now_ms);
    Color before = flow.backdrop;
    int center = flow.text_position;
    int shades = 0;
    for (uint32_t now = now_ms + 16; now < now_ms + 900; now += 16) {
        Color shown = flow.backdrop;
        screen->update(screen->context, now);
        CHECK(flow.text_position != center || flow.backdrop == before);
        CHECK(color_gap(shown, flow.backdrop) <= 3);
        CHECK(shown == flow.backdrop || flow.screen.redraw);
        shades += shown != flow.backdrop;
    }
    CHECK(flow.text_position != center);
    CHECK(shades >= 4);
    CHECK(flow.screen.rests);
}

static void turning_back_during_a_fade_starts_from_the_color_on_screen(void)
{
    start_sleeve_art();
    Color blue = flow.backdrop;
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 2000);
    bool turned = false;
    for (uint32_t now = 2016; now < 3600; now += 16) {
        Color shown = flow.backdrop;
        screen->update(screen->context, now);
        CHECK(color_gap(shown, flow.backdrop) <= 3);
        if (!turned && color_gap(blue, flow.backdrop) >= 4) {
            CHECK(!flow.screen.rests);
            volume(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, now);
            turned = true;
        }
    }
    CHECK(turned);
    CHECK_EQUAL(blue, flow.backdrop);
    CHECK(flow.screen.rests);
}

static void the_room_takes_each_albums_color_with_its_title(void)
{
    start_sleeve_art();
    Color blue = flow.backdrop;
    CHECK((blue & 31) > (blue >> 11));
    step_once(KEY_VOLUME_UP, 2000);
    Color red = flow.backdrop;
    CHECK((red >> 11) > (red & 31));
    CHECK_EQUAL(red, cover_tint.room.background);
    step_once(KEY_VOLUME_DOWN, 3000);
    CHECK_EQUAL(blue, flow.backdrop);
    step_once(KEY_VOLUME_DOWN, 4000);
    CHECK_EQUAL(0, flow.text_position);
    CHECK_EQUAL(room_theme.colors.background, flow.backdrop);
}

static void an_album_without_a_cover_keeps_the_night_ink(void)
{
    room_theme = BOARD_THEME;
    default_theme_set_appearance(&room_theme, APPEARANCE_SLEEVE);
    start_flow(fixture_library_open(&fixture));
    flow.config.theme = &room_theme;
    screen->enter(screen->context, 1000);
    CHECK_EQUAL(COVER_PLACEHOLDER, covers.halves[flow.target % COVER_CACHE_SLOTS].state);
    CHECK_EQUAL(room_theme.colors.background, flow.backdrop);
    CHECK(memcmp(&room_theme.colors, &cover_tint.room, sizeof cover_tint.room) == 0);
}

static void an_empty_library_opens_in_night_ink(void)
{
    room_theme = BOARD_THEME;
    default_theme_set_appearance(&room_theme, APPEARANCE_SLEEVE);
    start_flow(fixture_library_open(&fixture));
    flow.config.theme = &room_theme;
    flow.count = 0;
    flow.text_position = -1;
    screen->enter(screen->context, 1000);
    CHECK_EQUAL(room_theme.colors.background, flow.backdrop);
}

static void a_color_is_worked_out_once_and_leaves_the_playing_record_alone(void)
{
    cover_tint = (CoverTint){.record = 77, .tinted = true, .colors = {.background = 1234}};
    start_sleeve_art();
    cover_tint.room.accent = 4321;
    for (uint32_t now = 1016; now < 3000; now += 16) {
        screen->update(screen->context, now);
    }
    CHECK_EQUAL(4321, cover_tint.room.accent);
    step_once(KEY_VOLUME_UP, 4000);
    CHECK(cover_tint.room.accent != 4321);
    CHECK_EQUAL(77, cover_tint.record);
    CHECK(cover_tint.tinted);
    CHECK_EQUAL(1234, cover_tint.colors.background);
}

static int rooms_taken(uint32_t from_ms, uint32_t until_ms, KeyGesture gesture, uint32_t every_ms)
{
    int taken = 0;
    for (uint32_t now = from_ms; now < until_ms; now += 16) {
        if (every_ms > 0 && (now - from_ms) % every_ms < 16) {
            volume(KEY_VOLUME_UP, now == from_ms ? KEY_GESTURE_PRESS : gesture, now);
        }
        uint8_t waiting = flow.room;
        cover_tint.room_goal.accent = 4321;
        screen->update(screen->context, now);
        taken += cover_tint.room_goal.accent != 4321;
        CHECK(waiting != 0 || flow.room != 0 || cover_tint.room_goal.accent == 4321 ||
              now - flow.text_changed_ms < 16);
    }
    return taken;
}

static void rest_at(int target, uint32_t now_ms)
{
    flow.target = target;
    screen->enter(screen->context, now_ms);
}

static void a_fast_scroll_keeps_its_color_until_it_slows(void)
{
    room_theme = BOARD_THEME;
    default_theme_set_appearance(&room_theme, APPEARANCE_SLEEVE);
    start_flow(big_library_open(&big, BIG_ALBUMS * 2, 2));
    flow.config.theme = &room_theme;
    rest_at(1, 1000);
    CHECK_EQUAL(0, rooms_taken(2000, 2900, KEY_GESTURE_REPEAT, 80));
    CHECK_EQUAL(1, rooms_taken(2912, 5000, KEY_GESTURE_REPEAT, 0));
    CHECK(flow.screen.rests);
    rest_at(500, 5000);
    CHECK_EQUAL(0, rooms_taken(6000, 8000, KEY_GESTURE_PRESS, 80));
    CHECK_EQUAL(1, rooms_taken(8000, 9500, KEY_GESTURE_PRESS, 0));
    rest_at(500, 10000);
    CHECK_EQUAL(10, rooms_taken(11000, 15000, KEY_GESTURE_PRESS, 400));
    big_library_close(&big);
}

static void a_late_color_gets_its_own_frame_without_reading_the_library(void)
{
    start_sleeve_art();
    settle_flow(1016);
    CHECK(flow.screen.rests);
    flow.room = 1;
    flow.screen.redraw = false;
    int reads = fixture.memory.reads;
    screen->update(screen->context, 5000);
    CHECK(!flow.screen.rests);
    screen->update(screen->context, 5600);
    CHECK(flow.screen.redraw);
    CHECK(flow.screen.rests);
    CHECK_EQUAL(reads, fixture.memory.reads);
}

static bool strips_match(Canvas whole, int height)
{
    static Color copy[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    Rect all = whole.bounds;
    memcpy(copy, pixels, sizeof copy);
    for (int y = 0; y < all.height; y += height) {
        Rect strip = rect_intersection(all, (Rect){0, y, all.width, height});
        Canvas canvas = canvas_make(pixels + y * all.width, strip);
        screen->draw(screen->context, &canvas);
    }
    return memcmp(copy, pixels, sizeof copy) == 0;
}

static void every_strip_of_a_color_change_shows_the_same_room(void)
{
    start_sleeve_art();
    Rect all = {0, 0, room_theme.metrics.screen_width, room_theme.metrics.screen_height};
    volume(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 2000);
    for (uint32_t now = 2016; now < 2300; now += 16) {
        screen->update(screen->context, now);
        Canvas canvas = canvas_make(pixels, all);
        screen->draw(screen->context, &canvas);
        CHECK_EQUAL(flow.backdrop, canvas_pixel_at(&canvas, all.width - 1, 0));
        CHECK_EQUAL(flow.backdrop, canvas_pixel_at(&canvas, all.width - 1, all.height - 1));
        CHECK(strips_match(canvas, 23));
        CHECK(strips_match(canvas, 7));
    }
}

static bool kept_cover_matches(const Canvas *canvas, const Color *shown)
{
    Rect kept = cover_tint.kept;
    for (int y = kept.y; y < kept.y + kept.height; y++) {
        size_t row = (size_t)(y * canvas->bounds.width + kept.x);
        if (memcmp(shown + row, pixels + row, (size_t)kept.width * sizeof(Color)) != 0) {
            return false;
        }
    }
    return true;
}

static Canvas open_sleeve_room(uint32_t now, Orientation orientation, bool across)
{
    start_sleeve_art();
    default_theme_set_orientation(&room_theme, orientation);
    room_theme.covers_across = across;
    Rect all = {0, 0, room_theme.metrics.screen_width, room_theme.metrics.screen_height};
    screen->enter(screen->context, now);
    Canvas canvas = canvas_make(pixels, all);
    screen->draw(screen->context, &canvas);
    return canvas;
}

static int kept_frames(Canvas *canvas, Key key, uint32_t from_ms)
{
    static Color shown[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    volume(key, KEY_GESTURE_PRESS, from_ms);
    int kept = 0;
    for (uint32_t now = from_ms + 16; now < from_ms + 1200; now += 16) {
        memcpy(shown, pixels, sizeof shown);
        screen->update(screen->context, now);
        bool keeps = cover_tint.kept_screen == screen;
        CHECK(!keeps || flow.position == flow.target * COVER_FLOW_ONE);
        screen->draw(screen->context, canvas);
        CHECK(!keeps || kept_cover_matches(canvas, shown));
        kept += keeps && flow.fading;
    }
    CHECK(cover_tint.kept.width >= room_theme.metrics.screen_width / 4);
    CHECK(cover_tint.kept.height >= room_theme.metrics.screen_height / 3);
    return kept;
}

static int kept_without_art(Orientation orientation, bool across)
{
    Canvas canvas = open_sleeve_room(2000, orientation, across);
    int without_art = 0;
    uint32_t now = 3000;
    for (int step = 0; step < 2 * flow.count; step++) {
        Key key = step < flow.count ? KEY_VOLUME_UP : KEY_VOLUME_DOWN;
        int kept = kept_frames(&canvas, key, now);
        const CoverSlot *slot = cover_cache_any(&covers, flow.target);
        without_art += slot != NULL && slot->state != COVER_LOADED ? kept : 0;
        CHECK(step > 0 || kept >= 12);
        now += 1200;
    }
    return without_art;
}

static void a_settled_cover_keeps_its_pixels_while_the_room_changes_color(void)
{
    CHECK(kept_without_art(ORIENTATION_PORTRAIT, false) > 0);
    CHECK(kept_without_art(ORIENTATION_PORTRAIT, true) > 0);
    CHECK(kept_without_art(ORIENTATION_LANDSCAPE, false) > 0);
}

static void other_themes_keep_the_black_room(void)
{
    start_flow_on_art();
    for (int appearance = 0; appearance < APPEARANCE_SLEEVE; appearance++) {
        room_theme = BOARD_THEME;
        default_theme_set_appearance(&room_theme, (AppearanceTheme)appearance);
        flow.config.theme = &room_theme;
        cover_tint.room.background = 4321;
        screen->enter(screen->context, 1000);
        settle_flow(1016);
        CHECK_EQUAL(0, flow.backdrop);
        CHECK_EQUAL(4321, cover_tint.room.background);
        Canvas canvas = canvas_make(pixels, (Rect){0, 0, room_theme.metrics.screen_width, 23});
        screen->draw(screen->context, &canvas);
        CHECK(cover_tint.header_screen == NULL);
    }
}

static void check_random_line(int size)
{
    Theme theme;
    Canvas canvas = landscape_canvas(&theme, size);
    flow.position = 0;
    flow.target = 0;
    screen->update(screen->context, flow.now_ms);
    text_spy_reset();
    screen->draw(screen->context, &canvas);
    for (int index = 0; index < text_spy_cut_count(); index++) {
        CHECK_EQUAL(0, flow.title_cut);
        CHECK(strncmp(text_spy_cut(index)->text, flow.title, 4) == 0);
    }
}

static void the_random_hint_is_whole_or_left_out_in_any_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    start_flow(fixture_library_open(&fixture));
    int languages = 0;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t bytes = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        i18n_detach();
        CHECK(i18n_attach(pack, bytes));
        uint32_t segment = test_pack_segment_of(STR_RANDOM_ALBUM_HINT);
        CHECK(segment == 0 || test_pack_attach_segment(pack, segment));
        flow.text_position = -1;
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            check_random_line(size);
        }
        languages++;
    }
    i18n_detach();
    CHECK(languages >= 7);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(rtl_cover_flow_open_hint_draws_inside_the_screen_edge),
        TEST_CASE(hiding_hints_omits_the_cover_flow_open_chip),
        TEST_CASE(single_stepping_after_fast_scroll_never_clobbers_the_section_letter),
        TEST_CASE(settled_and_dark_cover_flow_updates_do_not_read_the_library),
        TEST_CASE(reopening_the_cache_refreshes_the_settled_cover_after_wake),
        TEST_CASE(preparing_cover_flow_does_not_walk_the_library_before_it_opens),
        TEST_CASE(albums_follow_their_album_artists),
        TEST_CASE(each_album_is_found_where_it_is_shown),
        TEST_CASE(every_album_of_a_big_library_is_shown_once),
        TEST_CASE(out_of_order_links_fall_back_to_album_order),
        TEST_CASE(holding_volume_accelerates_across_albums),
        TEST_CASE(a_long_hold_jumps_to_the_next_artist_letter),
        TEST_CASE(backward_holds_return_to_the_start_of_the_previous_artist_letter),
        TEST_CASE(taps_and_holds_keep_the_existing_clamped_endpoints),
        TEST_CASE(fallback_order_jumps_by_album_title_instead_of_unsorted_artists),
        TEST_CASE(a_new_cover_flow_explains_holding_volume_once),
        TEST_CASE(every_cover_is_ready_when_the_flow_opens),
        TEST_CASE(entering_loads_only_visible_covers_and_fills_outer_slots_on_updates),
        TEST_CASE(steady_scrolling_shows_every_cover_as_itself),
        TEST_CASE(a_long_hold_never_shows_an_empty_cover),
        TEST_CASE(the_chosen_cover_is_sharp_on_the_frame_the_flow_stops),
        TEST_CASE(a_slow_card_spreads_the_large_cover_over_updates),
        TEST_CASE(covers_beside_the_chosen_one_are_sharp_before_they_are_asked_for),
        TEST_CASE(the_first_frame_at_rest_already_shows_the_whole_cover),
        TEST_CASE(fast_scrolling_leaves_sharpening_for_later),
        TEST_CASE(a_card_that_fails_at_rest_leaves_the_smaller_cover),
        TEST_CASE(a_settled_flow_asks_for_one_last_frame_and_rests),
        TEST_CASE(hold_timing_survives_the_millisecond_clock_wrapping),
        TEST_CASE(the_letter_badge_is_visible_then_expires_in_every_screen_layout),
        TEST_CASE(an_artist_strip_shows_their_albums_by_year_with_title_and_year),
        TEST_CASE(an_artist_strip_has_no_random_album_or_letter_badge),
        TEST_CASE(an_artist_strip_explains_holding_play_once),
        TEST_CASE(each_strip_frame_reads_at_most_one_new_cover),
        TEST_CASE(the_strip_draws_its_covers_and_text_in_every_screen_layout),
        TEST_CASE(cover_flow_draws_readable_ink_on_its_dark_backdrop),
        TEST_CASE(white_covers_stay_dim_behind_the_title_as_they_pass),
        TEST_CASE(white_covers_never_reach_the_landscape_text),
        TEST_CASE(a_long_landscape_title_takes_a_second_line),
        TEST_CASE(the_room_takes_each_albums_color_with_its_title),
        TEST_CASE(turning_back_during_a_fade_starts_from_the_color_on_screen),
        TEST_CASE(an_album_without_a_cover_keeps_the_night_ink),
        TEST_CASE(an_empty_library_opens_in_night_ink),
        TEST_CASE(a_color_is_worked_out_once_and_leaves_the_playing_record_alone),
        TEST_CASE(a_fast_scroll_keeps_its_color_until_it_slows),
        TEST_CASE(a_late_color_gets_its_own_frame_without_reading_the_library),
        TEST_CASE(a_settled_cover_keeps_its_pixels_while_the_room_changes_color),
        TEST_CASE(every_strip_of_a_color_change_shows_the_same_room),
        TEST_CASE(other_themes_keep_the_black_room),
        TEST_CASE(the_random_hint_is_whole_or_left_out_in_any_language),
        TEST_CASE(landscape_text_is_whole_in_strips_of_any_height),
        TEST_CASE(covers_fade_into_the_background_the_screen_was_given),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
