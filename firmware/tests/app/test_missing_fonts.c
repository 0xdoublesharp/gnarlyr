#include <string.h>

#include "about_layout.h"
#include "check.h"
#include "core/bytes.h"
#include "core/drive_path.h"
#include "default_theme.h"
#include "extra_font.h"
#include "fake_hal.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "library_store.h"
#include "missing_fonts.h"
#include "screen_snapshot.h"
#include "settings_screens.h"
#include "test_glyph_face.h"
#include "text_spy.h"
#include "ui/brand_mark.h"
#include "ui/header.h"
#include "ui/status_bar.h"

enum {
    LIBRARY_BYTES = 1024,
    TRACKS_AT = 128,
    FOLDERS_AT = 512,
    STRINGS_AT = 640,
    TRACK_BYTES = 32,
    WORK_BYTES = 81920,
    LYRIC_FILE_BYTES = 52000,
    FONT_FILE_BYTES = 64 * 1024,
    MEMORY_BYTES = 0x6800 - 1024
};

static const char EXTRA_PATH[] =
    DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_DATA_DIRECTORY "/fonts/extra.font";
static const char *const COVERED[] = {"ko"};
static uint8_t library[LIBRARY_BYTES];
static uint8_t work[WORK_BYTES];
static uint8_t extra[FONT_FILE_BYTES];
static uint8_t lyric[LYRIC_FILE_BYTES];
static const char LYRIC_PATH[] = "/Music/Abba/01.lrc";
static uint32_t memory[MEMORY_BYTES / 4];
static Theme theme;
static HalFile handle;

static bool read_nothing(void *context, uint32_t face, uint32_t offset, void *buffer,
                         uint32_t length)
{
    (void)context;
    (void)face;
    (void)offset;
    (void)buffer;
    (void)length;
    return false;
}

static void section(LibrarySection section, uint32_t offset, uint32_t count, uint16_t stride)
{
    uint8_t *row = library + 8 + 12 * section;
    bytes_put_le32(row, offset);
    bytes_put_le32(row + 4, count);
    bytes_put_le16(row + 8, stride);
}

static uint32_t add_text(uint32_t *at, const char *text)
{
    uint32_t offset = *at - STRINGS_AT;
    size_t length = strlen(text) + 1;
    memcpy(library + *at, text, length);
    *at += (uint32_t)length;
    return offset;
}

static void add_track(uint32_t *at, uint32_t index, const char *title, const char *path)
{
    uint8_t *row = library + TRACKS_AT + index * TRACK_BYTES;
    bytes_put_le32(row, add_text(at, title));
    bytes_put_le32(row + 4, add_text(at, path));
}

static void add_library_with_path(const char *const *titles, uint32_t count, const char *path,
                                  const char *folder)
{
    memset(library, 0, sizeof library);
    memcpy(library, "DSDB", 4);
    bytes_put_le16(library + 4, LIBRARY_VERSION);
    bytes_put_le16(library + 6, LIBRARY_SECTION_COUNT);
    section(LIBRARY_TRACKS, TRACKS_AT, count, TRACK_BYTES);
    section(LIBRARY_ALBUMS, FOLDERS_AT, 0, 16);
    for (LibrarySection group = LIBRARY_ARTISTS; group <= LIBRARY_GENRES; group++) {
        section(group, FOLDERS_AT, 0, 12);
    }
    uint32_t at = STRINGS_AT + 1;
    for (uint32_t index = 0; index < count; index++) {
        add_track(&at, index, titles[index], path);
    }
    bytes_put_le32(library + FOLDERS_AT, add_text(&at, folder));
    section(LIBRARY_FOLDERS, FOLDERS_AT, 1, 16);
    section(LIBRARY_TITLE_ORDER, STRINGS_AT, 0, 2);
    section(LIBRARY_PLAYLISTS, STRINGS_AT, 0, 12);
    section(LIBRARY_LINKS, STRINGS_AT, 0, 2);
    section(LIBRARY_STRINGS, STRINGS_AT, at - STRINGS_AT, 1);
    fake_hal_add_file(LIBRARY_STORE_PATH, library, at);
}

static void add_library(const char *const *titles, uint32_t count)
{
    add_library_with_path(titles, count, "Music/Abba/01.flac", "Abba");
}

