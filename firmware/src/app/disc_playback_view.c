#include "player_private.h"

DiscPlayback player_disc_status(const Player *player)
{
    if (player == NULL || player->disc.minutes == 0) {
        return (DiscPlayback){0};
    }
    const DiscState *disc = &player->disc;
    HalAudioStatus audio = player->loaded ? hal_audio_status() : (HalAudioStatus){0};
    bool upcoming =
        player->pending.active && (audio.pregap_ms != 0 || audio.token == player->pending.token);
    uint16_t cursor = upcoming ? player->pending.cursor.position : player->queue.cursor.position;
    if (cursor >= disc->count) {
        return (DiscPlayback){0};
    }
    uint32_t start = cursor == 0 ? 0 : player->disc_ends[cursor - 1];
    if (cursor != 0 && (disc->flags & DISC_PLAY_PREGAP) != 0) {
        start += DISC_PREGAP_MS;
    }
    uint32_t length = player->disc_ends[cursor] - start;
    uint32_t current =
        player->loaded ? player_position_in_track(player, &audio) : player->paused_position_ms;
    current = current < length ? current : length;
    DiscPlayback status = {.title = disc->title,
                           .track_number =
                               (uint16_t)(play_queue_order_position(&player->queue, cursor) + 1),
                           .track_count = disc->count,
                           .minutes = disc->minutes,
                           .timer = (DiscTimeMode)disc->timer,
                           .active = true,
                           .shuffled = (disc->flags & DISC_PLAY_SHUFFLE) != 0,
                           .intro = (disc->flags & DISC_PLAY_INTRO) != 0,
                           .in_pregap = audio.pregap_ms != 0};
    if (status.in_pregap) {
        status.time_ms = audio.pregap_ms;
        status.negative = true;
    } else if (status.timer == DISC_TRACK_REMAINING) {
        status.time_ms = length - current;
        status.negative = true;
    } else if (status.timer == DISC_REMAINING) {
        status.time_ms = player->disc_ends[disc->count - 1] - start - current;
        status.negative = true;
    } else {
        status.time_ms = status.timer == DISC_ELAPSED ? start + current : current;
    }
    return status;
}
