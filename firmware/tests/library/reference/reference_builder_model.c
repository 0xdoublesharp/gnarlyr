#include <stddef.h>

#include "core/hash.h"
#include "library/library.h"
#include "library/sort_key.h"
#include "reference_internal.h"

typedef enum TrackField {
    FIELD_TITLE,
    FIELD_ARTIST,
    FIELD_ALBUM_ARTIST,
    FIELD_ALBUM,
    FIELD_GENRE,
    FIELD_FILE_NAME
} TrackField;

typedef struct SortContext {
    const ReferenceBuilder *builder;
    const LibraryModel *model;
    TrackField field;
} SortContext;

static uint32_t field_of(const TrackRecord *track, TrackField field)
{
    switch (field) {
    case FIELD_TITLE:
        return track->title;
    case FIELD_ARTIST:
        return track->artist;
    case FIELD_ALBUM_ARTIST:
        return track->album_artist;
    case FIELD_ALBUM:
        return track->album;
    case FIELD_GENRE:
        return track->genre;
    case FIELD_FILE_NAME:
        return track->file_name;
    }
    return track->title;
}

static uint32_t track_field(const ReferenceBuilder *builder, uint32_t track, TrackField field)
{
    return field_of(reference_track(builder, track), field);
}

static int compare_numbers(uint32_t left, uint32_t right)
{
    return left < right ? -1 : left > right ? 1 : 0;
}

static int by_field_key(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    return reference_compare_keys(sort->builder, track_field(sort->builder, left, sort->field),
                                  track_field(sort->builder, right, sort->field));
}

static uint16_t *identity(Work *work, uint32_t count)
{
    uint16_t *items = reference_work_alloc(work, count * 2);
    for (uint32_t index = 0; items != NULL && index < count; index++) {
        items[index] = (uint16_t)index;
    }
    return items;
}

static bool build_name_index(const ReferenceBuilder *builder, Work *work, TrackField field,
                             NameIndex *index, uint16_t *scratch)
{
    uint32_t count = builder->track_count;
    SortContext sort = {.builder = builder, .field = field};
    uint16_t *order = identity(work, count);
    index->group_of_track = reference_work_alloc(work, count * 2);
    index->display = reference_work_alloc(work, count * 4);
    if (work->failed) {
        return false;
    }
    reference_stable_sort(order, scratch, count, by_field_key, &sort);
    index->count = 0;
    for (uint32_t position = 0; position < count; position++) {
        uint32_t text = track_field(builder, order[position], field);
        if (position == 0 ||
            reference_compare_keys(builder, track_field(builder, order[position - 1], field),
                                   text) != 0) {
            index->display[index->count++] = text;
        }
        index->group_of_track[order[position]] = (uint16_t)(index->count - 1);
    }
    return true;
}

static int by_album_key(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    int artist =
        reference_compare_keys(sort->builder, track_field(sort->builder, left, FIELD_ALBUM_ARTIST),
                               track_field(sort->builder, right, FIELD_ALBUM_ARTIST));
    return artist != 0 ? artist
                       : reference_compare_keys(sort->builder,
                                                track_field(sort->builder, left, FIELD_ALBUM),
                                                track_field(sort->builder, right, FIELD_ALBUM));
}

static uint16_t most_common_genre_track(const ReferenceBuilder *builder, const uint16_t *members,
                                        uint32_t count)
{
    uint16_t best = members[0];
    uint32_t best_count = 0;
    for (uint32_t index = 0; index < count; index++) {
        uint32_t genre = reference_track(builder, members[index])->genre;
        bool seen = false;
        for (uint32_t earlier = 0; earlier < index && !seen; earlier++) {
            seen = reference_track(builder, members[earlier])->genre == genre;
        }
        uint32_t occurrences = 0;
        for (uint32_t other = index; !seen && other < count; other++) {
            occurrences += reference_track(builder, members[other])->genre == genre;
        }
        if (occurrences > best_count) {
            best_count = occurrences;
            best = members[index];
        }
    }
    return best;
}

static uint16_t earliest_year(const ReferenceBuilder *builder, const uint16_t *members,
                              uint32_t count)
{
    uint16_t year = 0;
    for (uint32_t index = 0; index < count; index++) {
        uint16_t candidate = reference_track(builder, members[index])->year;
        if (candidate != 0 && (year == 0 || candidate < year)) {
            year = candidate;
        }
    }
    return year;
}

