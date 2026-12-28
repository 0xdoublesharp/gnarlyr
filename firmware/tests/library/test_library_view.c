#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "fixture_library.h"
#include "library/library_view.h"

typedef struct Work {
    uint8_t bytes[LIBRARY_VIEW_WORK_BYTES];
    bool fail_read;
    bool fail_write;
    uint32_t reads;
    uint32_t writes;
    uint32_t fail_read_at;
    uint32_t fail_write_at;
} Work;

static FixtureLibrary fixture;
static LibraryView view;
static Work work;

static bool read_work(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    Work *file = context;
    file->reads++;
    if (file->fail_read || file->reads == file->fail_read_at || offset > sizeof file->bytes ||
        length > sizeof file->bytes - offset) {
        return false;
    }
    memcpy(bytes, file->bytes + offset, length);
    return true;
}

static bool write_work(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    Work *file = context;
    file->writes++;
    if (file->fail_write || file->writes == file->fail_write_at || offset > sizeof file->bytes ||
        length > sizeof file->bytes - offset) {
        return false;
    }
    memcpy(file->bytes + offset, bytes, length);
    return true;
}

static BuilderScratch scratch(void)
{
    return (BuilderScratch){read_work, write_work, &work, sizeof work.bytes};
}

static LibraryViewState finish(void)
{
    for (uint32_t step = 0; step < 2000000 && (view.state == LIBRARY_VIEW_SCANNING ||
                                               view.state == LIBRARY_VIEW_SORTING);
         step++) {
        library_view_step(&view);
    }
    return view.state;
}

static LibraryViewConfig begin_fixture(void)
{
    memset(&work, 0, sizeof work);
    fixture_library_open(&fixture);
    return library_view_defaults();
}

static bool results_are(const uint16_t *wanted, uint16_t count)
{
    uint16_t found[32];
    return view.count == count && count <= 32 && library_view_read(&view, 0, count, found) &&
           memcmp(found, wanted, count * sizeof *wanted) == 0;
}

static void folded_substring_search_preserves_original_track_identity(void)
{
    LibraryViewConfig config = begin_fixture();
    memcpy(config.text, "JOGA", 5);
    config.fields = LIBRARY_VIEW_FIELD_TITLE;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {6};
    CHECK(results_are(wanted, 1));
}

static void artist_search_is_accent_insensitive_and_articles_remain_searchable(void)
{
    LibraryViewConfig config = begin_fixture();
    memcpy(config.text, "BJORK", 6);
    config.fields = LIBRARY_VIEW_FIELD_ARTIST;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t artist[] = {3, 5, 6};
    CHECK(results_are(artist, 3));
    memcpy(config.text, "the", 4);
    config.fields = LIBRARY_VIEW_FIELD_ALBUM;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t albums[] = {3, 2, 7};
    CHECK(results_are(albums, 3));
}

static void filters_combine_inclusively_and_an_empty_result_is_success(void)
{
    LibraryViewConfig config = begin_fixture();
    config.artist = 3;
    config.genre = 0;
    config.album = 3;
    config.year_min = config.year_max = 1997;
    config.duration_min_ms = config.duration_max_ms = 60000;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {5, 6};
    CHECK(results_are(wanted, 2));
    config.duration_min_ms = 60001;
    config.duration_max_ms = 0;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK_EQUAL(0, view.count);
}

static void year_sort_is_descending_and_equal_keys_keep_source_order(void)
{
    LibraryViewConfig config = begin_fixture();
    config.sort = LIBRARY_VIEW_SORT_YEAR;
    config.descending = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {7, 3, 2, 5, 6, 0, 1, 4};
    CHECK(results_are(wanted, 8));
}

static void original_direction_and_duration_ties_do_not_renumber_tracks(void)
{
    LibraryViewConfig config = begin_fixture();
    config.descending = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t reverse[] = {7, 1, 6, 4, 5, 2, 0, 3};
    CHECK(results_are(reverse, 8));
    config.sort = LIBRARY_VIEW_SORT_DURATION;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t stable[] = {3, 0, 2, 5, 4, 6, 1, 7};
    CHECK(results_are(stable, 8));
}

