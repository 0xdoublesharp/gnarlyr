#include "discovery_screen.h"

#include <stddef.h>

#include "browse_screen.h"
#include "discovery_draw.h"
#include "discovery_playback.h"
#include "discovery_preferences.h"

#include "core/deadline.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/random.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "library/library_names.h"
#include "library/sort_key.h"
#include "library/spoken_path.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"
#include "ui/toast.h"

enum {
    ROW_BYTES = 192,
    NO_NAME = 0x7FFFFFFF,
    DETAIL_BYTES = 96,
    EDIT_QUERY = 0,
    EDIT_MIN_YEAR,
    EDIT_MAX_YEAR,
    EDIT_MIN_DURATION,
    EDIT_MAX_DURATION,
    EDIT_TAG_CREATE,
    EDIT_TAG_RENAME,
    PICK_ARTIST = 0,
    PICK_ALBUM,
    PICK_GENRE,
    INFO_ROWS = 11,
    FOOTER_HEIGHT = 20,
    PREVIEW_DELAY_MS = 350,
    PREVIEW_STEPS = 8,
    PREVIEW_TRACKS = 2048,
    PREVIEW_BUDGET_US = 2000,
    WORK_STEPS = 64,
    WORK_BUDGET_US = 12000
};

typedef struct DiscoveryWork {
    DiscoveryScreen *owner;
    LibraryView view;
    PersonalTags tags;
    PersonalTags *tag_store;
    uint32_t track_mask;
    uint32_t restore_first;
    union {
        struct {
            char labels[THEME_MAX_ROWS][ROW_BYTES];
            char details[THEME_MAX_ROWS][DETAIL_BYTES];
        } rows;
        struct {
            LibraryView view;
            uint32_t edited_ms;
            char title[ROW_BYTES];
        } preview;
    };
    char path[PLAYER_PATH_CAPACITY + 16];
    int first;
    int cached_mode;
    StringId notice;
    Toast toast;
    HalFile file;
    uint32_t stamp;
    bool file_open;
    bool hold_file;
    bool restoring;
    bool pending_search;
    bool remove_tag;
    bool mask_known;
} DiscoveryWork;

static DiscoveryWork work;
static const char WORK_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/view.tmp";
static const char CHECKED[] = "\xE2\x9C\x93";
static const StringId OPTIONS[] = {STR_SEARCH_THIS_LIST, STR_SORT_BY, STR_FILTERS, STR_RESET_VIEW,
                                   STR_CLEAR_SEARCH};
static const StringId SORTS[] = {STR_ORIGINAL_ORDER, STR_TITLE,    STR_ARTIST,        STR_ALBUM,
                                 STR_YEAR,           STR_DURATION, STR_SORT_DIRECTION};
static const StringId FILTERS[] = {STR_ARTIST,       STR_ALBUM,        STR_GENRE,
                                   STR_MIN_YEAR,     STR_MAX_YEAR,     STR_MIN_DURATION,
                                   STR_MAX_DURATION, STR_PERSONAL_TAGS};
static const StringId INFO[] = {STR_TITLE,     STR_ARTIST,        STR_ALBUM,      STR_ALBUM_ARTIST,
                                STR_GENRE,     STR_YEAR,          STR_DISC_TRACK, STR_DURATION,
                                STR_FILE_PATH, STR_PERSONAL_TAGS, STR_PLAY_NEXT};
static const StringId ACTIONS[] = {STR_PLAY_NEXT, STR_ADD_TO_UP_NEXT, STR_TRACK_INFO,
                                   STR_PERSONAL_TAGS};

static void copy_text(char *to, size_t capacity, const char *text)
{
    StringBuilder builder = string_builder_make(to, capacity);
    string_builder_append(&builder, text);
}

static void close_work_file(void)
{
    if (work.file_open) {
        hal_file_close(&work.file);
        work.file_open = false;
    }
    work.hold_file = false;
}

static bool ensure_work_file(void)
{
    if (work.file_open) {
        return true;
    }
    if (!work.hold_file) {
        return false;
    }
    work.file_open = hal_file_open(&work.file, WORK_PATH);
    return work.file_open;
}

static bool file_read(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    (void)context;
    if (ensure_work_file()) {
        if (offset <= work.file.size && length <= work.file.size - offset &&
            hal_file_read(work.file, offset, bytes, length)) {
            return true;
        }
        close_work_file();
        return false;
    }
    if (work.hold_file) {
        return false;
    }
    HalFile file;
    if (!hal_file_open(&file, WORK_PATH)) {
        return false;
    }
    bool ok = offset <= file.size && length <= file.size - offset &&
              hal_file_read(file, offset, bytes, length);
    hal_file_close(&file);
    return ok;
}

static bool file_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    (void)context;
    if (ensure_work_file()) {
        if (offset <= work.file.size && length <= work.file.size - offset &&
            hal_file_write_open(work.file, offset, bytes, length)) {
            return true;
        }
        close_work_file();
        return false;
    }
    return hal_file_write_at(WORK_PATH, offset, bytes, length);
}

static BuilderScratch scratch_for(DiscoveryScreen *screen)
{
    if (screen->config.scratch.read != NULL) {
        return screen->config.scratch;
    }
    HalReserveResult result = hal_file_reserve(WORK_PATH, LIBRARY_VIEW_WORK_BYTES);
    if (result != HAL_RESERVE_EXISTS && result != HAL_RESERVE_CREATED) {
        return (BuilderScratch){0};
    }
    HalFile file;
    if (!hal_file_open(&file, WORK_PATH)) {
        return (BuilderScratch){0};
    }
    bool sized = file.size >= LIBRARY_VIEW_WORK_BYTES;
    hal_file_close(&file);
    return sized ? (BuilderScratch){file_read, file_write, NULL, LIBRARY_VIEW_WORK_BYTES}
                 : (BuilderScratch){0};
}

static void ensure_work(DiscoveryScreen *screen)
{
    if (work.owner == screen) {
        return;
    }
    close_work_file();
    work = (DiscoveryWork){.owner = screen, .first = -1, .cached_mode = -1};
    work.tag_store = screen->config.tags;
    if (work.tag_store == NULL) {
        work.tag_store = &work.tags;
        personal_tags_init(work.tag_store, screen->config.library);
    }
    if (!screen->initialized) {
        discovery_preferences_load(screen, work.tag_store);
    }
}

static bool busy_view(void)
{
    return work.pending_search || work.restoring || work.view.state == LIBRARY_VIEW_SCANNING ||
           work.view.state == LIBRARY_VIEW_SORTING;
}

static bool tags_busy(void)
{
    return work.tag_store != NULL && work.tag_store->result == STORE_WORKING;
}

static LibraryViewAcceptance accept_filters(void *context, uint16_t track,
                                            const LibraryTrack *record)
{
    const DiscoveryScreen *screen = context;
    if (screen->config.scope_accept != NULL) {
        LibraryViewAcceptance accepted =
            screen->config.scope_accept(screen->config.scope_context, track, record);
        if (accepted != LIBRARY_VIEW_ACCEPT) {
            return accepted;
        }
    }
    if (screen->required_tags == 0) {
        return LIBRARY_VIEW_ACCEPT;
    }
    bool accepted = false;
    if (!personal_tags_matches(work.tag_store, track, screen->required_tags, &accepted)) {
        return LIBRARY_VIEW_ACCEPT_FAILED;
    }
    return accepted ? LIBRARY_VIEW_ACCEPT : LIBRARY_VIEW_REJECT;
}

static void begin_view(DiscoveryScreen *screen)
{
    ensure_work(screen);
    work.first = -1;
    work.restoring = false;
    work.pending_search = tags_busy();
    if (!work.pending_search) {
        discovery_preferences_validate_tags(screen, work.tag_store);
        screen->query.accept = screen->required_tags != 0 || screen->config.scope_accept != NULL
                                   ? accept_filters
                                   : NULL;
        screen->query.context = screen;
        library_view_begin(&work.view, screen->config.library, &screen->query, scratch_for(screen));
        if (!screen->group_play) {
            (void)discovery_preferences_save(screen, work.tag_store);
        }
    }
}

