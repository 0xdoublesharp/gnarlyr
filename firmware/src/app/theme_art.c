#include "theme_runtime.h"

#include <stddef.h>

#include "core/bytes.h"
#include "gfx/art_codec.h"
#include "hal/display.h"
#include "ui/icons.h"

enum {
    ART_BATCH = THEME_ART_ROW_BATCH,
    ART_TILE_MAX = 64,
    ART_WINDOW_BYTES = 4608,
    ART_SECTOR_BYTES = 512
};

typedef struct ArtWindow {
    uint32_t base;
    int first;
    int count;
    uint32_t offsets[ART_BATCH + 1];
    uint8_t bytes[ART_WINDOW_BYTES];
} ArtWindow;

typedef struct ArtJob {
    ThemeRuntime *runtime;
    const ThemeArtDesc *asset;
    const ArtPalette *palette;
    ArtWindow *window;
} ArtJob;

static int find_key(const ThemeRuntime *runtime, ThemeArtRequest request)
{
    int best = -1;
    int score = -1;
    for (unsigned at = 0; at < runtime->pack.asset_count; at++) {
        const ThemeAssetKey *key = &runtime->pack.assets[at];
        if (key->slot != request.slot ||
            (key->orientation != THEME_PACK_EITHER && key->orientation != request.orientation) ||
            (key->text_size != THEME_PACK_ANY && key->text_size != request.text_size)) {
            continue;
        }
        int next = (key->orientation != THEME_PACK_EITHER ? 2 : 0) +
                   (key->text_size != THEME_PACK_ANY ? 1 : 0);
        if (next > score) {
            best = (int)at;
            score = next;
        }
    }
    return best;
}

static bool size_fits(const uint8_t *bytes, uint16_t slot, uint32_t width, uint32_t height)
{
    bool portrait = bytes[2] == 1;
    if (bytes[19] != 0) {
        return bytes[19] == THEME_PACK_TILE && slot == THEME_ART_LIST && width - 1 < 64 &&
               height - 1 < 64;
    }
    if (slot >= THEME_ART_ICON) {
        return width - 1 < ICON_LARGE_GRID && height - 1 < ICON_LARGE_GRID;
    }
    if (slot == THEME_ART_CASSETTE_LABEL || slot >= THEME_ART_POWER_FIRST) {
        return width == THEME_POWER_WIDTH &&
               height == (slot == THEME_ART_CASSETTE_LABEL ? 48 : THEME_POWER_HEIGHT);
    }
    if (slot >= THEME_ART_CASSETTE_REEL_FIRST) {
        return width == THEME_CASSETTE_REEL_SIZE && height == THEME_CASSETTE_REEL_SIZE;
    }
    return bytes[2] < THEME_PACK_EITHER &&
           width == (portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE) &&
           height == (portrait ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE);
}

static bool descriptor_kept(const ThemeRuntime *runtime, int index, const uint8_t *bytes,
                            const ThemeArtDesc *art)
{
    const ThemeAssetKey *key = &runtime->pack.assets[index];
    uint16_t slot = (uint16_t)bytes_le16(bytes);
    bool indexed = art->codec == ART_CODEC_INDEXED && art->alpha <= bytes[17] + 1u;
    bool lossless = art->codec == ART_CODEC_LOSSLESS && bytes[17] == 0 && art->alpha <= 1 &&
                    slot != THEME_ART_NOW_PLAYING &&
                    (slot < THEME_ART_CASSETTE_SHELL || slot >= THEME_ART_ICON);
    return slot == key->slot && bytes[2] == key->orientation && bytes[3] == key->text_size &&
           (indexed || lossless) && (art->alpha == 0 || slot >= THEME_ART_ICON) && bytes[23] == 1 &&
           size_fits(bytes, slot, art->width, art->height);
}