static void cancellation_and_content_changes_make_results_unavailable(void)
{
    LibraryViewConfig config = begin_fixture();
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_SCANNING, view.state);
    library_view_step(&view);
    library_view_cancel(&view);
    CHECK_EQUAL(LIBRARY_VIEW_CANCELLED, library_view_step(&view));
    uint16_t track;
    CHECK(!library_view_read(&view, 0, 1, &track));
    library_view_begin(&view, &fixture.library, &config, scratch());
    fixture.library.content_fingerprint++;
    CHECK_EQUAL(LIBRARY_VIEW_CHANGED, library_view_step(&view));
}

static void storage_and_library_read_errors_are_not_empty_search_results(void)
{
    LibraryViewConfig config = begin_fixture();
    library_view_begin(&view, &fixture.library, &config, scratch());
    fixture.memory.failing = true;
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED, finish());
    fixture.memory.failing = false;
    work.fail_write = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_WRITE_FAILED, finish());
    work.fail_write = false;
    config.sort = LIBRARY_VIEW_SORT_YEAR;
    library_view_begin(&view, &fixture.library, &config, scratch());
    while (view.state == LIBRARY_VIEW_SCANNING) {
        library_view_step(&view);
    }
    work.fail_read = true;
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED, finish());
}

static LibraryViewConfig failure_test_config(bool tree)
{
    LibraryViewConfig config = begin_fixture();
    if (tree) {
        fixture_cue_library_open(&fixture);
        config.source = browse_root_query(BROWSE_FOLDER_TREE);
    }
    config.sort = LIBRARY_VIEW_SORT_TITLE;
    return config;
}

static void each_work_file_failure_stops_the_view_and_a_retry_succeeds(void)
{
    bool saw_reads = false;
    for (uint32_t scenario = 0; scenario < 2; scenario++) {
        LibraryViewConfig config = failure_test_config(scenario != 0);
        library_view_begin(&view, &fixture.library, &config, scratch());
        CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
        uint16_t expected_count = view.count;
        uint32_t counts[] = {work.reads, work.writes};
        saw_reads = saw_reads || counts[0] > 0;
        CHECK(counts[1] > 0);
        for (uint32_t writing = 0; writing < 2; writing++) {
            for (uint32_t operation = 1; operation <= counts[writing]; operation++) {
                config = failure_test_config(scenario != 0);
                if (writing) {
                    work.fail_write_at = operation;
                } else {
                    work.fail_read_at = operation;
                }
                library_view_begin(&view, &fixture.library, &config, scratch());
                CHECK_EQUAL(writing ? LIBRARY_VIEW_WRITE_FAILED : LIBRARY_VIEW_READ_FAILED,
                            finish());
                uint16_t track;
                CHECK(!library_view_read(&view, 0, 1, &track));
                work.fail_read_at = 0;
                work.fail_write_at = 0;
                library_view_begin(&view, &fixture.library, &config, scratch());
                CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
                CHECK_EQUAL(expected_count, view.count);
            }
        }
    }
    CHECK(saw_reads);
}

typedef struct SourceFault {
    ByteSource source;
    uint32_t calls;
    uint32_t fail_at;
} SourceFault;

static bool read_with_fault(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    SourceFault *fault = context;
    fault->calls++;
    return fault->calls != fault->fail_at &&
           fault->source.read(fault->source.context, offset, bytes, length);
}

static LibraryViewConfig source_failure_config(uint32_t scenario)
{
    LibraryViewConfig config = begin_fixture();
    if (scenario == 0) {
        fixture_cue_library_open(&fixture);
        config.source = browse_root_query(BROWSE_FOLDER_TREE);
        config.sort = LIBRARY_VIEW_SORT_TITLE;
    } else if (scenario == 1) {
        config.source = browse_root_query(BROWSE_ALBUM_TRACKS);
        config.source.subject = 3;
        config.sort = LIBRARY_VIEW_SORT_YEAR;
        config.year_min = 1990;
    } else if (scenario == 2) {
        memcpy(config.text, "no-match", 9);
    } else {
        config.sort = scenario == 3 ? LIBRARY_VIEW_SORT_ARTIST : LIBRARY_VIEW_SORT_ALBUM;
        config.descending = true;
    }
    return config;
}

