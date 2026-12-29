#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "bluetooth_store.h"
#include "card_files.h"
#include "check.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "home_editor.h"
#include "music_menu.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "test_pack.h"
#include "text_spy.h"
#include "wheel_tap.h"

enum {
    START_MS = 1000,
    KEY_HOLD_MS = 50,
    FRAME_MS = 120,
    SETTLE_FRAMES = 4,
    HEADER_BAND = 30,
    SCROLL_START_MS = 1500,
    SHOWN_ANYWAY = 1000,
    LOCK_TOAST_MS = 3000,
    HOME_MIXTAPES_ROW = 1,
    HOME_LISTENING_ROW = 2,
    HOME_USB_ROW = 3,
    HOME_CLOCK_ROW = 4,
    HOME_SETTINGS_ROW = 6,
    HOME_UP_NEXT_WITH_TRACK_ROW = 3,

    BJORK_ROW = 3,
    GROUP_SOUND = 0,
    GROUP_PLAYBACK = 1,
    GROUP_DISPLAY = 2,
    GROUP_LANGUAGE = 3,
    GROUP_POWER = 4,
    GROUP_CONNECTIONS = 5,
    GROUP_BUTTONS = 6,
    GROUP_LIBRARY = 7,
    GROUP_ABOUT = 8,
    SETTINGS_GROUPS = 10,
    SOUND_EQUALIZER_ROW = 0,
    SOUND_HEADPHONES_ROW = 3,
    SOUND_OUTPUT_ROW = 5,
    SOUND_CUSTOM_EQ_ROW = 1,
    SOUND_PARAMETRIC_ROW = 2,
    SOUND_REPLAY_GAIN_ROW = 8,
    PLAYBACK_SLEEP_ROW = 2,
    PLAYBACK_TRANSITIONS_ROW = 3,
    DISPLAY_THEME_ROW = 2,
    DISPLAY_HOME_ROW = 9,
    POWER_STANDBY_ROW = 1,
    POWER_BATTERY_TIME_ROW = 4,
    CONNECTIONS_BLUETOOTH_ROW = 0,
    LIBRARY_RESCAN_ROW = 0,
    LIBRARY_AUTO_SCAN_ROW = 1,
    LIBRARY_CARD_ACTION_ROW = 6,
    LIBRARY_FORMAT_ROW = 7,
    DISPLAY_ORIENTATION_ROW = 4,
    LIBRARY_GENRE_VIEW_ROW = 3,
    QUICK_BRIGHTNESS_ROW = 5,
    ABOUT_ROWS = 15,
    HOME_EDITOR_PODCASTS_ROW = 7,
    EQUALIZER_SAVE_ROW = 10,
    EQUALIZER_SLOT_OPTION = 9,
    MINIMUM_PACK_TEXTS = 400,
    WORD_CAPACITY = 64
};

static const char *const KNOWN_WORDS[] = {
    "kHz", "kbps", "mV", "MHz", "dB", "Hz", "ms", "FLAC", "MP3", "WAV", "AAC", "ALAC", "WavPack",
};

static const char *const ABOUT_WORDS[] = {
    "high", "low", "boot", "fn",  "in",  "out",  "pull", "none", "play",
    "vol",  "no",  "mic",  "min", "dip", "dips", "Auto", "Kept", "off",
};

static const char *const KNOWN_TEXTS[] = {
    FIRMWARE_NAME,
    FIRMWARE_SHORT_NAME,
    FIRMWARE_PLAYER_NAME,
    FIRMWARE_USB_NAME,
    FIRMWARE_USB_DAC_NAME,
    FIRMWARE_WEBSITE,
    "English",
    "test",
    "OnePlus Buds 3",
    "Kitchen",
    "Björk · The Best of Something",
};

static const char STAR[] = "\xE2\x98\x85 ";

static uint8_t pseudo[TEST_PACK_CAPACITY];
static uint8_t english[TEST_PACK_CAPACITY];
static uint32_t pseudo_size;
static uint32_t english_size;
static uint32_t now_ms;
static const char *variant = "";
static int texts_from_the_pack;
static bool portrait;
static bool engineering_values;
static TextSize variant_size;
static Orientation variant_orientation;
static bool variant_clock_24h = true;
static bool headers_only;
static bool bluetooth_on;
static int scrolled_titles;
static const char *language = "qps";

static void add_player_files(bool with_library)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    if (with_library) {
        fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", bytes, size);
        fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/build.tmp", NULL, 16 * 1024 * 1024);
    }
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        if (card_files_slow(index) && !hal_file_open(&file, card_files_path(index))) {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
}

static void start(TextSize size, Orientation orientation, bool with_library)
{
    static uint8_t saved[SETTINGS_FILE_SIZE];
    Settings settings = settings_defaults();
    settings.text_size = size;
    settings.orientation = orientation;
    settings.clock_24h = variant_clock_24h;
    settings_encode(&settings, saved);
    fake_hal_reset();
    i18n_detach();
    fake_hal_add_language_pack(0, pseudo, pseudo_size);
    fake_hal_add_language_pack(0, english, english_size);
    (void)hal_internal_file_write(SETTINGS_STORE_PATH, saved, sizeof saved);
    add_player_files(with_library);
    if (bluetooth_on) {
        bluetooth_store_save(&(BluetoothSaved){.enabled = true});
    }
    now_ms = START_MS;
    portrait = !BOARD_DISPLAY_PORTRAIT && orientation != ORIENTATION_LANDSCAPE;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    text_spy_reset();
}

static void frames(int count)
{
    for (int frame = 0; frame < count; frame++) {
        now_ms += FRAME_MS;
        fake_hal_set_milliseconds(now_ms);
        app_step();
    }
}

static void tap(Key key)
{
    if (wheel_tap(key, &now_ms)) {
        return;
    }
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + KEY_HOLD_MS);
    now_ms += KEY_HOLD_MS + 10;
    fake_hal_set_milliseconds(now_ms);
    app_step();
    if (key == KEY_POWER) {
        now_ms += 300;
        fake_hal_set_milliseconds(now_ms);
        app_step();
    }
}

