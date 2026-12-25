#include "theme_sweep.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "default_theme.h"
#include "fonts/fonts.h"

enum {
    ROLE_COUNT = 20,
    BUILT_IN_COUNT = APPEARANCE_THEME_COUNT + ACCENT_COLOR_COUNT - 1,
    EXTREME_COUNT = 2,
    SIGNIFICANT_SHARE = 20
};

typedef struct SweepPalette {
    char name[THEME_SWEEP_NAME];
    Color colors[ROLE_COUNT];
    bool horizon;
    bool header_rule;
} SweepPalette;

static const char *const BUILT_IN_NAMES[BUILT_IN_COUNT] = {
    "graphite",      "neon-noir",       "sunset",        "sea-glass",        "classic",
    "instrument",    "sleeve",          "graphite-red",  "graphite-orange",  "graphite-green",
    "graphite-teal", "graphite-purple", "graphite-pink", "graphite-graphite"};

static const uint32_t EXTREMES[EXTREME_COUNT][ROLE_COUNT] = {
    {0x0b0f14, 0xf1e6cf, 0xcdb991, 0xa8987c, 0x163a56, 0x7fc4ff, 0xffb54a,
     0xffffff, 0xc8b58e, 0xefe2c2, 0x1a1610, 0xc8b58e, 0xcdb991, 0xff6b5a,
     0x7ee08f, 0xcdb991, 0x1c2430, 0x0b0f14, 0xf1e6cf, 0xc8b58e},
    {0xffffff, 0x000000, 0x595959, 0x707070, 0x1a1a1a, 0x333333, 0x666666,
     0xffffff, 0x111111, 0x333333, 0xffffff, 0x000000, 0x444444, 0xaa0000,
     0x006600, 0x444444, 0xffffff, 0xeeeeee, 0x000000, 0x202020}};

static const char *const EXTREME_NAMES[EXTREME_COUNT] = {"extreme-champagne", "extreme-paper"};

static SweepPalette loaded[THEME_SWEEP_LIMIT];
static int loaded_count = -1;

static Color from_hex(uint32_t rgb)
{
    return COLOR_RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

static bool read_palette(FILE *file, SweepPalette *palette)
{
    int horizon = 0;
    int rule = 0;
    if (fscanf(file, "%47s %d %d", palette->name, &horizon, &rule) != 3) {
        return false;
    }
    for (int role = 0; role < ROLE_COUNT; role++) {
        unsigned rgb = 0;
        if (fscanf(file, "%x", &rgb) != 1) {
            return false;
        }
        palette->colors[role] = from_hex(rgb);
    }
    palette->horizon = horizon != 0;
    palette->header_rule = rule != 0;
    return true;
}

static void add_extremes(void)
{
    for (int index = 0; index < EXTREME_COUNT; index++) {
        SweepPalette *palette = &loaded[loaded_count++];
        snprintf(palette->name, sizeof palette->name, "%s", EXTREME_NAMES[index]);
        for (int role = 0; role < ROLE_COUNT; role++) {
            palette->colors[role] = from_hex(EXTREMES[index][role]);
        }
        palette->horizon = index == 1;
        palette->header_rule = index == 0;
    }
}

static void load(void)
{
    if (loaded_count >= 0) {
        return;
    }
    loaded_count = 0;
    add_extremes();
    const char *path = getenv("ECHO_TEST_PALETTES");
    FILE *file = path != NULL ? fopen(path, "r") : NULL;
    while (file != NULL && loaded_count < THEME_SWEEP_LIMIT &&
           read_palette(file, &loaded[loaded_count])) {
        loaded_count++;
    }
    if (file != NULL) {
        fclose(file);
    }
}

int theme_sweep_count(void)
{
    load();
    return BUILT_IN_COUNT + loaded_count;
}

bool theme_sweep_synthetic(int index)
{
    return index >= BUILT_IN_COUNT && index < BUILT_IN_COUNT + EXTREME_COUNT;
}

const char *theme_sweep_name(int index)
{
    load();
    return index < BUILT_IN_COUNT ? BUILT_IN_NAMES[index] : loaded[index - BUILT_IN_COUNT].name;
}

static ThemeColors colors_of(const Color *c)
{
    return (ThemeColors){c[0],  c[1],  c[2],  c[3],  c[4],  c[5],  c[6],  c[7],  c[8],  c[9],
                         c[10], c[11], c[12], c[13], c[14], c[15], c[16], c[17], c[18], c[19]};
}

void theme_sweep_apply(Theme *theme, int index)
{
    load();
    if (index < BUILT_IN_COUNT) {
        bool accent = index >= APPEARANCE_THEME_COUNT;
        default_theme_invalidate(theme);
        default_theme_set_appearance(theme, accent ? APPEARANCE_GRAPHITE : (AppearanceTheme)index);
        int shade = accent ? index - APPEARANCE_THEME_COUNT + 1 : ACCENT_BLUE;
        default_theme_set_accent(theme, (AccentColor)shade);
        return;
    }
    const SweepPalette *palette = &loaded[index - BUILT_IN_COUNT];
    theme->appearance = UINT8_MAX;
    theme->colors = colors_of(palette->colors);
    theme->horizon = palette->horizon;
    theme->header_rule = palette->header_rule;
    theme->solid_selection = false;
}

static double linear(int value, int top)
{
    double channel = (double)(value * 255 / top) / 255.0;
    return channel <= 0.04045 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4);
}

