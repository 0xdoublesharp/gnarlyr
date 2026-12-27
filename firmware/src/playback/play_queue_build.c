#include "playback/play_queue.h"

#include <stddef.h>

#include "core/seam.h"
#include "library/library_content.h"

enum {
    MOST_ENTRIES = UINT16_MAX
};

static bool shuffles_albums(const PlayQueue *queue)
{
    return queue->stored_order == NULL && queue->plan.shuffle == SHUFFLE_ALBUMS;
}

static bool anchor_in_list(const PlayQueue *queue)
{
    return queue->anchor_base < queue->base_count;
}

static bool source_track(const PlayQueue *queue, uint32_t position, uint16_t *track)
{
    BrowseItem item;
    if (!browse_item(queue->library, queue->plan.source, position, &item) ||
        item.kind != BROWSE_ITEM_TRACK) {
        return false;
    }
    *track = item.index;
    return true;
}

static bool base_value(const PlayQueue *queue, uint32_t base, uint16_t *value)
{
    if (base >= queue->base_count) {
        return false;
    }
    if (shuffles_albums(queue)) {
        *value = (uint16_t)base;
        return true;
    }
    return source_track(queue, queue->first_track + base, value);
}

static uint32_t first_track_position(const PlayQueue *queue, uint32_t available)
{
    uint16_t track = 0;
    uint32_t position = 0;
    while (position < available && !source_track(queue, position, &track)) {
        position++;
    }
    return position;
}

static uint16_t find_anchor(const PlayQueue *queue)
{
    BrowseKind kind = queue->plan.source.kind;
    if (kind == BROWSE_PLAYLIST_TRACKS || kind == BROWSE_FOLDER || kind == BROWSE_FOLDER_TREE ||
        kind == BROWSE_ALBUM_TRACKS) {
        uint32_t position = 0;
        return browse_find_track(queue->library, queue->plan.source, queue->anchor_value,
                                 &position) &&
                       position < queue->base_count
                   ? (uint16_t)position
                   : queue->base_count;
    }
    uint16_t track = 0;
    for (uint16_t base = 0; base < queue->base_count; base++) {
        if (base_value(queue, base, &track) && track == queue->anchor_value) {
            return base;
        }
    }
    return queue->base_count;
}

static void finish_layout(PlayQueue *queue)
{
    bool shuffled = queue->plan.shuffle != SHUFFLE_OFF;
    if (!anchor_in_list(queue) && queue->base_count == MOST_ENTRIES) {
        queue->base_count--;
        queue->anchor_base = queue->base_count;
    }
    queue->count = anchor_in_list(queue) ? queue->base_count : (uint16_t)(queue->base_count + 1);
    queue->cursor.position = !shuffled && anchor_in_list(queue) ? queue->anchor_base : 0;
    queue->order = permutation_make(shuffled ? (uint32_t)queue->count - 1 : 0, queue->plan.seed);
}

CORE_COLD static bool build_track_queue(PlayQueue *queue)
{
    uint32_t available = browse_count(queue->library, queue->plan.source);
    queue->first_track = first_track_position(queue, available);
    uint32_t tracks = available - queue->first_track;
    queue->base_count = (uint16_t)(tracks < MOST_ENTRIES ? tracks : MOST_ENTRIES);
    queue->anchor_value = queue->plan.anchor_track;
    queue->anchor_base = find_anchor(queue);
    finish_layout(queue);
    return true;
}

CORE_COLD static bool build_album_queue(PlayQueue *queue)
{
    LibraryTrack anchor;
    LibraryAlbum album;
    uint32_t albums = library_music_count(queue->library, LIBRARY_ALBUMS);
    uint32_t tracks = library_count(queue->library, LIBRARY_TRACKS);
    if (!library_read_track(queue->library, queue->plan.anchor_track, &anchor) ||
        !library_read_album(queue->library, anchor.album, &album) || anchor.album >= albums ||
        queue->plan.anchor_track < album.first_track ||
        queue->plan.anchor_track >= (uint32_t)album.first_track + album.track_count ||
        (uint32_t)album.first_track + album.track_count > tracks) {
        return false;
    }
    queue->base_count = (uint16_t)(albums < MOST_ENTRIES ? albums : MOST_ENTRIES);
    queue->anchor_value = anchor.album;
    queue->anchor_base = anchor.album;
    finish_layout(queue);
    queue->cursor.album_track = (uint16_t)(queue->plan.anchor_track - album.first_track);
    return true;
}

bool play_queue_build(PlayQueue *queue, const Library *library, PlayQueuePlan plan)
{
    *queue = (PlayQueue){.library = library, .plan = plan};
    return shuffles_albums(queue) ? build_album_queue(queue) : build_track_queue(queue);
}

static bool order_matches(const Library *library, const TrackOrder *order)
{
    uint32_t fingerprint = 0;
    return order != NULL && order->valid && !order->needs_reload &&
           library_content_fingerprint(library, &fingerprint) &&
           order->config.fingerprint == fingerprint &&
           order->config.track_limit == library_count(library, LIBRARY_TRACKS);
}

bool play_queue_use_order(PlayQueue *queue, const Library *library, const TrackOrder *order,
                          PlayQueuePlan plan)
{
    if (!order_matches(library, order)) {
        return false;
    }
    *queue = (PlayQueue){.library = library,
                         .plan = plan,
                         .count = order->count,
                         .stored_order = order,
                         .stored_generation = order->generation};
    return true;
}