static void sampled_library_read_failures_are_reported_and_retry_cleanly(void)
{
    for (uint32_t scenario = 0; scenario < 5; scenario++) {
        LibraryViewConfig config = source_failure_config(scenario);
        SourceFault fault = {.source = fixture.library.source};
        fixture.library.source = (ByteSource){read_with_fault, &fault};
        library_view_begin(&view, &fixture.library, &config, scratch());
        CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
        uint16_t expected_count = view.count;
        uint32_t reads = fault.calls;
        CHECK(reads > 0);
        uint32_t checkpoints = reads < 128 ? reads : 128;
        for (uint32_t part = 0; part < checkpoints; part++) {
            config = source_failure_config(scenario);
            fault = (SourceFault){.source = fixture.library.source};
            fixture.library.source = (ByteSource){read_with_fault, &fault};
            fault.fail_at = checkpoints > 1 ? 1 + (reads - 1) * part / (checkpoints - 1) : 1;
            library_view_begin(&view, &fixture.library, &config, scratch());
            CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED, finish());
            CHECK(fault.calls >= fault.fail_at);
            uint16_t track;
            CHECK(!library_view_read(&view, 0, 1, &track));
            fault.fail_at = 0;
            library_view_begin(&view, &fixture.library, &config, scratch());
            CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
            CHECK_EQUAL(expected_count, view.count);
        }
    }
}

static void invalid_search_configuration_is_rejected_before_scanning(void)
{
    LibraryViewConfig config = begin_fixture();
    config.sort = (LibraryViewSort)(LIBRARY_VIEW_SORT_DURATION + 1);
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config = library_view_defaults();
    config.fields = UINT32_MAX;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config = library_view_defaults();
    config.year_min = 2000;
    config.year_max = 1999;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config = library_view_defaults();
    config.duration_min_ms = 2;
    config.duration_max_ms = 1;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config = library_view_defaults();
    memset(config.text, 'x', sizeof config.text);
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
}

static void invalid_work_storage_and_result_ranges_are_rejected(void)
{
    LibraryViewConfig config = begin_fixture();
    BuilderScratch storage = scratch();
    storage.read = NULL;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, storage));
    storage = scratch();
    storage.write = NULL;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, storage));
    storage = scratch();
    storage.size--;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, storage));
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK(library_view_read(&view, view.count, 0, NULL));
    CHECK(!library_view_read(&view, 0, 1, NULL));
    uint16_t track;
    CHECK(!library_view_read(&view, view.count, 1, &track));
    work.fail_read = true;
    CHECK(!library_view_read(&view, 0, 1, &track));
}

static void invalid_scopes_do_not_produce_results(void)
{
    LibraryViewConfig config = begin_fixture();
    config.source = browse_root_query(BROWSE_ARTISTS);
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config.source = browse_root_query(BROWSE_FOLDER_TREE);
    config.source.subject = LIBRARY_NONE;
    CHECK_EQUAL(LIBRARY_VIEW_INVALID,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config.source = browse_root_query(BROWSE_ALBUM_TRACKS);
    config.source.subject = LIBRARY_NONE;
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED,
                library_view_begin(&view, &fixture.library, &config, scratch()));
    config.source = browse_root_query(BROWSE_PLAYLIST_TRACKS);
    config.source.subject = LIBRARY_NONE;
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED,
                library_view_begin(&view, &fixture.library, &config, scratch()));
}

static void ready_results_are_invalidated_when_the_library_changes(void)
{
    LibraryViewConfig config = begin_fixture();
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    uint16_t track;
    CHECK(library_view_read(&view, 0, 1, &track));
    fixture.library.content_fingerprint++;
    CHECK(!library_view_read(&view, 0, 1, &track));
    CHECK_EQUAL(LIBRARY_VIEW_CHANGED, library_view_step(&view));
}

