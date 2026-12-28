#include "theme_picker.h"

#include "app_screens.h"
#include "core/deadline.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "gfx/text.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"

static const StringId BUILTINS[] = {STR_THEME_GRAPHITE,  STR_THEME_NEON_NOIR, STR_THEME_SUNSET,
                                    STR_THEME_SEA_GLASS, STR_THEME_CLASSIC,   STR_THEME_INSTRUMENT,
                                    STR_THEME_SLEEVE};
_Static_assert(sizeof BUILTINS / sizeof BUILTINS[0] == APPEARANCE_THEME_COUNT,
               "every built-in theme has a name");

static int count(const void *context)
{
    (void)context;
    return APPEARANCE_THEME_COUNT + theme_picker_catalog()->count;
}

static const char *label(const void *context, int index)
{
    (void)context;
    return index < APPEARANCE_THEME_COUNT
               ? i18n_text(BUILTINS[index])
               : theme_picker_catalog()->entries[index - APPEARANCE_THEME_COUNT].name;
}

static const char *detail(const void *context, int index)
{
    (void)context;
    if (index < APPEARANCE_THEME_COUNT) {
        return NULL;
    }
    const ThemeCatalogEntry *entry =
        &theme_picker_catalog()->entries[index - APPEARANCE_THEME_COUNT];
    if (!entry->valid) {
        return i18n_text(STR_THEME_DAMAGED);
    }
    if (!entry->verified && !entry->low_contrast) {
        return entry->author;
    }
    char *text = theme_catalog_detail();
    StringBuilder builder = string_builder_make(text, 96);
    const char *arguments[] = {
        entry->author, i18n_text(entry->verified ? STR_THEME_VERIFIED : STR_THEME_LOW_CONTRAST)};
    i18n_format(&builder, STR_THEME_CREDIT, arguments, 2);
    return text;
}

static ThemeRuntime *runtime_of(ThemePicker *picker)
{
    return picker->screens->context.themes;
}

static bool open_preview(ThemePicker *picker, ThemeCatalogEntry *entry)
{
    if (!theme_runtime_open(runtime_of(picker), entry->filename, THEME_PACK_STRUCTURE)) {
        return false;
    }
    picker->check = theme_catalog_work()->check;
    picker->checked = false;
    return true;
}

static void damaged_preview(ThemePicker *picker, ThemeRuntime *runtime, int at)
{
    theme_runtime_close(runtime);
    ThemeCatalog *catalog = theme_picker_catalog();
    int next = theme_catalog_recover(catalog, at);
    if (next >= 0 && catalog->entries[next].valid &&
        picker->recoveries >= THEME_DAMAGED_REMEMBERED) {
        catalog->entries[next].valid = false;
        next = -1;
    }
    picker->preview = next < 0 ? runtime->saved_base : APPEARANCE_THEME_COUNT + next;
    list_view_select(&picker->list, picker->preview, picker->now_ms);
    if (next >= 0 && catalog->entries[next].valid) {
        picker->recoveries++;
        if (!open_preview(picker, &catalog->entries[next])) {
            theme_catalog_mark_damaged(catalog->entries[next].filename);
            catalog->entries[next].valid = false;
            picker->checked = true;
        }
    }
}

static void preview(ThemePicker *picker)
{
    if (picker->preview == picker->list.selected) {
        return;
    }
    picker->preview = picker->list.selected;
    picker->recoveries = 0;
    ThemeRuntime *runtime = runtime_of(picker);
    int index = picker->preview;
    picker->checked = true;
    runtime->previewing = true;
    runtime->shown_base = runtime->saved_base;
    theme_runtime_close(runtime);
    if (index < APPEARANCE_THEME_COUNT) {
        runtime->shown_base = (uint8_t)index;
    } else {
        int at = index - APPEARANCE_THEME_COUNT;
        ThemeCatalogEntry *entry = &theme_picker_catalog()->entries[at];
        if (entry->valid && !open_preview(picker, entry)) {
            damaged_preview(picker, runtime, at);
        }
    }
    default_theme_invalidate(picker->screens->context.styled_theme);
}