static StringId mode_title(const DiscoveryScreen *screen)
{
    switch (screen->mode) {
    case DISCOVERY_OPTIONS:
        return STR_VIEW_OPTIONS;
    case DISCOVERY_SORT:
        return STR_SORT_BY;
    case DISCOVERY_FILTERS:
        return STR_FILTERS;
    case DISCOVERY_INFO:
        return STR_TRACK_INFO;
    case DISCOVERY_TAGS:
    case DISCOVERY_TAG_ACTIONS:
    case DISCOVERY_TAG_DELETE:
    case DISCOVERY_TAG_FILTER:
        return STR_PERSONAL_TAGS;
    case DISCOVERY_ACTIONS:
        return STR_BUTTON_TRACK_ACTIONS;
    case DISCOVERY_EDITOR:
        if (screen->edit_kind == EDIT_QUERY) {
            return STR_SEARCH;
        }
        if (screen->edit_kind >= EDIT_TAG_CREATE) {
            return STR_TAG_NAME;
        }
        return FILTERS[screen->edit_kind + 2];
    case DISCOVERY_PICKER:
        return FILTERS[screen->picker_kind];
    default:
        return STR_SEARCH_RESULTS;
    }
}

static Rect list_area(const DiscoveryScreen *screen)
{
    Rect area = theme_content_area(screen->config.theme);
    if (screen->mode == DISCOVERY_RESULTS) {
        area.y += DISCOVERY_SUMMARY_HEIGHT;
        area.height -= DISCOVERY_SUMMARY_HEIGHT;
#if !BOARD_INPUT_HAS_WHEEL
        area.height -= footer_hints_height(
            screen->config.theme,
            (FooterHints){.items = (const FooterHint[]){{FOOTER_KEY_HOLD_MENU, STR_VIEW_OPTIONS}},
                          .count = 1});
#endif
    }
    return area;
}

static void fit(DiscoveryScreen *screen)
{
    list_view_fit_rows(&screen->list, list_view_rows_in(&screen->list, list_area(screen).height));
    screen->screen.fast_list = screen->model.count(screen) > screen->list.visible_rows;
    screen->info_screen.fast_list = screen->screen.fast_list;
}

static void reset_preview(const DiscoveryScreen *screen)
{
    work.preview.edited_ms = screen->now_ms;
    work.preview.view.state = LIBRARY_VIEW_IDLE;
    work.preview.title[0] = 0;
}

static void show_mode(DiscoveryScreen *screen, DiscoveryMode mode)
{
    screen->mode = (uint8_t)mode;
#if BOARD_INPUT_HAS_WHEEL
    screen->screen.typing = mode == DISCOVERY_EDITOR;
#endif
    if (mode == DISCOVERY_EDITOR) {
        reset_preview(screen);
    }
    screen->model.section_reverse = mode == DISCOVERY_RESULTS && screen->query.descending;
    screen->model.detail_below =
        mode == DISCOVERY_RESULTS || mode == DISCOVERY_FILTERS || mode == DISCOVERY_SORT;
    screen->screen.title = (mode == DISCOVERY_GROUP_ACTIONS ||
                            (mode == DISCOVERY_RESULTS && screen->query.text[0] == 0)) &&
                                   screen->config.scope_title != NULL
                               ? screen->config.scope_title
                               : i18n_text(mode_title(screen));
    screen->info_screen.title = screen->screen.title;
    work.first = -1;
    work.cached_mode = -1;
    list_view_init(&screen->list, &screen->model, screen->config.theme, screen->now_ms);
    fit(screen);
}

static void notice(DiscoveryScreen *screen, StringId text, DiscoveryMode back)
{
    work.notice = text;
    screen->previous_mode = (uint8_t)back;
    show_mode(screen, DISCOVERY_NOTICE);
}

static int active_tags(void)
{
    int count = 0;
    for (uint8_t tag = 0; tag < PERSONAL_TAG_LIMIT; tag++) {
        count += personal_tags_name(work.tag_store, tag) != NULL;
    }
    return count;
}

static uint8_t tag_at(int row)
{
    for (uint8_t tag = 0; tag < PERSONAL_TAG_LIMIT; tag++) {
        if (personal_tags_name(work.tag_store, tag) != NULL && row-- == 0) {
            return tag;
        }
    }
    return PERSONAL_TAG_LIMIT;
}

static LibrarySection picker_section(const DiscoveryScreen *screen)
{
    return screen->picker_kind == PICK_ARTIST  ? LIBRARY_ARTISTS
           : screen->picker_kind == PICK_ALBUM ? LIBRARY_ALBUMS
                                               : LIBRARY_GENRES;
}

static int row_count(const void *context)
{
    const DiscoveryScreen *screen = context;
    switch (screen->mode) {
    case DISCOVERY_RESULTS:
        return work.view.state == LIBRARY_VIEW_READY ? work.view.count : 0;
    case DISCOVERY_OPTIONS:
        return sizeof OPTIONS / sizeof *OPTIONS;
    case DISCOVERY_SORT:
        return sizeof SORTS / sizeof *SORTS;
    case DISCOVERY_FILTERS:
        return sizeof FILTERS / sizeof *FILTERS;
    case DISCOVERY_PICKER:
        return (int)library_count(screen->config.library, picker_section(screen)) + 1;
    case DISCOVERY_INFO:
        return INFO_ROWS;
    case DISCOVERY_TAGS:
    case DISCOVERY_TAG_FILTER:
        return active_tags() + 1;
    case DISCOVERY_TAG_ACTIONS:
    case DISCOVERY_TAG_DELETE:
        return 2;
    case DISCOVERY_GROUP_ACTIONS:
        return screen->group_action_count;
    case DISCOVERY_ACTIONS:
        return sizeof ACTIONS / sizeof *ACTIONS;
    default:
        return 0;
    }
}

static uint32_t group_offset(const Library *library, LibrarySection section, uint16_t id)
{
    LibraryGroup group;
    return library_read_group(library, section, id, &group) ? group.name : NO_NAME;
}

static uint32_t album_offset(const Library *library, uint16_t id)
{
    LibraryAlbum album;
    return library_read_album(library, id, &album) ? album.title : NO_NAME;
}

static void group_name(const Library *library, LibrarySection section, uint16_t id, char *text,
                       size_t capacity)
{
    library_shown_name(library, group_offset(library, section, id), text, capacity);
}

static ListSections row_sections(const void *context, int index)
{
    const DiscoveryScreen *screen = context;
    if (screen->mode == DISCOVERY_PICKER) {
        LibrarySection section = picker_section(screen);
        int split = (int)library_music_count(screen->config.library, section) + 1;
        return index < split ? (ListSections){0, split} : (ListSections){split, row_count(screen)};
    }
    bool named = screen->query.sort == LIBRARY_VIEW_SORT_TITLE ||
                 screen->query.sort == LIBRARY_VIEW_SORT_ARTIST ||
                 screen->query.sort == LIBRARY_VIEW_SORT_ALBUM ||
                 (screen->query.sort == LIBRARY_VIEW_SORT_ORIGINAL &&
                  screen->query.source.kind == BROWSE_ALL_SONGS);
    return (ListSections){0, screen->mode == DISCOVERY_RESULTS && named ? row_count(screen) : 0};
}

static int row_section(const void *context, int index)
{
    const DiscoveryScreen *screen = context;
    const Library *library = screen->config.library;
    uint32_t name = NO_NAME;
    if (screen->mode == DISCOVERY_PICKER && index > 0) {
        name = screen->picker_kind == PICK_ALBUM
                   ? album_offset(library, (uint16_t)(index - 1))
                   : group_offset(library, picker_section(screen), (uint16_t)(index - 1));
    } else if (screen->mode == DISCOVERY_RESULTS) {
        uint16_t id;
        LibraryTrack track;
        if (library_view_read(&work.view, (uint16_t)index, 1, &id) &&
            library_read_track(library, id, &track)) {
            if (screen->query.sort == LIBRARY_VIEW_SORT_ARTIST) {
                name = group_offset(library, LIBRARY_ARTISTS, track.artist);
            } else if (screen->query.sort == LIBRARY_VIEW_SORT_ALBUM) {
                name = album_offset(library, track.album);
            } else if (screen->query.source.kind == BROWSE_ALL_SONGS && track.title_initial != 0) {
                hal_audio_service();
                return list_section_of_key((char[]){(char)track.title_initial, 0});
            } else {
                name = track.title;
            }
        }
    }
    char text[ROW_BYTES];
    char key[SORT_KEY_CAPACITY];
    library_read_string(library, name, text, sizeof text);
    hal_audio_service();
    sort_key_make(text, key, sizeof key);
    return list_section_of_key(key);
}