static void title_artist_and_album_sorts_are_stable_in_both_directions(void)
{
    LibraryViewConfig config = begin_fixture();
    config.sort = LIBRARY_VIEW_SORT_TITLE;
    config.descending = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t titles[] = {7, 1, 6, 4, 5, 2, 0, 3};
    CHECK(results_are(titles, 8));
    config.sort = LIBRARY_VIEW_SORT_ARTIST;
    config.descending = false;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t artists[] = {0, 4, 1, 7, 2, 3, 5, 6};
    CHECK(results_are(artists, 8));
    config.sort = LIBRARY_VIEW_SORT_ALBUM;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t albums[] = {0, 1, 3, 2, 4, 5, 6, 7};
    CHECK(results_are(albums, 8));
}

static void metadata_search_can_select_album_artist_genre_and_path_fields(void)
{
    const uint32_t fields[] = {LIBRARY_VIEW_FIELD_ALBUM_ARTIST, LIBRARY_VIEW_FIELD_ALBUM,
                               LIBRARY_VIEW_FIELD_PATH};
    for (size_t index = 0; index < sizeof fields / sizeof *fields; index++) {
        LibraryViewConfig config = begin_fixture();
        const char *text = index == 0 ? "bjork" : "homogenic";
        memcpy(config.text, text, strlen(text) + 1);
        config.fields = fields[index];
        library_view_begin(&view, &fixture.library, &config, scratch());
        CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
        const uint16_t wanted[] = {5, 6};
        CHECK(results_are(wanted, 2));
    }
    LibraryViewConfig config = begin_fixture();
    memcpy(config.text, "POP", 4);
    config.fields = LIBRARY_VIEW_FIELD_GENRE;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t pop[] = {3, 2};
    CHECK(results_are(pop, 2));
}

static LibraryViewAcceptance accept_one(void *context, uint16_t track, const LibraryTrack *record)
{
    bool failed = *(bool *)context;
    CHECK(record->artist == 3);
    return failed       ? LIBRARY_VIEW_ACCEPT_FAILED
           : track == 5 ? LIBRARY_VIEW_ACCEPT
                        : LIBRARY_VIEW_REJECT;
}

static void personal_tag_predicates_combine_with_metadata_and_propagate_errors(void)
{
    LibraryViewConfig config = begin_fixture();
    bool failed = false;
    config.artist = 3;
    config.accept = accept_one;
    config.context = &failed;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {5};
    CHECK(results_are(wanted, 1));
    failed = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED, finish());
}

static void sorting_a_folder_by_title_compares_whole_numbers(void)
{
    LibraryViewConfig config = begin_fixture();
    LibraryTrack track;
    uint8_t *strings = fixture.bytes + fixture.library.sections[LIBRARY_STRINGS].offset;
    CHECK(library_read_track(&fixture.library, 0, &track));
    memcpy(strings + track.title, "Part 10", sizeof "Part 10");
    uint16_t folder = track.folder;
    CHECK(library_read_track(&fixture.library, 1, &track));
    memcpy(strings + track.title, "Part 2", sizeof "Part 2");
    CHECK(fixture_library_identify(&fixture.library));
    config.source = browse_root_query(BROWSE_FOLDER_TREE);
    config.source.subject = folder;
    config.sort = LIBRARY_VIEW_SORT_TITLE;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK(results_are((const uint16_t[]){1, 0}, 2));
    config.descending = true;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK(results_are((const uint16_t[]){0, 1}, 2));
}

static void album_and_playlist_scopes_keep_only_their_original_ids_and_duplicates(void)
{
    LibraryViewConfig config = begin_fixture();
    config.source = browse_root_query(BROWSE_ALBUM_TRACKS);
    config.source.subject = 3;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t album[] = {5, 6};
    CHECK(results_are(album, 2));
    LibraryExtraPlaylist extra = {.name = "Saved", .playlist = 0, .count = 3, .tracks = {6, 3, 6}};
    fixture.library.extra = &extra;
    config.source = browse_root_query(BROWSE_PLAYLIST_TRACKS);
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK(results_are(extra.tracks, 3));
    config.sort = LIBRARY_VIEW_SORT_TITLE;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t sorted[] = {3, 6, 6};
    CHECK(results_are(sorted, 3));
}

