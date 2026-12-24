#pragma once

#include "playback/store.h"
#include "theme_pack.h"

typedef struct ThemeArtwork {
    ThemePalette palette;
    uint8_t id[16];
    uint8_t base;
    uint8_t asset_count;
    ThemeAssetKey assets[THEME_PACK_MAX_ASSETS];
    ThemeVisualStyle visual_style;
} ThemeArtwork;

typedef struct ThemeArtDesc {
    uint32_t offset;
    uint32_t bytes;
    uint32_t table;
    uint16_t width;
    uint16_t height;
    uint8_t codec;
    uint8_t alpha;
    int8_t index;
    bool palette_ready;
} ThemeArtDesc;

enum {
    THEME_ART_ROW_BATCH = 64
};

// One batch of the described image's row offsets, so that a full redraw reads the row table once
// per batch and not once per strip. row_count is 0 until the batch is read.
typedef struct ThemeArtCache {
    ThemeArtDesc desc;
    uint32_t rows[THEME_ART_ROW_BATCH + 1];
    uint16_t row_first;
    uint16_t row_count;
    Color palette[256];
} ThemeArtCache;

typedef struct ThemeRuntime {
    ThemeArtwork pack;
    ThemeArtCache art;
    HalFile file;
    uint8_t saved_id[16];
    uint32_t generation;
    uint8_t bank;
    uint8_t saved_base;
    uint8_t shown_base;
    bool stored;
    bool blocked;
    bool previewing;
    bool active;
    char name[THEME_PACK_NAME_BYTES];
} ThemeRuntime;

void theme_runtime_apply(ThemeRuntime *runtime, Theme *theme);
bool theme_runtime_draw(void *context, Canvas *canvas, ThemeArtRequest request);
bool theme_art_module_draw(const Theme *theme, Canvas *canvas, int slot, Rect area);
void theme_runtime_boot(ThemeRuntime *runtime);
void theme_runtime_restore(ThemeRuntime *runtime);
bool theme_runtime_open(ThemeRuntime *runtime, const char *name, ThemePackCheck check);
bool theme_runtime_load(ThemeRuntime *runtime, const char *name);
bool theme_runtime_save(ThemeRuntime *runtime, int builtin);
void theme_runtime_close(ThemeRuntime *runtime);
extern const char THEME_PACK_FOLDER[];
extern const char THEME_SELECTION_PATH[];