static bool describe(ThemeRuntime *runtime, int index, ThemeArtDesc *art)
{
    uint8_t bytes[THEME_PACK_ASSET_BYTES];
    if (art->index == index) {
        return true;
    }
    if (!hal_file_read(runtime->file,
                       THEME_PACK_HEADER_BYTES + (uint32_t)index * THEME_PACK_ASSET_BYTES, bytes,
                       sizeof bytes)) {
        return false;
    }
    art->width = (uint16_t)bytes_le16(bytes + 4);
    art->height = (uint16_t)bytes_le16(bytes + 6);
    art->codec = bytes[16];
    art->alpha = bytes[18];
    if (!descriptor_kept(runtime, index, bytes, art)) {
        return false;
    }
    uint32_t entries = art->codec == ART_CODEC_INDEXED ? bytes[17] + 1u : 0;
    uint32_t nibbles = entries > 0 ? (art->alpha + 1u) / 2 : 0;
    art->offset = bytes_le32(bytes + 8);
    art->bytes = bytes_le32(bytes + 12);
    art->table = THEME_PACK_PAYLOAD_HEAD_BYTES + entries * 2 + nibbles;
    art->index = (int8_t)index;
    art->palette_ready = false;
    if (art == &runtime->art.desc) {
        runtime->art.row_count = 0;
    }
    uint32_t size = runtime->file.size;
    return art->offset <= size && art->bytes <= size - art->offset &&
           art->table + 4u * (art->height + 1u) <= art->bytes;
}

static int rows_that_fit(const ArtWindow *window, const ThemeArtDesc *asset, int count)
{
    int fit = 0;
    while (fit < count && window->offsets[fit + 1] > window->offsets[fit] &&
           window->offsets[fit + 1] <= asset->bytes &&
           asset->offset + window->offsets[fit + 1] - window->base <= ART_WINDOW_BYTES) {
        fit++;
    }
    return fit;
}

static bool load_palette(ThemeRuntime *runtime, ThemeArtDesc *asset, ArtPalette *palette,
                         uint8_t *scratch)
{
    uint32_t colors = asset->table - THEME_PACK_PAYLOAD_HEAD_BYTES;
    uint32_t nibbles = asset->codec == ART_CODEC_INDEXED ? (asset->alpha + 1u) / 2 : 0;
    uint32_t color_bytes = colors - nibbles;
    palette->alpha_entries = asset->alpha;
    palette->entries = color_bytes / 2;
    if (asset->palette_ready) {
        __builtin_memcpy(palette->colors, runtime->art.palette, sizeof palette->colors);
        return true;
    }
    if (!hal_file_read(runtime->file, asset->offset, scratch, asset->table) ||
        scratch[0] != asset->codec ||
        scratch[1] != (palette->entries > 0 ? palette->entries - 1 : 0) ||
        scratch[2] != asset->alpha || scratch[3] != 1) {
        return false;
    }
    __builtin_memset(palette->colors, 0, sizeof palette->colors);
    __builtin_memcpy(palette->colors, scratch + THEME_PACK_PAYLOAD_HEAD_BYTES, color_bytes);
    __builtin_memcpy(palette->alpha, scratch + THEME_PACK_PAYLOAD_HEAD_BYTES + color_bytes,
                     nibbles);
    if (asset == &runtime->art.desc && asset->alpha == 0) {
        __builtin_memcpy(runtime->art.palette, palette->colors, sizeof runtime->art.palette);
        asset->palette_ready = true;
    }
    return true;
}

static bool read_offsets(const ArtJob *job, int row, int count, uint32_t *offsets)
{
    const ThemeArtDesc *asset = job->asset;
    return hal_file_read(job->runtime->file, asset->offset + asset->table + (uint32_t)row * 4,
                         offsets, (uint32_t)(count + 1) * 4);
}

static bool load_offsets(const ArtJob *job, int row, int count)
{
    ThemeArtCache *art = &job->runtime->art;
    if (job->asset != &art->desc) {
        return read_offsets(job, row, count, job->window->offsets);
    }
    if (row < art->row_first || row + count > art->row_first + art->row_count) {
        int left = job->asset->height - row;
        int batch = left < ART_BATCH ? left : ART_BATCH;
        art->row_count = 0;
        if (!read_offsets(job, row, batch, art->rows)) {
            return false;
        }
        art->row_first = (uint16_t)row;
        art->row_count = (uint16_t)batch;
    }
    __builtin_memcpy(job->window->offsets, art->rows + (row - art->row_first),
                     (uint32_t)(count + 1) * 4);
    return true;
}

static bool fill(const ArtJob *job, int row, int wanted_rows)
{
    ArtWindow *window = job->window;
    const ThemeArtDesc *asset = job->asset;
    int target = row;
    int count = asset->height - row;
    if (wanted_rows > count && asset->height <= ART_BATCH &&
        asset->bytes - asset->table <= ART_WINDOW_BYTES - ART_SECTOR_BYTES) {
        row = 0;
        count = asset->height;
    } else if (wanted_rows < count) {
        count = wanted_rows;
    }
    if (count > ART_BATCH) {
        count = ART_BATCH;
    }
    if (!load_offsets(job, row, count) || window->offsets[0] >= asset->bytes) {
        return false;
    }
    window->base = (asset->offset + window->offsets[0]) / ART_SECTOR_BYTES * ART_SECTOR_BYTES;
    window->first = row;
    window->count = rows_that_fit(window, asset, count);
    if (window->count <= target - row) {
        return false;
    }
    uint32_t length = asset->offset + window->offsets[window->count] - window->base;
    return hal_file_read(job->runtime->file, window->base, window->bytes, length);
}