static void folder_tree_traversal_keeps_cue_parts_without_parent_duplicates(void)
{
    begin_fixture();
    fixture_cue_library_open(&fixture);
    LibraryViewConfig config = library_view_defaults();
    config.source = browse_root_query(BROWSE_FOLDER_TREE);
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    uint32_t count = browse_count(&fixture.library, config.source);
    CHECK_EQUAL(count, view.count);
    for (uint32_t row = 0; row < count; row++) {
        BrowseItem item;
        uint16_t actual = LIBRARY_NONE;
        CHECK(browse_item(&fixture.library, config.source, row, &item));
        CHECK(library_view_read(&view, (uint16_t)row, 1, &actual));
        CHECK_EQUAL(item.index, actual);
    }
}

static void cancelling_a_sort_cannot_publish_partial_rows(void)
{
    LibraryViewConfig config = begin_fixture();
    config.sort = LIBRARY_VIEW_SORT_YEAR;
    library_view_begin(&view, &fixture.library, &config, scratch());
    while (view.state == LIBRARY_VIEW_SCANNING) {
        library_view_step(&view);
    }
    CHECK_EQUAL(LIBRARY_VIEW_SORTING, view.state);
    library_view_step(&view);
    library_view_cancel(&view);
    CHECK_EQUAL(LIBRARY_VIEW_CANCELLED, library_view_step(&view));
    uint16_t actual;
    CHECK(!library_view_read(&view, 0, 1, &actual));
}

enum {
    LARGE_TITLES_OFFSET = 3000000,
    TREE_TEST_TRACKS = 4102,
    TREE_FOLDERS_OFFSET = 200000,
    TREE_LINKS_OFFSET = 201000
};

static bool read_tree_fixture(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    (void)context;
    static const uint16_t LINKS[] = {1, 2, 0, 1, 4100, 4101, 0, 4100};
    uint8_t *out = bytes;
    if (offset < TREE_TEST_TRACKS * 32u && offset % 32u == 0 && length == 32) {
        memset(out, 0, length);
        return true;
    }
    if (offset >= TREE_FOLDERS_OFFSET && offset < TREE_FOLDERS_OFFSET + 3u * 16u &&
        (offset - TREE_FOLDERS_OFFSET) % 16u == 0 && length == 16) {
        uint32_t index = (offset - TREE_FOLDERS_OFFSET) / 16u;
        memset(out, 0, length);
        bytes_put_le16(out + 4, index == 0 ? (uint32_t)LIBRARY_NONE : 0u);
        bytes_put_le16(out + 6, index == 0 ? 2u : 0u);
        bytes_put_le32(out + 8, index == 0 ? 0u : index == 1 ? 6u : 7u);
        bytes_put_le16(out + 12, index == 0 ? 4u : 1u);
        bytes_put_le16(out + 14, index == 0 ? 0u : (uint32_t)LIBRARY_FOLDER_SHEET);
        return true;
    }
    if (offset >= TREE_LINKS_OFFSET && offset < TREE_LINKS_OFFSET + sizeof LINKS &&
        (offset - TREE_LINKS_OFFSET) % 2u == 0 && length == 2) {
        bytes_put_le16(out, LINKS[(offset - TREE_LINKS_OFFSET) / 2u]);
        return true;
    }
    return false;
}

