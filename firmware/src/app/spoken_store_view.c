#include "spoken_store.h"

#include "core/format.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"

enum {
    TIME_CAPACITY = 16,
    DETAIL_CAPACITY = 48
};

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
           library_read_track(store->library, track, &record) &&
           library_read_string(store->library, record.path, path, sizeof path) &&
           spoken_part_key(path, record.start_ms) == track_key;
}

CORE_COLD uint16_t spoken_store_resume_chapter(const SpokenStore *store, uint16_t folder)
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