static uint16_t selected_track(const DiscoveryScreen *screen)
{
    uint16_t track = LIBRARY_NONE;
    if (work.view.state == LIBRARY_VIEW_READY && screen->list.selected < work.view.count) {
        library_view_read(&work.view, (uint16_t)screen->list.selected, 1, &track);
    }
    return track;
}

static void describe_result(const DiscoveryScreen *screen, uint16_t id, char *label, char *detail)
{
    LibraryTrack track;
    const Library *library = screen->config.library;
    if (library_read_track(library, id, &track)) {
        library_shown_title(library, &track, label, ROW_BYTES);
        group_name(library, LIBRARY_ARTISTS, track.artist, detail, DETAIL_BYTES);
    }
}

static void describe_picker(const DiscoveryScreen *screen, int index, char *label)
{
    const Library *library = screen->config.library;
    if (index == 0) {
        copy_text(label, ROW_BYTES, i18n_text(STR_ANY));
    } else if (screen->picker_kind == PICK_ALBUM) {
        library_shown_name(library, album_offset(library, (uint16_t)(index - 1)), label, ROW_BYTES);
    } else {
        group_name(library, picker_section(screen), (uint16_t)(index - 1), label, ROW_BYTES);
    }
}

static void append_info(DiscoveryScreen *screen, int index, StringBuilder *builder)
{
    const Library *library = screen->config.library;
    LibraryTrack track;
    LibraryAlbum album;
    char text[PLAYER_PATH_CAPACITY];
    if (!library_read_track(library, screen->info_track, &track)) {
        return;
    }
    bool has_album = library_read_album(library, track.album, &album);
    text[0] = 0;
    if (index == 0) {
        library_shown_title(library, &track, text, sizeof text);
    } else if (index == 1) {
        group_name(library, LIBRARY_ARTISTS, track.artist, text, sizeof text);
    } else if (index == 2) {
        library_shown_name(library, album_offset(library, track.album), text, sizeof text);
    } else if (index == 3 && has_album) {
        group_name(library, LIBRARY_ALBUM_ARTISTS, album.album_artist, text, sizeof text);
    } else if (index == 4) {
        group_name(library, LIBRARY_GENRES, track.genre, text, sizeof text);
    } else if (index == 5 && has_album) {
        if (album.year != 0) {
            string_builder_append_unsigned(builder, album.year);
        }
        return;
    } else if (index == 6) {
        string_builder_append_unsigned(builder, track.disc);
        string_builder_append_char(builder, '/');
        string_builder_append_unsigned(builder, track.number);
        return;
    } else if (index == 7) {
        format_duration(track.duration_ms, text, sizeof text);
    } else if (index == 8) {
        library_read_string(library, track.path, text, sizeof text);
        string_builder_append(builder, spoken_on_drive(text));
        return;
    }
    string_builder_append(builder, text);
}

static void describe_info(DiscoveryScreen *screen, int index, char *label, size_t capacity)
{
    StringBuilder builder = string_builder_make(label, capacity);
    string_builder_append(&builder, i18n_text(INFO[index]));
    if (index < 9) {
        /* A left-to-right mark keeps the number of a title in front, also after a Hebrew label. */
        string_builder_append(&builder, i18n_is_rtl() ? ": \xE2\x80\x8E" : ": ");
        append_info(screen, index, &builder);
    }
}

static uint32_t numeric_filter(const DiscoveryScreen *screen, int index)
{
    if (index == 3) {
        return screen->query.year_min;
    }
    if (index == 4) {
        return screen->query.year_max;
    }
    return (index == 5 ? screen->query.duration_min_ms : screen->query.duration_max_ms) / 60000;
}

static void describe_filter(const DiscoveryScreen *screen, int index, char *detail)
{
    const Library *library = screen->config.library;
    if (index == 0 && screen->query.artist != LIBRARY_NONE) {
        group_name(library, LIBRARY_ARTISTS, screen->query.artist, detail, DETAIL_BYTES);
    } else if (index == 1 && screen->query.album != LIBRARY_NONE) {
        library_shown_name(library, album_offset(library, screen->query.album), detail,
                           DETAIL_BYTES);
    } else if (index == 2 && screen->query.genre != LIBRARY_NONE) {
        group_name(library, LIBRARY_GENRES, screen->query.genre, detail, DETAIL_BYTES);
    } else if (index >= 3 && index <= 6 && numeric_filter(screen, index) != 0) {
        StringBuilder builder = string_builder_make(detail, DETAIL_BYTES);
        string_builder_append_unsigned(&builder, numeric_filter(screen, index));
    } else if (index == 7 && screen->required_tags != 0) {
        copy_text(detail, DETAIL_BYTES, CHECKED);
    } else {
        copy_text(detail, DETAIL_BYTES, i18n_text(STR_ANY));
    }
}

static void describe_tag(const DiscoveryScreen *screen, int index, char *label, char *detail)
{
    bool filter = screen->mode == DISCOVERY_TAG_FILTER;
    if (index == 0) {
        copy_text(label, ROW_BYTES, i18n_text(filter ? STR_DONE : STR_NEW_TAG));
        return;
    }
    uint8_t tag = tag_at(index - 1);
    const char *name = personal_tags_name(work.tag_store, tag);
    if (name != NULL) {
        copy_text(label, ROW_BYTES, name);
        uint32_t mask = filter ? screen->required_tags : work.track_mask;
        if ((mask & (1u << tag)) != 0) {
            copy_text(detail, DETAIL_BYTES, CHECKED);
        }
    }
}

static StringId group_action_label(const DiscoveryScreen *screen, uint8_t action)
{
    switch ((DiscoveryGroupAction)action) {
    case DISCOVERY_GROUP_PLAY_ALL:
        return STR_PLAY_ALL_ALBUMS;
    case DISCOVERY_GROUP_SHUFFLE_ALBUMS:
        return STR_SHUFFLE_ALL_ALBUMS;
    case DISCOVERY_GROUP_PLAY_LIST:
    case DISCOVERY_GROUP_PLAY_SCAN:
        return STR_PLAY;
    case DISCOVERY_GROUP_FAVORITE:
        return screen->config.favorites != NULL &&
                       favorites_store_contains_album(screen->config.favorites, screen->group_album)
                   ? STR_REMOVE_FROM_FAVORITE_PLAYLIST
                   : STR_ADD_TO_FAVORITE_PLAYLIST;
    case DISCOVERY_GROUP_OPTIONS:
        return STR_VIEW_OPTIONS;
    }
    return STR_PLAY;
}

static void describe_row(DiscoveryScreen *screen, int index, char *label, char *detail)
{
    switch (screen->mode) {
    case DISCOVERY_PICKER:
        describe_picker(screen, index, label);
        break;
    case DISCOVERY_INFO:
        describe_info(screen, index, label, ROW_BYTES);
        break;
    case DISCOVERY_FILTERS:
        copy_text(label, ROW_BYTES, i18n_text(FILTERS[index]));
        describe_filter(screen, index, detail);
        break;
    case DISCOVERY_SORT:
        copy_text(label, ROW_BYTES, i18n_text(SORTS[index]));
        if (index == 6) {
            copy_text(detail, DETAIL_BYTES,
                      i18n_text(screen->query.descending ? STR_DESCENDING : STR_ASCENDING));
        } else if (index == (int)screen->query.sort) {
            copy_text(detail, DETAIL_BYTES, CHECKED);
        }
        break;
    case DISCOVERY_OPTIONS:
        copy_text(label, ROW_BYTES, i18n_text(OPTIONS[index]));
        break;
    case DISCOVERY_GROUP_ACTIONS:
        copy_text(label, ROW_BYTES,
                  i18n_text(group_action_label(screen, screen->group_actions[index])));
        break;
    case DISCOVERY_ACTIONS:
        copy_text(label, ROW_BYTES, i18n_text(ACTIONS[index]));
        break;
    case DISCOVERY_TAGS:
    case DISCOVERY_TAG_FILTER:
        describe_tag(screen, index, label, detail);
        break;
    case DISCOVERY_TAG_ACTIONS:
        copy_text(label, ROW_BYTES, i18n_text(index == 0 ? STR_RENAME : STR_DELETE));
        break;
    case DISCOVERY_TAG_DELETE:
        copy_text(label, ROW_BYTES, i18n_text(index == 0 ? STR_KEEP_TAG : STR_DELETE));
        break;
    default:
        break;
    }
}

