#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "library/lyrics.h"
#include "screen_snapshot.h"
#include "screens/format_work.h"
#include "screens/lyrics_screen.h"
#include "text_spy.h"
#include "ui/marquee.h"

static const char TEXT[] =
    "[00:00]Before\n[00:00.100]Intro\n[00:01]Middle\n[00:01.500]After\n[00:02.493]Closing\n";

enum {
    FOOTER_BAND_HEIGHT = 24
};

static FixtureLibrary fixture;
static Player player;
static LyricsScreen screen;
static Theme theme;
static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];

static void start(bool cue)
{
    fake_hal_reset();
    Library *library = cue ? fixture_cue_library_open(&fixture) : fixture_library_open(&fixture);
    player_init(&player, library);
    BrowseQuery query = cue ? (BrowseQuery){.kind = BROWSE_ALBUM_TRACKS,
                                            .group = LIBRARY_ARTISTS,
                                            .subject = 1,
                                            .artist = LIBRARY_NONE}
                            : browse_root_query(BROWSE_ALL_SONGS);
    CHECK(player_play_list(&player, query, cue ? 1 : 0, 7));
    theme = BOARD_THEME;
    lyrics_screen_init(&screen, (LyricsScreenConfig){&player, library, &theme, NULL});
}

static const char *sidecar_path(bool uppercase)
{
    static char path[PLAYER_PATH_CAPACITY];
    snprintf(path, sizeof path, "%s", fake_hal_audio_playing_path());
    char *extension = strrchr(path, '.');
    CHECK(extension != NULL);
    if (extension != NULL) {
        memcpy(extension, uppercase ? ".LRC" : ".lrc", 5);
    }
    return path;
}

static void add_sidecar_text(bool uppercase, const char *text)
{
    fake_hal_add_file(sidecar_path(uppercase), (const uint8_t *)text, (uint32_t)strlen(text));
}

static void add_sidecar(bool uppercase)
{
    add_sidecar_text(uppercase, TEXT);
}

static bool saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->shown, text) == 0 || strcmp(entry->rest, text) == 0) {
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
    return screen.screen.handle_key(&screen, (KeyEvent){.key = button, .gesture = gesture}, 100);
}

static void start_lyrics(void)
{
    start(false);
    add_sidecar(false);
    screen.screen.enter(&screen, 0);
}

static void playback_position_updates_the_visible_lyric_window(void)
{
    start_lyrics();
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    marquee_watch_start();
    draw();
    Rect time_band = marquee_watch_band(MARQUEE_BAND_TIME);
    Rect content = theme_content_area(&theme);
    CHECK_EQUAL(content.y + content.height - FOOTER_BAND_HEIGHT, time_band.y);
    CHECK_EQUAL(FOOTER_BAND_HEIGHT, time_band.height);
    CHECK_EQUAL(content.x + theme.metrics.padding, time_band.x);
    CHECK_EQUAL(content.width - 2 * theme.metrics.padding, time_band.width);
    CHECK(screen.screen.rests);
    CHECK(saw("Intro"));
    CHECK(saw("Middle"));
    CHECK(saw("After"));
    CHECK(!saw("Before"));
    CHECK(fake_hal_keep_alive_count() > 0);
    CHECK(fake_hal_audio_service_count() > 0);
}

static void a_timed_line_change_asks_for_a_redraw_at_once(void)
{
    start_lyrics();
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    screen.screen.redraw = false;
    fake_hal_audio_set_position(1400);
    screen.screen.update(&screen, 20);
    CHECK(!screen.screen.redraw);
    fake_hal_audio_set_position(1600);
    screen.screen.update(&screen, 30);
    CHECK(screen.screen.redraw);
    draw();
    CHECK(saw("After"));
}

static void a_track_without_lyrics_asks_for_a_redraw_when_it_loads(void)
{
    start_lyrics();
    screen.screen.redraw = false;
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 1, 7));
    screen.screen.update(&screen, 20);
    CHECK(screen.screen.redraw);
}