static void hold(Key key, uint32_t duration_ms)
{
    fake_hal_queue_transition(key, true, now_ms);
    now_ms += duration_ms;
    fake_hal_set_milliseconds(now_ms);
    app_step();
    fake_hal_queue_transition(key, false, now_ms);
    frames(1);
}

static void down(int times)
{
    for (int count = 0; count < times; count++) {
        tap(portrait ? KEY_VOLUME_DOWN : KEY_VOLUME_UP);
    }
}

static void back(int times)
{
    for (int count = 0; count < times; count++) {
        tap(KEY_BACK);
        frames(SETTLE_FRAMES);
    }
}

static bool is_ascii_letter(char character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
}

static int bracket_balance(const char *text)
{
    int balance = 0;
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        balance += *cursor == '[' ? 1 : *cursor == ']' ? -1 : 0;
    }
    return balance;
}

static bool is_listed(const char *word, const char *const *words, size_t count)
{
    for (size_t index = 0; index < count; index++) {
        if (strcmp(word, words[index]) == 0) {
            return true;
        }
    }
    return false;
}

static bool starts_a_listed_word(const char *word, const char *const *words, size_t count)
{
    for (size_t index = 0; index < count; index++) {
        if (strncmp(word, words[index], strlen(word)) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_known_word(const char *word)
{
    return is_listed(word, KNOWN_WORDS, sizeof KNOWN_WORDS / sizeof KNOWN_WORDS[0]) ||
           (engineering_values &&
            starts_a_listed_word(word, ABOUT_WORDS, sizeof ABOUT_WORDS / sizeof ABOUT_WORDS[0]));
}

static bool is_data(const char *text)
{
    uint32_t size = 0;
    text += strncmp(text, STAR, sizeof STAR - 1) == 0 ? sizeof STAR - 1 : 0;
    const uint8_t *library = fixture_bytes(&size);
    size_t length = strlen(text);
    for (size_t index = 0; index < sizeof KNOWN_TEXTS / sizeof KNOWN_TEXTS[0]; index++) {
        if (strcmp(text, KNOWN_TEXTS[index]) == 0) {
            return true;
        }
    }
    for (uint32_t offset = 0; length > 0 && offset + length <= size; offset++) {
        if (memcmp(library + offset, text, length) == 0) {
            return true;
        }
    }
    return false;
}

static bool has_english_outside_brackets(const TextSpyEntry *entry)
{
    int depth = bracket_balance(entry->rest) < 0 ? -bracket_balance(entry->rest) : 0;
    char word[WORD_CAPACITY];
    size_t length = 0;
    for (const char *cursor = entry->shown;; cursor++) {
        if (is_ascii_letter(*cursor) && depth == 0 && length < sizeof word - 1) {
            word[length++] = *cursor;
            continue;
        }
        word[length] = '\0';
        if (length > 1 && !is_known_word(word)) {
            return true;
        }
        length = 0;
        depth += *cursor == '[' ? 1 : *cursor == ']' && depth > 0 ? -1 : 0;
        if (*cursor == '\0') {
            return false;
        }
    }
}

static void check_entry(const char *screen, const TextSpyEntry *entry)
{
    bool literal =
        has_english_outside_brackets(entry) && !is_data(entry->rest) && !is_data(entry->shown);
    bool cut_in_a_buffer = bracket_balance(entry->rest) > 0;
    if (literal) {
        printf("  %s, %s: \"%s\" is not from the language pack\n", variant, screen, entry->shown);
    }
    if (cut_in_a_buffer) {
        printf("  %s, %s: \"%s\" lost its end before it was drawn\n", variant, screen, entry->rest);
    }
    CHECK(!literal);
    CHECK(!cut_in_a_buffer);
    texts_from_the_pack += strchr(entry->shown, '[') != NULL ? 1 : 0;
}

static const char *cut_title(void)
{
    for (int index = 0; index < text_spy_cut_count(); index++) {
        if (text_spy_cut(index)->baseline < HEADER_BAND) {
            return text_spy_cut(index)->text;
        }
    }
    return NULL;
}

static bool header_drawn(void)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (text_spy_entry(index)->baseline < HEADER_BAND) {
            return true;
        }
    }
    return false;
}

typedef struct TitleState {
    bool drawn;
    bool cut;
    bool whole;
    char text[TEXT_SPY_TEXT];
} TitleState;

static void follow_title(TitleState *title)
{
    if (header_drawn()) {
        const char *cut = cut_title();
        title->drawn = true;
        title->cut = cut != NULL;
        title->whole |= cut == NULL;
        snprintf(title->text, sizeof title->text, "%s", cut != NULL ? cut : "");
    }
}

static void title_frames(TitleState *title, int count)
{
    for (int frame = 0; frame < count; frame++) {
        text_spy_reset();
        frames(1);
        follow_title(title);
    }
}

static void repaint_and_wait(TitleState *title)
{
    tap(KEY_POWER);
    text_spy_reset();
    tap(KEY_POWER);
    frames(1);
    *title = (TitleState){.drawn = text_spy_count() > 0, .cut = cut_title() != NULL};
    title->whole = title->drawn && !title->cut;
    title_frames(title, SCROLL_START_MS / FRAME_MS + 1);
}

static int check_headers(const char *screen)
{
    TitleState title = {.drawn = false};
    follow_title(&title);
    title_frames(&title, SETTLE_FRAMES);
    if (title.cut) {
        char shown[TEXT_SPY_TEXT];
        snprintf(shown, sizeof shown, "%s", title.text);
        title = (TitleState){.drawn = false};
        title_frames(&title, SCROLL_START_MS / FRAME_MS + 1);
        if (!title.drawn) {
            repaint_and_wait(&title);
        }
        bool scrolls = title.whole;
        if (!scrolls) {
            printf("  %s, %s, %s: the title \"%s\" is cut and does not scroll\n", language, variant,
                   screen, shown);
        }
        CHECK(scrolls);
        scrolled_titles += scrolls ? 1 : 0;
    }
    text_spy_reset();
    return SHOWN_ANYWAY;
}

static int show(const char *screen)
{
    if (headers_only) {
        return check_headers(screen);
    }
    frames(SETTLE_FRAMES);
    int before = texts_from_the_pack;
    for (int index = 0; index < text_spy_count(); index++) {
        check_entry(screen, text_spy_entry(index));
    }
    CHECK(text_spy_count() > 0);
    CHECK(text_spy_count() < TEXT_SPY_CAPACITY);
    text_spy_reset();
    return texts_from_the_pack - before;
}

static void show_titled(const char *screen, StringId title)
{
    bool there = strcmp(i18n_text(title), app_screen_title()) == 0;
    if (!there) {
        printf("  %s: expected %s, on \"%s\"\n", variant, screen, app_screen_title());
    }
    CHECK(there);
    CHECK(show(screen) > 0);
}

static bool drew_text(StringId id)
{
    const char *expected = i18n_text(id);
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(expected, text_spy_entry(index)->rest) == 0) {
            return true;
        }
    }
    return false;
}