static bool read_results(const DiscoveryScreen *screen, uint16_t *tracks)
{
    int count = screen->mode == DISCOVERY_RESULTS ? row_count(screen) - work.first : 0;
    count = count < THEME_MAX_ROWS ? count : THEME_MAX_ROWS;
    return count > 0 &&
           library_view_read(&work.view, (uint16_t)work.first, (uint16_t)count, tracks);
}

static void refresh_rows(DiscoveryScreen *screen)
{
    if (screen->mode == DISCOVERY_EDITOR ||
        (work.first == screen->list.top && work.cached_mode == screen->mode)) {
        return;
    }
    work.first = screen->list.top;
    work.cached_mode = screen->mode;
    int count = row_count(screen);
    uint16_t tracks[THEME_MAX_ROWS];
    bool read = read_results(screen, tracks);
    for (int row = 0; row < THEME_MAX_ROWS; row++) {
        char *label = work.rows.labels[row];
        char *detail = work.rows.details[row];
        label[0] = detail[0] = 0;
        if (work.first + row >= count) {
            continue;
        }
        if (read) {
            describe_result(screen, tracks[row], label, detail);
        } else {
            describe_row(screen, work.first + row, label, detail);
        }
    }
}

static const char *row_label(const void *context, int index)
{
    const DiscoveryScreen *screen = context;
    int row = index - screen->list.top;
    if (screen->mode == DISCOVERY_INFO && index == 8) {
        return work.path;
    }
    return row >= 0 && row < THEME_MAX_ROWS ? work.rows.labels[row] : "";
}

static const char *row_detail(const void *context, int index)
{
    const DiscoveryScreen *screen = context;
    int row = index - screen->list.top;
    return row >= 0 && row < THEME_MAX_ROWS && work.rows.details[row][0] != 0
               ? work.rows.details[row]
               : NULL;
}

static bool row_opens(const void *context, int index)
{
    const DiscoveryScreen *screen = context;
    return screen->mode == DISCOVERY_OPTIONS || screen->mode == DISCOVERY_FILTERS ||
           screen->mode == DISCOVERY_ACTIONS ||
           (screen->mode == DISCOVERY_GROUP_ACTIONS && index >= 0 &&
            index < screen->group_action_count &&
            screen->group_actions[index] == DISCOVERY_GROUP_OPTIONS) ||
           (screen->mode == DISCOVERY_INFO && index >= 9) ||
           (screen->mode == DISCOVERY_TAGS && (index == 0 || screen->info_track == LIBRARY_NONE));
}

static void remember_selection(DiscoveryScreen *screen)
{
    if (screen->mode == DISCOVERY_RESULTS && work.view.state == LIBRARY_VIEW_READY &&
        !work.restoring) {
        screen->selected_track = selected_track(screen);
        screen->play_position = (uint16_t)screen->list.selected;
    }
}

static void results(DiscoveryScreen *screen, bool rebuild)
{
    screen->options_external = false;
    show_mode(screen, DISCOVERY_RESULTS);
    if (rebuild) {
        begin_view(screen);
    } else {
        list_view_select(&screen->list, screen->play_position, screen->now_ms);
        work.first = -1;
    }
}

static void apply_choice(DiscoveryScreen *screen)
{
    screen->group_play = false;
    results(screen, true);
}

static void begin_editor(DiscoveryScreen *screen, uint8_t kind, const char *text)
{
    screen->previous_mode = screen->mode;
    screen->editor_external = false;
    screen->edit_kind = kind;
    discovery_text_begin(&screen->editor, text, kind >= EDIT_MIN_YEAR && kind <= EDIT_MAX_DURATION);
    show_mode(screen, DISCOVERY_EDITOR);
}

static void prepare_info(DiscoveryScreen *screen)
{
    describe_info(screen, 8, work.path, sizeof work.path);
}

static void open_info(DiscoveryScreen *screen, uint16_t track)
{
    screen->info_track = track;
    show_mode(screen, DISCOVERY_INFO);
    prepare_info(screen);
}

static void leave_info(DiscoveryScreen *screen)
{
    screen->info_external = false;
    screen->info_track = screen->return_track;
    if (screen->return_mode == DISCOVERY_RESULTS) {
        results(screen, false);
    } else {
        show_mode(screen, (DiscoveryMode)screen->return_mode);
        prepare_info(screen);
    }
}

static void open_tags(DiscoveryScreen *screen)
{
    work.mask_known = screen->info_track == LIBRARY_NONE;
    work.track_mask = 0;
    if (screen->info_track != LIBRARY_NONE && !tags_busy()) {
        if (!personal_tags_mask(work.tag_store, screen->info_track, &work.track_mask)) {
            notice(screen, STR_TAG_SAVE_FAILED, DISCOVERY_INFO);
            return;
        }
        work.mask_known = true;
    }
    show_mode(screen, DISCOVERY_TAGS);
}

static void begin_tag_change(DiscoveryScreen *screen, PersonalTagChange change)
{
    if (!personal_tags_change(work.tag_store, change)) {
        notice(screen, STR_TAG_SAVE_FAILED, DISCOVERY_TAGS);
    } else {
        screen->saving_tags = true;
        work.mask_known = false;
        work.remove_tag = change.operation == PERSONAL_TAG_DELETE;
    }
}

static void edit_new_tag(DiscoveryScreen *screen)
{
    for (uint8_t tag = 0; tag < PERSONAL_TAG_LIMIT; tag++) {
        if (personal_tags_name(work.tag_store, tag) == NULL) {
            screen->tag = tag;
            begin_editor(screen, EDIT_TAG_CREATE, "");
            return;
        }
    }
    notice(screen, STR_TAG_SAVE_FAILED, DISCOVERY_TAGS);
}

static void choose_filter(DiscoveryScreen *screen, int index)
{
    if (index < 3) {
        screen->picker_kind = (uint8_t)index;
        show_mode(screen, DISCOVERY_PICKER);
    } else if (index == 7) {
        show_mode(screen, DISCOVERY_TAG_FILTER);
    } else {
        char text[16] = "";
        uint32_t value = numeric_filter(screen, index);
        if (value != 0) {
            StringBuilder builder = string_builder_make(text, sizeof text);
            string_builder_append_unsigned(&builder, value);
        }
        begin_editor(screen, (uint8_t)(index - 2), text);
    }
}

static void choose_picker(DiscoveryScreen *screen, int index)
{
    uint16_t id = index == 0 ? LIBRARY_NONE : (uint16_t)(index - 1);
    if (screen->picker_kind == PICK_ARTIST) {
        screen->query.artist = id;
    } else if (screen->picker_kind == PICK_ALBUM) {
        screen->query.album = id;
    } else {
        screen->query.genre = id;
    }
    show_mode(screen, DISCOVERY_FILTERS);
}

static void open_filters(DiscoveryScreen *screen)
{
    const LibraryViewConfig *query = &screen->query;
    screen->filters_before = (DiscoveryFilterSelection){
        .required_tags = screen->required_tags,
        .duration_min_ms = query->duration_min_ms,
        .duration_max_ms = query->duration_max_ms,
        .artist = query->artist,
        .album = query->album,
        .genre = query->genre,
        .year_min = query->year_min,
        .year_max = query->year_max,
    };
    show_mode(screen, DISCOVERY_FILTERS);
}

