#include "ui/cover_flow.h"

#include <stdbool.h>

#include "core/seam.h"
#include "gfx/color.h"

enum {
    TIME_CONSTANT_MS = 55,
    ARRIVAL_MS = 2 * TIME_CONSTANT_MS,
    HERO_SHRINK_PARTS = 5,
    HERO_REACH = COVER_FLOW_ONE + COVER_FLOW_ONE / 2,
    MIN_UNITS_PER_MS = 1
};

static int32_t abs_of(int32_t value)
{
    return value < 0 ? -value : value;
}

static int lerp(int from, int to, int32_t amount)
{
    return from + (int)((int32_t)(to - from) * amount / COVER_FLOW_ONE);
}

CoverHeroPose cover_flow_hero_pose(const CoverHeroLayout *layout, int32_t relative)
{
    int32_t distance = abs_of(relative);
    int32_t near = distance < COVER_FLOW_ONE ? distance : COVER_FLOW_ONE;
    int32_t beyond = distance - near;
    int32_t size = layout->size * COVER_FLOW_ONE - (layout->size - layout->side_size) * near -
                   layout->side_size * beyond / HERO_SHRINK_PARTS;
    int32_t offset =
        (relative < 0 ? layout->before : layout->after) * near + layout->spacing * beyond;
    int32_t middle = layout->middle * COVER_FLOW_ONE + (relative < 0 ? -offset : offset);
    int32_t light = lerp(COLOR_LIGHT_FULL, layout->side_light, near);
    int first = (int)((middle - size / 2 + COVER_FLOW_ONE / 2) / COVER_FLOW_ONE);
    int last = (int)((middle + size / 2 + COVER_FLOW_ONE / 2) / COVER_FLOW_ONE);
    int32_t left = HERO_REACH - beyond;
    return (CoverHeroPose){first, last - first, 2 * (int)(size / (2 * COVER_FLOW_ONE)),
                           left > 0 ? (int)(light * left / HERO_REACH) : 0};
}

int32_t cover_flow_approach(int32_t position, int32_t target, uint32_t elapsed_ms)
{
    if (elapsed_ms >= ARRIVAL_MS) {
        return target;
    }
    int32_t difference = target - position;
    int32_t distance = abs_of(difference);
    int32_t step = (int32_t)(2 * (int64_t)distance * elapsed_ms / (ARRIVAL_MS + elapsed_ms));
    int32_t minimum = (int32_t)elapsed_ms * MIN_UNITS_PER_MS;
    step = step < minimum ? minimum : step;
    step = step > distance ? distance : step;
    return difference < 0 ? position - step : position + step;
}

static void insert_by_distance(int *albums, int count, int32_t position)
{
    int album = albums[count];
    int32_t distance = abs_of(album * COVER_FLOW_ONE - position);
    int slot = count;
    while (slot > 0 && abs_of(albums[slot - 1] * COVER_FLOW_ONE - position) < distance) {
        albums[slot] = albums[slot - 1];
        slot--;
    }
    albums[slot] = album;
}

CORE_SEAM int cover_flow_draw_order(int32_t position, int count, int *albums)
{
    int center = (int)((position + COVER_FLOW_ONE / 2) / COVER_FLOW_ONE);
    int found = 0;
    for (int album = center - COVER_FLOW_REACH; album <= center + COVER_FLOW_REACH; album++) {
        if (album < 0 || album >= count) {
            continue;
        }
        albums[found] = album;
        insert_by_distance(albums, found, position);
        found++;
    }
    return found;
}