static void an_uppercase_sidecar_is_found_and_can_be_read_again(void)
{
    start(false);
    add_sidecar(true);
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(1600);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("After"));
    CHECK(!saw(i18n_text(STR_NO_LYRICS)));
}

static void a_dark_screen_reads_no_lyrics_until_the_display_comes_back(void)
{
    static bool dark;
    start(false);
    add_sidecar(false);
    dark = true;
    screen.config.dark = &dark;
    fake_hal_audio_set_position(1200);
    int services = fake_hal_audio_service_count();
    screen.screen.enter(&screen, 0);
    screen.screen.update(&screen, 10);
    CHECK_EQUAL(services, fake_hal_audio_service_count());
    dark = false;
    screen.screen.update(&screen, 20);
    CHECK(fake_hal_audio_service_count() > services);
    draw();
    CHECK(saw("Middle"));
}

static void cue_lyrics_follow_file_time_rather_than_chapter_time(void)
{
    start(true);
    add_sidecar(false);
    screen.screen.enter(&screen, 0);
    draw();
    CHECK_EQUAL(0, player_status(&player).position_ms);
    CHECK(saw("Middle"));
    CHECK(saw("After"));
    CHECK(!saw("Before"));
}

static void scrolling_is_bounded_and_long_play_restores_automatic_follow(void)
{
    start_lyrics();
    int plays = fake_hal_audio_play_count();
    for (int index = 0; index < 2 * LYRICS_LINE_CAPACITY; index++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    draw();
    CHECK(saw("Closing"));
    CHECK(screen.scroll < LYRICS_LINE_CAPACITY);
    for (int index = 0; index < 4 * LYRICS_LINE_CAPACITY; index++) {
        key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    }
    draw();
    CHECK(saw("Before"));
    CHECK(screen.scroll > -LYRICS_LINE_CAPACITY);
    key(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(0, screen.scroll);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
}

static void selection_pauses_and_back_or_home_do_not_restart_playback(void)
{
    start_lyrics();
    int plays = fake_hal_audio_play_count();
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(PLAYER_PAUSED, player_status(&player).state);
    key(KEY_PLAY, KEY_GESTURE_PRESS);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK_EQUAL(SCREEN_ACTION_POP, key(KEY_BACK, KEY_GESTURE_PRESS).type);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, key(KEY_BACK, KEY_GESTURE_LONG_PRESS).type);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void changing_tracks_clears_the_previous_tracks_lyrics_and_scroll(void)
{
    start_lyrics();
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 1, 7));
    screen.screen.update(&screen, 20);
    draw();
    CHECK_EQUAL(0, screen.scroll);
    CHECK(saw(i18n_text(STR_NO_LYRICS)));
    CHECK(!saw("Before"));
}

static void a_read_failure_after_indexing_does_not_show_blank_cached_lyrics(void)
{
    start_lyrics();
    fake_hal_fail_file_reads(sidecar_path(false));
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 20);
    draw();
    CHECK(saw(i18n_text(STR_NO_LYRICS)));
}

static void reentering_the_screen_recovers_from_a_temporary_read_failure(void)
{
    start_lyrics();
    fake_hal_fail_file_reads(sidecar_path(false));
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 20);
    fake_hal_fail_file_reads(NULL);
    screen.screen.enter(&screen, 30);
    draw();
    CHECK(saw("Middle"));
    CHECK(!saw(i18n_text(STR_NO_LYRICS)));
}

static void lyrics_are_found_again_after_another_screen_used_the_work_area(void)
{
    start_lyrics();
    memset(&format_work, 0xA5, sizeof format_work);
    format_work_owner = &theme;
    draw();
    CHECK(saw(i18n_text(STR_NO_LYRICS)));
    fake_hal_audio_set_position(1600);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("After"));
    CHECK(!saw(i18n_text(STR_NO_LYRICS)));
}