static int compare_by_value(const ReferenceBuilder *builder, uint32_t left, uint32_t right)
{
    char a[SORT_KEY_CAPACITY];
    char b[SORT_KEY_CAPACITY];
    size_t na = sort_key_make(reference_text(builder, left), a, sizeof a);
    size_t nb = sort_key_make(reference_text(builder, right), b, sizeof b);
    return sort_path_key_compare((const uint8_t *)a, na, (const uint8_t *)b, nb);
}

static int by_track_order(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    const TrackRecord *a = reference_track(sort->builder, left);
    const TrackRecord *b = reference_track(sort->builder, right);
    int disc = compare_numbers(a->disc, b->disc);
    int number = compare_numbers(a->number, b->number);
    if (disc != 0 || number != 0) {
        return disc != 0 ? disc : number;
    }
    TrackField tie = a->number == UINT8_MAX ? FIELD_FILE_NAME : sort->field;
    return compare_by_value(sort->builder, field_of(a, tie), field_of(b, tie));
}

static void describe_album(const ReferenceBuilder *builder, const LibraryModel *model,
                           AlbumModel *album, uint16_t *scratch)
{
    const uint16_t *members = model->album_members + album->member_start;
    uint16_t first = members[0];
    uint16_t genre_track = most_common_genre_track(builder, members, album->track_count);
    album->first_seen = first;
    album->title = reference_track(builder, first)->album;
    album->album_artist = model->album_artists.group_of_track[first];
    album->genre = model->genres.group_of_track[genre_track];
    album->year = earliest_year(builder, members, album->track_count);
    SortContext sort = {.builder = builder, .field = FIELD_TITLE};
    reference_stable_sort(model->album_members + album->member_start, scratch, album->track_count,
                          by_track_order, &sort);
}

static bool group_albums(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                         uint16_t *scratch)
{
    uint32_t count = builder->track_count;
    SortContext sort = {.builder = builder};
    model->album_members = identity(work, count);
    model->albums =
        reference_work_alloc(work, (count > 0 ? count : 1) * (uint32_t)sizeof(AlbumModel));
    if (work->failed) {
        return false;
    }
    reference_stable_sort(model->album_members, scratch, count, by_album_key, &sort);
    model->album_count = 0;
    for (uint32_t position = 0; position < count; position++) {
        if (position == 0 || by_album_key(&sort, model->album_members[position - 1],
                                          model->album_members[position]) != 0) {
            model->albums[model->album_count++] =
                (AlbumModel){.member_start = (uint16_t)position, .track_count = 0};
        }
        model->albums[model->album_count - 1].track_count++;
    }
    for (uint32_t album = 0; album < model->album_count; album++) {
        describe_album(builder, model, &model->albums[album], scratch);
    }
    return true;
}

static int by_first_seen(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    return compare_numbers(sort->model->albums[left].first_seen,
                           sort->model->albums[right].first_seen);
}

static int by_album_title(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    const LibraryModel *model = sort->model;
    const AlbumModel *a = &model->albums[left];
    const AlbumModel *b = &model->albums[right];
    int title = reference_compare_keys(sort->builder, a->title, b->title);
    if (title != 0) {
        return title;
    }
    return reference_compare_keys(sort->builder, model->album_artists.display[a->album_artist],
                                  model->album_artists.display[b->album_artist]);
}

static bool order_albums(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                         uint16_t *scratch)
{
    SortContext sort = {.builder = builder, .model = model};
    uint16_t *order = identity(work, model->album_count);
    AlbumModel *ordered = reference_work_alloc(
        work, (model->album_count > 0 ? model->album_count : 1u) * (uint32_t)sizeof(AlbumModel));
    if (work->failed) {
        return false;
    }
    reference_stable_sort(order, scratch, model->album_count, by_first_seen, &sort);
    reference_stable_sort(order, scratch, model->album_count, by_album_title, &sort);
    for (uint32_t index = 0; index < model->album_count; index++) {
        ordered[index] = model->albums[order[index]];
    }
    model->albums = ordered;
    return true;
}

