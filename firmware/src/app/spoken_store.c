#include "spoken_store.h"

#include "core/format.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/storage.h"

const char SPOKEN_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/bookmarks.bin";

enum {
    TIME_CAPACITY = 16,
    DETAIL_CAPACITY = 48
};

static bool track_path(const Library *library, uint16_t track, LibraryTrack *record, char *path)
{
    return library_read_track(library, track, record) &&
           library_read_string(library, record->path, path, PLAYER_PATH_CAPACITY);
}

void spoken_store_load(SpokenStore *store, const Library *library)
{
    store->library = library;
    store->follow = (SpokenFollow){.known = false, .active = false};
    store->last_state = PLAYER_IDLE;
    store->dirty = false;
    store->retry = false;
    store->last_put_ms = 0;
    store->last_save_ms = 0;
    StoreLoad load = spoken_store_read(&store->bookmarks);
    store->unread = store_blocking(load);
    if (load != STORE_READY) {
        bookmarks_clear(&store->bookmarks);
    }
}

static void save(SpokenStore *store, uint32_t now_ms)
{
    uint8_t bytes[BOOKMARKS_FILE_CAPACITY];
    store->dirty = false;
    if (!store->unread) {
        uint32_t length = bookmarks_encode(&store->bookmarks, bytes);
        store->dirty = !hal_file_write(SPOKEN_STORE_PATH, bytes, length);
    }
    store->retry = store->dirty;
    store->last_save_ms = now_ms;
}

__attribute__((noinline)) static void put(SpokenStore *store, Bookmark bookmark, uint32_t now_ms)
{
    const Bookmark *first = &store->bookmarks.entries[0];
    if (store->bookmarks.count == 0 || first->key != bookmark.key ||
        first->track_key != bookmark.track_key || first->position_ms != bookmark.position_ms ||
        first->chapter != bookmark.chapter || first->flags != bookmark.flags) {
        bookmarks_put(&store->bookmarks, bookmark);
        store->dirty = true;
    }
    store->last_put_ms = now_ms;
}

static bool follow_finished(const SpokenFollow *follow)
{
    return follow->finishes && spoken_near_end(follow->bookmark.position_ms, follow->duration_ms);
}

static void leave(SpokenStore *store, uint32_t now_ms)
{
    Bookmark bookmark = store->follow.bookmark;
    if (follow_finished(&store->follow)) {
        bookmark.flags = BOOKMARK_FINISHED;
        bookmark.position_ms = 0;
    }
    put(store, bookmark, now_ms);
    store->follow.active = false;
}

static void begin(SpokenStore *store, uint16_t track)
{
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    uint16_t chapter = 0;
    store->follow = (SpokenFollow){.known = true, .active = false, .track = track};
    if (!track_path(store->library, track, &record, path) || spoken_kind_of(path) == SPOKEN_NONE) {
        return;
    }
    spoken_chapter_of(store->library, track, &chapter);
    uint32_t key = spoken_record_key(path, &record);
    LibraryFolder folder;
    bool last = key == spoken_track_key(path) ||
                (library_read_folder(store->library, record.folder, &folder) &&
                 chapter + 1 >= folder.track_count);
    store->follow.active = true;
    store->follow.finishes = record.end_ms == 0 && last;
    store->follow.duration_ms = record.duration_ms;
    store->follow.bookmark = (Bookmark){
        .key = key, .track_key = spoken_part_key(path, record.start_ms), .chapter = chapter};
}

static void record(SpokenStore *store, PlayerStatus status, uint32_t now_ms, bool flush)
{
    store->follow.bookmark.position_ms = status.position_ms;
    store->follow.bookmark.flags = 0;
    bool state_changed = status.state != store->last_state;
    if (flush || state_changed || now_ms - store->last_put_ms >= SPOKEN_PUT_INTERVAL_MS) {
        put(store, store->follow.bookmark, now_ms);
    }
}

static void save_when_due(SpokenStore *store, PlayerState state, uint32_t now_ms, bool flush)
{
    bool stopped_playing = state != PLAYER_PLAYING && store->last_state == PLAYER_PLAYING;
    bool due = now_ms - store->last_save_ms >= SPOKEN_SAVE_INTERVAL_MS;
    bool leaving = stopped_playing || !store->follow.active;
    if (store->dirty && (flush || due || (leaving && !store->retry))) {
        save(store, now_ms);
    }
}

static bool listening(PlayerStatus status)
{
    return status.has_track && status.state != PLAYER_IDLE && status.spoken;
}

static void follow(SpokenStore *store, PlayerStatus status, uint32_t now_ms, bool flush)
{
    bool moved = !store->follow.known || status.track != store->follow.track;
    if (store->follow.active && (!listening(status) || moved)) {
        leave(store, now_ms);
    }
    if (!listening(status)) {
        store->follow.known = false;
    } else if (moved) {
        begin(store, status.track);
        store->last_put_ms = now_ms - SPOKEN_PUT_INTERVAL_MS;
    }
    if (store->follow.active) {
        record(store, status, now_ms, flush);
    }
    save_when_due(store, status.state, now_ms, flush);
    store->last_state = status.state;
}

void spoken_store_follow(SpokenStore *store, PlayerStatus status, uint32_t now_ms)
{
    follow(store, status, now_ms, false);
}

