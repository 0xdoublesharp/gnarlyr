#include "cover_tint.h"

#include "hal/audio.h"
#include "home_art.h"

enum {
    GRID = 32,
    SERVICE_ROWS = 8,
    HUES = 12,
    LEVELS = 3,
    CLUSTERS = HUES * LEVELS,
    MIN_CHROMA = 4,
    FULL_CHROMA = 10,
    FIELD_SAMPLES = GRID * GRID / 8,
    ACCENT_SAMPLES = GRID * GRID / 40,
    ACCENT_HUE_GAP = 2,
    TEXT_CONTRAST = 7,
    LIGHT_GROUND = 58
};

typedef struct Cluster {
    uint16_t count;
    uint16_t weight;
    uint16_t red;
    uint16_t green;
    uint16_t blue;
} Cluster;

int color_luminance(Color color)
{
    static const uint8_t LINEAR_SRGB[] = {
        0,   0,   1,   1,   1,   2,   2,   3,   4,   5,   6,   7,   8,   9,   10,  12,
        13,  15,  17,  19,  21,  23,  26,  28,  31,  33,  36,  39,  42,  46,  49,  53,
        56,  60,  64,  69,  73,  78,  82,  87,  92,  97,  103, 108, 114, 119, 125, 132,
        138, 145, 151, 158, 165, 172, 180, 187, 195, 203, 211, 220, 228, 237, 246, 255,
    };
    int red = (color >> 10 & 62) | color >> 15;
    int green = color >> 5 & 63;
    int blue = (color << 1 & 62) | (color >> 4 & 1);
    return 13 +
           ((54 * LINEAR_SRGB[red] + 183 * LINEAR_SRGB[green] + 19 * LINEAR_SRGB[blue] + 128) >> 8);
}

static Color pushed(Color color, int limit, bool darker)
{
    Color endpoint = darker ? 0 : UINT16_MAX;
    for (int step = 0; step < COLOR_ALPHA_OPAQUE; step++) {
        Color ink = color_blend(color, endpoint, (uint8_t)step);
        int luminance = color_luminance(ink);
        if (darker ? luminance <= limit : luminance >= limit) {
            return ink;
        }
    }
    return endpoint;
}

Color color_readable(Color hue, int background)
{
    bool light = background >= LIGHT_GROUND;
    return pushed(hue, light ? 4 * background / 21 : 23 * background / 4, light);
}

static int hue_of(const int *rgb, int high, int chroma)
{
    int turn = high == rgb[0]   ? rgb[1] - rgb[2]
               : high == rgb[1] ? rgb[2] - rgb[0] + 2 * chroma
                                : rgb[0] - rgb[1] + 4 * chroma;
    return (2 * turn + HUES * chroma + chroma / 2) / chroma % HUES;
}

static void tally(Cluster *clusters, Color color)
{
    int rgb[] = {color >> 11, color >> 6 & 31, color & 31};
    int high = rgb[0];
    int low = rgb[0];
    for (int part = 1; part < 3; part++) {
        high = rgb[part] > high ? rgb[part] : high;
        low = rgb[part] < low ? rgb[part] : low;
    }
    int chroma = high - low;
    if (chroma < MIN_CHROMA || chroma * 4 < high) {
        return;
    }
    Cluster *cluster = &clusters[hue_of(rgb, high, chroma) * LEVELS + high / 11];
    cluster->count++;
    int weight = chroma < FULL_CHROMA ? chroma : FULL_CHROMA;
    cluster->weight = (uint16_t)(cluster->weight + weight);
    cluster->red = (uint16_t)(cluster->red + rgb[0]);
    cluster->green = (uint16_t)(cluster->green + (color >> 5 & 63));
    cluster->blue = (uint16_t)(cluster->blue + rgb[2]);
}

static void survey(const Image *cover, Cluster *clusters)
{
    for (int y = 0; y < GRID; y++) {
        const Color *row = cover->pixels + cover->height * y / GRID * cover->width;
        for (int x = 0; x < GRID; x++) {
            tally(clusters, row[cover->width * x / GRID]);
        }
        if (y % SERVICE_ROWS == 0) {
            hal_audio_service();
        }
    }
}

