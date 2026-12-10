#include "player.h"

#include "core/seam.h"

CORE_COLD void player_disc_cycle_time(Player *player)
{
    if (player->disc.minutes != 0) {
        player->disc.timer = (uint8_t)((player->disc.timer + 1u) % 4u);
        (void)player_save(player);
    }
}