void spoken_store_flush(SpokenStore *store, PlayerStatus status, uint32_t now_ms)
{
    follow(store, status, now_ms, true);
}

bool spoken_store_track(const SpokenStore *store, uint16_t track, Bookmark *bookmark)
{
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    return track_path(store->library, track, &record, path) &&
           bookmarks_find(&store->bookmarks, spoken_record_key(path, &record), bookmark) &&
           bookmark->track_key == spoken_part_key(path, record.start_ms);
}

static uint32_t book_key(const SpokenStore *store, uint16_t track)
{
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    return track_path(store->library, track, &record, path) ? spoken_record_key(path, &record) : 0;
}

static bool still_following(const SpokenStore *store, uint16_t track, uint16_t after)
{
    return store->follow.active && store->follow.track == track && after != LIBRARY_NONE &&
           store->follow.bookmark.key != book_key(store, after);
}

static uint32_t resume_position(void *context, uint16_t track, uint16_t after)
{
    const SpokenStore *store = context;
    if (still_following(store, track, after)) {
        return follow_finished(&store->follow) ? 0 : store->follow.bookmark.position_ms;
    }
    Bookmark bookmark;
    if (!spoken_store_track(context, track, &bookmark) || bookmark_finished(bookmark) ||
        bookmark.key == book_key(context, after)) {
        return 0;
    }
    return bookmark.position_ms;
}

PlayerResume spoken_store_resume(SpokenStore *store)
{
    return (PlayerResume){.position_for = resume_position, .context = store};
}

bool spoken_store_book(const SpokenStore *store, uint16_t folder, Bookmark *bookmark)
{
    uint32_t key = 0;
    return spoken_folder_key(store->library, folder, &key) &&
           bookmarks_find(&store->bookmarks, key, bookmark);
}

static bool chapter_matches(const SpokenStore *store, uint16_t folder, uint16_t chapter,
                            uint32_t track_key)
{
    uint16_t track = 0;
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    return spoken_chapter_track(store->library, folder, chapter, &track) &&
           track_path(store->library, track, &record, path) &&
           spoken_part_key(path, record.start_ms) == track_key;
}

uint16_t spoken_store_resume_chapter(const SpokenStore *store, uint16_t folder)
{
    Bookmark bookmark;
    LibraryFolder record;
    if (!spoken_store_book(store, folder, &bookmark) || bookmark_finished(bookmark) ||
        !library_read_folder(store->library, folder, &record)) {
        return 0;
    }
    if (chapter_matches(store, folder, bookmark.chapter, bookmark.track_key)) {
        return bookmark.chapter;
    }
    for (uint16_t chapter = 0; chapter < record.track_count; chapter++) {
        if (chapter_matches(store, folder, chapter, bookmark.track_key)) {
            return chapter;
        }
    }
    return 0;
}

static void append_count(StringBuilder *builder, uint32_t count, bool episodes)
{
    static const StringId PATTERNS[2][2] = {{STR_CHAPTERS, STR_ONE_CHAPTER},
                                            {STR_EPISODES, STR_ONE_EPISODE}};
    i18n_format_counts(builder, PATTERNS[episodes][count == 1], count, 0);
}

static bool describe_folder(const SpokenStore *store, SpokenRow row, StringBuilder *builder)
{
    LibraryFolder folder;
    Bookmark bookmark;
    if (!library_read_folder(store->library, row.item.index, &folder) || folder.track_count == 0) {
        return false;
    }
    if (row.shelf != SPOKEN_AUDIOBOOK || !spoken_store_book(store, row.item.index, &bookmark)) {
        append_count(builder, folder.track_count, row.shelf == SPOKEN_PODCAST);
    } else if (bookmark_finished(bookmark)) {
        string_builder_append(builder, i18n_text(STR_FINISHED));
    } else {
        i18n_format_counts(builder, STR_CHAPTER_OF, (uint32_t)bookmark.chapter + 1u,
                           folder.track_count);
    }
    return true;
}

static bool describe_track(const SpokenStore *store, SpokenRow row, StringBuilder *builder)
{
    Bookmark bookmark;
    LibraryTrack record;
    if (!spoken_store_track(store, row.item.index, &bookmark) ||
        !library_read_track(store->library, row.item.index, &record)) {
        return false;
    }
    if (bookmark_finished(bookmark)) {
        string_builder_append(builder, i18n_text(STR_PLAYED));
        return true;
    }
    if (bookmark.position_ms == 0 || bookmark.position_ms >= record.duration_ms) {
        return false;
    }
    char left[TIME_CAPACITY];
    format_duration(record.duration_ms - bookmark.position_ms, left, sizeof left);
    i18n_format_text(builder, STR_TIME_LEFT, left);
    return true;
}

bool spoken_store_describe(const SpokenStore *store, SpokenRow row)
{
    char detail[DETAIL_CAPACITY];
    StringBuilder builder = string_builder_make(detail, sizeof detail);
    bool described = row.item.kind == BROWSE_ITEM_FOLDER  ? describe_folder(store, row, &builder)
                     : row.item.kind == BROWSE_ITEM_TRACK ? describe_track(store, row, &builder)
                                                          : false;
    if (!described) {
        return false;
    }
    StringBuilder out = string_builder_make(row.detail, row.capacity);
    string_builder_append(&out, detail);
    return true;
}
