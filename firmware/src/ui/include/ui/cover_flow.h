#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    COVER_FLOW_ONE = 256,
    COVER_FLOW_REACH = 3,
    COVER_FLOW_MAX_VISIBLE = 2 * COVER_FLOW_REACH + 1
};

typedef enum CoverHeroPlace {
    COVER_HERO_DOWN,
    COVER_HERO_ACROSS,
    COVER_HERO_BESIDE,
    COVER_HERO_COUNT
} CoverHeroPlace;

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
    int16_t text_left;
    bool across;
} CoverHeroLayout;

typedef struct CoverHeroPose {
    int first;
    int length;
    int size;
    int light;
} CoverHeroPose;

CoverHeroPose cover_flow_hero_pose(const CoverHeroLayout *layout, int32_t relative);
int32_t cover_flow_approach(int32_t position, int32_t target, uint32_t elapsed_ms);
int cover_flow_draw_order(int32_t position, int count, int *albums);