static void show_toast(const char *screen, StringId text)
{
    const char *toast = app_toast_text();
    bool shown = toast != NULL && (text == STRING_COUNT || strcmp(i18n_text(text), toast) == 0);
    if (!shown) {
        printf("  %s, %s: the toast is \"%s\"\n", variant, screen, toast != NULL ? toast : "");
    }
    CHECK(shown);
    CHECK(headers_only || (toast != NULL && toast[0] == '['));
    CHECK(show(screen) > 0);
}

static void begin(void)
{
    start(variant_size, variant_orientation, true);
    frames(SETTLE_FRAMES);
    text_spy_reset();
}

static void open_music_row(int item)
{
    begin();
    tap(KEY_PLAY);
    down(music_row(item));
}

static void open_home_row(int row)
{
    begin();
    down(row);
    tap(KEY_PLAY);
}

static void open_settings_row(int row)
{
    open_home_row(HOME_SETTINGS_ROW);
    down(row);
}

static void open_setting(int group, int row)
{
    open_settings_row(group);
    tap(KEY_PLAY);
    down(row);
}

static void up(int times)
{
    for (int count = 0; count < times; count++) {
        tap(portrait ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
    }
}

static void walk_music_pages(void)
{
    static const StringId TITLES[] = {STR_ALBUMS,      STR_ARTISTS,       STR_FAVORITES,
                                      STR_PLAYLISTS,   STR_FOLDERS,       STR_COVER_FLOW,
                                      STR_SMART_LISTS, STR_ALL_SONGS,     STR_ALBUM_ARTISTS,
                                      STR_GENRES,      STR_PERSONAL_TAGS, STR_SEARCH};
    open_music_row(MUSIC_COVER_FLOW);
    show_titled("Music", STR_MUSIC);
    for (int entry = 0; entry < (int)(sizeof TITLES / sizeof TITLES[0]); entry++) {
        open_music_row(entry);
        tap(KEY_PLAY);
        show_titled("a Music list", TITLES[entry]);
    }
}

static void walk_smart_lists(void)
{
    static const StringId LISTS[] = {STR_RECENTLY_ADDED, STR_RECENTLY_PLAYED, STR_MOST_PLAYED,
                                     STR_NEVER_PLAYED, STR_FORGOTTEN_FAVORITES};
    for (int list = 0; list < 5; list++) {
        open_music_row(MUSIC_SMART_LISTS);
        tap(KEY_PLAY);
        down(list);
        tap(KEY_PLAY);
        show_titled("a smart list", LISTS[list]);
    }
}

static void walk_cover_flow(void)
{
    open_music_row(MUSIC_COVER_FLOW);
    tap(KEY_PLAY);
    CHECK(strcmp(i18n_text(STR_COVER_FLOW), app_screen_title()) == 0);
    show("Cover Flow");
    tap(portrait ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
    CHECK(show("Cover Flow on the random album") >= 2);
    down(1);
    hold(KEY_PLAY, 700);
    CHECK(show("Cover Flow album actions") >= 2);
    down(1);
    tap(KEY_PLAY);
    show_toast("Cover Flow after a favorite", STR_FAVORITE_ADDED);
    hold(KEY_PLAY, 700);
    CHECK(show("Cover Flow favorite actions") >= 2);
    down(1);
    tap(KEY_PLAY);
    show_toast("Cover Flow after a favorite is removed", STR_FAVORITE_REMOVED);
}

static void walk_artist_albums(void)
{
    open_music_row(MUSIC_ARTISTS);
    tap(KEY_PLAY);
    down(BJORK_ROW);
    tap(KEY_PLAY);
    show_toast("an artist's albums",
               BOARD_INPUT_HAS_WHEEL ? STR_ARTIST_ALBUMS_CENTER_HINT : STR_ARTIST_ALBUMS_HINT);
    down(1);
    show("an artist's second album");
}

static void walk_song_actions(void)
{
    static const StringId TOASTS[3] = {STR_PLAYING_NEXT, STR_ADDED_TO_UP_NEXT, STRING_COUNT};
    for (int action = 0; action < 3; action++) {
        open_music_row(MUSIC_ALL_SONGS);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        back(1);
        down(1);
        hold(KEY_PLAY, 700);
        CHECK_EQUAL(4, app_screen_depth());
        CHECK(show("the song actions") >= 3);
        down(action);
        tap(KEY_PLAY);
        show_toast("a song action", TOASTS[action]);
    }
}

static void walk_home_with_a_track(void)
{
    hold(KEY_BACK, 700);
    show_titled("Home with a track", STR_HOME);
    tap(KEY_PLAY);
    show_titled("Now Playing from Home", STR_NOW_PLAYING);
    back(1);
    down(HOME_UP_NEXT_WITH_TRACK_ROW);
    tap(KEY_PLAY);
    show_titled("Up Next from Home", STR_UP_NEXT);
    back(1);
    up(HOME_UP_NEXT_WITH_TRACK_ROW);
    tap(KEY_PLAY);
}

static void walk_now_playing(void)
{
    open_music_row(MUSIC_ALL_SONGS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(strcmp(i18n_text(STR_NOW_PLAYING), app_screen_title()) == 0);
    show("Now Playing");
    walk_home_with_a_track();
    tap(portrait ? KEY_VOLUME_DOWN : KEY_VOLUME_UP);
    CHECK(show("Now Playing with the volume") > 0);
    frames(20);
    hold(KEY_PLAY, 700);
    CHECK(show("Now Playing while seeking") > 0);
    tap(BOARD_INPUT_HAS_WHEEL ? KEY_BACK : KEY_PLAY);
    tap(KEY_MENU);
    show_titled("Quick Settings", STR_QUICK_SETTINGS);
    down(QUICK_BRIGHTNESS_ROW);
    tap(KEY_PLAY);
    show_titled("Quick Settings brightness", STR_BRIGHTNESS);
    down(1);
    show("another Quick Settings brightness");
    back(1);
    up(QUICK_BRIGHTNESS_ROW);
    tap(KEY_PLAY);
    show_titled("Up Next", STR_UP_NEXT);
}

static const StringId GROUP_TITLES[SETTINGS_GROUPS] = {
    STR_SETTINGS_SOUND,   STR_SETTINGS_PLAYBACK,      STR_SETTINGS_DISPLAY_TEXT,
    STR_LANGUAGE,         STR_SETTINGS_POWER_BATTERY, STR_SETTINGS_CONNECTIONS,
    STR_SETTINGS_BUTTONS, STR_SETTINGS_LIBRARY,       STR_ABOUT,
    STR_QUICK_GUIDE};
static const uint8_t GROUP_ROWS[SETTINGS_GROUPS] = {13, 8, 14, 0, 5, 4, 0, 6, 0, 0};

static void walk_settings_rows(void)
{
    open_settings_row(0);
    show_titled("Settings", STR_SETTINGS);
    for (int group = 1; group < SETTINGS_GROUPS; group++) {
        down(1);
        show_titled("a Settings group", STR_SETTINGS);
    }
    for (int group = 0; group < SETTINGS_GROUPS; group++) {
        if (GROUP_ROWS[group] == 0) {
            continue;
        }
        open_setting(group, 0);
        show_titled("a Settings group's list", GROUP_TITLES[group]);
        for (int row = 1; row < GROUP_ROWS[group]; row++) {
            down(1);
            show_titled("a row in a Settings group", GROUP_TITLES[group]);
        }
    }
}

typedef struct SettingPlace {
    uint8_t group;
    uint8_t row;
    StringId title;
} SettingPlace;

static int display_row(int row)
{
    return row + (orientation_is_portrait(variant_orientation) && row > DISPLAY_ORIENTATION_ROW);
}

static void open_place(SettingPlace place)
{
    if (GROUP_ROWS[place.group] == 0) {
        open_settings_row(place.group);
    } else {
        open_setting(place.group,
                     place.group == GROUP_DISPLAY ? display_row(place.row) : place.row);
    }
    tap(KEY_PLAY);
}

static void walk_settings_choices(void)
{
    static const SettingPlace PLACES[] = {
        {GROUP_SOUND, SOUND_EQUALIZER_ROW, STR_EQUALIZER},
        {GROUP_SOUND, 4, STR_GAIN},
        {GROUP_SOUND, SOUND_OUTPUT_ROW, STR_OUTPUT},
        {GROUP_SOUND, SOUND_CUSTOM_EQ_ROW, STR_CUSTOM_EQ},
        {GROUP_SOUND, SOUND_REPLAY_GAIN_ROW, STR_REPLAY_GAIN},
        {GROUP_SOUND, 6, STR_VOLUME_STEPS},
        {GROUP_SOUND, 7, STR_SAFE_START_VOLUME},
        {GROUP_SOUND, 9, STR_CROSSFEED},
        {GROUP_SOUND, 10, STR_STEREO_WIDTH},
        {GROUP_SOUND, 11, STR_DAC_FILTER},
        {GROUP_PLAYBACK, 0, STR_SHUFFLE},
        {GROUP_PLAYBACK, 1, STR_REPEAT},
        {GROUP_PLAYBACK, PLAYBACK_SLEEP_ROW, STR_SLEEP_TIMER},
        {GROUP_PLAYBACK, 4, STR_PLAYBACK_SPEED},
        {GROUP_DISPLAY, 0, STR_BRIGHTNESS},
        {GROUP_DISPLAY, 1, STR_SCREEN_TIMEOUT},
        {GROUP_DISPLAY, DISPLAY_THEME_ROW, STR_THEME},
        {GROUP_DISPLAY, 3, STR_TEXT_SIZE},
        {GROUP_DISPLAY, DISPLAY_ORIENTATION_ROW, STR_ORIENTATION},
        {GROUP_DISPLAY, 5, STR_NOW_PLAYING_STYLE},
        {GROUP_DISPLAY, 6, STR_SET_CLOCK},
        {GROUP_DISPLAY, 8, STR_STATUS_BAR},
        {GROUP_DISPLAY, 10, STR_MUSIC_MENU},
        {GROUP_DISPLAY, 11, STR_START_SCREEN},
        {GROUP_DISPLAY, 12, STR_SCREEN_TRANSITION},
        {GROUP_LANGUAGE, 0, STR_LANGUAGE},
        {GROUP_POWER, 0, STR_AUTO_OFF},
        {GROUP_POWER, POWER_BATTERY_TIME_ROW, STR_BATTERY_TIME},
        {GROUP_CONNECTIONS, CONNECTIONS_BLUETOOTH_ROW, STR_BLUETOOTH},
        {GROUP_CONNECTIONS, 1, STR_PREFERRED_OUTPUT},
        {GROUP_CONNECTIONS, 2, STR_USB_MODE},
        {GROUP_CONNECTIONS, 3, STR_USB_ANSWER},
        {GROUP_BUTTONS, 0, STR_SETTINGS_BUTTONS},
    };
    for (size_t index = 0; index < sizeof PLACES / sizeof PLACES[0]; index++) {
        open_place(PLACES[index]);
        show_titled("a screen opened from Settings", PLACES[index].title);
        for (int option = 0; option < 4; option++) {
            down(1);
            show("its other options");
        }
    }
}

static void toggle_on_menu(StringId title)
{
    int depth = app_screen_depth();
    tap(KEY_PLAY);
    CHECK_EQUAL(depth, app_screen_depth());
    show_titled("an inline setting after one press", title);
}

static Settings saved_settings(void)
{
    Settings saved = {0};
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size);
    CHECK(bytes != NULL && settings_decode(bytes, size, &saved));
    return saved;
}

static void walk_inline_settings(void)
{
    open_setting(GROUP_SOUND, 12);
    toggle_on_menu(STR_SETTINGS_SOUND);
    CHECK(saved_settings().reverse_stereo);

    open_setting(GROUP_PLAYBACK, 5);
    toggle_on_menu(STR_SETTINGS_PLAYBACK);
    CHECK(!saved_settings().rewind_on_resume);
    down(1);
    toggle_on_menu(STR_SETTINGS_PLAYBACK);
    CHECK(saved_settings().skip_silence);
    down(1);
    toggle_on_menu(STR_SETTINGS_PLAYBACK);
    CHECK(saved_settings().speech_boost);

    open_setting(GROUP_DISPLAY, display_row(7));
    toggle_on_menu(STR_SETTINGS_DISPLAY_TEXT);
    CHECK_EQUAL(!variant_clock_24h, saved_settings().clock_24h);

    open_setting(GROUP_POWER, 2);
    toggle_on_menu(STR_SETTINGS_POWER_BATTERY);
    CHECK(saved_settings().power_on_flags != settings_defaults().power_on_flags);
    down(1);
    toggle_on_menu(STR_SETTINGS_POWER_BATTERY);
    CHECK(!saved_settings().startup_animation);
}

static void walk_conditional_settings(void)
{
    open_setting(GROUP_SOUND, SOUND_REPLAY_GAIN_ROW);
    tap(KEY_PLAY);
    down(1);
    tap(KEY_PLAY);
    down(1);
    toggle_on_menu(STR_SETTINGS_SOUND);
    CHECK(!saved_settings().replay_gain.prevent_clipping);
    down(1);
    tap(KEY_PLAY);
    show_titled("the ReplayGain preamp", STR_REPLAY_GAIN_PREAMP);

    tap(KEY_BACK);
    down(1);
    tap(KEY_PLAY);
    show_titled("the level for songs without tags", STR_REPLAY_GAIN_UNTAGGED);

    tap(KEY_BACK);
    down(1);
    tap(KEY_PLAY);
    show_titled("Crossfeed after enabling ReplayGain", STR_CROSSFEED);

    open_setting(GROUP_DISPLAY, DISPLAY_THEME_ROW);
    tap(KEY_PLAY);
    down(1);
    tap(KEY_PLAY);
    down(1);
    tap(KEY_PLAY);
    show_titled("Accent color in Graphite", STR_COLOR);
    down(1);
    show("another accent color");

    open_setting(GROUP_PLAYBACK, PLAYBACK_TRANSITIONS_ROW);
    toggle_on_menu(STR_SETTINGS_PLAYBACK);
    CHECK_EQUAL(TRACK_TRANSITION_FADE, saved_settings().track_transition);
    down(1);
    tap(KEY_PLAY);
    show_titled("Transition length with transitions on", STR_TRANSITION_LENGTH);
    down(1);
    show("another transition length");
}

static void choose_option(int group, int row, int option)
{
    open_setting(group, row);
    tap(KEY_PLAY);
    down(option);
    frames(SETTLE_FRAMES);
    text_spy_reset();
    tap(KEY_PLAY);
}

static void walk_settings_toasts(void)
{
    choose_option(GROUP_PLAYBACK, PLAYBACK_SLEEP_ROW, 1);
    show_toast("the sleep timer toast", STRING_COUNT);
    choose_option(GROUP_PLAYBACK, PLAYBACK_SLEEP_ROW, 0);
    show_toast("the sleep timer off toast", STR_SLEEP_OFF);
    choose_option(GROUP_SOUND, SOUND_OUTPUT_ROW, 0);
    show_toast("the output toast", STR_OUTPUT_FOLLOWS);
    choose_option(GROUP_SOUND, SOUND_OUTPUT_ROW, 1);
    show_toast("the 3.5 mm output toast", STR_OUTPUT_USING_35);
    open_setting(GROUP_LIBRARY, LIBRARY_RESCAN_ROW);
    text_spy_reset();
    tap(KEY_PLAY);
    frames(2);
    show_toast("the rescan result", STR_SCAN_NO_MUSIC);
}

static void walk_equalizer(void)
{
    open_setting(GROUP_SOUND, SOUND_CUSTOM_EQ_ROW);
    tap(KEY_PLAY);
    show_titled("Custom EQ", STR_CUSTOM_EQ);
    tap(KEY_PLAY);
    CHECK(show("Custom EQ while adjusting a band") > 0);
    tap(KEY_PLAY);
    down(EQUALIZER_SAVE_ROW);
    tap(KEY_PLAY);
    CHECK(show("Custom EQ while choosing a slot") > 0);
    tap(KEY_PLAY);
    show_toast("Custom EQ after saving a slot", STRING_COUNT);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    show_titled("Custom EQ with a used slot", STR_CUSTOM_EQ);
    back(1);
    up(SOUND_CUSTOM_EQ_ROW - SOUND_EQUALIZER_ROW);
    tap(KEY_PLAY);
    down(EQUALIZER_SLOT_OPTION);
    show_titled("the equalizer choices with a saved slot", STR_EQUALIZER);
}

static void walk_parametric(void)
{
    open_setting(GROUP_SOUND, SOUND_PARAMETRIC_ROW);
    tap(KEY_PLAY);
    show_titled("Parametric EQ", STR_PEQ);
    tap(KEY_PLAY);
    show_titled("a parametric filter", STR_PEQ);
    for (int field = 0; field < 5; field++) {
        if (field > 0 || headers_only) {
            show("a parametric field");
        }
        tap(KEY_PLAY);
        down(1);
        show("a parametric adjustment");
        tap(KEY_BACK);
        down(1);
    }
    tap(KEY_BACK);
}

static void walk_sound_shaping(void)
{
    open_setting(GROUP_SOUND, SOUND_EQUALIZER_ROW);
    tap(KEY_PLAY);
    tap(portrait ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    show_titled("Sound shaping", STR_SOUND_SHAPING);
    for (int slider = 0; slider < 7; slider++) {
        show("a shaping slider");
        tap(KEY_PLAY);
        down(1);
        show("a shaping adjustment");
        tap(KEY_BACK);
        down(1);
    }
    show("Reset shaping");
    down(1);
    tap(KEY_PLAY);
    show("a shaping destination");
    tap(KEY_BACK);
    down(1);
    tap(KEY_PLAY);
    down(1);
    show("a missing shaping correction");
    tap(KEY_BACK);
}

static void find_devices(void)
{
    HalBluetoothStatus *status = fake_hal_bluetooth();
    status->state = HAL_BLUETOOTH_SCANNING;
    status->device_count = 2;
    strcpy(status->devices[0].name, "OnePlus Buds 3");
    status->devices[0].address[0] = 0x5C;
    strcpy(status->devices[1].name, "Kitchen");
    status->devices[1].address[0] = 0x22;
}

static void walk_bluetooth(void)
{
    open_setting(GROUP_CONNECTIONS, CONNECTIONS_BLUETOOTH_ROW);
    tap(KEY_PLAY);
    show_titled("Bluetooth off", STR_BLUETOOTH);
    tap(KEY_PLAY);
    frames(7);
    show_titled("Bluetooth on", STR_BLUETOOTH);
    down(1);
    tap(KEY_PLAY);
    find_devices();
    show_titled("Bluetooth searching", STR_BLUETOOTH);
    for (int row = 0; row < 2; row++) {
        down(1);
        show_titled("a Bluetooth device found", STR_BLUETOOTH);
    }
    tap(KEY_PLAY);
    show_titled("Bluetooth pairing", STR_BLUETOOTH);
    back(2);
    CHECK(show("Home with Bluetooth on") >= 2);
}

static void walk_card_format(void)
{
    open_setting(GROUP_LIBRARY, 0);
    HalCardInfo card = {
        .present = true, .ejected = true, .sectors = 64u * 2 * 1024 * 1024, .generation = 1};
    fake_hal_set_card(card, true);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 4000});
    down(LIBRARY_CARD_ACTION_ROW);
    frames(SETTLE_FRAMES);
    CHECK(drew_text(STR_CARD_MOUNT));
    show_titled("Library with an ejected card", STR_SETTINGS_LIBRARY);

    card.ejected = false;
    card.mounted = true;
    fake_hal_set_card(card, true);
    down(1);
    up(1);
    frames(SETTLE_FRAMES);
    CHECK(drew_text(STR_CARD_EJECT));
    show_titled("Library with a mounted card", STR_SETTINGS_LIBRARY);
    up(LIBRARY_CARD_ACTION_ROW - LIBRARY_GENRE_VIEW_ROW);
    tap(KEY_PLAY);
    show_titled("Genre view", STR_GENRE_VIEW);
    tap(KEY_BACK);
    down(1);
    tap(KEY_PLAY);
    show_titled("Folder view", STR_FOLDER_VIEW);
    tap(KEY_BACK);
    down(1);
    tap(KEY_PLAY);
    show_titled("Song lists", STR_SONG_LIST_VIEW);
    tap(KEY_BACK);
    up(LIBRARY_GENRE_VIEW_ROW + 2 - LIBRARY_AUTO_SCAN_ROW);
    toggle_on_menu(STR_SETTINGS_LIBRARY);
    CHECK(saved_settings().manual_scan);
    down(LIBRARY_FORMAT_ROW - LIBRARY_AUTO_SCAN_ROW);
    tap(KEY_PLAY);
    show_titled("the card format warning", STR_CARD_FORMAT);
    tap(KEY_PLAY);
    show_titled("the final card format confirmation", STR_CARD_FORMAT_CONFIRM);
    down(1);
    show("the erase card choice");
    tap(KEY_BACK);
}

static void open_home_editor(void)
{
    open_setting(GROUP_DISPLAY, display_row(DISPLAY_HOME_ROW));
    tap(KEY_PLAY);
}

static void walk_home_editor_rows(void)
{
    open_home_editor();
    show_titled("Home screen", STR_HOME_SCREEN);
    for (int row = 1; row < HOME_EDITOR_ROWS; row++) {
        down(1);
        show_titled("a Home screen row", STR_HOME_SCREEN);
    }
    tap(KEY_PLAY);
    show_toast("the Home reset toast", STR_HOME_WAS_RESET);
}

static void walk_home_editor(void)
{
    walk_home_editor_rows();
    open_home_editor();
    down(HOME_EDITOR_PODCASTS_ROW);
    tap(KEY_PLAY);
    show_toast("the Home shown toast", STRING_COUNT);
    tap(KEY_PLAY);
    show_toast("the Home hidden toast", STRING_COUNT);
    hold(KEY_PLAY, 700);
    CHECK(show("a Home item being moved") >= 2);
    down(1);
    tap(KEY_PLAY);
    show_toast("the Home placed toast", STRING_COUNT);
    hold(KEY_PLAY, 700);
    tap(KEY_BACK);
    show_toast("the Home move cancelled toast", STR_HOME_MOVE_CANCELLED);
}

static void walk_about(void)
{
    open_settings_row(GROUP_ABOUT);
    tap(KEY_PLAY);
    engineering_values = true;
    show_titled("About", STR_ABOUT);
    for (int row = 1; row < ABOUT_ROWS; row++) {
        down(1);
        show_titled("an About row", STR_ABOUT);
    }
    engineering_values = false;
}

static void walk_power(void)
{
    begin();
    fake_hal_set_battery((HalBattery){
        .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true});
    hold(KEY_POWER, 2000);
    frames(4);
    CHECK(show("Goodbye") > 0);
    frames(14);
    CHECK(app_charging());
    CHECK(show("the charge screen while charging") >= 2);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 100, .millivolts = 4200, .usb_power = true});
    tap(KEY_PLAY);
    frames(7);
    CHECK(show("the charge screen when charged") >= 2);
}

