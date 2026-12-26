#pragma once

#include "theme_runtime.h"
#include "ui/list_view.h"
#include "ui/screen.h"

struct AppScreens;

typedef struct ThemeCatalogEntry {
    char filename[THEME_PACK_FILENAME_BYTES];
    char name[THEME_PACK_NAME_BYTES];
    char author[THEME_PACK_NAME_BYTES];
    char version[32];
    uint8_t id[16];
    bool valid;
    bool verified;
    bool low_contrast;
} ThemeCatalogEntry;

typedef struct ThemeCatalog {
    ThemeCatalogEntry entries[THEME_PACK_MAX_INSTALLED];
    uint8_t count;
} ThemeCatalog;

enum {
    THEME_DAMAGED_REMEMBERED = 4,
    THEME_PICKER_CHECK_MS = 250
};

typedef struct ThemeWork {
    ThemeCatalog catalog;
    ThemePack pack;
    char detail[96];
    char damaged[THEME_DAMAGED_REMEMBERED][THEME_PACK_FILENAME_BYTES];
    uint8_t damaged_next;
    bool ready;
} ThemeWork;

ThemePack *theme_catalog_work(void);
char *theme_catalog_detail(void);

typedef struct ThemePicker {
    Screen screen;
    ListView list;
    ListModel model;
    struct AppScreens *screens;
    int preview;
    uint8_t recoveries;
    bool checked;
    ThemeCheck check;
    uint32_t moved_ms;
    uint32_t now_ms;
} ThemePicker;

ThemeCatalog *theme_picker_catalog(void);
void theme_catalog_scan(ThemeCatalog *catalog);
bool theme_catalog_same_id(const uint8_t *first, const uint8_t *second);
void theme_catalog_mark_damaged(const char *filename);
void theme_catalog_forget_damaged(void);
int theme_catalog_find(const ThemeCatalog *catalog, const uint8_t *id);
int theme_catalog_recover(ThemeCatalog *catalog, int at);
void theme_picker_init(ThemePicker *picker, struct AppScreens *screens);