static int rank(const Cluster *clusters, int at)
{
    int sum = clusters[at].weight;
    for (int level = 0; level < LEVELS; level++) {
        sum += clusters[at / LEVELS * LEVELS + level].weight;
    }
    return sum;
}

static int strongest(const Cluster *clusters, int minimum, int field)
{
    int best = -1;
    int best_rank = 0;
    for (int at = 0; at < CLUSTERS; at++) {
        int gap = (at / LEVELS - field / LEVELS + HUES) % HUES;
        bool apart = field < 0 || (gap >= ACCENT_HUE_GAP && gap <= HUES - ACCENT_HUE_GAP);
        if (apart && clusters[at].count >= minimum && rank(clusters, at) > best_rank) {
            best = at;
            best_rank = rank(clusters, at);
        }
    }
    return best;
}

static Color average(const Cluster *cluster)
{
    int count = cluster->count;
    return (Color)(cluster->red / count << 11 | cluster->green / count << 5 |
                   cluster->blue / count);
}

static void fill_colors(ThemeColors *tint, Color field, Color ink)
{
    tint->background = tint->header_background = tint->header_top = field;
    tint->backdrop_top = tint->backdrop_bottom = tint->selection_text = field;
    tint->text = tint->header_text = tint->accent_alt = ink;
    tint->selection_background = tint->selection_top = ink;
    tint->text_secondary = color_between(ink, field, 1, BOARD_OPEN_REEL ? 10 : 6);
    tint->text_tertiary = color_between(ink, field, 1, BOARD_OPEN_REEL ? 5 : 6);
    tint->chevron = tint->scrollbar_thumb = tint->text_secondary;
}

static Color fill_ground(ThemeColors *tint, const ThemeColors *base, Color field)
{
    int light = color_luminance(base->text);
    int dark = color_luminance(base->background);
    int ground = color_luminance(field);
    bool bright = ground * ground > light * dark;
    // Leave deep cover colors intact. Allow for RGB565 rounding across both progress steps.
    int contrast = BOARD_OPEN_REEL && ground * 8 > light ? 10 : TEXT_CONTRAST;
    field = pushed(field, bright ? dark * TEXT_CONTRAST : light / contrast, !bright);
    fill_colors(tint, field, bright ? base->background : base->text);
    tint->divider = color_between(field, 0, bright ? 3 : 6, 16);
    return field;
}

bool cover_tint_pick(const Image *cover, const ThemeColors *base, ThemeColors *tint)
{
    Cluster clusters[CLUSTERS] = {0};
    survey(cover, clusters);
    int main = strongest(clusters, FIELD_SAMPLES, -1);
    if (main < 0) {
        return false;
    }
    Color field = fill_ground(tint, base, average(&clusters[main]));
    int second = strongest(clusters, ACCENT_SAMPLES, main);
    Color hue = second < 0 ? base->accent_alt : average(&clusters[second]);
    tint->accent = color_readable(hue, color_luminance(field));
    tint->danger = tint->success = tint->selection_shine = tint->accent;
    return true;
}

void cover_tint_update(const CoverCache *covers, const Theme *theme, bool reloaded)
{
    if (theme->appearance != APPEARANCE_SLEEVE || covers->full_state == COVER_EMPTY ||
        (!reloaded && cover_tint.record == covers->full_record)) {
        return;
    }
    Image cover = {covers->full, COVER_FULL_SIZE, COVER_FULL_SIZE};
    cover_tint.record = covers->full_record;
    cover_tint.tinted = covers->full_state == COVER_LOADED &&
                        cover_tint_pick(&cover, &theme->colors, &cover_tint.colors);
}

void cover_tint_art_update(void *context, uint32_t now_ms)
{
    const HomeArt *art = context;
    home_art_update(context, now_ms);
    cover_tint_update(art->covers, art->theme, false);
}