static void start(void)
{
    fake_hal_reset();
    font_pack_detach_extra();
    font_pack_attach((FontPackReader){read_nothing, NULL}, memory, sizeof memory);
    handle = (HalFile){.handle = -1};
    theme = BOARD_THEME;
}

static void attach_hangul(void)
{
    TestExtraFont font = {.languages = COVERED, .language_count = 1};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){200, 0xAC00, 1, 0, 0};
    }
    fake_hal_add_file(EXTRA_PATH, extra, test_extra_font_build(extra, FONT_FILE_BYTES, &font));
    extra_font_open(&handle);
}

static void a_scan_records_each_undrawable_character_once_in_code_point_order(void)
{
    static const char *const names[] = {"Busker / \xEB\xB2\x84\xEC\x8A\xA4\xEC\xBB\xA4",
                                        "\xED\x95\x9C\xEA\xB5\xAD", "Abba"};
    start();
    add_library_with_path(names, 3, "Music/\xEA\xB0\x80/\xEA\xB0\x81.flac", "\xEA\xB0\x80");
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    uint32_t size = 0;
    const uint8_t *text = fake_hal_file_bytes(MISSING_FONTS_PATH, &size);
    CHECK(text != NULL);
    CHECK_EQUAL(MISSING_FONTS_FILE_BYTES, size);
    static const char expected[] =
        "\xEA\xB0\x80\xEA\xB5\xAD\xEB\xB2\x84\xEC\x8A\xA4\xEC\xBB\xA4\xED\x95\x9C";
    CHECK(text != NULL && memcmp(expected, text, sizeof expected - 1) == 0);
    for (uint32_t index = sizeof expected - 1; text != NULL && index < size; index++) {
        CHECK_EQUAL(0, text[index]);
    }
    const uint8_t *count = fake_hal_file_bytes(MISSING_FONTS_COUNT_PATH, &size);
    CHECK(count != NULL && bytes_le32(count) == 3);
    CHECK_EQUAL(3, missing_fonts_names(theme.fonts.body));
}

static uint32_t encode_three(uint8_t *out, uint32_t codepoint)
{
    out[0] = (uint8_t)(0xE0 | (codepoint >> 12));
    out[1] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
    out[2] = (uint8_t)(0x80 | (codepoint & 0x3F));
    return 3;
}

static uint32_t fill_hanzi_lyrics(uint32_t prefix, uint32_t count)
{
    uint32_t size = 0;
    for (uint32_t index = 0; index < prefix; index++) {
        lyric[size++] = 'x';
    }
    for (uint32_t index = 0; index < count; index++) {
        size += encode_three(lyric + size, 0x4E00 + index);
    }
    return size;
}

static void add_hanzi_lyrics(uint32_t count)
{
    fake_hal_add_file(LYRIC_PATH, lyric, fill_hanzi_lyrics(0, count));
}

static const uint8_t *recorded_text(void)
{
    uint32_t size = 0;
    const uint8_t *text = fake_hal_file_bytes(MISSING_FONTS_PATH, &size);
    CHECK(text != NULL);
    CHECK_EQUAL(MISSING_FONTS_FILE_BYTES, size);
    return text;
}

static uint32_t recorded_names(void)
{
    uint32_t size = 0;
    const uint8_t *count = fake_hal_file_bytes(MISSING_FONTS_COUNT_PATH, &size);
    CHECK(count != NULL);
    return count != NULL ? bytes_le32(count) : UINT32_MAX;
}

static void lyric_characters_follow_name_characters_without_counting_as_names(void)
{
    static const char *const names[] = {"\xED\x95\x9C", "Abba"};
    static const char text[] = "\xEF\xBB\xBF[00:01.00]\xEA\xB0\x80\xED\x95\x9C\n";
    start();
    add_library(names, 2);
    fake_hal_add_file(LYRIC_PATH, (const uint8_t *)text, sizeof text - 1);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    const uint8_t *recorded = recorded_text();
    static const char expected[] = "\xED\x95\x9C\0\xEA\xB0\x80";
    CHECK(recorded != NULL && memcmp(expected, recorded, sizeof expected) == 0);
    CHECK_EQUAL(1, recorded_names());
}

