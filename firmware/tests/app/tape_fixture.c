#include "tape_fixture.h"

#include "check.h"
#include "player_private.h"

enum {
    TAPE_FIXTURE_SONGS = 3
};

static bool tracks(void *context, uint16_t first, uint16_t count, uint16_t *output)
{
    (void)context;
    for (uint16_t index = 0; index < count; index++) {
        output[index] = (uint16_t)(first + index);
    }
    return first + count <= TAPE_FIXTURE_SONGS;
}

static TrackOrder stored_order(Player *player)
{
    CHECK(player_play_list(player, browse_root_query(BROWSE_ALL_SONGS), 0, 0));
    TrackOrder order;
    CHECK_EQUAL(STORE_EMPTY, player_storage_order(&player->storage, &order, NULL));
    TrackOrderJob job = {0};
    CHECK(track_order_job_begin(&job, &order, (TrackOrderSource){tracks, NULL, TAPE_FIXTURE_SONGS},
                                (TrackOrderEdit){.operation = TRACK_ORDER_COPY}));
    while (track_order_job_step(&job) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_DONE, job.write.result);
    return order;
}

void tape_fixture_load(Player *player)
{
    TrackOrder order = stored_order(player);
    CassetteState tape = {.count = TAPE_FIXTURE_SONGS, .split = 1, .active = true};
    CHECK(player_use_tape(player, &order, 0, &tape));
}

void tape_fixture_load_disc(Player *player)
{
    TrackOrder order = stored_order(player);
    MixEntry disc = {.name = "Weekend",
                     .generation = 1,
                     .active = true,
                     .count = TAPE_FIXTURE_SONGS,
                     .side_minutes = 74};
    CHECK(player_use_disc(player, &order, &disc, 0, false, false));
}