static double luminance(Color color)
{
    return 0.2126 * linear(color >> 11, 31) + 0.7152 * linear(color >> 5 & 63, 63) +
           0.0722 * linear(color & 31, 31);
}

double theme_sweep_contrast(Color first, Color second)
{
    double one = luminance(first) + 0.05;
    double two = luminance(second) + 0.05;
    return one > two ? one / two : two / one;
}

static double needed_for(const void *font)
{
    bool large = font == &FONT_INTER_SEMIBOLD_22 || font == &FONT_INTER_SEMIBOLD_26 ||
                 font == &FONT_INTER_REGULAR_26;
    return large ? 3.0 : 4.5;
}

static ThemeSweepFinding finding_of(const TextSpyEntry *entry)
{
    ThemeSweepFinding finding = {(double)INFINITY, needed_for(entry->font), 0, entry};
    for (int index = 0; index < entry->behind_count; index++) {
        double ratio = theme_sweep_contrast(entry->color, entry->behind[index]);
        bool significant = entry->behind_pixels[index] * SIGNIFICANT_SHARE >= entry->box_pixels;
        if (significant && ratio < finding.ratio) {
            finding.ratio = ratio;
            finding.behind = entry->behind[index];
        }
    }
    return finding;
}

static ThemeSweepFinding worst_except(const Color *skipped, int skip_count)
{
    ThemeSweepFinding worst = {(double)INFINITY, 1.0, 0, NULL};
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        bool skip = false;
        for (int at = 0; at < skip_count; at++) {
            skip = skip || entry->color == skipped[at];
        }
        ThemeSweepFinding finding = finding_of(entry);
        if (!skip && entry->box_pixels > 0 &&
            finding.ratio / finding.needed < worst.ratio / worst.needed) {
            worst = finding;
        }
    }
    return worst;
}

ThemeSweepFinding theme_sweep_worst(void)
{
    return worst_except(NULL, 0);
}

static void write_text(FILE *file, const char *text)
{
    fputc('"', file);
    for (const char *at = text; *at != '\0'; at++) {
        fputc(*at == '"' ? '\'' : *at, file);
    }
    fputc('"', file);
}

static void write_finding(FILE *file, ThemeSweepShot shot, ThemeSweepFinding finding)
{
    fprintf(file, "%s,%s,%d,%.2f,%.1f,%04x,%04x,", shot.screen, theme_sweep_name(shot.theme),
            shot.variant, finding.ratio, finding.needed, finding.entry->color, finding.behind);
    write_text(file, finding.entry->shown);
    fputc('\n', file);
}

void theme_sweep_report(ThemeSweepShot shot)
{
    const char *directory = getenv("ECHO_TEST_SCREENSHOTS");
    char path[1024];
    if (directory == NULL ||
        snprintf(path, sizeof path, "%s/contrast.csv", directory) >= (int)sizeof path) {
        return;
    }
    FILE *file = fopen(path, "a");
    for (int index = 0; file != NULL && index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (entry->box_pixels > 0) {
            write_finding(file, shot, finding_of(entry));
        }
    }
    if (file != NULL) {
        fclose(file);
    }
}

static bool readable_except(ThemeSweepShot shot, const Color *skipped, int skip_count)
{
    ThemeSweepFinding worst = worst_except(skipped, skip_count);
    theme_sweep_report(shot);
    if (worst.entry == NULL || worst.ratio >= worst.needed) {
        return true;
    }
    printf("%s in %s, variant %d: \"%s\" is %.2f:1, below %.1f:1\n", shot.screen,
           theme_sweep_name(shot.theme), shot.variant, worst.entry->shown, worst.ratio,
           worst.needed);
    return false;
}

bool theme_sweep_readable(ThemeSweepShot shot)
{
    return readable_except(shot, NULL, 0);
}

bool theme_sweep_text_roles_readable(ThemeSweepShot shot, const Theme *theme)
{
    const Color accents[] = {theme->colors.accent, theme->colors.accent_alt};
    return readable_except(shot, accents, 2);
}