static void walk_clock(void)
{
    open_home_row(HOME_CLOCK_ROW);
    show_titled("Clock without a time", STR_CLOCK);
    tap(KEY_PLAY);
    show_titled("Calendar without a time", STR_CALENDAR);
    for (int format = 0; format < 2; format++) {
        variant_clock_24h = format != 0;
        begin();
        fake_hal_set_wall(1794390060u, 60);
        down(HOME_CLOCK_ROW);
        tap(KEY_PLAY);
        show_titled("Clock", STR_CLOCK);
        tap(KEY_PLAY);
        show_titled("Calendar", STR_CALENDAR);
        fake_hal_set_wall(1794439800u, 0);
        show_titled("Calendar at night", STR_CALENDAR);
        tap(KEY_BACK);
        show_titled("Clock at night", STR_CLOCK);
    }
    variant_clock_24h = true;
    fake_hal_set_wall(0, 0);
}

static void walk_usb_prompt(void)
{
    begin();
    app_ask_usb_mode();
    show_titled("the USB prompt", STR_PLUG_TITLE);
    tap(KEY_VOLUME_DOWN);
    hold(KEY_PLAY, 700);
    show_toast("the always toast", STRING_COUNT);
    open_home_row(HOME_USB_ROW);
    show_titled("USB mode opened from Home", STR_USB_MODE);
}