static bool read_preview(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    return hal_file_read(*(HalFile *)context, offset, bytes, length);
}

static void check_preview(ThemePicker *picker)
{
    ThemeRuntime *runtime = runtime_of(picker);
    if (!runtime->active) {
        picker->checked = true;
        return;
    }
    ByteSource source = {read_preview, &runtime->file};
    ThemeCheckResult result = theme_pack_continue(&picker->check, source);
    picker->checked = result != THEME_CHECK_MORE;
    if (result == THEME_CHECK_FAILED) {
        damaged_preview(picker, runtime, picker->preview - APPEARANCE_THEME_COUNT);
        default_theme_invalidate(picker->screens->context.styled_theme);
    }
}

static bool pack_unchanged(ThemeRuntime *runtime, int at)
{
    if (!runtime->active) {
        return false;
    }
    ThemeCatalogEntry *entry = &theme_picker_catalog()->entries[at];
    uint8_t id[16];
    for (int byte = 0; byte < 16; byte++) {
        id[byte] = runtime->pack.id[byte];
    }
    if (theme_runtime_load(runtime, entry->filename) &&
        theme_catalog_same_id(runtime->pack.id, id)) {
        return true;
    }
    theme_catalog_mark_damaged(entry->filename);
    entry->valid = false;
    theme_runtime_close(runtime);
    return false;
}

static ScreenAction select_theme(void *context, int index)
{
    ThemePicker *picker = context;
    ThemeRuntime *runtime = runtime_of(picker);
    picker->checked = true;
    if (index >= APPEARANCE_THEME_COUNT &&
        !pack_unchanged(runtime, index - APPEARANCE_THEME_COUNT)) {
        toast_show(picker->screens->context.toast, i18n_text(STR_THEME_DAMAGED), picker->now_ms);
        return screen_action_none();
    }
    if (!theme_runtime_save(runtime, index < APPEARANCE_THEME_COUNT ? index : -1)) {
        toast_show(picker->screens->context.toast, i18n_text(STR_SETTINGS_NOT_SAVED),
                   picker->now_ms);
        return screen_action_none();
    }
    if (index < APPEARANCE_THEME_COUNT) {
        default_theme_set_appearance(picker->screens->context.styled_theme, (AppearanceTheme)index);
    }
    return screen_action_pop();
}

static ScreenAction key(void *context, KeyEvent event, uint32_t now_ms)
{
    ThemePicker *picker = context;
    picker->now_ms = now_ms;
    ListSelection selection = {.select = select_theme, .context = picker};
    ScreenAction action = list_navigation_handle(&picker->list, event, now_ms, selection);
    if (action.type == SCREEN_ACTION_NONE) {
        picker->moved_ms = now_ms;
        preview(picker);
    }
    return action;
}

static void enter(void *context, uint32_t now_ms)
{
    ThemePicker *picker = context;
    ThemeRuntime *runtime = runtime_of(picker);
    if (!runtime->stored) {
        runtime->saved_base = (uint8_t)picker->screens->context.settings->settings.appearance;
    }
    theme_catalog_scan(theme_picker_catalog());
    int selected = runtime->saved_base;
    for (unsigned at = 0; at < theme_picker_catalog()->count; at++) {
        if (theme_picker_catalog()->entries[at].valid &&
            theme_catalog_same_id(runtime->saved_id, theme_picker_catalog()->entries[at].id)) {
            selected = APPEARANCE_THEME_COUNT + (int)at;
        }
    }
    picker->now_ms = now_ms;
    picker->moved_ms = now_ms;
    picker->preview = -1;
    list_view_select(&picker->list, selected, now_ms);
    preview(picker);
}

