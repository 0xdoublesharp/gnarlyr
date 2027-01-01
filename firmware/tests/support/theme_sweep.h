#pragma once

#include "text_spy.h"
#include "ui/theme.h"

enum {
    THEME_SWEEP_NAME = 48,
    THEME_SWEEP_LIMIT = 64
};

typedef struct ThemeSweepFinding {
    double ratio;
    double needed;
    Color behind;
    const TextSpyEntry *entry;
} ThemeSweepFinding;

typedef struct ThemeSweepShot {
    const char *screen;
    int theme;
    int variant;
} ThemeSweepShot;

int theme_sweep_count(void);
const char *theme_sweep_name(int index);
void theme_sweep_apply(Theme *theme, int index);
double theme_sweep_contrast(Color first, Color second);
ThemeSweepFinding theme_sweep_worst(void);
void theme_sweep_report(ThemeSweepShot shot);
bool theme_sweep_readable(ThemeSweepShot shot);
bool theme_sweep_text_roles_readable(ThemeSweepShot shot, const Theme *theme);
bool theme_sweep_synthetic(int index);
