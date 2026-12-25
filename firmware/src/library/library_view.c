#include "library_view_private.h"

#include <stddef.h>

#include "library/library_content.h"

typedef enum NextTrack {
    NEXT_TRACK,
    NEXT_AGAIN,
    NEXT_END,
    NEXT_FAILED
} NextTrack;

_Static_assert(TREE_BITMAP_BYTES % TREE_CACHE_BYTES == 0, "bitmap divides into cache pages");
_Static_assert(TREE_BITMAP_BYTES / TREE_CACHE_BYTES < TREE_NO_PAGE, "bitmap page fits");
_Static_assert(sizeof(ViewPrivate) <= LIBRARY_VIEW_PRIVATE_BYTES, "view state fits its storage");
_Static_assert(sizeof(LibraryView) <= 4096, "view state stays bounded");

static const ViewPrivate *const_details(const LibraryView *view)
{
    return (const ViewPrivate *)(const void *)view->private.bytes;
}

static void tree_discard(LibraryView *view)
{
    if (view->state == LIBRARY_VIEW_SCANNING) {
        ViewPrivate *job = library_view_details(view);
        job->scan.tree_dirty = false;
        job->scan.tree_page = TREE_NO_PAGE;
    }
}

bool library_view_fail(LibraryView *view, LibraryViewState state)
{
    tree_discard(view);
    view->state = state;
    return false;
}

static bool work_read(LibraryView *view, uint32_t offset, void *bytes, uint32_t length)
{
    return view->work.read(view->work.context, offset, bytes, length) ||
           library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
}

static bool work_write(LibraryView *view, uint32_t offset, const void *bytes, uint32_t length)
{
    return view->work.write(view->work.context, offset, bytes, length) ||
           library_view_fail(view, LIBRARY_VIEW_WRITE_FAILED);
}

static bool current(const LibraryView *view)
{
    uint32_t fingerprint;
    return library_content_fingerprint(view->library, &fingerprint) &&
           fingerprint == view->fingerprint;
}

LibraryViewConfig library_view_defaults(void)
{
    return (LibraryViewConfig){.source = browse_root_query(BROWSE_ALL_SONGS),
                               .fields = LIBRARY_VIEW_FIELDS_ALL,
                               .artist = LIBRARY_NONE,
                               .genre = LIBRARY_NONE,
                               .album = LIBRARY_NONE};
}

static bool valid_config(const LibraryViewConfig *config)
{
    for (size_t index = 0; index < LIBRARY_VIEW_TEXT_BYTES; index++) {
        if (config->text[index] == '\0') {
            return (uint32_t)config->sort <= LIBRARY_VIEW_SORT_DURATION &&
                   (config->fields & ~(uint32_t)LIBRARY_VIEW_FIELDS_ALL) == 0 &&
                   (config->year_max == 0 || config->year_min <= config->year_max) &&
                   (config->duration_max_ms == 0 ||
                    config->duration_min_ms <= config->duration_max_ms);
        }
    }
    return false;
}