static void folder_tree_bitmap_cache_flushes_dirty_pages_across_page_switches(void)
{
    memset(&work, 0, sizeof work);
    Library library = {
        .source = {read_tree_fixture, NULL}, .content_known = true, .content_fingerprint = 4321};
    library.sections[LIBRARY_TRACKS] =
        (LibrarySectionInfo){0, TREE_TEST_TRACKS, 32, TREE_TEST_TRACKS};
    library.sections[LIBRARY_FOLDERS] = (LibrarySectionInfo){TREE_FOLDERS_OFFSET, 3, 16, 3};
    library.sections[LIBRARY_LINKS] = (LibrarySectionInfo){TREE_LINKS_OFFSET, 8, 2, 8};
    LibraryViewConfig config = library_view_defaults();
    config.source = browse_root_query(BROWSE_FOLDER_TREE);
    library_view_begin(&view, &library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK_EQUAL(4, work.reads);
    CHECK_EQUAL(19, work.writes);
    const uint16_t wanted[] = {0, 4100, 1, 4101};
    CHECK(results_are(wanted, 4));
}

static bool read_large(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    if (context != NULL) {
        (*(uint32_t *)context)++;
    }
    uint8_t *out = bytes;
    if (offset < UINT16_MAX * 32u && offset % 32u == 0 && length == 32) {
        memset(out, 0, length);
        bytes_put_le32(out + 16, offset / 32u + 1u);
        return true;
    }
    if (offset >= LARGE_TITLES_OFFSET && offset < LARGE_TITLES_OFFSET + UINT16_MAX * 2u &&
        (offset - LARGE_TITLES_OFFSET) % 2u == 0 && length == 2) {
        bytes_put_le16(out, (uint16_t)((offset - LARGE_TITLES_OFFSET) / 2u));
        return true;
    }
    return false;
}

static void merge_sort_reuses_retained_comparison_keys_across_steps(void)
{
    memset(&work, 0, sizeof work);
    uint32_t calls = 0;
    Library library = {
        .source = {read_large, &calls}, .content_known = true, .content_fingerprint = 5678};
    library.sections[LIBRARY_TRACKS] = (LibrarySectionInfo){0, 16, 32, 16};
    library.sections[LIBRARY_TITLE_ORDER] = (LibrarySectionInfo){LARGE_TITLES_OFFSET, 16, 2, 16};
    LibraryViewConfig config = library_view_defaults();
    config.sort = LIBRARY_VIEW_SORT_DURATION;
    config.descending = true;
    library_view_begin(&view, &library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK_EQUAL(16, view.count);
    CHECK(calls < 88 + 16);
    const uint16_t wanted[] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
    CHECK(results_are(wanted, 16));
}

static void a_full_65535_track_catalogue_sorts_without_a_resident_result_array(void)
{
    memset(&work, 0, sizeof work);
    Library library = {
        .source = {read_large, NULL}, .content_known = true, .content_fingerprint = 1234};
    library.sections[LIBRARY_TRACKS] = (LibrarySectionInfo){0, UINT16_MAX, 32, UINT16_MAX};
    library.sections[LIBRARY_TITLE_ORDER] =
        (LibrarySectionInfo){LARGE_TITLES_OFFSET, UINT16_MAX, 2, UINT16_MAX};
    LibraryViewConfig config = library_view_defaults();
    config.sort = LIBRARY_VIEW_SORT_DURATION;
    config.descending = true;
    library_view_begin(&view, &library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    CHECK_EQUAL(UINT16_MAX, view.count);
    uint16_t found[LIBRARY_VIEW_PAGE_TRACKS];
    for (uint32_t first = 0; first < UINT16_MAX; first += LIBRARY_VIEW_PAGE_TRACKS) {
        uint32_t count = UINT16_MAX - first;
        count = count < LIBRARY_VIEW_PAGE_TRACKS ? count : LIBRARY_VIEW_PAGE_TRACKS;
        CHECK(library_view_source_read(&view, (uint16_t)first, (uint16_t)count, found));
        for (uint32_t index = 0; index < count; index++) {
            CHECK_EQUAL(UINT16_MAX - 1u - first - index, found[index]);
        }
    }
    CHECK(!library_view_read(&view, UINT16_MAX, 1, found));
    CHECK(sizeof view <= 4096);
}

static void fixture_track_path(const char *path)
{
    LibrarySectionInfo *strings = &fixture.library.sections[LIBRARY_STRINGS];
    uint32_t offset = strings->count;
    uint32_t bytes = (uint32_t)strlen(path) + 1;
    uint32_t end = strings->offset + offset + bytes;
    CHECK(end <= sizeof fixture.bytes);
    memcpy(fixture.bytes + strings->offset + offset, path, bytes);
    strings->count += bytes;
    bytes_put_le32(fixture.bytes + 8 + LIBRARY_STRINGS * 12 + 4, strings->count);
    bytes_put_le32(fixture.bytes + fixture.library.sections[LIBRARY_TRACKS].offset + 4, offset);
    if (end > fixture.size) {
        fixture.size = end;
    }
    fixture.memory.size = fixture.size;
    CHECK(fixture_library_identify(&fixture.library));
}

static void path_suffixes_beyond_the_metadata_display_limit_remain_searchable(void)
{
    LibraryViewConfig config = begin_fixture();
    char path[259];
    memset(path, 'a', sizeof path - 1);
    memcpy(path + 255, "zzz", 4);
    fixture_track_path(path);
    memcpy(config.text, "zzz", 4);
    config.fields = LIBRARY_VIEW_FIELD_PATH;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {0};
    CHECK(results_are(wanted, 1));
}

static void folded_path_expansion_does_not_hide_a_later_suffix(void)
{
    LibraryViewConfig config = begin_fixture();
    char path[512];
    for (size_t index = 0; index < 140; index++) {
        memcpy(path + index * 3, "\xEF\xB7\xBA", 3);
    }
    memcpy(path + 420, "/Needle.mp3", 12);
    fixture_track_path(path);
    memcpy(config.text, "needle", 7);
    config.fields = LIBRARY_VIEW_FIELD_PATH;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {0};
    CHECK(results_are(wanted, 1));
}

static void path_search_matches_across_normalization_chunks_and_spaces(void)
{
    LibraryViewConfig config = begin_fixture();
    char path[96] = {0};
    memset(path, 'a', 29);
    memcpy(path + 29, "The Night Drive/song.flac", 26);
    fixture_track_path(path);
    memcpy(config.text, "THE NIGHT DRIVE", 16);
    config.fields = LIBRARY_VIEW_FIELD_PATH;
    library_view_begin(&view, &fixture.library, &config, scratch());
    CHECK_EQUAL(LIBRARY_VIEW_READY, finish());
    const uint16_t wanted[] = {0};
    CHECK(results_are(wanted, 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(path_suffixes_beyond_the_metadata_display_limit_remain_searchable),
        TEST_CASE(folded_path_expansion_does_not_hide_a_later_suffix),
        TEST_CASE(path_search_matches_across_normalization_chunks_and_spaces),
        TEST_CASE(title_artist_and_album_sorts_are_stable_in_both_directions),
        TEST_CASE(metadata_search_can_select_album_artist_genre_and_path_fields),
        TEST_CASE(personal_tag_predicates_combine_with_metadata_and_propagate_errors),
        TEST_CASE(album_and_playlist_scopes_keep_only_their_original_ids_and_duplicates),
        TEST_CASE(sorting_a_folder_by_title_compares_whole_numbers),
        TEST_CASE(folder_tree_traversal_keeps_cue_parts_without_parent_duplicates),
        TEST_CASE(folder_tree_bitmap_cache_flushes_dirty_pages_across_page_switches),
        TEST_CASE(merge_sort_reuses_retained_comparison_keys_across_steps),
        TEST_CASE(cancelling_a_sort_cannot_publish_partial_rows),
        TEST_CASE(a_full_65535_track_catalogue_sorts_without_a_resident_result_array),
        TEST_CASE(folded_substring_search_preserves_original_track_identity),
        TEST_CASE(artist_search_is_accent_insensitive_and_articles_remain_searchable),
        TEST_CASE(filters_combine_inclusively_and_an_empty_result_is_success),
        TEST_CASE(year_sort_is_descending_and_equal_keys_keep_source_order),
        TEST_CASE(original_direction_and_duration_ties_do_not_renumber_tracks),
        TEST_CASE(cancellation_and_content_changes_make_results_unavailable),
        TEST_CASE(storage_and_library_read_errors_are_not_empty_search_results),
        TEST_CASE(each_work_file_failure_stops_the_view_and_a_retry_succeeds),
        TEST_CASE(sampled_library_read_failures_are_reported_and_retry_cleanly),
        TEST_CASE(invalid_search_configuration_is_rejected_before_scanning),
        TEST_CASE(invalid_work_storage_and_result_ranges_are_rejected),
        TEST_CASE(invalid_scopes_do_not_produce_results),
        TEST_CASE(ready_results_are_invalidated_when_the_library_changes),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