static void loaded_lyrics_and_read_errors_render_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_lyrics();
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            fake_hal_audio_set_position(1200);
            screen.screen.update(&screen, 10);
            Canvas canvas = draw();
            CHECK(saw("Middle"));
            screen_snapshot_write(&canvas, "lyrics", orientation * TEXT_SIZE_COUNT + size);
            fake_hal_fail_file_reads(sidecar_path(false));
            fake_hal_audio_set_position(1600);
            screen.screen.update(&screen, 20);
            canvas = draw();
            CHECK(saw(i18n_text(STR_NO_LYRICS)));
            screen_snapshot_write(&canvas, "lyrics-error", orientation * TEXT_SIZE_COUNT + size);
        }
    }
}

static void scrolling_past_either_end_clamps_immediately_without_accumulating(void)
{
    start_lyrics();
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    for (int index = 0; index < 20; index++) {
        key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    }
    CHECK_EQUAL(2, screen.scroll);
    draw();
    CHECK(saw("Closing"));
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    CHECK_EQUAL(1, screen.scroll);
    draw();
    CHECK(saw("After"));
    for (int index = 0; index < 20; index++) {
        key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    }
    CHECK_EQUAL(-2, screen.scroll);
    draw();
    CHECK(saw("Before"));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    CHECK_EQUAL(-1, screen.scroll);
    draw();
    CHECK(saw("Intro"));
}

static uint32_t build_id3_uslt(uint8_t *out, const char *lrc)
{
    uint32_t lrc_len = (uint32_t)strlen(lrc);
    uint32_t body_len = 5 + lrc_len;
    uint32_t tag_len = 10 + body_len;
    memcpy(out, "ID3\x03\x00\x00", 6);
    out[6] = (uint8_t)((tag_len >> 21) & 0x7F);
    out[7] = (uint8_t)((tag_len >> 14) & 0x7F);
    out[8] = (uint8_t)((tag_len >> 7) & 0x7F);
    out[9] = (uint8_t)(tag_len & 0x7F);
    memcpy(out + 10, "USLT", 4);
    bytes_put_be32(out + 14, body_len);
    out[18] = 0;
    out[19] = 0;
    out[20] = 3;
    memcpy(out + 21, "eng", 3);
    out[24] = 0;
    memcpy(out + 25, lrc, lrc_len);
    return 10 + tag_len;
}

static uint32_t build_mp4_lyr(uint8_t *out, const char *lrc)
{
    uint32_t lrc_len = (uint32_t)strlen(lrc);
    uint32_t data_size = 16 + lrc_len;
    uint32_t lyr_size = 8 + data_size;
    uint32_t ilst_size = 8 + lyr_size;
    uint32_t meta_size = 12 + ilst_size;
    uint32_t udta_size = 8 + meta_size;
    uint32_t moov_size = 8 + udta_size;
    uint32_t at = 0;
    bytes_put_be32(out + at, 16);
    memcpy(out + at + 4, "ftypM4B \x00\x00\x00\x00", 12);
    at += 16;
    bytes_put_be32(out + at, moov_size);
    memcpy(out + at + 4, "moov", 4);
    at += 8;
    bytes_put_be32(out + at, udta_size);
    memcpy(out + at + 4, "udta", 4);
    at += 8;
    bytes_put_be32(out + at, meta_size);
    memcpy(out + at + 4, "meta", 4);
    bytes_put_be32(out + at + 8, 0);
    at += 12;
    bytes_put_be32(out + at, ilst_size);
    memcpy(out + at + 4, "ilst", 4);
    at += 8;
    bytes_put_be32(out + at, lyr_size);
    memcpy(out + at + 4, "\xa9lyr", 4);
    at += 8;
    bytes_put_be32(out + at, data_size);
    memcpy(out + at + 4, "data", 4);
    bytes_put_be32(out + at + 8, 1);
    bytes_put_be32(out + at + 12, 0);
    at += 16;
    memcpy(out + at, lrc, lrc_len);
    return at + lrc_len;
}

