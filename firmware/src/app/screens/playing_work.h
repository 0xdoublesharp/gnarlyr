#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/audio_visual.h"
#include "cover_cache.h"
#include "gfx/canvas.h"
#include "screens/up_next_screen.h"
#include "settings/settings.h"

enum {
    PLAYING_STORED_PIXELS = 5 * COVER_LARGE_SIZE,
    PLAYING_NEON_PIXELS = 1024,
    SCOPE_TRAILS = 3,
    SCOPE_POINTS = 250,
    SCOPE_GROUP = 8,
    SCOPE_GROUPS = (SCOPE_POINTS + SCOPE_GROUP - 1) / SCOPE_GROUP,
    BROWSE_ARTIST_ROWS = 14,
    BROWSE_ARTIST_CAPACITY = 64
};

typedef enum PlayingWorkOwner {
    PLAYING_WORK_NONE,
    PLAYING_WORK_STORED,
    PLAYING_WORK_STYLES,
    PLAYING_WORK_UP_NEXT,
    PLAYING_WORK_BROWSE
} PlayingWorkOwner;

typedef struct BrowseArtists {
    const void *owner;
    int first;
    int count;
    char artists[BROWSE_ARTIST_ROWS][BROWSE_ARTIST_CAPACITY];
} BrowseArtists;

typedef struct UpNextRows {
    const UpNextScreen *owner;
    int first;
    int count;
    char labels[UP_NEXT_ROWS][UP_NEXT_LABEL_CAPACITY];
    char details[UP_NEXT_ROWS][UP_NEXT_DETAIL_CAPACITY];
} UpNextRows;

typedef struct MeterState {
    AudioVisualNeedle needles[2];
    uint8_t shown[2];
    uint8_t pulse;
    uint32_t peak_until[2];
    uint8_t bars[AUDIO_VISUAL_BANDS];
    uint8_t caps[AUDIO_VISUAL_BANDS];
    uint32_t cap_until[AUDIO_VISUAL_BANDS];
    uint32_t frame;
    uint32_t updated_ms;
    uint32_t text_changed_ms;
    uint32_t look;
    uint16_t track;
    NowPlayingStyle style;
    bool active;
    bool repaint;
} MeterState;

typedef struct ScopeTrails {
    uint8_t points[SCOPE_TRAILS][SCOPE_POINTS][2];
    uint8_t reach[SCOPE_TRAILS][SCOPE_GROUPS][2];
    uint8_t counts[SCOPE_TRAILS];
    uint8_t head;
    uint32_t level;
} ScopeTrails;

typedef struct PlayingStyleWork {
    MeterState meter;
    union {
        AudioVisualWork audio;
        Color pixels[PLAYING_NEON_PIXELS];
        ScopeTrails scope;
    } neon;
} PlayingStyleWork;

typedef struct StoredRows {
    const CoverCache *cache;
    const ImageBlock *blocks;
    uint32_t record;
    uint8_t first;
    uint8_t end;
    uint8_t last;
    uint8_t side;
    uint8_t packed;
    Color pixels[PLAYING_STORED_PIXELS + IMAGE_BLOCK_SIDE];
} StoredRows;

typedef struct PlayingModuleWork {
    uint8_t owner;
    union {
        StoredRows stored;
        PlayingStyleWork styles;
        UpNextRows up_next;
        BrowseArtists browse;
    } as;
} PlayingModuleWork;

extern PlayingModuleWork playing_module_work;

StoredRows *playing_work_stored(const CoverCache *cache, const ImageBlock *blocks);
PlayingStyleWork *playing_work_styles(void);
UpNextRows *playing_work_up_next(void);
BrowseArtists *playing_work_browse(void);