static void walk_recap(void)
{
    tap(KEY_PLAY);
    show_titled("Recap periods", STR_RECAP);
    tap(KEY_PLAY);
    show_titled("Recap without a clock", STR_RECAP);
    back(1);
    down(3);
    tap(KEY_PLAY);
    show_titled("Recap without history", STR_RECAP);
    back(2);
}

static void walk_listening(void)
{
    static const StringId TOP_LISTS[] = {STR_TOP_ARTISTS, STR_TOP_ALBUMS, STR_TOP_SONGS};
    open_home_row(HOME_LISTENING_ROW);
    frames(SETTLE_FRAMES);
    CHECK(drew_text(STR_LISTENING_EMPTY));
    CHECK(!drew_text(STR_CLEAR_HISTORY));
    show_titled("Listening without history", STR_LISTENING);
    walk_recap();
    for (size_t row = 0; row < sizeof TOP_LISTS / sizeof TOP_LISTS[0]; row++) {
        down(1);
        tap(KEY_PLAY);
        show_titled("a top listening list", TOP_LISTS[row]);
        back(1);
    }
    down(1);
    tap(KEY_PLAY);
    CHECK(strcmp(i18n_text(STR_EXPORT_PLAYS), app_screen_title()) == 0);
    CHECK(show("Export plays") >= 3);
    back(1);
    down(1);
    tap(KEY_PLAY);
    show_titled("Moments", STR_MOMENTS);
}