static uint32_t put_screen_ogg_page(uint8_t *out, uint8_t flags, uint32_t seq, const uint8_t *body,
                                    uint32_t len, bool finish)
{
    uint8_t segs[255];
    uint32_t count = 0;
    uint32_t left = len;
    while (left >= 255) {
        segs[count++] = 255;
        left -= 255;
    }
    if (left > 0 || finish) {
        segs[count++] = (uint8_t)left;
    }
    memcpy(out, "OggS", 4);
    out[4] = 0;
    out[5] = flags;
    memset(out + 6, 0, 8);
    bytes_put_le32(out + 14, 0x22334455u);
    bytes_put_le32(out + 18, seq);
    bytes_put_le32(out + 22, 0);
    out[26] = (uint8_t)count;
    memcpy(out + 27, segs, count);
    memcpy(out + 27 + count, body, len);
    return 27 + count + len;
}

static void sidecar_lrc_takes_precedence_over_embedded_lyrics(void)
{
    uint8_t mp3[256];
    uint32_t size = build_id3_uslt(mp3, "[00:01]Embedded Line\n");
    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, size);
    add_sidecar(false);
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("Middle"));
    CHECK(!saw("Embedded Line"));
}

static void embedded_lyrics_load_when_sidecar_is_missing_or_untimed(void)
{
    uint8_t mp3[256];
    uint32_t size = build_id3_uslt(mp3, "[00:00]First\n[00:01]Embedded Winner\n[00:02]Last\n");
    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, size);
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("Embedded Winner"));

    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, size);
    add_sidecar_text(false, "Just untimed text in lrc\n");
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("Embedded Winner"));
}

static void embedded_sylt_scrolls_forward_and_backward_across_reopens(void)
{
    static const uint8_t SYLT_BODY[] = "\x03"
                                       "eng"
                                       "\x02\x01"
                                       "\x00"
                                       "Sylt Three\x00\x00\x00\x0b\xb8"
                                       "\nSylt One\x00\x00\x00\x03\xe8"
                                       "\r\nSylt Two\n\x00\x00\x00\x07\xd0"
                                       "Sylt Four\x00\x00\x00\x0f\xa0";
    uint8_t mp3[256];
    uint32_t body_len = sizeof SYLT_BODY - 1;
    uint32_t tag_len = 10 + body_len;
    memcpy(mp3, "ID3\x03\x00\x00", 6);
    mp3[6] = 0;
    mp3[7] = 0;
    mp3[8] = (uint8_t)((tag_len >> 7) & 0x7F);
    mp3[9] = (uint8_t)(tag_len & 0x7F);
    memcpy(mp3 + 10, "SYLT", 4);
    bytes_put_be32(mp3 + 14, body_len);
    mp3[18] = 0;
    mp3[19] = 0;
    memcpy(mp3 + 20, SYLT_BODY, body_len);

    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, 10 + tag_len);
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(1000);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("Sylt One"));
    CHECK(saw("Sylt Two"));
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_UP, KEY_GESTURE_PRESS);
    draw();
    CHECK(saw("Sylt Four"));
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    key(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS);
    draw();
    CHECK(saw("Sylt One"));
}

static void embedded_multipage_ogg_lyrics_scroll_and_reopen_cleanly(void)
{
    static uint8_t pkt[4096];
    static uint8_t ogg[8192];
    uint32_t used = 8;
    memcpy(pkt, "OpusTags", 8);
    bytes_put_le32(pkt + used, 4);
    memcpy(pkt + used + 4, "test", 4);
    used += 8;
    bytes_put_le32(pkt + used, 1);
    used += 4;
    char lrc[2048];
    uint32_t lrc_len = 0;
    for (uint32_t at = 0; at < 30; at++) {
        lrc_len += (uint32_t)snprintf(lrc + lrc_len, sizeof lrc - lrc_len,
                                      "[00:%02u.00]Page Line %02u\n", at, at);
    }
    bytes_put_le32(pkt + used, 7 + lrc_len);
    memcpy(pkt + used + 4, "LYRICS=", 7);
    memcpy(pkt + used + 11, lrc, lrc_len);
    used += 11 + lrc_len;

    uint8_t head[19] = {0};
    memcpy(head, "OpusHead", 8);
    uint32_t ogg_len = put_screen_ogg_page(ogg, 2, 0, head, sizeof head, true);
    uint32_t pos = 0;
    uint32_t seq = 1;
    while (pos < used) {
        uint32_t chunk = used - pos > 255 ? 255 : used - pos;
        ogg_len += put_screen_ogg_page(ogg + ogg_len, pos == 0 ? 0 : 1, seq++, pkt + pos, chunk,
                                       pos + chunk == used);
        pos += chunk;
    }
    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), ogg, ogg_len);
    screen.screen.enter(&screen, 0);
    fake_hal_audio_set_position(25000);
    screen.screen.update(&screen, 10);
    draw();
    CHECK(saw("Page Line 25"));
    fake_hal_audio_set_position(1000);
    screen.screen.update(&screen, 20);
    draw();
    CHECK(saw("Page Line 01"));
}