static bool source_begin(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    BrowseQuery source = view->config.source;
    LibraryAlbum album;
    LibraryGroup playlist;
    switch (source.kind) {
    case BROWSE_ALL_SONGS:
        view->total = library_music_count(view->library, LIBRARY_TITLE_ORDER);
        job->scan.tree_phase = TREE_MARK;
        job->scan.tree_page = TREE_NO_PAGE;
        return true;
    case BROWSE_ALBUM_TRACKS:
        if (!library_read_album(view->library, source.subject, &album)) {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        if ((uint32_t)album.first_track + album.track_count >
            library_count(view->library, LIBRARY_TRACKS)) {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        job->first = album.first_track;
        view->total = album.track_count;
        return true;
    case BROWSE_PLAYLIST_TRACKS:
        if (!library_read_group(view->library, LIBRARY_PLAYLISTS, source.subject, &playlist)) {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        if (playlist.first_link > UINT32_MAX - playlist.link_count) {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        job->first = playlist.first_link;
        view->total = playlist.link_count;
        return true;
    case BROWSE_FOLDER_TREE:
        if (source.subject >= library_count(view->library, LIBRARY_FOLDERS)) {
            return library_view_fail(view, LIBRARY_VIEW_INVALID);
        }
        view->total = library_count(view->library, LIBRARY_TRACKS);
        job->scan.tree_phase = TREE_ZERO;
        job->scan.tree_page = TREE_NO_PAGE;
        return true;
    default:
        return library_view_fail(view, LIBRARY_VIEW_INVALID);
    }
}

LibraryViewState library_view_begin(LibraryView *view, const Library *library,
                                    const LibraryViewConfig *config, BuilderScratch work)
{
    *view = (LibraryView){
        .library = library, .config = *config, .work = work, .state = LIBRARY_VIEW_SCANNING};
    if (!valid_config(config) || work.read == NULL || work.write == NULL ||
        work.size < LIBRARY_VIEW_WORK_BYTES ||
        !library_content_fingerprint(library, &view->fingerprint)) {
        view->state = LIBRARY_VIEW_INVALID;
    } else {
        library_view_fold_text(config->text, library_view_details(view)->scan.needle);
        source_begin(view);
    }
    return view->state;
}

static bool tree_flush(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    if (!job->scan.tree_dirty) {
        return true;
    }
    uint32_t offset = BANK_BYTES + (uint32_t)job->scan.tree_page * TREE_CACHE_BYTES;
    if (!work_write(view, offset, job->scan.tree_cache, TREE_CACHE_BYTES)) {
        return false;
    }
    job->scan.tree_dirty = false;
    return true;
}

static bool tree_load_page(LibraryView *view, uint8_t page)
{
    ViewPrivate *job = library_view_details(view);
    if (job->scan.tree_page == page) {
        return true;
    }
    if (!tree_flush(view)) {
        return false;
    }
    uint32_t offset = BANK_BYTES + (uint32_t)page * TREE_CACHE_BYTES;
    if (!work_read(view, offset, job->scan.tree_cache, TREE_CACHE_BYTES)) {
        job->scan.tree_page = TREE_NO_PAGE;
        return false;
    }
    job->scan.tree_page = page;
    return true;
}

static bool tree_bit(LibraryView *view, uint16_t track, bool set, bool *marked)
{
    if (track >= library_count(view->library, LIBRARY_TRACKS)) {
        return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
    }
    uint32_t byte_index = track / 8u;
    uint8_t page = (uint8_t)(byte_index / TREE_CACHE_BYTES);
    if (!tree_load_page(view, page)) {
        return false;
    }
    ViewPrivate *job = library_view_details(view);
    uint8_t *slot = &job->scan.tree_cache[byte_index % TREE_CACHE_BYTES];
    uint8_t bit = (uint8_t)(1u << (track % 8u));
    *marked = (*slot & bit) != 0;
    if (set && !*marked) {
        *slot = (uint8_t)(*slot | bit);
        job->scan.tree_dirty = true;
    }
    return true;
}

static bool read_folder(LibraryView *view, uint32_t index, LibraryFolder *folder)
{
    return (library_read_folder(view->library, index, folder) &&
            (uint64_t)folder->first_link + folder->subfolder_count + folder->track_count <=
                library_count(view->library, LIBRARY_LINKS)) ||
           library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
}

static NextTrack tree_prepare(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    if (job->scan.tree_phase == TREE_ZERO) {
        uint8_t zeros[512] = {0};
        if (!work_write(view, BANK_BYTES + job->source_position, zeros, sizeof zeros)) {
            return NEXT_FAILED;
        }
        job->source_position += sizeof zeros;
        if (job->source_position == TREE_BITMAP_BYTES) {
            job->scan.tree_phase = TREE_MARK;
            job->source_position = 0;
        }
        return NEXT_AGAIN;
    }
    if (job->source_position >= library_count(view->library, LIBRARY_FOLDERS)) {
        if (!tree_flush(view)) {
            return NEXT_FAILED;
        }
        job->scan.tree_phase = TREE_WALK;
        job->scan.depth = 1;
        job->scan.folders[0] = (FolderFrame){.folder = view->config.source.subject};
        return NEXT_AGAIN;
    }
    LibraryFolder folder;
    if (!read_folder(view, job->source_position++, &folder)) {
        return NEXT_FAILED;
    }
    uint16_t track;
    bool marked;
    if ((folder.flags & LIBRARY_FOLDER_SHEET) != 0 && folder.track_count != 0 &&
        (!library_read_index(view->library, LIBRARY_LINKS,
                             folder.first_link + folder.subfolder_count, &track) ||
         !tree_bit(view, track, true, &marked))) {
        return NEXT_FAILED;
    }
    return NEXT_AGAIN;
}

static NextTrack tree_next(LibraryView *view, uint16_t *track)
{
    ViewPrivate *job = library_view_details(view);
    if (job->scan.tree_phase != TREE_WALK) {
        return tree_prepare(view);
    }
    if (job->scan.depth == 0) {
        return NEXT_END;
    }
    FolderFrame *frame = &job->scan.folders[job->scan.depth - 1];
    LibraryFolder folder;
    if (!read_folder(view, frame->folder, &folder)) {
        return NEXT_FAILED;
    }
    if (frame->phase == 0 && frame->next < folder.subfolder_count) {
        uint16_t child;
        if (!library_read_index(view->library, LIBRARY_LINKS, folder.first_link + frame->next++,
                                &child) ||
            job->scan.depth == TREE_DEPTH) {
            return NEXT_FAILED;
        }
        for (uint8_t depth = 0; depth < job->scan.depth; depth++) {
            if (job->scan.folders[depth].folder == child) {
                return NEXT_FAILED;
            }
        }
        job->scan.folders[job->scan.depth++] = (FolderFrame){.folder = child};
        return NEXT_AGAIN;
    }
    if (frame->phase == 0) {
        frame->phase = 1;
        frame->next = 0;
        return NEXT_AGAIN;
    }
    if (frame->next >= folder.track_count) {
        job->scan.depth--;
        return NEXT_AGAIN;
    }
    if (!library_read_index(view->library, LIBRARY_LINKS,
                            folder.first_link + folder.subfolder_count + frame->next++, track)) {
        return NEXT_FAILED;
    }
    bool marked = false;
    if ((folder.flags & LIBRARY_FOLDER_SHEET) == 0 && !tree_bit(view, *track, false, &marked)) {
        return NEXT_FAILED;
    }
    return marked ? NEXT_AGAIN : NEXT_TRACK;
}

static bool flush_output(LibraryView *view, uint8_t bank)
{
    ViewPrivate *job = library_view_details(view);
    if (job->output_count == 0) {
        return true;
    }
    if (!work_write(view, bank * BANK_BYTES + job->output_first * 2, job->output,
                    job->output_count * 2u)) {
        return false;
    }
    job->output_count = 0;
    return true;
}

static bool append_track(LibraryView *view, uint16_t track, uint32_t position, uint8_t bank)
{
    ViewPrivate *job = library_view_details(view);
    if (job->output_count == 0) {
        job->output_first = position;
    }
    job->output[job->output_count++] = track;
    return job->output_count < LIBRARY_VIEW_PAGE_TRACKS || flush_output(view, bank);
}

static bool in_record_order(const LibraryView *view)
{
    return view->config.source.kind == BROWSE_ALL_SONGS && !view->config.first_match;
}

static NextTrack list_hits(LibraryView *view, uint32_t count)
{
    ViewPrivate *job = library_view_details(view);
    for (uint32_t index = 0; index < count; index++) {
        uint16_t track;
        if ((job->scan.hits[index / 8u] >> (index % 8u) & 1u) == 0) {
            continue;
        }
        if (!library_read_index(view->library, LIBRARY_TITLE_ORDER, job->source_position + index,
                                &track) ||
            !append_track(view, track, view->count, 0)) {
            return NEXT_FAILED;
        }
        view->count++;
    }
    for (uint32_t index = 0; index < sizeof job->scan.hits; index++) {
        job->scan.hits[index] = 0;
    }
    job->source_position += count;
    return NEXT_AGAIN;
}

static bool find_hits(LibraryView *view, uint32_t count)
{
    ViewPrivate *job = library_view_details(view);
    for (uint32_t index = 0; index < count; index++) {
        uint16_t track;
        if (!library_read_index(view->library, LIBRARY_TITLE_ORDER, job->source_position + index,
                                &track) ||
            track >= library_count(view->library, LIBRARY_TRACKS)) {
            return false;
        }
        bool marked = false;
        if (track / PAGE_TRACKS == job->scan.depth && !tree_bit(view, track, false, &marked)) {
            return false;
        }
        job->scan.hits[index / 8u] |= (uint8_t)(marked << (index % 8u));
    }
    return true;
}

static NextTrack next_title(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    uint32_t count = view->total - job->source_position;
    count = count < LIBRARY_VIEW_PAGE_TRACKS ? count : LIBRARY_VIEW_PAGE_TRACKS;
    if (count == 0 || view->count == job->scan.marked) {
        return NEXT_END;
    }
    if (!find_hits(view, count)) {
        return NEXT_FAILED;
    }
    job->scan.depth++;
    if (job->scan.depth * (uint32_t)PAGE_TRACKS <
        library_music_count(view->library, LIBRARY_TRACKS)) {
        return NEXT_AGAIN;
    }
    job->scan.depth = 0;
    return list_hits(view, count);
}

/* Looks at the songs in the order the library stores them, where the texts of neighbors share
   blocks, and marks the ones that match. Then lists those in the order of their titles. */
static NextTrack next_record(LibraryView *view, uint16_t *track)
{
    ViewPrivate *job = library_view_details(view);
    if (job->scan.tree_phase == TREE_WALK) {
        return next_title(view);
    }
    if (job->source_position == library_music_count(view->library, LIBRARY_TRACKS)) {
        job->scan.tree_phase = TREE_WALK;
        job->source_position = 0;
        return NEXT_AGAIN;
    }
    uint8_t page = (uint8_t)(job->source_position / PAGE_TRACKS);
    if (page != job->scan.tree_page) {
        if (!tree_flush(view)) {
            return NEXT_FAILED;
        }
        for (uint32_t index = 0; index < TREE_CACHE_BYTES; index++) {
            job->scan.tree_cache[index] = 0;
        }
        job->scan.tree_page = page;
        job->scan.tree_dirty = true;
    }
    *track = (uint16_t)job->source_position++;
    return NEXT_TRACK;
}

static NextTrack next_track(LibraryView *view, uint16_t *track)
{
    ViewPrivate *job = library_view_details(view);
    if (in_record_order(view)) {
        return next_record(view, track);
    }
    if (view->config.source.kind == BROWSE_FOLDER_TREE) {
        return tree_next(view, track);
    }
    if (job->source_position >= view->total) {
        return NEXT_END;
    }
    uint32_t position = job->source_position++;
    if (view->config.source.kind == BROWSE_ALBUM_TRACKS) {
        *track = (uint16_t)(job->first + position);
        return NEXT_TRACK;
    }
    LibrarySection section =
        view->config.source.kind == BROWSE_ALL_SONGS ? LIBRARY_TITLE_ORDER : LIBRARY_LINKS;
    return library_read_index(view->library, section, job->first + position, track) ? NEXT_TRACK
                                                                                    : NEXT_FAILED;
}

static bool filters_match(LibraryView *view, uint16_t id, const LibraryTrack *track)
{
    const LibraryViewConfig *config = &view->config;
    if ((config->artist != LIBRARY_NONE && config->artist != track->artist) ||
        (config->genre != LIBRARY_NONE && config->genre != track->genre) ||
        (config->album != LIBRARY_NONE && config->album != track->album) ||
        (config->source.artist != LIBRARY_NONE && config->source.artist != track->artist) ||
        (config->source.genre_plus_one != 0 &&
         config->source.genre_plus_one != track->genre + 1u) ||
        track->duration_ms < config->duration_min_ms ||
        (config->duration_max_ms != 0 && track->duration_ms > config->duration_max_ms)) {
        return false;
    }
    if (config->year_min != 0 || config->year_max != 0) {
        LibraryAlbum album;
        if (!library_view_album(view, track, &album) || album.year < config->year_min ||
            (config->year_max != 0 && album.year > config->year_max)) {
            return false;
        }
    }
    return !library_hidden(view->library, id);
}

static bool predicate_matches(LibraryView *view, uint16_t id, const LibraryTrack *track)
{
    const LibraryViewConfig *config = &view->config;
    LibraryViewAcceptance accepted =
        config->accept == NULL ? LIBRARY_VIEW_ACCEPT : config->accept(config->context, id, track);
    if (accepted == LIBRARY_VIEW_ACCEPT_FAILED) {
        return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
    }
    return accepted == LIBRARY_VIEW_ACCEPT;
}

static void finish_scan(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    if ((view->config.source.kind == BROWSE_FOLDER_TREE && !tree_flush(view)) ||
        !flush_output(view, 0)) {
        return;
    }
    job->bank = 0;
    if (view->count < 2 || view->config.sort == LIBRARY_VIEW_SORT_ORIGINAL ||
        (view->config.sort == LIBRARY_VIEW_SORT_TITLE && !view->config.descending &&
         view->config.source.kind == BROWSE_ALL_SONGS)) {
        view->state = LIBRARY_VIEW_READY;
        return;
    }
    job->sort.width = 1;
    job->sort.base = 0;
    job->sort.merging = false;
    job->sort.page[0] = job->sort.page[1] = UINT32_MAX;
    job->sort.cache.valid = false;
    view->state = LIBRARY_VIEW_SORTING;
}

static void scan_step(LibraryView *view)
{
    uint16_t track;
    NextTrack next = next_track(view, &track);
    if (next == NEXT_END) {
        finish_scan(view);
    } else if (next == NEXT_FAILED) {
        if (view->state == LIBRARY_VIEW_SCANNING) {
            library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
    } else if (next == NEXT_TRACK) {
        view->scanned++;
        LibraryTrack record;
        if (!library_read_track(view->library, track, &record)) {
            library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        } else if (filters_match(view, track, &record) &&
                   library_view_text_matches(view, &record) &&
                   predicate_matches(view, track, &record)) {
            if (record.title_initial != 0 && view->config.source.kind == BROWSE_ALL_SONGS &&
                view->config.sort == LIBRARY_VIEW_SORT_TITLE) {
                view->config.sort = LIBRARY_VIEW_SORT_ORIGINAL;
            }
            if (in_record_order(view)) {
                bool marked;
                library_view_details(view)->scan.marked += tree_bit(view, track, true, &marked);
            } else if (view->count == UINT16_MAX) {
                library_view_fail(view, LIBRARY_VIEW_INVALID);
            } else if (append_track(view, track, view->count, 0)) {
                view->count++;
            }
        }
    }
}

static bool input_track(LibraryView *view, uint32_t position, int slot, uint16_t *track)
{
    ViewPrivate *job = library_view_details(view);
    uint32_t page = position / INPUT_TRACKS;
    if (job->sort.page[slot] != page) {
        uint32_t first = page * INPUT_TRACKS;
        uint32_t count = view->count - first;
        count = count < INPUT_TRACKS ? count : INPUT_TRACKS;
        if (!work_read(view, job->bank * BANK_BYTES + first * 2, job->sort.input[slot],
                       count * 2)) {
            return false;
        }
        job->sort.page[slot] = page;
    }
    *track = job->sort.input[slot][position % INPUT_TRACKS];
    return true;
}

static int compare_number(uint32_t left, uint32_t right)
{
    return left < right ? -1 : left > right ? 1 : 0;
}

static int compare_keys(const char *left, const char *right)
{
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    while (*a != 0 && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

static bool numeric_sort(LibraryViewSort sort)
{
    return sort == LIBRARY_VIEW_SORT_DURATION || sort == LIBRARY_VIEW_SORT_YEAR;
}

static bool load_sort_key(LibraryView *view, uint16_t id, uint32_t *number, char *key)
{
    LibraryTrack track;
    if (!library_read_track(view->library, id, &track)) {
        return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
    }
    if (view->config.sort == LIBRARY_VIEW_SORT_DURATION) {
        *number = track.duration_ms;
        return true;
    }
    if (view->config.sort == LIBRARY_VIEW_SORT_YEAR) {
        LibraryAlbum album;
        if (!library_view_album(view, &track, &album)) {
            return false;
        }
        *number = album.year;
        return true;
    }
    uint32_t field = view->config.sort == LIBRARY_VIEW_SORT_TITLE   ? LIBRARY_VIEW_FIELD_TITLE
                     : view->config.sort == LIBRARY_VIEW_SORT_ALBUM ? LIBRARY_VIEW_FIELD_ALBUM
                                                                    : LIBRARY_VIEW_FIELD_ARTIST;
    return library_view_field_key(view, &track, field, key);
}

static void copy_sort_key(char *to, const char *from)
{
    for (size_t index = 0;; index++) {
        to[index] = from[index];
        if (from[index] == '\0') {
            return;
        }
    }
}

static void store_sort_cache(SortKeyCache *cache, uint16_t track, uint32_t number, const char *key)
{
    cache->track = track;
    cache->number = number;
    cache->valid = true;
    if (key != NULL) {
        copy_sort_key(cache->key, key);
    }
}

static bool prime_sort_cache(LibraryView *view, uint16_t left, uint16_t right)
{
    SortKeyCache *cache = &library_view_details(view)->sort.cache;
    if (cache->valid && (cache->track == left || cache->track == right)) {
        return true;
    }
    cache->valid = false;
    if (!load_sort_key(view, left, &cache->number, cache->key)) {
        return false;
    }
    cache->track = left;
    cache->valid = true;
    return true;
}

static bool choose_left(LibraryView *view, uint16_t left, uint16_t right)
{
    if (!prime_sort_cache(view, left, right)) {
        return false;
    }
    if (left == right) {
        return true;
    }
    SortKeyCache *cache = &library_view_details(view)->sort.cache;
    bool left_cached = cache->track == left;
    uint16_t other = left_cached ? right : left;
    uint32_t other_number = 0;
    char other_key[SORT_KEY_CAPACITY];
    if (!load_sort_key(view, other, &other_number, other_key)) {
        return false;
    }
    bool numeric = numeric_sort(view->config.sort);
    int compared =
        numeric ? compare_number(cache->number, other_number) : compare_keys(cache->key, other_key);
    compared = left_cached ? compared : -compared;
    compared = view->config.descending ? -compared : compared;
    bool take_left = compared <= 0;
    if (take_left == left_cached) {
        store_sort_cache(cache, other, other_number, numeric ? NULL : other_key);
    }
    return take_left;
}

static void merge_begin(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    job->sort.left = job->sort.base;
    job->sort.middle = job->sort.base + job->sort.width;
    if (job->sort.middle > view->count) {
        job->sort.middle = view->count;
    }
    job->sort.right = job->sort.middle;
    job->sort.end = job->sort.middle + job->sort.width;
    if (job->sort.end > view->count) {
        job->sort.end = view->count;
    }
    job->sort.output_position = job->sort.base;
    job->sort.merging = true;
}

static void merge_pass_done(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    if (!flush_output(view, (uint8_t)(job->bank ^ 1u))) {
        return;
    }
    job->bank ^= 1u;
    job->sort.width *= 2;
    job->sort.base = 0;
    job->sort.page[0] = job->sort.page[1] = UINT32_MAX;
    if (job->sort.width >= view->count) {
        view->state = LIBRARY_VIEW_READY;
    }
}

static void sort_step(LibraryView *view)
{
    ViewPrivate *job = library_view_details(view);
    if (!job->sort.merging) {
        if (job->sort.base >= view->count) {
            merge_pass_done(view);
        } else {
            merge_begin(view);
        }
        return;
    }
    if (job->sort.left == job->sort.middle && job->sort.right == job->sort.end) {
        job->sort.base = job->sort.end;
        job->sort.merging = false;
        return;
    }
    uint16_t left = 0;
    uint16_t right = 0;
    bool have_left = job->sort.left < job->sort.middle;
    bool have_right = job->sort.right < job->sort.end;
    if ((have_left && !input_track(view, job->sort.left, 0, &left)) ||
        (have_right && !input_track(view, job->sort.right, 1, &right))) {
        return;
    }
    bool take_left = have_left && (!have_right || choose_left(view, left, right));
    if (view->state != LIBRARY_VIEW_SORTING) {
        return;
    }
    uint16_t chosen = take_left ? left : right;
    if (append_track(view, chosen, job->sort.output_position, (uint8_t)(job->bank ^ 1u))) {
        job->sort.output_position++;
        if (take_left) {
            job->sort.left++;
        } else {
            job->sort.right++;
        }
    }
}

LibraryViewState library_view_step(LibraryView *view)
{
    if (view->state != LIBRARY_VIEW_SCANNING && view->state != LIBRARY_VIEW_SORTING &&
        view->state != LIBRARY_VIEW_READY) {
        return view->state;
    }
    if (!current(view)) {
        tree_discard(view);
        view->state = LIBRARY_VIEW_CHANGED;
    } else if (view->state == LIBRARY_VIEW_SCANNING) {
        scan_step(view);
    } else if (view->state == LIBRARY_VIEW_SORTING) {
        sort_step(view);
    }
    return view->state;
}

void library_view_cancel(LibraryView *view)
{
    tree_discard(view);
    view->state = LIBRARY_VIEW_CANCELLED;
}

bool library_view_read(const LibraryView *view, uint16_t first, uint16_t count, uint16_t *tracks)
{
    if (view->state != LIBRARY_VIEW_READY || !current(view) ||
        (uint32_t)first + count > view->count || (count != 0 && tracks == NULL)) {
        return false;
    }
    if (count == 0) {
        return true;
    }
    bool reverse = view->config.sort == LIBRARY_VIEW_SORT_ORIGINAL && view->config.descending;
    uint32_t position = reverse ? view->count - (uint32_t)first - count : first;
    uint32_t offset = const_details(view)->bank * BANK_BYTES + position * 2;
    if (!view->work.read(view->work.context, offset, tracks, (uint32_t)count * 2)) {
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        if (tracks[index] >= library_count(view->library, LIBRARY_TRACKS)) {
            return false;
        }
    }
    if (reverse) {
        for (uint32_t index = 0; index < count / 2u; index++) {
            uint16_t swap = tracks[index];
            tracks[index] = tracks[count - 1u - index];
            tracks[count - 1u - index] = swap;
        }
    }
    return true;
}

bool library_view_source_read(void *context, uint16_t first, uint16_t count, uint16_t *tracks)
{
    return library_view_read(context, first, count, tracks);
}