static void walk_headphones(void)
{
    static const StringId FIELDS[] = {STR_HEADPHONE_NAME, STR_HEADPHONE_TRIM, STR_HEADPHONE_BALANCE,
                                      STR_HEADPHONE_CEILING, STR_CROSSFEED};
    open_setting(GROUP_SOUND, SOUND_HEADPHONES_ROW);
    tap(KEY_PLAY);
    show_titled("Headphones", STR_HEADPHONES);
    tap(KEY_PLAY);
    show_titled("the active headphone choices", STR_HEADPHONE_ACTIVE);
    down(1);
    show("another headphone choice");
    back(1);
    down(1);
    tap(KEY_PLAY);
    show("a headphone profile");
    for (int field = 0; field < 5; field++) {
        down(1);
        tap(KEY_PLAY);
        show_titled("a headphone value", FIELDS[field]);
        down(1);
        show("another headphone value");
        back(1);
    }
}

static void walk_standby_settings(void)
{
    open_setting(GROUP_POWER, POWER_STANDBY_ROW);
    toggle_on_menu(STR_SETTINGS_POWER_BATTERY);
    CHECK(saved_settings().standby_enabled);
    down(1);
    tap(KEY_PLAY);
    show_titled("Standby timeout with Standby on", STR_STANDBY_TIMEOUT);
    down(1);
    show("another Standby timeout");
    back(1);
    up(1);
    toggle_on_menu(STR_SETTINGS_POWER_BATTERY);
    CHECK(!saved_settings().standby_enabled);
    down(1);
    toggle_on_menu(STR_SETTINGS_POWER_BATTERY);
}