static bool filters_changed(const DiscoveryScreen *screen)
{
    const LibraryViewConfig *query = &screen->query;
    const DiscoveryFilterSelection *before = &screen->filters_before;
    return screen->required_tags != before->required_tags || query->artist != before->artist ||
           query->album != before->album || query->genre != before->genre ||
           query->year_min != before->year_min || query->year_max != before->year_max ||
           query->duration_min_ms != before->duration_min_ms ||
           query->duration_max_ms != before->duration_max_ms;
}

static void choose_options(DiscoveryScreen *screen, int index)
{
    if (index == 0) {
        begin_editor(screen, EDIT_QUERY, screen->query.text);
    } else if (index == 1) {
        show_mode(screen, DISCOVERY_SORT);
    } else if (index == 2) {
        open_filters(screen);
    } else {
        if (index == 3) {
            BrowseQuery source = screen->query.source;
            screen->query = library_view_defaults();
            screen->query.source = source;
            screen->required_tags = 0;
        } else {
            screen->query.text[0] = 0;
        }
        apply_choice(screen);
    }
}

static void queue_selected(DiscoveryScreen *screen, bool next)
{
    if (screen->config.player == NULL) {
        return;
    }
    PlayerUpNextResult result =
        next ? player_play_next(screen->config.player, screen->info_track)
             : player_add_to_up_next(screen->config.player, screen->info_track);
    if (screen->mode != DISCOVERY_INFO || !screen->info_external) {
        results(screen, false);
    }
    toast_show(&work.toast, i18n_text(browse_up_next_message(result, next)), screen->now_ms);
}

static void choose_tag(DiscoveryScreen *screen, int index)
{
    if (index == 0) {
        if (screen->mode == DISCOVERY_TAG_FILTER) {
            show_mode(screen, DISCOVERY_FILTERS);
        } else {
            edit_new_tag(screen);
        }
        return;
    }
    uint8_t tag = tag_at(index - 1);
    if (tag >= PERSONAL_TAG_LIMIT) {
        return;
    }
    if (screen->mode == DISCOVERY_TAG_FILTER) {
        discovery_preferences_validate_tags(screen, work.tag_store);
        screen->required_tags ^= 1u << tag;
        work.first = -1;
    } else if (screen->info_track == LIBRARY_NONE) {
        screen->tag = tag;
        show_mode(screen, DISCOVERY_TAG_ACTIONS);
    } else {
        begin_tag_change(screen, (PersonalTagChange){.operation = PERSONAL_TAG_ASSIGN,
                                                     .track = screen->info_track,
                                                     .mask = work.track_mask ^ (1u << tag)});
    }
}

static ScreenAction play_group_list(DiscoveryScreen *screen)
{
    Player *player = screen->config.player;
    if (player == NULL) {
        return screen_action_pop();
    }
    BrowseQuery source = screen->group_query;
    if (source.kind == BROWSE_PLAYLIST_TRACKS && screen->config.scope_title != NULL &&
        discovery_tune(player, source, screen->config.scope_title)) {
        return screen->config.now_playing != NULL
                   ? screen_action_replace(screen->config.now_playing)
                   : screen_action_pop();
    }
    uint32_t count = browse_count(screen->config.library, source);
    if (count == 0) {
        if (screen->config.toast != NULL) {
            toast_show(screen->config.toast,
                       i18n_text(source.kind == BROWSE_FOLDER_TREE ? STR_NO_SONGS_IN_FOLDER
                                                                   : STR_NOTHING_HERE),
                       screen->now_ms);
        }
        return screen_action_pop();
    }
    bool shuffled = player_status(player).shuffle == SHUFFLE_SONGS;
    Random pick = random_seeded(hal_clock_microseconds());
    uint32_t position = shuffled ? random_next(&pick) % count : 0;
    PlayerListStart start = {.source = source, .position = position, .seed = random_next(&pick)};
    if (!player_play_from(player, start)) {
        return screen_action_pop();
    }
    return screen->config.now_playing != NULL ? screen_action_replace(screen->config.now_playing)
                                              : screen_action_pop();
}

static ScreenAction toggle_group_favorite(DiscoveryScreen *screen)
{
    if (screen->config.favorites != NULL && screen->group_album != LIBRARY_NONE) {
        FavoriteResult result =
            favorites_store_toggle_album(screen->config.favorites, screen->group_album);
        if (screen->config.toast != NULL) {
            toast_show(screen->config.toast, favorites_store_message(result), screen->now_ms);
        }
    }
    return screen_action_pop();
}

static ScreenAction choose_group_action(DiscoveryScreen *screen, int index)
{
    if (index < 0 || index >= screen->group_action_count) {
        return screen_action_none();
    }
    switch ((DiscoveryGroupAction)screen->group_actions[index]) {
    case DISCOVERY_GROUP_PLAY_ALL:
    case DISCOVERY_GROUP_SHUFFLE_ALBUMS:
        screen->query.source = screen->group_query;
        screen->shuffle_albums = screen->group_actions[index] == DISCOVERY_GROUP_SHUFFLE_ALBUMS;
        screen->play_position = 0;
        screen->request = DISCOVERY_REQUEST_ALBUMS;
        return screen_action_none();
    case DISCOVERY_GROUP_PLAY_LIST:
        return play_group_list(screen);
    case DISCOVERY_GROUP_PLAY_SCAN:
        screen->query = library_view_defaults();
        screen->required_tags = 0;
        screen->group_play = true;
        discovery_screen_open(screen, screen->group_query, false);
        screen->auto_play = true;
        return screen_action_none();
    case DISCOVERY_GROUP_FAVORITE:
        return toggle_group_favorite(screen);
    case DISCOVERY_GROUP_OPTIONS:
        if (screen->config.open_group_options != NULL) {
            screen->config.open_group_options(screen);
        }
        return screen_action_none();
    }
    return screen_action_none();
}

static ScreenAction choose_row(DiscoveryScreen *screen, int index)
{
    switch (screen->mode) {
    case DISCOVERY_GROUP_ACTIONS:
        return choose_group_action(screen, index);
    case DISCOVERY_RESULTS:
        if (work.view.state == LIBRARY_VIEW_READY && work.view.count != 0 && !busy_view()) {
            remember_selection(screen);
            screen->play_position = (uint16_t)index;
            screen->request = DISCOVERY_REQUEST_PLAY;
        }
        break;
    case DISCOVERY_OPTIONS:
        choose_options(screen, index);
        break;
    case DISCOVERY_SORT:
        if (index == 6) {
            screen->query.descending = !screen->query.descending;
        } else {
            screen->query.sort = (LibraryViewSort)index;
        }
        apply_choice(screen);
        break;
    case DISCOVERY_FILTERS:
        choose_filter(screen, index);
        break;
    case DISCOVERY_PICKER:
        choose_picker(screen, index);
        break;
    case DISCOVERY_INFO:
        if (index == 9) {
            open_tags(screen);
        } else if (index == 10) {
            queue_selected(screen, true);
        }
        break;
    case DISCOVERY_TAGS:
    case DISCOVERY_TAG_FILTER:
        choose_tag(screen, index);
        break;
    case DISCOVERY_TAG_ACTIONS:
        if (index == 0) {
            begin_editor(screen, EDIT_TAG_RENAME, personal_tags_name(work.tag_store, screen->tag));
        } else {
            show_mode(screen, DISCOVERY_TAG_DELETE);
        }
        break;
    case DISCOVERY_TAG_DELETE:
        if (index == 0) {
            show_mode(screen, DISCOVERY_TAGS);
        } else {
            begin_tag_change(
                screen, (PersonalTagChange){.operation = PERSONAL_TAG_DELETE, .tag = screen->tag});
        }
        break;
    case DISCOVERY_ACTIONS:
        if (index < 2) {
            queue_selected(screen, index == 0);
        } else if (index == 2) {
            open_info(screen, screen->info_track);
        } else {
            open_tags(screen);
        }
        break;
    default:
        break;
    }
    return screen_action_none();
}