static void lyrics_are_read_to_the_end_across_reads_and_past_a_nul(void)
{
    static const char *const names[] = {"Abba"};
    static uint8_t expected[MISSING_FONTS_FILE_BYTES];
    start();
    add_library(names, 1);
    uint32_t size = fill_hanzi_lyrics(1, 1200);
    lyric[size++] = 0;
    size += encode_three(lyric + size, 0xAC00);
    fake_hal_add_file(LYRIC_PATH, lyric, size);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    uint32_t length = 1;
    for (uint32_t index = 0; index < 1200; index++) {
        length += encode_three(expected + length, 0x4E00 + index);
    }
    length += encode_three(expected + length, 0xAC00);
    const uint8_t *recorded = recorded_text();
    CHECK(recorded != NULL && memcmp(expected, recorded, MISSING_FONTS_FILE_BYTES) == 0);
    CHECK_EQUAL(1, recorded_names());
    CHECK_EQUAL(1, missing_fonts_names(theme.fonts.body));
}

static void truncated_leads_do_not_consume_stale_bytes_past_the_last_read(void)
{
    static const char *const names[] = {"Abba"};
    static const uint8_t leads[] = {0xC0, 0xDF, 0xE4, 0xF0, 0xF7};
    for (size_t at = 0; at < sizeof leads; at++) {
        start();
        add_library(names, 1);
        memset(lyric, ' ', 513);
        memcpy(lyric + 1, "\xB8\x80\x84", 3);
        lyric[511] = leads[at];
        lyric[512] = leads[at];
        fake_hal_add_file(LYRIC_PATH, lyric, 513);
        CHECK_EQUAL(0, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    }
}

static void wide_lyrics_decode_both_orders_and_pairs_across_reads(void)
{
    static const char *const names[] = {"Abba"};
    for (int big = 0; big < 2; big++) {
        start();
        add_library(names, 1);
        memset(lyric, 0, 517);
        bytes_put_le16(lyric, 0xFEFF);
        bytes_put_le16(lyric + 510, 0xD83C);
        bytes_put_le16(lyric + 512, 0xDF04);
        bytes_put_le16(lyric + 514, 0x4E00);
        for (int at = 0; big && at < 516; at += 2) {
            uint8_t first = lyric[at];
            lyric[at] = lyric[at + 1];
            lyric[at + 1] = first;
        }
        fake_hal_add_file(LYRIC_PATH, lyric, 517);
        CHECK_EQUAL(1, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
        const uint8_t *text = recorded_text();
        CHECK(text != NULL && memcmp(text, "\0一🌄\0", 9) == 0);
    }
}

static void embedded_lyrics_are_found_without_a_sidecar(void)
{
    static const char *const names[] = {"Abba"};
    static const uint8_t mp3[] = "ID3\3\0\0\0\0\0\31"
                                 "USLT\0\0\0\17\0\0\3eng\0[00:01]一";
    start();
    add_library_with_path(names, 1, "Music/Abba/01.mp3", "Abba");
    fake_hal_add_file("/Music/Abba/01.mp3", mp3, sizeof mp3 - 1);
    CHECK_EQUAL(1, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    const uint8_t *text = recorded_text();
    CHECK(text != NULL && memcmp(text, "\0一\0", 5) == 0);
    static const uint8_t sidecar[] = "[00:01]가";
    fake_hal_add_file(LYRIC_PATH, sidecar, sizeof sidecar - 1);
    CHECK_EQUAL(2, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    text = recorded_text();
    CHECK(text != NULL && memcmp(text, "\0一가\0", 8) == 0);
}

static void name_characters_keep_their_place_when_lyrics_fill_the_report(void)
{
    static const char *const names[] = {"\xED\x95\x9C"};
    start();
    add_library(names, 1);
    add_hanzi_lyrics(17000);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    const uint8_t *recorded = recorded_text();
    CHECK(recorded != NULL && memcmp("\xED\x95\x9C", recorded, 3) == 0);
    uint32_t room = (MISSING_FONTS_FILE_BYTES - 4) / 3;
    uint8_t last[3];
    encode_three(last, 0x4E00 + room - 1);
    CHECK(recorded != NULL && memcmp("\0\xE4\xB8\x80", recorded + 3, 4) == 0);
    CHECK(recorded != NULL && memcmp(last, recorded + 4 + (room - 1) * 3, 3) == 0);
}

static void the_notice_stays_while_lyric_characters_are_still_missing(void)
{
    static const char *const names[] = {"\xEA\xB0\x80"};
    start();
    add_library(names, 1);
    add_hanzi_lyrics(4);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    CHECK_EQUAL(1, missing_fonts_names(theme.fonts.body));
    attach_hangul();
    CHECK(font_pack_extra_attached());
    CHECK_EQUAL(1, missing_fonts_names(theme.fonts.body));
    extra_font_close(&handle);
}

static void lyrics_only_missing_characters_trigger_notice_and_clear_when_drawn(void)
{
    static const char *const names[] = {"Abba"};
    static const char text[] = "[00:01.00]\xEA\xB0\x80\n";
    start();
    add_library(names, 1);
    fake_hal_add_file(LYRIC_PATH, (const uint8_t *)text, sizeof text - 1);
    CHECK_EQUAL(1, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    CHECK_EQUAL(1, recorded_names());
    CHECK_EQUAL(1, missing_fonts_names(theme.fonts.body));
    attach_hangul();
    CHECK(font_pack_extra_attached());
    CHECK_EQUAL(0, missing_fonts_names(theme.fonts.body));
    extra_font_close(&handle);
}

static void multiple_lyric_files_with_missing_characters_each_count(void)
{
    static const char *const titles[] = {"Song 1", "Song 2"};
    static const char text[] = "[00:01.00]\xEA\xB0\x80\n";
    start();
    memset(library, 0, sizeof library);
    memcpy(library, "DSDB", 4);
    bytes_put_le16(library + 4, LIBRARY_VERSION);
    bytes_put_le16(library + 6, LIBRARY_SECTION_COUNT);
    section(LIBRARY_TRACKS, TRACKS_AT, 2, TRACK_BYTES);
    section(LIBRARY_ALBUMS, FOLDERS_AT, 0, 16);
    for (LibrarySection group = LIBRARY_ARTISTS; group <= LIBRARY_GENRES; group++) {
        section(group, FOLDERS_AT, 0, 12);
    }
    uint32_t at = STRINGS_AT + 1;
    add_track(&at, 0, titles[0], "Music/Abba/01.flac");
    add_track(&at, 1, titles[1], "Music/Abba/02.flac");
    bytes_put_le32(library + FOLDERS_AT, add_text(&at, "Abba"));
    section(LIBRARY_FOLDERS, FOLDERS_AT, 1, 16);
    section(LIBRARY_TITLE_ORDER, STRINGS_AT, 0, 2);
    section(LIBRARY_PLAYLISTS, STRINGS_AT, 0, 12);
    section(LIBRARY_LINKS, STRINGS_AT, 0, 2);
    section(LIBRARY_STRINGS, STRINGS_AT, at - STRINGS_AT, 1);
    fake_hal_add_file(LIBRARY_STORE_PATH, library, at);
    fake_hal_add_file("/Music/Abba/01.lrc", (const uint8_t *)text, sizeof text - 1);
    fake_hal_add_file("/Music/Abba/02.lrc", (const uint8_t *)text, sizeof text - 1);
    CHECK_EQUAL(2, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    CHECK_EQUAL(2, missing_fonts_names(theme.fonts.body));
}

static void an_unreadable_lyric_file_still_records_the_names(void)
{
    static const char *const names[] = {"\xED\x95\x9C"};
    start();
    add_library(names, 1);
    add_hanzi_lyrics(4);
    fake_hal_fail_file_reads(LYRIC_PATH);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    const uint8_t *recorded = recorded_text();
    CHECK(recorded != NULL && memcmp("\xED\x95\x9C\0", recorded, 4) == 0);
    CHECK_EQUAL(1, recorded_names());
}

static void tracks_sharing_one_file_read_its_lyrics_once(void)
{
    static const char *const one[] = {"Abba"};
    static const char *const three[] = {"Abba", "Abba", "Abba"};
    start();
    add_library(one, 1);
    add_hanzi_lyrics(4);
    int opens = fake_hal_file_open_count();
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    int single = fake_hal_file_open_count() - opens;
    start();
    add_library(three, 3);
    add_hanzi_lyrics(4);
    opens = fake_hal_file_open_count();
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    CHECK_EQUAL(single, fake_hal_file_open_count() - opens);
    CHECK(single >= 2);
}

typedef struct Listing {
    const char *const *names;
    int count;
    int next;
    int opened;
    bool fails;
} Listing;

static bool open_listing(void *context, const char *path, const ScanPlace *place)
{
    (void)place;
    Listing *listing = context;
    CHECK(strcmp("/Music/Abba", path) == 0);
    listing->next = 0;
    listing->opened++;
    return true;
}

static bool next_listed(void *context, ScanEntry *entry)
{
    Listing *listing = context;
    if (listing->next == listing->count) {
        return false;
    }
    *entry = (ScanEntry){.directory = false};
    strcpy(entry->name, listing->names[listing->next++]);
    return true;
}

static void close_listing(void *context)
{
    (void)context;
}

static bool listing_failed(void *context)
{
    const Listing *listing = context;
    return listing->fails;
}

static int lookups_for(Listing *listing)
{
    static const char *const titles[] = {"One", "Two", "Three", "Four", "Five", "Six"};
    static const char *const paths[] = {"Music/Abba/01.flac", "Music/Abba/02.flac",
                                        "Music/Abba/03.flac", "Music/Abba/04.flac",
                                        "Music/Abba/05.flac", "Music/Abba/06.flac"};
    uint32_t at = STRINGS_AT + 1;
    start();
    add_library(titles, 6);
    for (uint32_t index = 0; index < 6; index++) {
        add_track(&at, index, titles[index], paths[index]);
    }
    bytes_put_le32(library + FOLDERS_AT, add_text(&at, "Abba"));
    section(LIBRARY_STRINGS, STRINGS_AT, at - STRINGS_AT, 1);
    fake_hal_add_file(LIBRARY_STORE_PATH, library, at);
    const ScanFileSystem files = {.open_dir = open_listing,
                                  .next_entry = next_listed,
                                  .close_dir = close_listing,
                                  .context = listing,
                                  .dir_failed = listing_failed};
    int before = fake_hal_file_lookup_count();
    missing_fonts_record(work, sizeof work, theme.fonts.body, &files);
    return fake_hal_file_lookup_count() - before;
}

static void a_folder_without_lyrics_is_searched_once_for_all_its_songs(void)
{
    static const char *const without[] = {"01.flac", "02.flac", "cover.jpg"};
    static const char *const with[] = {"01.flac", "01.LRC", "02.flac"};
    Listing bare = {.names = without, .count = 3};
    Listing sung = {.names = with, .count = 3};
    Listing unreadable = {.names = without, .count = 3, .fails = true};
    int lookups = lookups_for(&bare);
    CHECK_EQUAL(1, bare.opened);
    CHECK_EQUAL(lookups + 6, lookups_for(&sung));
    CHECK_EQUAL(1, sung.opened);
    CHECK_EQUAL(lookups + 6, lookups_for(&unreadable));
}

static void folder_and_playlist_names_count_but_file_paths_do_not(void)
{
    static const char *const titles[] = {"Abba", "Song"};
    start();
    add_library_with_path(titles, 2, "Music/\xEA\xB0\x80/\xEA\xB0\x81.flac", "\xEA\xB0\x80");
    section(LIBRARY_PLAYLISTS, FOLDERS_AT + 16, 1, 12);
    bytes_put_le32(library + FOLDERS_AT + 16, bytes_le32(library + FOLDERS_AT));
    CHECK_EQUAL(2, missing_fonts_record(work, sizeof work, theme.fonts.body, NULL));
    uint32_t size = 0;
    const uint8_t *text = fake_hal_file_bytes(MISSING_FONTS_PATH, &size);
    CHECK(text != NULL && strcmp((const char *)text, "가") == 0);
    CHECK_EQUAL(2, missing_fonts_names(theme.fonts.body));
}

static void the_notice_goes_away_once_extra_fonts_draw_the_characters(void)
{
    static const char *const names[] = {"\xEA\xB0\x80\xEA\xB0\x81"};
    start();
    add_library(names, 1);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    CHECK_EQUAL(1, missing_fonts_names(theme.fonts.body));
    attach_hangul();
    CHECK(font_pack_extra_attached());
    CHECK_EQUAL(0, missing_fonts_names(theme.fonts.body));
    extra_font_close(&handle);
}

static void too_little_memory_or_a_damaged_library_records_nothing(void)
{
    static const char *const names[] = {"\xEA\xB0\x80"};
    start();
    add_library(names, 1);
    missing_fonts_record(work, 1024, theme.fonts.body, NULL);
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes(MISSING_FONTS_PATH, &size) == NULL);
    library[0] = 'X';
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    CHECK(fake_hal_file_bytes(MISSING_FONTS_PATH, &size) == NULL);
}

static void choosing_about_in_settings_counts_the_names_for_its_notice(void)
{
    static const char *const names[] = {"\xEA\xB0\x80", "\xEA\xB0\x81", "Abba"};
    static SettingsScreens screens;
    static SettingsStore store;
    static Player player;
    static Library songs;
    static PowerPolicy power;
    static Toast toast;
    static BluetoothLink link;
    static BluetoothScreen bluetooth;
    static Screen about;
    start();
    add_library(names, 3);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    store.settings = settings_defaults();
    player_init(&player, &songs);
    bluetooth_screen_init(&bluetooth, &link, &theme);
    SettingsContext context = {.store = &store,
                               .player = &player,
                               .power = &power,
                               .toast = &toast,
                               .bluetooth = &bluetooth,
                               .theme = &theme};
    settings_screens_init(&screens, context, &theme);
    screens.about = &about;
    const MenuItem *row = &screens.groups[SETTINGS_GROUP_ABOUT];
    CHECK(row->select(row->context).target == &about);
    CHECK_EQUAL(2, screens.missing_names);
}

static bool about_says(const char *words)
{
    char shown[TEXT_SPY_TEXT * 4] = "";
    size_t used = 0;
    for (int index = 0; index < text_spy_count() && used + TEXT_SPY_TEXT < sizeof shown; index++) {
        size_t length = strlen(text_spy_entry(index)->shown);
        memcpy(shown + used, text_spy_entry(index)->shown, length);
        used += length;
        shown[used++] = ' ';
    }
    shown[used] = 0;
    return strstr(shown, words) != NULL;
}

static void about_draws_the_count_as_its_notice(void)
{
    static Color pixels[480 * 480];
    static MenuScreen menu;
    static MenuItem items[] = {{.label = "Firmware"}};
    start();
    menu_screen_init(
        &menu, (MenuConfig){.title = "About", .items = items, .item_count = 1, .theme = &theme});
    about_layout_attach(&menu);
    uint32_t names = 2;
    about_layout_notice(&names);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    menu.screen.draw(&menu, &canvas);
    CHECK(about_says("2 names need fonts."));
    names = 0;
    text_spy_reset();
    menu.screen.draw(&menu, &canvas);
    CHECK(!about_says("need fonts"));
    about_layout_notice(NULL);
}

static const char *about_value(const void *context)
{
    return context;
}

static bool header_names_the_firmware(const Theme *shown)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (entry->font == shown->fonts.header && strcmp(entry->shown, FIRMWARE_NAME) == 0) {
            return true;
        }
    }
    return false;
}

static bool mark_drawn(const Canvas *canvas, const Theme *shown)
{
    Rect mark = brand_mark_lead_area(header_title_bounds(shown), shown->fonts.header);
    for (int y = mark.y; y < mark.y + mark.height; y++) {
        for (int x = mark.x; x < mark.x + mark.width; x++) {
            if (canvas_pixel_at(canvas, x, y) != shown->colors.header_background) {
                return true;
            }
        }
    }
    return false;
}

static bool volume_clears_the_name(const MenuScreen *menu, const Theme *shown)
{
    StatusBarState bar = {.playback = STATUS_PLAYBACK_NONE,
                          .volume = "60",
                          .title_width = menu->screen.header_title_width,
                          .logo = !menu->screen.brand_header};
    int name_end = shown->metrics.padding +
                   brand_mark_lead_step(
                       brand_mark_lead_area(header_title_bounds(shown), shown->fonts.header)) +
                   text_width(shown->fonts.header, FIRMWARE_NAME);
    Rect volume = status_bar_item_area(shown, &bar, STATUS_BAR_VOLUME);
    return volume.width == 0 || volume.x >= name_end + shown->metrics.padding;
}

static StatusBarState busy_bar(const MenuScreen *menu)
{
    return (StatusBarState){.playback = STATUS_PLAYBACK_PLAYING,
                            .bluetooth = STATUS_BLUETOOTH_CONNECTED,
                            .battery_known = true,
                            .battery_percent = 85,
                            .percent = "85%",
                            .clock = "12:34",
                            .volume = "60",
                            .title_width = menu->screen.header_title_width,
                            .logo = !menu->screen.brand_header};
}

static bool name_fits_beside_the_status_bar(MenuScreen *menu, Canvas *canvas, Theme *shown)
{
    StatusBarState bar = busy_bar(menu);
    Rect room = status_bar_title_area(shown, &bar);
    shown->header_room = (HeaderRoom){(int16_t)room.x, (int16_t)(room.x + room.width), 0};
    menu->screen.draw(menu, canvas);
    status_bar_draw(canvas, shown, bar);
    shown->header_room = (HeaderRoom){0};
    return menu->screen.header_title_width <= room.width;
}

static void about_draws_at_every_size_and_orientation(void)
{
    static Color pixels[480 * 480];
    static MenuScreen menu;
    static MenuItem items[] = {
        {.label = "Player", .value = about_value, .context = FIRMWARE_PLAYER_NAME},
        {.label = "Firmware", .value = about_value, .context = FIRMWARE_VERSION},
        {.label = "Battery", .value = about_value, .context = "4162 mV • Charging slowly"},
        {.label = "Storage", .value = about_value, .context = "Card + internal"},
        {.label = "Jack 3.5", .value = about_value, .context = "Empty"},
        {.label = "Jack 4.4", .value = about_value, .context = "Empty"},
        {.label = "Headset", .value = about_value, .context = "None"},
        {.label = "CPU clock", .value = about_value, .context = "200 MHz"},
        {.label = "Keys", .opens = true},
    };
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start();
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            menu_screen_init(&menu, (MenuConfig){.title = "About",
                                                 .items = items,
                                                 .item_count = sizeof items / sizeof items[0],
                                                 .theme = &theme});
            about_layout_attach(&menu);
            uint32_t names = 8;
            about_layout_notice(&names);
            Canvas canvas = canvas_make(
                pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
            text_spy_reset();
            menu.screen.draw(&menu, &canvas);
            CHECK(menu.screen.brand_header);
            CHECK(header_names_the_firmware(&theme));
            CHECK(mark_drawn(&canvas, &theme));
            CHECK(volume_clears_the_name(&menu, &theme));
            screen_snapshot_write(&canvas, "about-notice", orientation * 10 + size);
            about_layout_notice(NULL);
            text_spy_reset();
            CHECK(name_fits_beside_the_status_bar(&menu, &canvas, &theme));
            screen_snapshot_write(&canvas, "about-status", orientation * 10 + size);
        }
    }
}

static void invisible_joiners_and_variation_selectors_are_ignored(void)
{
    static const char *const names[] = {"Track \xE2\x80\x8D\xEF\xB8\x8F\xEF\xBB\xBF"};
    start();
    add_library(names, 1);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes(MISSING_FONTS_PATH, &size) == NULL);
    CHECK(fake_hal_file_bytes(MISSING_FONTS_COUNT_PATH, &size) == NULL);
    CHECK_EQUAL(0, missing_fonts_names(theme.fonts.body));
}

static bool stop_after_one_check(void *context)
{
    int *calls = context;
    return (*calls)++ > 0;
}

static void stopping_mid_pass_writes_no_report_and_reports_stopped(void)
{
    static const char *const names[] = {"Track \xE6\x9C\x88", "Second \xE9\xA2\xA8"};
    start();
    add_library(names, 2);
    int calls = 0;
    bool stopped = false;
    MissingFontsOptions options = {
        .stop = stop_after_one_check,
        .stop_context = &calls,
        .include_embedded = true,
    };
    uint32_t found =
        missing_fonts_record_with(work, sizeof work, theme.fonts.body, NULL, &options, &stopped);
    CHECK(stopped);
    CHECK_EQUAL(0u, found);
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes(MISSING_FONTS_PATH, &size) == NULL);
    CHECK(fake_hal_file_bytes(MISSING_FONTS_COUNT_PATH, &size) == NULL);
}