static void walk_everything(void)
{
    begin();
    tap(portrait ? KEY_VOLUME_DOWN : KEY_VOLUME_UP);
    CHECK(strcmp(i18n_text(STR_HOME), app_screen_title()) == 0);
    CHECK(show("Home") >= 2);
    open_home_row(HOME_MIXTAPES_ROW);
    show_titled("Mixtapes opened from Home", STR_MIXTAPES);
    walk_music_pages();
    walk_smart_lists();
    walk_cover_flow();
    walk_artist_albums();
    walk_settings_rows();
    walk_standby_settings();
    walk_card_format();
    walk_settings_choices();
    walk_inline_settings();
    walk_conditional_settings();
    walk_settings_toasts();
    walk_equalizer();
    walk_parametric();
    walk_sound_shaping();
    walk_bluetooth();
    walk_home_editor();
    walk_headphones();
    walk_about();
    walk_song_actions();
    walk_now_playing();
    walk_listening();
    walk_clock();
    walk_usb_prompt();
    walk_power();
}

static void walk_without_a_library(void)
{
    start(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE, false);
    frames(SETTLE_FRAMES);
    text_spy_reset();
    tap(KEY_PLAY);
    down(music_row(MUSIC_ALBUMS));
    tap(KEY_PLAY);
    show_titled("No library", STR_NO_LIBRARY);
    back(2);
    CHECK(show("Home without a library") >= 2);
}

static void every_screen_draws_only_text_from_the_pack_at(TextSize size, Orientation orientation,
                                                          const char *name)
{
    variant = name;
    variant_size = size;
    variant_orientation = orientation;
    texts_from_the_pack = 0;
    walk_everything();
    CHECK(texts_from_the_pack > MINIMUM_PACK_TEXTS);
}

static void medium_landscape_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE,
                                                  "medium landscape");
}

static void small_landscape_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_SMALL, ORIENTATION_LANDSCAPE,
                                                  "small landscape");
}

static void large_landscape_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_LARGE, ORIENTATION_LANDSCAPE,
                                                  "large landscape");
}

static void medium_portrait_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_MEDIUM, ORIENTATION_PORTRAIT,
                                                  "medium portrait");
}

static void small_portrait_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_SMALL, ORIENTATION_PORTRAIT,
                                                  "small portrait");
}