static void finish_editor(DiscoveryScreen *screen)
{
    if (screen->edit_kind == EDIT_QUERY) {
        copy_text(screen->query.text, sizeof screen->query.text, screen->editor.text);
        apply_choice(screen);
        return;
    }
    if (screen->edit_kind >= EDIT_TAG_CREATE) {
        PersonalTagOperation operation =
            screen->edit_kind == EDIT_TAG_CREATE ? PERSONAL_TAG_CREATE : PERSONAL_TAG_RENAME;
        begin_tag_change(screen, (PersonalTagChange){.operation = operation,
                                                     .tag = screen->tag,
                                                     .name = screen->editor.text});
        return;
    }
    uint32_t number;
    bool year = screen->edit_kind <= EDIT_MAX_YEAR;
    if (!discovery_text_number(&screen->editor, year ? UINT16_MAX : UINT32_MAX / 60000, &number)) {
        notice(screen, STR_ENTER_NUMBER, DISCOVERY_FILTERS);
        return;
    }
    if (screen->edit_kind == EDIT_MIN_YEAR) {
        screen->query.year_min = (uint16_t)number;
    } else if (screen->edit_kind == EDIT_MAX_YEAR) {
        screen->query.year_max = (uint16_t)number;
    } else if (screen->edit_kind == EDIT_MIN_DURATION) {
        screen->query.duration_min_ms = number * 60000;
    } else {
        screen->query.duration_max_ms = number * 60000;
    }
    show_mode(screen, DISCOVERY_FILTERS);
}

static ScreenAction back(DiscoveryScreen *screen)
{
    if (screen->request != DISCOVERY_REQUEST_NONE) {
        screen->request = DISCOVERY_REQUEST_CANCEL_PLAY;
    } else if (screen->saving_tags) {
        personal_tags_cancel(work.tag_store);
        screen->saving_tags = false;
        show_mode(screen, DISCOVERY_TAGS);
    } else if (screen->mode == DISCOVERY_RESULTS) {
        if (busy_view()) {
            library_view_cancel(&work.view);
        } else {
            return screen_action_pop();
        }
        work.pending_search = work.restoring = false;
    } else if (screen->mode == DISCOVERY_EDITOR) {
        if (screen->editor_external) {
            return screen_action_pop();
        }
        show_mode(screen, (DiscoveryMode)screen->previous_mode);
    } else if (screen->mode == DISCOVERY_INFO && screen->info_external) {
        leave_info(screen);
        return screen_action_pop();
    } else if (screen->mode == DISCOVERY_OPTIONS) {
        if (screen->options_external) {
            return screen_action_pop();
        }
        results(screen, work.view.state == LIBRARY_VIEW_IDLE && !work.pending_search);
    } else if (screen->mode == DISCOVERY_INFO || screen->mode == DISCOVERY_ACTIONS) {
        results(screen, work.view.state != LIBRARY_VIEW_READY);
    } else if (screen->mode == DISCOVERY_TAGS && screen->info_track == LIBRARY_NONE) {
        return screen_action_pop();
    } else if (screen->mode == DISCOVERY_TAGS) {
        show_mode(screen, DISCOVERY_INFO);
        prepare_info(screen);
    } else if (screen->mode == DISCOVERY_NOTICE) {
        if (screen->previous_mode == DISCOVERY_RESULTS) {
            results(screen, false);
        } else {
            show_mode(screen, (DiscoveryMode)screen->previous_mode);
        }
    } else if (screen->mode == DISCOVERY_FILTERS) {
        if (filters_changed(screen)) {
            apply_choice(screen);
        } else {
            show_mode(screen, DISCOVERY_OPTIONS);
        }
    } else if (screen->mode == DISCOVERY_TAG_ACTIONS || screen->mode == DISCOVERY_TAG_DELETE) {
        show_mode(screen, DISCOVERY_TAGS);
    } else if (screen->mode == DISCOVERY_TAG_FILTER || screen->mode == DISCOVERY_PICKER) {
        show_mode(screen, DISCOVERY_FILTERS);
    } else {
        show_mode(screen, DISCOVERY_OPTIONS);
    }
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    DiscoveryScreen *screen = context;
    ensure_work(screen);
    screen->now_ms = now_ms;
    Navigation navigation = navigation_from_key(event);
    if (navigation.intent == NAVIGATION_HOME) {
        discovery_screen_cancel(screen);
        return screen_action_pop_to_root();
    }
    if (navigation.intent == NAVIGATION_BACK) {
        if (screen->mode == DISCOVERY_GROUP_ACTIONS) {
            discovery_screen_cancel(screen);
            return screen_action_pop();
        }
        return back(screen);
    }
    if (screen->request != DISCOVERY_REQUEST_NONE || screen->saving_tags ||
        (tags_busy() && (screen->mode == DISCOVERY_TAGS || screen->mode == DISCOVERY_TAG_FILTER))) {
        return screen_action_none();
    }
    if (screen->mode == DISCOVERY_EDITOR) {
        if (event.key == KEY_PLAY && event.gesture == KEY_GESTURE_LONG_PRESS) {
            finish_editor(screen);
        } else {
            discovery_text_key(&screen->editor, event);
            if (event.gesture == KEY_GESTURE_PRESS &&
                (event.key == KEY_PLAY || event.key == KEY_MENU)) {
                reset_preview(screen);
            }
        }
    } else if (event.key == KEY_MENU && screen->mode == DISCOVERY_RESULTS) {
        if (BOARD_INPUT_HAS_WHEEL || event.gesture == KEY_GESTURE_LONG_PRESS) {
            remember_selection(screen);
            show_mode(screen, DISCOVERY_OPTIONS);
        } else if (event.gesture == KEY_GESTURE_PRESS && screen->config.player != NULL &&
                   screen->config.player->has_track) {
            return screen_action_push(screen->config.now_playing);
        }
    } else if (navigation.intent == NAVIGATION_NEXT || navigation.intent == NAVIGATION_PREVIOUS) {
        int direction = navigation.intent == NAVIGATION_NEXT ? 1 : -1;
        if (navigation.repeated) {
            work.hold_file =
                screen->mode == DISCOVERY_RESULTS && screen->config.scratch.read == NULL;
            list_view_keep_scrolling(&screen->list, direction, now_ms);
            close_work_file();
        } else {
            list_view_start_scroll(&screen->list, direction, !event.wheel, now_ms);
        }
    } else if (navigation.intent == NAVIGATION_SELECT && row_count(screen) != 0) {
        return choose_row(screen, screen->list.selected);
    } else if (navigation.intent == NAVIGATION_OPTIONS) {
        if (screen->mode == DISCOVERY_RESULTS && work.view.state == LIBRARY_VIEW_READY) {
            remember_selection(screen);
            screen->info_track = selected_track(screen);
            show_mode(screen, DISCOVERY_ACTIONS);
        } else if (screen->mode == DISCOVERY_TAGS && screen->list.selected > 0) {
            screen->tag = tag_at(screen->list.selected - 1);
            show_mode(screen, DISCOVERY_TAG_ACTIONS);
        }
    }
    return screen_action_none();
}

static void restore_selection(DiscoveryScreen *screen)
{
    uint16_t tracks[LIBRARY_VIEW_PAGE_TRACKS];
    uint32_t remaining = work.view.count - work.restore_first;
    uint16_t count =
        remaining > LIBRARY_VIEW_PAGE_TRACKS ? LIBRARY_VIEW_PAGE_TRACKS : (uint16_t)remaining;
    if (count == 0 || !library_view_read(&work.view, (uint16_t)work.restore_first, count, tracks)) {
        work.restoring = false;
        return;
    }
    for (uint16_t index = 0; index < count; index++) {
        if (tracks[index] == screen->selected_track) {
            list_view_select(&screen->list, (int)(work.restore_first + index), screen->now_ms);
            work.restoring = false;
            break;
        }
    }
    work.restore_first += count;
    if (work.restore_first == work.view.count) {
        work.restoring = false;
    }
}

static void update_tags(DiscoveryScreen *screen)
{
    bool was_busy = tags_busy();
    if (was_busy) {
        personal_tags_step(work.tag_store);
    }
    if (was_busy && !tags_busy()) {
        work.first = -1;
    }
    if (screen->saving_tags && !tags_busy()) {
        screen->saving_tags = false;
        if (work.tag_store->result != STORE_DONE) {
            notice(screen, STR_TAG_SAVE_FAILED, DISCOVERY_TAGS);
        } else {
            if (work.remove_tag) {
                screen->required_tags &= ~(1u << screen->tag);
            }
            show_mode(screen, DISCOVERY_TAGS);
        }
    }
    if (screen->mode == DISCOVERY_TAGS && !tags_busy() && !work.mask_known &&
        screen->info_track != LIBRARY_NONE) {
        if (!personal_tags_mask(work.tag_store, screen->info_track, &work.track_mask)) {
            notice(screen, STR_TAG_SAVE_FAILED, DISCOVERY_INFO);
        } else {
            work.mask_known = true;
        }
        work.first = -1;
    }
}

