#include "playback/play_queue.h"

#include <stddef.h>

#include "core/seam.h"

enum {
    MOST_ENTRIES = UINT16_MAX,
    STREAM_SCAN_ALBUMS = 16
};

static bool shuffles_albums(const PlayQueue *queue)
{
    return queue->stored_order == NULL && queue->plan.shuffle == SHUFFLE_ALBUMS;
}

static bool anchor_in_list(const PlayQueue *queue)
{
    return queue->anchor_base < queue->base_count;
}

static bool stored_current(const PlayQueue *queue)
{
    const TrackOrder *order = queue->stored_order;
    return order == NULL || (order->valid && queue->stored_generation == order->generation);
}

static bool album_cursor(const PlayQueue *queue, PlayQueueCursor cursor, LibraryAlbum *album)
{
    return cursor.position < queue->count && play_queue_album_at(queue, cursor.position, album) &&
           cursor.album_track < album->track_count &&
           (uint32_t)album->first_track + cursor.album_track <
               library_count(queue->library, LIBRARY_TRACKS);
}

static bool cursor_valid(const PlayQueue *queue, PlayQueueCursor cursor)
{
    if (!shuffles_albums(queue)) {
        return cursor.position < queue->count && cursor.album_track == 0;
    }
    LibraryAlbum album;
    return album_cursor(queue, cursor, &album);
}

void play_queue_stream_init(PlayQueueStream *stream, const PlayQueue *queue)
{
    bool usable =
        stored_current(queue) && (queue->count == 0 || cursor_valid(queue, queue->cursor));
    *stream = (PlayQueueStream){.queue = *queue,
                                .count = queue->count,
                                .current = queue->cursor.position,
                                .result = shuffles_albums(queue) ? STORE_WORKING : STORE_DONE};
    if (!usable) {
        stream->result = STORE_FAILED;
    }
}

static bool scan_album(PlayQueueStream *stream)
{
    LibraryAlbum album;
    PlayQueueCursor cursor = stream->queue.cursor;
    if (!play_queue_album_at(&stream->queue, stream->scan, &album) || album.track_count == 0 ||
        stream->total + album.track_count > MOST_ENTRIES) {
        return false;
    }
    if (stream->scan == cursor.position) {
        if (cursor.album_track >= album.track_count) {
            return false;
        }
        stream->current = (uint16_t)(stream->total + cursor.album_track);
    }
    stream->total += album.track_count;
    stream->scan++;
    return true;
}

StoreResult play_queue_stream_prepare(PlayQueueStream *stream)
{
    if (stream->result != STORE_WORKING) {
        return stream->result;
    }
    for (int step = 0; step < STREAM_SCAN_ALBUMS && stream->scan < stream->queue.count; step++) {
        if (!scan_album(stream)) {
            stream->result = STORE_FAILED;
            return stream->result;
        }
    }
    if (stream->scan == stream->queue.count) {
        stream->count = (uint16_t)stream->total;
        stream->result = STORE_DONE;
    }
    return stream->result;
}

static bool walk_album(PlayQueueStream *stream)
{
    PlayQueueWalk *walk = &stream->walk;
    if (!walk->has_album) {
        walk->has_album =
            play_queue_album_at(&stream->queue, walk->cursor.position, &walk->album) &&
            walk->album.track_count > 0;
    }
    return walk->has_album;
}

static void walk_advance(PlayQueueWalk *walk, uint16_t count)
{
    walk->position += count;
    walk->cursor.album_track = (uint16_t)(walk->cursor.album_track + count);
    if (walk->cursor.album_track == walk->album.track_count) {
        walk->cursor.position++;
        walk->cursor.album_track = 0;
        walk->has_album = false;
    }
}

static bool walk_to(PlayQueueStream *stream, uint16_t first)
{
    PlayQueueWalk *walk = &stream->walk;
    if (first < walk->position) {
        *walk = (PlayQueueWalk){0};
    }
    while (walk->position < first) {
        if (!walk_album(stream)) {
            return false;
        }
        uint32_t left = (uint32_t)walk->album.track_count - walk->cursor.album_track;
        uint32_t skip = first - walk->position;
        walk_advance(walk, (uint16_t)(skip < left ? skip : left));
    }
    return true;
}

static bool read_albums(PlayQueueStream *stream, uint16_t first, uint16_t count, uint16_t *tracks)
{
    PlayQueueWalk *walk = &stream->walk;
    uint32_t limit = library_count(stream->queue.library, LIBRARY_TRACKS);
    if (!walk_to(stream, first)) {
        return false;
    }
    for (uint16_t index = 0; index < count; index++) {
        if (!walk_album(stream)) {
            return false;
        }
        uint32_t track = (uint32_t)walk->album.first_track + walk->cursor.album_track;
        if (track >= limit || track >= MOST_ENTRIES) {
            return false;
        }
        tracks[index] = (uint16_t)track;
        walk_advance(walk, 1);
    }
    return true;
}

static bool read_entries(const PlayQueue *queue, uint16_t first, uint16_t count, uint16_t *tracks)
{
    if (queue->stored_order != NULL && !queue->permute_order) {
        return stored_current(queue) && track_order_read(queue->stored_order, first, count, tracks);
    }
    for (uint16_t index = 0; index < count; index++) {
        PlayQueueCursor cursor = {.position = (uint16_t)(first + index)};
        if (!play_queue_track_at(queue, cursor, &tracks[index])) {
            return false;
        }
    }
    return true;
}

CORE_COLD static bool read_links(PlayQueueStream *stream, uint16_t first, uint16_t count,
                                 uint16_t *tracks)
{
    const Library *library = stream->queue.library;
    LibraryGroup links;
    if (!browse_track_links(library, stream->queue.plan.source, &links)) {
        return false;
    }
    PlayQueueWalk *walk = &stream->walk;
    if (first < walk->position) {
        *walk = (PlayQueueWalk){0};
    }
    while (count != 0 && walk->cursor.position < links.link_count) {
        uint16_t track = 0;
        if (!library_read_index(library, LIBRARY_LINKS, links.first_link + walk->cursor.position,
                                &track)) {
            return false;
        }
        walk->cursor.position++;
        if (!library_hidden(library, track) && walk->position++ >= first) {
            *tracks++ = track;
            count--;
        }
    }
    return count == 0;
}

bool play_queue_stream_read(PlayQueueStream *stream, uint16_t first, uint16_t count,
                            uint16_t *tracks)
{
    if (stream->result != STORE_DONE || first > stream->count || count > stream->count - first ||
        (count > 0 && tracks == NULL)) {
        return false;
    }
    if (count == 0) {
        return true;
    }
    if (shuffles_albums(&stream->queue)) {
        return read_albums(stream, first, count, tracks);
    }
    const PlayQueue *queue = &stream->queue;
    BrowseKind kind = queue->plan.source.kind;
    if (queue->stored_order == NULL && queue->plan.shuffle == SHUFFLE_OFF &&
        anchor_in_list(queue) && (kind == BROWSE_FOLDER || kind == BROWSE_PLAYLIST_TRACKS)) {
        return read_links(stream, first, count, tracks);
    }
    return read_entries(queue, first, count, tracks);
}

static bool stream_read(void *context, uint16_t first, uint16_t count, uint16_t *tracks)
{
    return play_queue_stream_read(context, first, count, tracks);
}

TrackOrderSource play_queue_stream_source(PlayQueueStream *stream)
{
    return (TrackOrderSource){.read = stream_read, .context = stream, .count = stream->count};
}