static void update(void *context, uint32_t now_ms)
{
    ThemePicker *picker = context;
    picker->now_ms = now_ms;
    list_view_fit(&picker->list);
    picker->screen.status_in_body = theme_is_portrait(picker->screens->context.theme);
    bool rested = deadline_elapsed(now_ms, picker->moved_ms, THEME_PICKER_CHECK_MS);
    preview(picker);
    if (!picker->checked && rested) {
        check_preview(picker);
    }
}

static void draw_chips(Canvas *canvas, Rect box, int index)
{
    Theme sample = {.appearance = APPEARANCE_THEME_COUNT};
    default_theme_set_appearance(&sample, (AppearanceTheme)index);
    const ThemeColors *colors = &sample.colors;
    const Color chips[] = {colors->background, colors->backdrop_top, colors->accent_alt,
                           colors->accent, colors->text};
    canvas_fill_rect(canvas, box, colors->divider);
    int width = (box.width - 2) / 5;
    for (int i = 0; i < 5; i++) {
        Rect chip = {box.x + 1 + i * width, box.y + 1, width, box.height - 2};
        canvas_fill_rect(canvas, chip, chips[i]);
    }
}

static void draw_swatches(const ThemePicker *picker, Canvas *canvas, Rect area)
{
    const ListView *list = &picker->list;
    const Theme *theme = list->theme;
    int height = list_view_row_height(list);
    int pad = theme->metrics.padding;
    int width = (area.width >= 300 ? 16 : 8) * 5 + 2;
    int edge = pad + theme->metrics.scrollbar_width;
    int room = area.width - width - edge;
    int x = area.x + (i18n_is_rtl() ? edge : room);
    int limit = list->top + list->visible_rows;
    for (int i = list->top; i < limit && i < APPEARANCE_THEME_COUNT; i++) {
        int top = area.y + (i - list->top) * height;
        Rect box = {x, top + (theme->metrics.row_height - 14) / 2, width, 14};
        const Font *font = i == list->selected ? theme->fonts.title : theme->fonts.body;
        if (!rect_is_empty(rect_intersection(canvas->clip, box)) &&
            text_width(font, label(picker, i)) <= room - 2 * pad) {
            draw_chips(canvas, box, i);
        }
    }
}

static void draw_website(const ThemePicker *picker, Canvas *canvas, Rect area)
{
    const ListView *list = &picker->list;
    const Theme *theme = list->theme;
    int line = font_line_height(theme->fonts.small);
    int pad = theme->metrics.padding;
    int used = count(picker) * list_view_row_height(list);
    if (!picker->screen.status_in_body || used + line + 2 * pad > area.height) {
        return;
    }
    Rect row = {area.x, area.y + area.height - line - pad, area.width, line};
    label_draw(
        canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
        (Label){label_centered_area(theme->fonts.small, row, FIRMWARE_WEBSITE), FIRMWARE_WEBSITE});
}

static void draw(void *context, Canvas *canvas)
{
    ThemePicker *picker = context;
    const Theme *theme = picker->screens->context.theme;
    header_draw(canvas, theme, picker->screen.title);
    Rect area = theme_content_area(theme);
    list_view_draw(&picker->list, canvas, area, picker->now_ms);
    draw_swatches(picker, canvas, area);
    draw_website(picker, canvas, area);
}

void theme_picker_init(ThemePicker *picker, AppScreens *screens)
{
    *picker = (ThemePicker){.screens = screens, .preview = -1};
    picker->model = (ListModel){
        .context = picker, .count = count, .label = label, .detail = detail, .small_detail = true};
    list_view_init(&picker->list, &picker->model, screens->context.theme, 0);
    picker->list.background = THEME_ART_HOME;
    picker->screen = (Screen){.title = i18n_text(STR_THEME),
                              .header_status = FIRMWARE_WEBSITE,
                              .context = picker,
                              .enter = enter,
                              .handle_key = key,
                              .update = update,
                              .draw = draw};
}