static bool draw_row(const ArtJob *job, int row, int wanted_rows, ArtSpan span)
{
    ArtWindow *window = job->window;
    if ((row < window->first || row >= window->first + window->count) &&
        !fill(job, row, wanted_rows)) {
        return false;
    }
    int at = row - window->first;
    uint32_t start = job->asset->offset + window->offsets[at] - window->base;
    uint32_t end = job->asset->offset + window->offsets[at + 1] - window->base;
    ArtRow source = {window->bytes + start, window->bytes + end, job->asset->width};
    return job->asset->codec == ART_CODEC_INDEXED
               ? art_row_indexed(&source, job->palette, span)
               : art_row_lossless(&source, job->palette->alpha_entries != 0, span);
}

static bool draw_asset(const ArtJob *job, Canvas *canvas, Rect clip, Point origin)
{
    const ThemeArtDesc *asset = job->asset;
    int width = asset->width;
    int height = asset->height;
    if (clip.width <= 0) {
        return true;
    }
    int row = (clip.y - origin.y) % height;
    int first_from = (clip.x - origin.x) % width;
    bool tiled = first_from + clip.width > width;
    if (tiled && width > ART_TILE_MAX) {
        return false;
    }
    Color tile[ART_TILE_MAX];
    Color *pixels = canvas->pixels + (clip.y - canvas->bounds.y) * canvas->bounds.width +
                    (clip.x - canvas->bounds.x);
    for (int left = clip.height; left > 0; left--) {
        ArtSpan span = tiled ? (ArtSpan){tile, 0, width}
                             : (ArtSpan){pixels, first_from, first_from + clip.width};
        if (!draw_row(job, row, left, span)) {
            return false;
        }
        if (tiled) {
            int from = first_from;
            for (int x = 0; x < clip.width; x++) {
                pixels[x] = tile[from];
                if (++from == width) {
                    from = 0;
                }
            }
        }
        pixels += canvas->bounds.width;
        if (++row == height) {
            row = 0;
        }
    }
    return true;
}

static bool fail_art(ThemeRuntime *runtime)
{
    runtime->pack.visual_style.scene_mask = 0;
    theme_runtime_close(runtime);
    return false;
}

bool theme_runtime_draw(void *context, Canvas *canvas, ThemeArtRequest request)
{
    ThemeRuntime *runtime = context;
    int index = runtime->active ? find_key(runtime, request) : -1;
    ArtPalette palette;
    ArtWindow window;
    ThemeArtDesc local;
    local.index = -1;
    window.first = 0;
    window.count = 0;
    if (index < 0) {
        return false;
    }
    Rect clip = rect_intersection(canvas->clip, request.area);
    if (rect_is_empty(clip)) {
        return true;
    }
    ThemeArtDesc *asset = request.slot < THEME_ART_ICON ? &runtime->art.desc : &local;
    if (!describe(runtime, index, asset)) {
        return fail_art(runtime);
    }
    bool placed =
        request.slot >= THEME_ART_CASSETTE_LABEL && request.slot != THEME_ART_CASSETTE_SHELL;
    if (placed) {
        if (request.area.width < asset->width || request.area.height < asset->height) {
            return false;
        }
        request.area.width = asset->width;
        request.area.height = asset->height;
        clip = rect_intersection(clip, request.area);
    }
    ArtJob job = {runtime, asset, &palette, &window};
    Point origin = placed ? (Point){request.area.x, request.area.y} : (Point){0, 0};
    if (!load_palette(runtime, asset, &palette, window.bytes) ||
        !draw_asset(&job, canvas, clip, origin)) {
        return fail_art(runtime);
    }
    return true;
}

bool theme_art_module_draw(const Theme *theme, Canvas *canvas, int slot, Rect area)
{
    ThemeArtRequest request = {.area = area,
                               .slot = (uint16_t)slot,
                               .orientation = theme_is_portrait(theme) ? 1 : 0,
                               .text_size = (uint8_t)theme->metrics.text_size};
    return theme_runtime_draw(theme->art_context, canvas, request);
}