typedef struct ProgressLog {
    uint32_t calls;
    uint32_t first_done;
    uint32_t last_done;
    uint32_t total;
} ProgressLog;

static void record_progress(void *context, uint32_t done, uint32_t total)
{
    ProgressLog *log = context;
    if (log->calls == 0) {
        log->first_done = done;
    }
    log->calls++;
    log->last_done = done;
    log->total = total;
}

static void skipping_embedded_lyrics_avoids_audio_opens_and_reports_progress(void)
{
    static const char *const names[] = {"Abba"};
    static const uint8_t mp3[] = "ID3\3\0\0\0\0\0\31"
                                 "USLT\0\0\0\17\0\0\3eng\0[00:01]一";
    start();
    add_library_with_path(names, 1, "Music/Abba/01.mp3", "Abba");
    fake_hal_add_file("/Music/Abba/01.mp3", mp3, sizeof mp3 - 1);
    ProgressLog log = {0};
    MissingFontsOptions fast = {
        .progress = record_progress,
        .progress_context = &log,
        .include_embedded = false,
    };
    CHECK_EQUAL(0u,
                missing_fonts_record_with(work, sizeof work, theme.fonts.body, NULL, &fast, NULL));
    CHECK_EQUAL(2u, log.calls);
    CHECK_EQUAL(0u, log.first_done);
    CHECK_EQUAL(1u, log.last_done);
    CHECK_EQUAL(1u, log.total);
    static const uint8_t sidecar[] = "[00:01]가";
    fake_hal_add_file(LYRIC_PATH, sidecar, sizeof sidecar - 1);
    CHECK_EQUAL(1u,
                missing_fonts_record_with(work, sizeof work, theme.fonts.body, NULL, &fast, NULL));
    const uint8_t *text = recorded_text();
    CHECK(text != NULL && memcmp(text, "\0가\0", 5) == 0);
}