static void large_portrait_screens_draw_only_text_from_the_pack(void)
{
    every_screen_draws_only_text_from_the_pack_at(TEXT_SIZE_LARGE, ORIENTATION_PORTRAIT,
                                                  "large portrait");
}

static void the_screens_without_a_library_draw_only_text_from_the_pack(void)
{
    variant = "no library";
    walk_without_a_library();
}

static void an_english_literal_would_be_caught(void)
{
    TextSpyEntry literal = {.shown = "Settings", .rest = "Settings"};
    TextSpyEntry from_pack = {.shown = "[S\xC3\xA9tt\xC3\xADngs!!!]",
                              .rest = "[S\xC3\xA9tt\xC3\xADngs!!!]"};
    TextSpyEntry cut_by_a_label = {.shown = "[S\xC3\xA9tt", .rest = "[S\xC3\xA9tt\xC3\xADngs!!!]"};
    TextSpyEntry second_line = {.shown = "t\xC3\xB3 \xC3\xA1"
                                         "dd \xC3\xADt!!!]",
                                .rest = "t\xC3\xB3 \xC3\xA1"
                                        "dd \xC3\xADt!!!]"};
    TextSpyEntry cut_in_a_buffer = {.shown = "[Ch\xC3\xA1pt\xC3\xA9r 1 \xC3\xB3"
                                             "f",
                                    .rest = "[Ch\xC3\xA1pt\xC3\xA9r 1 \xC3\xB3"
                                            "f"};
    TextSpyEntry mixed = {.shown = "[16-b\xC3\xADt!] \xC2\xB7 8 kHz",
                          .rest = "[16-b\xC3\xADt!] \xC2\xB7 8 kHz"};
    TextSpyEntry unit_and_word = {.shown = "8 kHz stereo", .rest = "8 kHz stereo"};
    CHECK(has_english_outside_brackets(&literal));
    CHECK(!has_english_outside_brackets(&from_pack));
    CHECK(!has_english_outside_brackets(&cut_by_a_label));
    CHECK(!has_english_outside_brackets(&second_line));
    CHECK(!has_english_outside_brackets(&mixed));
    CHECK(has_english_outside_brackets(&unit_and_word));
    CHECK(bracket_balance(cut_in_a_buffer.rest) > 0);
    CHECK(bracket_balance(cut_by_a_label.rest) == 0);
    CHECK(bracket_balance(second_line.rest) < 0);
}

#ifdef ECHO_OFFICIAL_PACKS
static const char *only_language;

static void hold_play_and_power(void)
{
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, true, now_ms + 40);
    for (int index = 0; index < 24; index++) {
        now_ms += 50;
        fake_hal_set_milliseconds(now_ms);
        app_step();
    }
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 20);
    now_ms += 30;
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void a_locked_long_title_still_scrolls(void)
{
    variant = "portrait, locked";
    variant_orientation = ORIENTATION_PORTRAIT;
    begin();
    open_setting(GROUP_POWER, 0);
    hold_play_and_power();
    frames(LOCK_TOAST_MS / FRAME_MS);
    TitleState title = {.drawn = false};
    title_frames(&title, SCROLL_START_MS / FRAME_MS + 1);
    if (!title.drawn) {
        repaint_and_wait(&title);
    }
    bool scrolls = !title.drawn || title.whole;
    if (!scrolls) {
        printf("  %s, %s: the title is cut and does not scroll\n", language, variant);
    }
    CHECK(scrolls);
    scrolled_titles += title.drawn && title.whole ? 1 : 0;
}

static void long_titles_scroll_in_every_built_in_language(void)
{
    static const Orientation TURNS[] = {ORIENTATION_LANDSCAPE, ORIENTATION_PORTRAIT};
    static const char *const NAMES[] = {"landscape, Bluetooth on", "portrait, Bluetooth on"};
    char packs[] = ECHO_OFFICIAL_PACKS;
    int languages = 0;
    headers_only = true;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        char *path = strchr(entry, '=');
        *path++ = '\0';
        if (only_language != NULL && strcmp(only_language, entry) != 0) {
            continue;
        }
        language = entry;
        pseudo_size = test_pack_load(path, pseudo, sizeof pseudo);
        CHECK(pseudo_size > 0);
        variant_size = TEXT_SIZE_MEDIUM;
        bluetooth_on = true;
        for (int turn = 0; turn < 2; turn++) {
            variant = NAMES[turn];
            variant_orientation = TURNS[turn];
            walk_everything();
        }
        bluetooth_on = false;
        bool in_english = strcmp(language, "en") == 0;
        CHECK(!in_english || scrolled_titles > 0 || BOARD_COMPACT_DISPLAY);
        scrolled_titles = 0;
        a_locked_long_title_still_scrolls();
        CHECK(!in_english || scrolled_titles == 1);
        languages++;
    }
    CHECK_EQUAL(only_language != NULL ? 1 : 7, languages);
}
#endif

int main(int argc, char **argv)
{
    english_size = test_pack_build(english, (TestPackLanguage){"en", "English", NULL});
#ifdef ECHO_OFFICIAL_PACKS
    only_language = argc > 1 ? argv[1] : NULL;
    static const TestCase titles[] = {TEST_CASE(long_titles_scroll_in_every_built_in_language)};
    return test_run_all(titles, TEST_CASE_COUNT(titles));
#else
    (void)argc;
    (void)argv;
#endif
    pseudo_size = test_pack_load(ECHO_PSEUDO_PACK, pseudo, sizeof pseudo);
    static const TestCase cases[] = {
        TEST_CASE(an_english_literal_would_be_caught),
        TEST_CASE(medium_landscape_screens_draw_only_text_from_the_pack),
        TEST_CASE(small_landscape_screens_draw_only_text_from_the_pack),
        TEST_CASE(large_landscape_screens_draw_only_text_from_the_pack),
        TEST_CASE(medium_portrait_screens_draw_only_text_from_the_pack),
        TEST_CASE(small_portrait_screens_draw_only_text_from_the_pack),
        TEST_CASE(large_portrait_screens_draw_only_text_from_the_pack),
        TEST_CASE(the_screens_without_a_library_draw_only_text_from_the_pack),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
