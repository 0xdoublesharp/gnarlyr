#include "playback/up_next.h"

void up_next_clear(UpNext *up_next)
{
    up_next->count = 0;
}

bool up_next_add(UpNext *up_next, uint16_t track)
{
    if (up_next->count == UP_NEXT_CAPACITY) {
        return false;
    }
    up_next->tracks[up_next->count++] = track;
    return true;
}

bool up_next_play_next(UpNext *up_next, uint16_t track)
{
    if (up_next->count > 0 && up_next->tracks[0] == track) {
        return true;
    }
    if (up_next->count == UP_NEXT_CAPACITY) {
        return false;
    }
    for (uint16_t index = up_next->count; index > 0; index--) {
        up_next->tracks[index] = up_next->tracks[index - 1];
    }
    up_next->tracks[0] = track;
    up_next->count++;
    return true;
}

bool up_next_first(const UpNext *up_next, uint16_t *track)
{
    if (up_next->count == 0) {
        return false;
    }
    *track = up_next->tracks[0];
    return true;
}

void up_next_drop(UpNext *up_next, uint16_t count)
{
    if (count >= up_next->count) {
        up_next->count = 0;
        return;
    }
    for (uint16_t index = count; index < up_next->count; index++) {
        up_next->tracks[index - count] = up_next->tracks[index];
    }
    up_next->count = (uint16_t)(up_next->count - count);
}