static bool order_tracks(const ReferenceBuilder *builder, Work *work, LibraryModel *model)
{
    uint32_t count = builder->track_count;
    model->final_tracks = reference_work_alloc(work, count * 2 + 2);
    model->track_album = reference_work_alloc(work, count * 2 + 2);
    if (work->failed) {
        return false;
    }
    uint32_t position = 0;
    for (uint32_t album = 0; album < model->album_count; album++) {
        AlbumModel *record = &model->albums[album];
        record->first_track = (uint16_t)position;
        for (uint32_t member = 0; member < record->track_count; member++) {
            model->final_tracks[position] = model->album_members[record->member_start + member];
            model->track_album[position++] = (uint16_t)album;
        }
    }
    return true;
}

static int by_chronology(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    const AlbumModel *a = &sort->model->albums[left];
    const AlbumModel *b = &sort->model->albums[right];
    int year = compare_numbers(a->year, b->year);
    return year != 0 ? year : reference_compare_keys(sort->builder, a->title, b->title);
}

static int by_title_only(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    return reference_compare_keys(sort->builder, sort->model->albums[left].title,
                                  sort->model->albums[right].title);
}

static void count_group_albums(const LibraryModel *model, const NameIndex *index, GroupLinks *links,
                               uint32_t *seen)
{
    for (uint32_t album = 0; album < model->album_count; album++) {
        const AlbumModel *record = &model->albums[album];
        for (uint32_t member = 0; member < record->track_count; member++) {
            uint16_t group =
                index->group_of_track[model->final_tracks[record->first_track + member]];
            if (seen[group] != album + 1) {
                seen[group] = album + 1;
                links->count[group]++;
            }
        }
    }
}

static void fill_group_albums(const LibraryModel *model, const NameIndex *index, GroupLinks *links,
                              uint32_t *seen)
{
    for (uint32_t album = 0; album < model->album_count; album++) {
        const AlbumModel *record = &model->albums[album];
        for (uint32_t member = 0; member < record->track_count; member++) {
            uint16_t group =
                index->group_of_track[model->final_tracks[record->first_track + member]];
            if (seen[group] != album + 1) {
                seen[group] = album + 1;
                links->albums[links->first[group] + links->count[group]++] = (uint16_t)album;
            }
        }
    }
}

static bool build_group_links(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                              const NameIndex *index, GroupLinks *links, IndexCompare order,
                              uint16_t *scratch)
{
    uint32_t groups = index->count > 0 ? index->count : 1u;
    links->first = reference_work_alloc(work, groups * 4);
    links->count = reference_work_alloc(work, groups * 2);
    uint32_t *seen = reference_work_alloc(work, groups * 4);
    if (work->failed) {
        return false;
    }
    for (uint32_t group = 0; group < groups; group++) {
        links->count[group] = 0;
        seen[group] = 0;
    }
    count_group_albums(model, index, links, seen);
    links->total = 0;
    for (uint32_t group = 0; group < index->count; group++) {
        links->first[group] = links->total;
        links->total += links->count[group];
        links->count[group] = 0;
        seen[group] = 0;
    }
    links->albums = reference_work_alloc(work, links->total * 2 + 2);
    if (work->failed) {
        return false;
    }
    fill_group_albums(model, index, links, seen);
    SortContext sort = {.builder = builder, .model = model};
    for (uint32_t group = 0; group < index->count; group++) {
        reference_stable_sort(links->albums + links->first[group], scratch, links->count[group],
                              order, &sort);
    }
    return true;
}

static int by_folder_name(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    uint32_t a = reference_folder(sort->builder, left)->name;
    uint32_t b = reference_folder(sort->builder, right)->name;
    int key = compare_by_value(sort->builder, a, b);
    return key != 0 ? key : reference_compare_raw(sort->builder, a, b);
}

typedef struct FolderTree {
    uint16_t *children;
    uint32_t *child_start;
    uint16_t *child_count;
    uint16_t *new_index;
    uint16_t *order;
    uint16_t *track_start_of_node;
    uint16_t *tracks;
    uint16_t *track_count_of_node;
    uint16_t *titled;
    uint8_t *flags;
} FolderTree;