static void embedded_mp4_lyrics_apply_cue_start_offset_once(void)
{
    uint8_t mp4[512];
    uint32_t size = build_mp4_lyr(mp4, TEXT);
    start(true);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp4, size);
    screen.screen.enter(&screen, 0);
    draw();
    CHECK_EQUAL(0, player_status(&player).position_ms);
    CHECK(saw("Middle"));
    CHECK(saw("After"));
    CHECK(!saw("Before"));
}

static void untimed_embedded_lyrics_show_no_lyrics_message(void)
{
    uint8_t mp3[256];
    uint32_t size = build_id3_uslt(mp3, "Plain lyrics only\nNo timestamps here");
    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, size);
    screen.screen.enter(&screen, 0);
    draw();
    CHECK(saw(i18n_text(STR_NO_LYRICS)));
}

static void embedded_read_failure_after_indexing_recovers_on_reenter(void)
{
    uint8_t mp3[256];
    uint32_t size = build_id3_uslt(mp3, "[00:00]Intro\n[00:01]Verse\n");
    start(false);
    fake_hal_add_file(fake_hal_audio_playing_path(), mp3, size);
    screen.screen.enter(&screen, 0);
    fake_hal_fail_file_reads(fake_hal_audio_playing_path());
    fake_hal_audio_set_position(1200);
    screen.screen.update(&screen, 20);
    draw();
    CHECK(saw(i18n_text(STR_NO_LYRICS)));
    fake_hal_fail_file_reads(NULL);
    screen.screen.enter(&screen, 30);
    draw();
    CHECK(saw("Verse"));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(scrolling_past_either_end_clamps_immediately_without_accumulating),
        TEST_CASE(playback_position_updates_the_visible_lyric_window),
        TEST_CASE(a_timed_line_change_asks_for_a_redraw_at_once),
        TEST_CASE(a_track_without_lyrics_asks_for_a_redraw_when_it_loads),
        TEST_CASE(an_uppercase_sidecar_is_found_and_can_be_read_again),
        TEST_CASE(a_dark_screen_reads_no_lyrics_until_the_display_comes_back),
        TEST_CASE(cue_lyrics_follow_file_time_rather_than_chapter_time),
        TEST_CASE(scrolling_is_bounded_and_long_play_restores_automatic_follow),
        TEST_CASE(selection_pauses_and_back_or_home_do_not_restart_playback),
        TEST_CASE(changing_tracks_clears_the_previous_tracks_lyrics_and_scroll),
        TEST_CASE(a_read_failure_after_indexing_does_not_show_blank_cached_lyrics),
        TEST_CASE(reentering_the_screen_recovers_from_a_temporary_read_failure),
        TEST_CASE(lyrics_are_found_again_after_another_screen_used_the_work_area),
        TEST_CASE(loaded_lyrics_and_read_errors_render_at_every_size_and_orientation),
        TEST_CASE(sidecar_lrc_takes_precedence_over_embedded_lyrics),
        TEST_CASE(embedded_lyrics_load_when_sidecar_is_missing_or_untimed),
        TEST_CASE(embedded_sylt_scrolls_forward_and_backward_across_reopens),
        TEST_CASE(embedded_multipage_ogg_lyrics_scroll_and_reopen_cleanly),
        TEST_CASE(embedded_mp4_lyrics_apply_cue_start_offset_once),
        TEST_CASE(untimed_embedded_lyrics_show_no_lyrics_message),
        TEST_CASE(embedded_read_failure_after_indexing_recovers_on_reenter),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