static bool step_view(DiscoveryScreen *screen)
{
    work.hold_file = screen->config.scratch.read == NULL;
    uint32_t started = hal_clock_microseconds();
    for (unsigned step = 0; step < WORK_STEPS && busy_view(); step++) {
        library_view_step(&work.view);
        hal_audio_service();
        if (deadline_elapsed(hal_clock_microseconds(), started, WORK_BUDGET_US)) {
            break;
        }
    }
    close_work_file();
    if (work.view.state != LIBRARY_VIEW_READY) {
        return false;
    }
    work.restore_first = 0;
    work.restoring = screen->selected_track != LIBRARY_NONE;
    fit(screen);
    work.first = -1;
    return true;
}

static bool searching(const DiscoveryScreen *screen)
{
    return screen->mode == DISCOVERY_RESULTS && busy_view();
}

static int working_shape(const DiscoveryScreen *screen)
{
    bool tags = screen->mode == DISCOVERY_TAGS || screen->mode == DISCOVERY_TAG_FILTER;
    if (screen->mode == DISCOVERY_EDITOR) {
        return -1;
    }
    if (screen->saving_tags) {
        return WIRE_SHAPE_CASSETTE;
    }
    if (screen->request != DISCOVERY_REQUEST_NONE || searching(screen)) {
        return WIRE_SHAPE_DISC;
    }
    return tags && tags_busy() ? WIRE_SHAPE_ICOSAHEDRON : -1;
}

static void follow_motion(DiscoveryScreen *screen, uint32_t now_ms)
{
    WireMotion *motion = screen->config.motion;
    int shape = working_shape(screen);
    if (shape < 0) {
        wire_motion_end(motion, screen);
        return;
    }
    wire_motion_run(motion, screen, (WireShape)shape, now_ms);
    if (screen->request == DISCOVERY_REQUEST_NONE && searching(screen)) {
        wire_motion_progress(motion, work.view.scanned, work.view.total);
    }
}

static LibraryViewAcceptance preview_match(void *context, uint16_t track,
                                           const LibraryTrack *record)
{
    LibraryViewAcceptance accepted = accept_filters(context, track, record);
    if (accepted != LIBRARY_VIEW_ACCEPT) {
        return accepted;
    }
    const DiscoveryScreen *screen = context;
    if (!library_shown_title(screen->config.library, record, work.preview.title, ROW_BYTES)) {
        return LIBRARY_VIEW_ACCEPT_FAILED;
    }
    return LIBRARY_VIEW_ACCEPT;
}

static bool preview_no_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    (void)context;
    (void)offset;
    (void)bytes;
    (void)length;
    return false;
}

static void step_preview(DiscoveryScreen *screen)
{
    LibraryView *view = &work.preview.view;
    if (screen->editor.text[0] == 0 || tags_busy() ||
        screen->query.source.kind == BROWSE_FOLDER_TREE ||
        (view->state != LIBRARY_VIEW_IDLE &&
         (view->state != LIBRARY_VIEW_SCANNING || view->count)) ||
        !deadline_elapsed(screen->now_ms, work.preview.edited_ms, PREVIEW_DELAY_MS)) {
        return;
    }
    uint32_t started = hal_clock_microseconds();
    if (view->state == LIBRARY_VIEW_IDLE) {
        LibraryViewConfig query = screen->query;
        query.accept = preview_match;
        query.context = screen;
        query.first_match = true;
        copy_text(query.text, sizeof query.text, screen->editor.text);
        BuilderScratch scratch = {file_read, preview_no_write, NULL, LIBRARY_VIEW_WORK_BYTES};
        library_view_begin(view, screen->config.library, &query, scratch);
    }
    for (int step = 0;
         step < PREVIEW_STEPS && view->state == LIBRARY_VIEW_SCANNING && view->count == 0; step++) {
        library_view_step(view);
        hal_audio_service();
        if (deadline_elapsed(hal_clock_microseconds(), started, PREVIEW_BUDGET_US)) {
            break;
        }
    }
    if (view->state == LIBRARY_VIEW_SCANNING && view->count == 0 &&
        view->scanned >= PREVIEW_TRACKS) {
        library_view_cancel(view);
    }
}

static bool editing_query(const DiscoveryScreen *screen)
{
    return screen->mode == DISCOVERY_EDITOR && screen->edit_kind == EDIT_QUERY;
}

static void follow_changes(DiscoveryScreen *screen, uint32_t now_ms)
{
    const LibraryView *view = screen->mode == DISCOVERY_EDITOR ? &work.preview.view : &work.view;
    uint32_t stamp = screen->mode | (uint32_t)view->state << 4 | (uint32_t)screen->request << 8 |
                     (uint32_t)(view->count != 0) << 10 | (uint32_t)busy_view() << 11 |
                     (uint32_t)tags_busy() << 12 | (uint32_t)work.toast.visible << 13;
    bool changed = list_view_section_ended(&screen->list, now_ms) || stamp != work.stamp;
    work.stamp = stamp;
    Screen *screens[] = {&screen->screen, &screen->info_screen};
    for (int index = 0; index < 2; index++) {
        screens[index]->rests = working_shape(screen) < 0;
        screens[index]->redraw |= changed;
    }
}

static void update(void *context, uint32_t now_ms)
{
    DiscoveryScreen *screen = context;
    screen->now_ms = now_ms;
    toast_update(&work.toast, now_ms);
    discovery_screen_reload(screen);
    update_tags(screen);
    if (editing_query(screen)) {
        step_preview(screen);
    }
    if (work.pending_search && !tags_busy()) {
        begin_view(screen);
    }
    if (!editing_query(screen) &&
        (work.view.state == LIBRARY_VIEW_SCANNING || work.view.state == LIBRARY_VIEW_SORTING)) {
        step_view(screen);
    }
    if (work.restoring && screen->mode == DISCOVERY_RESULTS) {
        restore_selection(screen);
    }
    refresh_rows(screen);
    follow_motion(screen, now_ms);
    follow_changes(screen, now_ms);
    hal_audio_service();
}

static void enter(void *context, uint32_t now_ms)
{
    DiscoveryScreen *screen = context;
    bool missing = work.owner != screen;
    screen->now_ms = now_ms;
    ensure_work(screen);
    if (missing && screen->mode == DISCOVERY_RESULTS) {
        begin_view(screen);
    } else if (missing && screen->mode == DISCOVERY_INFO) {
        prepare_info(screen);
    }
    fit(screen);
    refresh_rows(screen);
}

static void enter_results(void *context, uint32_t now_ms)
{
    DiscoveryScreen *screen = context;
    if (screen->info_external) {
        leave_info(screen);
    }
    enter(context, now_ms);
}

static const char *state_message(void)
{
    if (work.view.state == LIBRARY_VIEW_CANCELLED) {
        return i18n_text(STR_SEARCH_CANCELLED);
    }
    if (busy_view()) {
        return i18n_text(STR_SEARCHING_MUSIC);
    }
    return i18n_text(work.view.state == LIBRARY_VIEW_READY ? STR_NO_MATCHES : STR_SEARCH_FAILED);
}

static void draw_working(const DiscoveryScreen *screen, Canvas *canvas, Rect area, const char *text)
{
    MessageConfig config = {.message = text,
                            .theme = screen->config.theme,
                            .motion = working_shape(screen) >= 0 ? screen->config.motion : NULL};
    message_draw_working(canvas, area, &config);
}