static bool collect_children(const ReferenceBuilder *builder, Work *work, FolderTree *tree,
                             uint16_t *scratch)
{
    uint32_t nodes = builder->folder_count;
    tree->children = reference_work_alloc(work, nodes * 2);
    tree->child_start = reference_work_alloc(work, nodes * 4);
    tree->child_count = reference_work_alloc(work, nodes * 2);
    if (work->failed) {
        return false;
    }
    for (uint32_t node = 0; node < nodes; node++) {
        tree->child_count[node] = 0;
    }
    for (uint32_t node = 1; node < nodes; node++) {
        tree->child_count[reference_folder(builder, node)->parent]++;
    }
    uint32_t total = 0;
    for (uint32_t node = 0; node < nodes; node++) {
        tree->child_start[node] = total;
        total += tree->child_count[node];
        tree->child_count[node] = 0;
    }
    for (uint32_t node = 1; node < nodes; node++) {
        uint16_t parent = reference_folder(builder, node)->parent;
        tree->children[tree->child_start[parent] + tree->child_count[parent]++] = (uint16_t)node;
    }
    SortContext sort = {.builder = builder};
    for (uint32_t node = 0; node < nodes; node++) {
        reference_stable_sort(tree->children + tree->child_start[node], scratch,
                              tree->child_count[node], by_folder_name, &sort);
    }
    return true;
}

static bool number_folders(const ReferenceBuilder *builder, Work *work, FolderTree *tree)
{
    uint32_t nodes = builder->folder_count;
    tree->new_index = reference_work_alloc(work, nodes * 2);
    tree->order = reference_work_alloc(work, nodes * 2);
    uint16_t *stack = reference_work_alloc(work, nodes * 2);
    uint16_t *next = reference_work_alloc(work, nodes * 2);
    if (work->failed) {
        return false;
    }
    uint32_t depth = 1;
    uint32_t numbered = 1;
    stack[0] = 0;
    next[0] = 0;
    tree->new_index[0] = 0;
    tree->order[0] = 0;
    while (depth > 0) {
        uint16_t node = stack[depth - 1];
        if (next[depth - 1] >= tree->child_count[node]) {
            depth--;
            continue;
        }
        uint16_t child = tree->children[tree->child_start[node] + next[depth - 1]++];
        tree->new_index[child] = (uint16_t)numbered;
        tree->order[numbered++] = child;
        stack[depth] = child;
        next[depth++] = 0;
    }
    return true;
}

static int by_file_name(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    return compare_by_value(
        sort->builder, reference_track(sort->builder, sort->model->final_tracks[left])->file_name,
        reference_track(sort->builder, sort->model->final_tracks[right])->file_name);
}

static int by_folder_number(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    return by_track_order(context, sort->model->final_tracks[left],
                          sort->model->final_tracks[right]);
}

static int by_title_then_artist(const void *context, uint16_t left, uint16_t right)
{
    const SortContext *sort = context;
    const TrackRecord *a = reference_track(sort->builder, sort->model->final_tracks[left]);
    const TrackRecord *b = reference_track(sort->builder, sort->model->final_tracks[right]);
    int title = compare_by_value(sort->builder, a->title, b->title);
    return title != 0 ? title : reference_compare_keys(sort->builder, a->artist, b->artist);
}

typedef struct FolderSongs {
    const SortContext *sort;
    uint16_t *tracks;
    uint32_t count;
} FolderSongs;

static const TrackRecord *folder_song(const FolderSongs *songs, uint32_t index)
{
    return reference_track(songs->sort->builder,
                           songs->sort->model->final_tracks[songs->tracks[index]]);
}

static bool all_numbered(const FolderSongs *songs)
{
    for (uint32_t index = 0; index < songs->count; index++) {
        if (folder_song(songs, index)->number == 0) {
            return false;
        }
    }
    return true;
}

static bool one_album(const FolderSongs *songs)
{
    for (uint32_t index = 0; index < songs->count; index++) {
        const TrackRecord *song = folder_song(songs, index);
        if (song->album_guessed ||
            reference_compare_keys(songs->sort->builder, folder_song(songs, 0)->album,
                                   song->album) != 0) {
            return false;
        }
    }
    return true;
}

static bool counts_through(const FolderSongs *songs)
{
    uint32_t disc = 0;
    uint32_t number = 0;
    for (uint32_t index = 0; index < songs->count; index++) {
        const TrackRecord *song = folder_song(songs, index);
        if (song->number != number + 1 && (song->number != 1 || song->disc <= disc)) {
            return false;
        }
        disc = song->disc;
        number = song->number;
    }
    return true;
}

