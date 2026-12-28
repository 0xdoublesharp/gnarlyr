#include "playback/play_queue.h"

#include <stddef.h>

static bool shuffles_albums(const PlayQueue *queue)
{
    return queue->stored_order == NULL && queue->plan.shuffle == SHUFFLE_ALBUMS;
}

static bool anchor_in_list(const PlayQueue *queue)
{
    return queue->anchor_base < queue->base_count;
}

__attribute__((noinline)) static bool source_track(const PlayQueue *queue, uint32_t position,
                                                   uint16_t *track)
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

static bool stored_current(const PlayQueue *queue)
{
    const TrackOrder *order = queue->stored_order;
    return order == NULL || (order->valid && queue->stored_generation == order->generation);
}

static bool entry_at(const PlayQueue *queue, uint16_t position, uint16_t *value)
{
    if (position >= queue->count) {
        return false;
    }
    bool shuffled = queue->plan.shuffle != SHUFFLE_OFF;
    if (!shuffled && anchor_in_list(queue)) {
        return base_value(queue, position, value);
    }
    if (position == 0) {
        *value = queue->anchor_value;
        return true;
    }
    uint32_t base = (uint32_t)position - 1;
    if (shuffled) {
        base = permutation_at(&queue->order, base);
    }
    if (anchor_in_list(queue) && base >= queue->anchor_base) {
        base++;
    }
    return base_value(queue, base, value);
}

bool play_queue_album_at(const PlayQueue *queue, uint16_t position, LibraryAlbum *album)
{
    uint16_t index = 0;
    return entry_at(queue, position, &index) && library_read_album(queue->library, index, album);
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

bool play_queue_track_at(const PlayQueue *queue, PlayQueueCursor cursor, uint16_t *track)
{
    if (!stored_current(queue)) {
        return false;
    }
    if (queue->stored_order != NULL) {
        if (!cursor_valid(queue, cursor)) {
            return false;
        }
        return track_order_read(queue->stored_order,
                                play_queue_order_position(queue, cursor.position), 1, track);
    }
    if (!shuffles_albums(queue)) {
        return cursor_valid(queue, cursor) && entry_at(queue, cursor.position, track);
    }
    LibraryAlbum album;
    if (!album_cursor(queue, cursor, &album)) {
        return false;
    }
    *track = (uint16_t)(album.first_track + cursor.album_track);
    return true;
}

bool play_queue_current(const PlayQueue *queue, uint16_t *track)
{
    return play_queue_track_at(queue, queue->cursor, track);
}

static bool neighbor_position(const PlayQueue *queue, uint16_t from, int direction, bool wrap,
                              uint16_t *result)
{
    int target = from + direction;
    if (target >= 0 && target < queue->count) {
        *result = (uint16_t)target;
        return true;
    }
    if (!wrap || queue->count == 0) {
        return false;
    }
    *result = (uint16_t)(target < 0 ? queue->count - 1 : 0);
    return true;
}

static bool album_neighbor(const PlayQueue *queue, PlayQueueCursor from, int direction, bool wrap,
                           PlayQueueCursor *result)
{
    LibraryAlbum album;
    if (!album_cursor(queue, from, &album)) {
        return false;
    }
    int track = from.album_track + direction;
    if (track >= 0 && track < album.track_count) {
        *result = (PlayQueueCursor){from.position, (uint16_t)track};
        return true;
    }
    uint16_t position = 0;
    if (!neighbor_position(queue, from.position, direction, wrap, &position) ||
        !play_queue_album_at(queue, position, &album)) {
        return false;
    }
    uint16_t last_track = album.track_count > 0 ? (uint16_t)(album.track_count - 1) : 0;
    PlayQueueCursor next = {position, direction > 0 ? 0 : last_track};
    if (!album_cursor(queue, next, &album)) {
        return false;
    }
    *result = next;
    return true;
}

bool play_queue_step(const PlayQueue *queue, PlayQueueCursor from, int direction, bool wrap,
                     PlayQueueCursor *result)
{
    if (!stored_current(queue)) {
        return false;
    }
    if (shuffles_albums(queue)) {
        return album_neighbor(queue, from, direction, wrap, result);
    }
    if (!cursor_valid(queue, from)) {
        return false;
    }
    uint16_t position = 0;
    if (!neighbor_position(queue, from.position, direction, wrap, &position)) {
        return false;
    }
    *result = (PlayQueueCursor){position, 0};
    return true;
}

__attribute__((noinline)) bool play_queue_neighbor(const PlayQueue *queue, int direction, bool wrap,
                                                   PlayQueueCursor *result)
{
    return play_queue_step(queue, queue->cursor, direction, wrap, result);
}

bool play_queue_upcoming(const PlayQueue *queue, RepeatMode repeat, PlayQueueCursor *result)
{
    if (!stored_current(queue)) {
        return false;
    }
    if (repeat == REPEAT_ONE) {
        if (!cursor_valid(queue, queue->cursor)) {
            return false;
        }
        *result = queue->cursor;
        return queue->count > 0;
    }
    return play_queue_neighbor(queue, 1, repeat == REPEAT_ALL, result);
}

void play_queue_move_to(PlayQueue *queue, PlayQueueCursor cursor)
{
    queue->cursor = cursor;
}

PlayQueuePlace play_queue_place(const PlayQueue *queue)
{
    if (!stored_current(queue)) {
        return (PlayQueuePlace){0, 0};
    }
    if (!shuffles_albums(queue)) {
        if (!cursor_valid(queue, queue->cursor)) {
            return (PlayQueuePlace){0, 0};
        }
        return (PlayQueuePlace){(uint16_t)(queue->cursor.position + 1), queue->count};
    }
    LibraryAlbum album;
    if (!album_cursor(queue, queue->cursor, &album)) {
        return (PlayQueuePlace){0, 0};
    }
    return (PlayQueuePlace){(uint16_t)(queue->cursor.album_track + 1), album.track_count};
}