static void draw(void *context, Canvas *canvas)
{
    DiscoveryScreen *screen = context;
    const Theme *theme = screen->config.theme;
    Rect area = theme_content_area(theme);
    canvas_fill_rect(canvas, area, theme->colors.background);
    header_draw(canvas, theme, screen->screen.title);
    if (screen->mode == DISCOVERY_EDITOR) {
        discovery_draw_editor(screen, canvas, editing_query(screen) ? &work.preview.view : NULL,
                              work.preview.title);
        return;
    }
    if (screen->request != DISCOVERY_REQUEST_NONE || screen->saving_tags) {
        draw_working(screen, canvas, area,
                     i18n_text(screen->saving_tags ? STR_SAVING_TAGS : STR_DISCOVERY_PREPARING));
        return;
    }
    if (screen->mode == DISCOVERY_NOTICE) {
        message_draw(canvas, theme, area, i18n_text(work.notice));
        return;
    }
    if (screen->mode == DISCOVERY_RESULTS) {
        discovery_draw_summary(screen, canvas, area, &work.view);
        if (busy_view() || work.view.state != LIBRARY_VIEW_READY || work.view.count == 0) {
            draw_working(screen, canvas, list_area(screen), state_message());
        } else {
            list_view_draw(&screen->list, canvas, list_area(screen), screen->now_ms);
        }
#if !BOARD_INPUT_HAS_WHEEL
        const FooterHint hint[] = {{FOOTER_KEY_HOLD_MENU, STR_VIEW_OPTIONS}};
        FooterHints footer = {.items = hint, .count = 1, .align = FOOTER_ALIGN_START};
        footer_hints_draw(canvas, theme, footer_hints_area(theme, area, footer), footer);
#endif
        toast_draw(&work.toast, canvas, theme);
        return;
    }
    if ((screen->mode == DISCOVERY_TAGS || screen->mode == DISCOVERY_TAG_FILTER) && tags_busy()) {
        draw_working(screen, canvas, area, i18n_text(STR_LOADING_TAGS));
    } else {
        list_view_draw(&screen->list, canvas, area, screen->now_ms);
    }
    if (screen->mode == DISCOVERY_INFO) {
        toast_draw(&work.toast, canvas, theme);
    }
}

Screen *discovery_screen_init(DiscoveryScreen *screen, DiscoveryScreenConfig config)
{
    *screen = (DiscoveryScreen){.config = config,
                                .selected_track = LIBRARY_NONE,
                                .info_track = LIBRARY_NONE,
                                .group_album = LIBRARY_NONE};
    screen->query = library_view_defaults();
    if (work.owner == screen) {
        close_work_file();
        work.owner = NULL;
    }
    screen->model = (ListModel){.context = screen,
                                .count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .opens = row_opens,
                                .detail_below = true,
                                .section = row_section,
                                .sections = row_sections};
    screen->screen = (Screen){.title = i18n_text(STR_SEARCH_RESULTS),
                              .context = screen,
                              .keys = SCREEN_KEYS_ALL,
                              .stays_on_wake = true,
                              .enter = enter,
#if BOARD_INPUT_HAS_WHEEL
                              .wheel_back = true,
#endif
                              .handle_key = handle_key,
                              .update = update,
                              .draw = draw};
    screen->info_screen = screen->screen;
    screen->screen.enter = enter_results;
    ensure_work(screen);
    screen->initialized = true;
    show_mode(screen, DISCOVERY_RESULTS);
    return &screen->screen;
}

void discovery_screen_reload(DiscoveryScreen *screen)
{
    if (work.owner == screen || !screen->initialized) {
        return;
    }
    ensure_work(screen);
    if (screen->mode == DISCOVERY_RESULTS) {
        begin_view(screen);
    }
}

static void open_scope(DiscoveryScreen *screen, BrowseQuery source)
{
    ensure_work(screen);
    screen->query.source = source;
    screen->info_external = false;
    screen->options_external = false;
    screen->auto_play = false;
    screen->saving_tags = false;
    screen->request = DISCOVERY_REQUEST_NONE;
    screen->destination = NULL;
}

Screen *discovery_screen_open(DiscoveryScreen *screen, BrowseQuery source, bool edit_search)
{
    open_scope(screen, source);
    show_mode(screen, DISCOVERY_RESULTS);
    if (edit_search) {
        begin_editor(screen, EDIT_QUERY, screen->query.text);
        screen->editor_external = true;
    } else {
        begin_view(screen);
    }
    screen->initialized = true;
    return &screen->screen;
}

Screen *discovery_screen_group_actions(DiscoveryScreen *screen, DiscoveryGroupMenu menu)
{
    discovery_screen_cancel(screen);
    ensure_work(screen);
    uint8_t count =
        menu.count <= DISCOVERY_GROUP_ACTION_LIMIT ? menu.count : DISCOVERY_GROUP_ACTION_LIMIT;
    screen->group_query = menu.query;
    screen->group_album = menu.album;
    screen->group_action_count = count;
    for (uint8_t index = 0; index < count; index++) {
        screen->group_actions[index] = menu.actions[index];
    }
    screen->info_external = false;
    screen->options_external = false;
    screen->auto_play = false;
    screen->saving_tags = false;
    screen->request = DISCOVERY_REQUEST_NONE;
    screen->destination = NULL;
    show_mode(screen, DISCOVERY_GROUP_ACTIONS);
    return &screen->screen;
}

Screen *discovery_screen_albums(DiscoveryScreen *screen, BrowseQuery source)
{
    DiscoveryGroupMenu menu = {
        .query = source,
        .album = LIBRARY_NONE,
        .actions = {DISCOVERY_GROUP_PLAY_ALL, DISCOVERY_GROUP_SHUFFLE_ALBUMS},
        .count = 2};
    return discovery_screen_group_actions(screen, menu);
}

Screen *discovery_screen_options(DiscoveryScreen *screen, BrowseQuery source)
{
    discovery_screen_cancel(screen);
    open_scope(screen, source);
    work.view.state = LIBRARY_VIEW_IDLE;
    screen->options_external = true;
    show_mode(screen, DISCOVERY_OPTIONS);
    return &screen->screen;
}

void discovery_screen_restore_preferences(DiscoveryScreen *screen)
{
    if (screen->group_play) {
        screen->group_play = false;
        ensure_work(screen);
        discovery_preferences_load(screen, work.tag_store);
    }
}

Screen *discovery_screen_info(DiscoveryScreen *screen, uint16_t track)
{
    ensure_work(screen);
    if (!screen->info_external) {
        screen->return_mode = screen->mode;
        screen->return_track = screen->info_track;
    }
    screen->info_external = true;
    open_info(screen, track);
    return &screen->info_screen;
}

Screen *discovery_screen_tags(DiscoveryScreen *screen, uint16_t track)
{
    discovery_screen_info(screen, track);
    open_tags(screen);
    return &screen->info_screen;
}

TrackOrderSource discovery_screen_order(DiscoveryScreen *screen)
{
    if (work.owner != screen || work.view.state != LIBRARY_VIEW_READY || busy_view()) {
        return (TrackOrderSource){0};
    }
    return (TrackOrderSource){library_view_source_read, &work.view, work.view.count};
}

void discovery_screen_playback_done(DiscoveryScreen *screen, bool success)
{
    bool cancelled = screen->request == DISCOVERY_REQUEST_CANCEL_PLAY;
    screen->request = DISCOVERY_REQUEST_NONE;
    if (!success && !cancelled) {
        notice(screen, STR_QUEUE_SAVE_FAILED,
               screen->mode == DISCOVERY_GROUP_ACTIONS ? DISCOVERY_GROUP_ACTIONS
                                                       : DISCOVERY_RESULTS);
    }
}

void discovery_screen_cancel(DiscoveryScreen *screen)
{
    if (work.owner == screen) {
        close_work_file();
        if (busy_view() && !work.restoring) {
            library_view_cancel(&work.view);
        }
        if (screen->saving_tags) {
            personal_tags_cancel(work.tag_store);
        }
        work.pending_search = work.restoring = false;
    }
    screen->saving_tags = false;
    if (screen->request != DISCOVERY_REQUEST_NONE) {
        screen->request = DISCOVERY_REQUEST_CANCEL_PLAY;
    }
    screen->destination = NULL;
}

LibraryViewState discovery_screen_state(const DiscoveryScreen *screen)
{
    return work.owner != screen  ? LIBRARY_VIEW_IDLE
           : work.pending_search ? LIBRARY_VIEW_SCANNING
                                 : work.view.state;
}