static uint32_t name_number(const char *name)
{
    if (*name < '0' || *name > '9') {
        return 0;
    }
    uint32_t hash = HASH_START;
    while (*name != '\0') {
        unsigned char letter = (unsigned char)*name;
        if (letter >= 0x80 || (letter >= 'A' && letter <= 'Z') ||
            (letter >= 'a' && letter <= 'z')) {
            break;
        }
        if (letter < '0' || letter > '9') {
            name++;
            continue;
        }
        const char *start = name;
        while (*name >= '0' && *name <= '9') {
            name++;
        }
        while (start + 1 < name && *start == '0') {
            start++;
        }
        hash = hash_mix_byte(hash, '-');
        hash = hash_update(hash, start, (size_t)(name - start));
    }
    return hash == 0 ? 1u : hash;
}

static bool names_numbered(const FolderSongs *songs)
{
    uint32_t fresh = 0;
    uint32_t last = 0;
    for (uint32_t index = 0; index < songs->count; index++) {
        uint32_t number =
            name_number(reference_text(songs->sort->builder, folder_song(songs, index)->file_name));
        fresh += number != 0 && number != last;
        last = number;
    }
    return 2 * fresh > songs->count;
}

static int by_position(const void *context, uint16_t left, uint16_t right)
{
    (void)context;
    return compare_numbers(left, right);
}

static uint8_t order_folder(const FolderSongs *songs, uint16_t *titled, uint16_t *scratch)
{
    const SortContext *sort = songs->sort;
    reference_stable_sort(songs->tracks, scratch, songs->count, by_folder_number, sort);
    if (all_numbered(songs) && (one_album(songs) || counts_through(songs))) {
        return 0;
    }
    reference_stable_sort(songs->tracks, scratch, songs->count, by_file_name, sort);
    if (names_numbered(songs)) {
        return LIBRARY_FOLDER_NAMED;
    }
    for (uint32_t index = 0; index < songs->count; index++) {
        titled[index] = songs->tracks[index];
    }
    reference_stable_sort(titled, scratch, songs->count, by_position, sort);
    reference_stable_sort(titled, scratch, songs->count, by_title_then_artist, sort);
    return LIBRARY_FOLDER_NAMED | LIBRARY_FOLDER_TITLED;
}

static bool collect_folder_tracks(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                                  FolderTree *tree, uint16_t *scratch)
{
    uint32_t nodes = builder->folder_count;
    uint32_t count = builder->track_count;
    tree->track_start_of_node = reference_work_alloc(work, nodes * 2);
    tree->track_count_of_node = reference_work_alloc(work, nodes * 2);
    tree->tracks = reference_work_alloc(work, count * 2 + 2);
    tree->titled = reference_work_alloc(work, count * 2 + 2);
    tree->flags = reference_work_alloc(work, nodes);
    if (work->failed) {
        return false;
    }
    for (uint32_t node = 0; node < nodes; node++) {
        tree->track_count_of_node[node] = 0;
    }
    for (uint32_t position = 0; position < count; position++) {
        tree->track_count_of_node[reference_track(builder, model->final_tracks[position])
                                      ->folder]++;
    }
    uint32_t total = 0;
    for (uint32_t node = 0; node < nodes; node++) {
        tree->track_start_of_node[node] = (uint16_t)total;
        total += tree->track_count_of_node[node];
        tree->track_count_of_node[node] = 0;
    }
    for (uint32_t position = 0; position < count; position++) {
        uint16_t node = reference_track(builder, model->final_tracks[position])->folder;
        tree->tracks[tree->track_start_of_node[node] + tree->track_count_of_node[node]++] =
            (uint16_t)position;
    }
    SortContext sort = {.builder = builder, .model = model, .field = FIELD_FILE_NAME};
    for (uint32_t node = 0; node < nodes; node++) {
        uint32_t start = tree->track_start_of_node[node];
        FolderSongs songs = {.sort = &sort,
                             .tracks = tree->tracks + start,
                             .count = tree->track_count_of_node[node]};
        tree->flags[node] = order_folder(&songs, tree->titled + start, scratch);
    }
    return true;
}