static void emoji_and_mathematical_letters_are_recorded_as_themselves(void)
{
    static const char *const names[] = {"Sunrise \xF0\x9F\x8C\x84\xF0\x9F\x8F\xBD",
                                        "\xF0\x9D\x93\x90 \xE1\x88\xB4 \xF0\xA0\x80\x80"};
    start();
    add_library(names, 2);
    missing_fonts_record(work, sizeof work, theme.fonts.body, NULL);
    uint32_t size = 0;
    const uint8_t *text = fake_hal_file_bytes(MISSING_FONTS_PATH, &size);
    static const char expected[] = "\xE1\x88\xB4\xF0\x9F\x8C\x84\xF0\x9D\x93\x90";
    CHECK(text != NULL && memcmp(expected, text, sizeof expected) == 0);
    CHECK_EQUAL(2, missing_fonts_names(theme.fonts.body));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_scan_records_each_undrawable_character_once_in_code_point_order),
        TEST_CASE(lyric_characters_follow_name_characters_without_counting_as_names),
        TEST_CASE(lyrics_are_read_to_the_end_across_reads_and_past_a_nul),
        TEST_CASE(truncated_leads_do_not_consume_stale_bytes_past_the_last_read),
        TEST_CASE(wide_lyrics_decode_both_orders_and_pairs_across_reads),
        TEST_CASE(embedded_lyrics_are_found_without_a_sidecar),
        TEST_CASE(name_characters_keep_their_place_when_lyrics_fill_the_report),
        TEST_CASE(an_unreadable_lyric_file_still_records_the_names),
        TEST_CASE(the_notice_stays_while_lyric_characters_are_still_missing),
        TEST_CASE(lyrics_only_missing_characters_trigger_notice_and_clear_when_drawn),
        TEST_CASE(multiple_lyric_files_with_missing_characters_each_count),
        TEST_CASE(tracks_sharing_one_file_read_its_lyrics_once),
        TEST_CASE(a_folder_without_lyrics_is_searched_once_for_all_its_songs),
        TEST_CASE(folder_and_playlist_names_count_but_file_paths_do_not),
        TEST_CASE(the_notice_goes_away_once_extra_fonts_draw_the_characters),
        TEST_CASE(too_little_memory_or_a_damaged_library_records_nothing),
        TEST_CASE(choosing_about_in_settings_counts_the_names_for_its_notice),
        TEST_CASE(about_draws_the_count_as_its_notice),
        TEST_CASE(about_draws_at_every_size_and_orientation),
        TEST_CASE(invisible_joiners_and_variation_selectors_are_ignored),
        TEST_CASE(stopping_mid_pass_writes_no_report_and_reports_stopped),
        TEST_CASE(skipping_embedded_lyrics_avoids_audio_opens_and_reports_progress),
        TEST_CASE(emoji_and_mathematical_letters_are_recorded_as_themselves),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
