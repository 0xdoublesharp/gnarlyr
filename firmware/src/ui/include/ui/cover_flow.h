#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/image.h"

enum {
    COVER_FLOW_ONE = 256,
    COVER_FLOW_REACH = 3,
    COVER_FLOW_MAX_VISIBLE = 2 * COVER_FLOW_REACH + 1
};

typedef struct CoverFlowLayout {
    int center_x;
    int center_top;
    int center_size;
    int side_offset;
    int side_spacing;
    int side_width;
    int side_near_height;
    int side_far_height;
    uint16_t side_near_light;
    uint16_t side_far_light;
    int32_t fade_start;
    int32_t fade_end;
} CoverFlowLayout;

typedef struct CoverHeroLayout {
    int16_t still;
    int16_t middle;
    int16_t size;
    int16_t side_size;
    int16_t before;
    int16_t after;
    int16_t spacing;
    int16_t side_light;
    int16_t clear;
    int16_t dark;
    bool across;
} CoverHeroLayout;

typedef struct CoverHeroPose {
    int first;
    int length;
    int size;
    int light;
} CoverHeroPose;

Quad cover_flow_quad(const CoverFlowLayout *layout, int32_t relative);
CoverHeroPose cover_flow_hero_pose(const CoverHeroLayout *layout, int32_t relative);
QuadLight cover_flow_light(const CoverFlowLayout *layout, int32_t relative);
int32_t cover_flow_approach(int32_t position, int32_t target, uint32_t elapsed_ms);
int cover_flow_draw_order(int32_t position, int count, int *albums);