static uint32_t put_folder_links(LibraryModel *model, const FolderTree *tree, uint16_t node,
                                 const uint16_t *tracks)
{
    uint32_t links = model->folder_link_count;
    for (uint32_t child = 0; child < tree->child_count[node]; child++) {
        model->folder_links[links++] =
            tree->new_index[tree->children[tree->child_start[node] + child]];
    }
    for (uint32_t track = 0; track < tree->track_count_of_node[node]; track++) {
        model->folder_links[links++] = tracks[tree->track_start_of_node[node] + track];
    }
    return links;
}

static bool write_folder_models(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                                const FolderTree *tree)
{
    uint32_t nodes = builder->folder_count;
    model->folder_count = (uint16_t)nodes;
    model->folders = reference_work_alloc(work, nodes * (uint32_t)sizeof(FolderModel));
    model->folder_links = reference_work_alloc(work, (nodes + builder->track_count) * 4 + 2);
    model->track_folder = reference_work_alloc(work, builder->track_count * 2 + 2);
    if (work->failed) {
        return false;
    }
    model->folder_link_count = 0;
    for (uint32_t index = 0; index < nodes; index++) {
        uint16_t node = tree->order[index];
        const FolderNode *folder = reference_folder(builder, node);
        model->folders[index] =
            (FolderModel){.name = folder->name,
                          .parent = node == 0 ? REFERENCE_NONE : tree->new_index[folder->parent],
                          .subfolder_count = tree->child_count[node],
                          .track_count = tree->track_count_of_node[node],
                          .node = node,
                          .flags = tree->flags[node],
                          .first_link = model->folder_link_count};
        model->folder_link_count = put_folder_links(model, tree, node, tree->tracks);
        if ((tree->flags[node] & LIBRARY_FOLDER_TITLED) != 0) {
            model->folder_link_count = put_folder_links(model, tree, node, tree->titled);
        }
        for (uint32_t track = 0; track < tree->track_count_of_node[node]; track++) {
            model->track_folder[tree->tracks[tree->track_start_of_node[node] + track]] =
                (uint16_t)index;
        }
    }
    return true;
}

static bool build_folders(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                          uint16_t *scratch)
{
    FolderTree tree;
    return collect_children(builder, work, &tree, scratch) &&
           number_folders(builder, work, &tree) &&
           collect_folder_tracks(builder, work, model, &tree, scratch) &&
           write_folder_models(builder, work, model, &tree);
}

static bool build_title_order(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                              uint16_t *scratch)
{
    SortContext sort = {.builder = builder, .model = model};
    model->title_order = identity(work, builder->track_count + 1);
    if (work->failed) {
        return false;
    }
    reference_stable_sort(model->title_order, scratch, builder->track_count, by_title_then_artist,
                          &sort);
    return true;
}

static bool build_name_indexes(const ReferenceBuilder *builder, Work *work, LibraryModel *model,
                               uint16_t *scratch)
{
    return build_name_index(builder, work, FIELD_ALBUM_ARTIST, &model->album_artists, scratch) &&
           build_name_index(builder, work, FIELD_ARTIST, &model->artists, scratch) &&
           build_name_index(builder, work, FIELD_GENRE, &model->genres, scratch);
}

bool reference_build_model(ReferenceBuilder *builder, Work *work, LibraryModel *model)
{
    *model = (LibraryModel){.track_count = builder->track_count};
    uint32_t largest =
        builder->track_count > builder->folder_count ? builder->track_count : builder->folder_count;
    uint16_t *scratch = reference_work_alloc(work, largest * 2 + 2);
    if (scratch == NULL) {
        return false;
    }
    return build_name_indexes(builder, work, model, scratch) &&
           group_albums(builder, work, model, scratch) &&
           order_albums(builder, work, model, scratch) && order_tracks(builder, work, model) &&
           build_group_links(builder, work, model, &model->artists, &model->artist_links,
                             by_chronology, scratch) &&
           build_group_links(builder, work, model, &model->album_artists,
                             &model->album_artist_links, by_chronology, scratch) &&
           build_group_links(builder, work, model, &model->genres, &model->genre_links,
                             by_title_only, scratch) &&
           build_folders(builder, work, model, scratch) &&
           build_title_order(builder, work, model, scratch);
}
