#include "parametric_screen.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "equalizer_plot.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/navigation.h"

enum {
    ENABLED,
    TYPE,
    FREQUENCY,
    GAIN,
    QUALITY,
    REMOVE,
    FIELD_COUNT
};

enum {
    SUMMARY_CAPACITY = 128,
    SUMMARY_LINES = 2
};

typedef struct EditorSpacing {
    bool tight;
    int dropped;
} EditorSpacing;

static char labels[PARAMETRIC_FILTERS + 3][48];
static char details[PARAMETRIC_FILTERS + 3][48];

static const StringId TYPES[] = {STR_PEQ_PEAK, STR_PEQ_LOW_SHELF, STR_PEQ_HIGH_SHELF};
static const StringId FIELDS[] = {STR_PEQ_ENABLED, STR_PEQ_TYPE, STR_PEQ_FREQUENCY,
                                  STR_GAIN,        STR_PEQ_Q,    STR_PEQ_REMOVE};

static int rows(const void *context)
{
    const ParametricScreen *editor = context;
    return editor->shaping_mode ? SOUND_SHAPING_COUNT + 3
           : editor->filter < 0 ? editor->working.count + 3
                                : FIELD_COUNT;
}

static const char *label(const void *context, int index)
{
    const ParametricScreen *editor = context;
    return editor->labels[index];
}

static bool opens_filter(const void *context, int index)
{
    const ParametricScreen *editor = context;
    return !editor->shaping_mode && editor->filter < 0 && index < editor->working.count;
}

static void format_q(StringBuilder *builder, uint16_t q)
{
    string_builder_append_unsigned(builder, q / 100);
    string_builder_append_char(builder, '.');
    if (q % 100 < 10) {
        string_builder_append_char(builder, '0');
    }
    string_builder_append_unsigned(builder, q % 100);
}

static void format_filter(ParametricScreen *editor, int index)
{
    const ParametricFilter *filter = &editor->working.filters[index];
    StringBuilder builder =
        string_builder_make(editor->labels[index], sizeof editor->labels[index]);
    i18n_format_counts(&builder, STR_PEQ_FILTER, (uint32_t)index + 1, 0);
    builder = string_builder_make(editor->details[index], sizeof editor->details[index]);
    string_builder_append(&builder, i18n_text(filter->enabled ? TYPES[filter->type] : STR_OFF));
    string_builder_append_char(&builder, ' ');
    i18n_format_counts(&builder, STR_PEQ_HZ, filter->hz, 0);
}

static void texts(ParametricScreen *editor)
{
    for (int row = 0; row < PARAMETRIC_FILTERS + 3; row++) {
        editor->labels[row][0] = '\0';
        editor->details[row][0] = '\0';
    }
    if (editor->filter < 0) {
        for (int index = 0; index < editor->working.count; index++) {
            format_filter(editor, index);
        }
        StringId actions[] = {STR_PEQ_ADD, STR_PEQ_PREAMP, STR_EQ_SAVE_TO_SLOT};
        for (int action = 0; action < 3; action++) {
            StringBuilder builder =
                string_builder_make(editor->labels[editor->working.count + action], 48);
            string_builder_append(&builder, i18n_text(actions[action]));
        }
        equalizer_plot_gain(editor->details[editor->working.count + 1], 48, editor->working.preamp);
        StringBuilder builder = string_builder_make(editor->details[editor->working.count + 2], 48);
        string_builder_append_unsigned(&builder, (uint32_t)editor->slot + 1);
    } else {
        const ParametricFilter *filter = &editor->working.filters[editor->filter];
        for (int field = 0; field < FIELD_COUNT; field++) {
            StringBuilder builder = string_builder_make(editor->labels[field], 48);
            string_builder_append(&builder, i18n_text(FIELDS[field]));
        }
        StringBuilder builder = string_builder_make(editor->details[ENABLED], 48);
        string_builder_append(&builder, i18n_text(filter->enabled ? STR_ON : STR_OFF));
        builder = string_builder_make(editor->details[TYPE], 48);
        string_builder_append(&builder, i18n_text(TYPES[filter->type]));
        builder = string_builder_make(editor->details[FREQUENCY], 48);
        i18n_format_counts(&builder, STR_PEQ_HZ, filter->hz, 0);
        equalizer_plot_gain(editor->details[GAIN], 48, filter->gain);
        builder = string_builder_make(editor->details[QUALITY], 48);
        format_q(&builder, filter->q);
    }
}

static void response(ParametricScreen *editor)
{
    SettingsEqualizerCurve curve = {.is_parametric = true, .parametric = editor->working};
    editor->response = equalizer_plot_response(editor);
    equalizer_response_make(editor->response, &curve);
    if (editor->shaping_mode) {
        sound_shaping_screen_texts(editor);
    } else {
        texts(editor);
    }
}

static void preview(ParametricScreen *editor)
{
    response(editor);
    if (editor->config.preview != NULL) {
        SettingsEqualizerCurve curve = {
            .is_parametric = true, .preview = true, .parametric = editor->working};
        editor->config.preview(editor->config.context, &curve);
    }
    editor->previewing = true;
}

static void restore(ParametricScreen *editor)
{
    editor->working = editor->kept;
    editor->adjusting = false;
    response(editor);
    if (editor->previewing && editor->config.preview != NULL) {
        SettingsEqualizerCurve curve = settings_equalizer_curve(editor->config.settings);
        editor->config.preview(editor->config.context, &curve);
    }
    editor->previewing = false;
}

static bool commit(ParametricScreen *editor, int slot)
{
    bool was_previewing = editor->previewing;
    if (!editor->config.commit(editor->config.context, &editor->working, slot)) {
        restore(editor);
        return false;
    }
    editor->kept = editor->working;
    editor->adjusting = false;
    editor->previewing = false;
    if (!was_previewing) {
        response(editor);
    }
    return true;
}

static int bounded(int value, int minimum, int maximum)
{
    return value < minimum ? minimum : value > maximum ? maximum : value;
}

static void change(ParametricScreen *editor, int step)
{
    int row = editor->list.selected;
    if (editor->filter < 0) {
        if (row == editor->working.count + 2) {
            editor->slot = bounded(editor->slot + step, 0, EQUALIZER_SLOT_COUNT - 1);
            texts(editor);
            return;
        }
        editor->working.preamp = (int16_t)bounded(editor->working.preamp + step,
                                                  PARAMETRIC_MIN_PREAMP, PARAMETRIC_MAX_PREAMP);
    } else {
        ParametricFilter *filter = &editor->working.filters[editor->filter];
        if (row == ENABLED) {
            filter->enabled = step > 0;
        } else if (row == TYPE) {
            filter->type = (uint8_t)bounded(filter->type + step, 0, PARAMETRIC_HIGH_SHELF);
        } else if (row == FREQUENCY) {
            int delta = (filter->hz * 293 + 5000) / 10000;
            filter->hz = (uint16_t)bounded(filter->hz + step * (delta > 0 ? delta : 1), 20, 20000);
        } else if (row == GAIN) {
            filter->gain = (int16_t)bounded(filter->gain + step, -120, 120);
        } else if (row == QUALITY) {
            filter->q = (uint16_t)bounded(filter->q + step, 30, 1000);
        }
    }
    preview(editor);
}

static void select(ParametricScreen *editor)
{
    int row = editor->list.selected;
    if (editor->filter < 0 && row < editor->working.count) {
        editor->filter = row;
        list_view_select(&editor->list, 0, editor->now_ms);
    } else if (editor->filter < 0 && row == editor->working.count) {
        if (editor->working.count == PARAMETRIC_FILTERS) {
            return;
        }
        int added = editor->working.count++;
        editor->working.filters[added] = (ParametricFilter){1000, 71, 0, PARAMETRIC_PEAK, true};
        if (commit(editor, -1)) {
            editor->filter = added;
            list_view_select(&editor->list, 0, editor->now_ms);
        }
    } else if (editor->filter >= 0 && row == REMOVE) {
        int removed = editor->filter;
        for (int index = removed + 1; index < editor->working.count; index++) {
            editor->working.filters[index - 1] = editor->working.filters[index];
        }
        editor->working.count--;
        if (commit(editor, -1)) {
            editor->filter = -1;
            list_view_select(&editor->list, removed, editor->now_ms);
        }
    } else {
        editor->adjusting = true;
    }
    texts(editor);
}

static ScreenAction key(void *context, KeyEvent event, uint32_t now_ms)
{
    ParametricScreen *editor = context;
    editor->now_ms = now_ms;
    NavigationIntent intent = navigation_from_key(event).intent;
    if (editor->shaping_mode) {
        return sound_shaping_screen_key(editor, intent);
    }
    if (intent == NAVIGATION_NEXT || intent == NAVIGATION_PREVIOUS) {
        int step = intent == NAVIGATION_NEXT ? 1 : -1;
        if (editor->adjusting) {
            change(editor, step);
        } else {
            list_view_move(&editor->list, step, false, now_ms);
        }
    } else if (intent == NAVIGATION_SELECT) {
        if (editor->adjusting) {
            bool save = editor->filter < 0 && editor->list.selected == editor->working.count + 2;
            commit(editor, save ? editor->slot : -1);
        } else {
            select(editor);
        }
    } else if (intent == NAVIGATION_BACK || intent == NAVIGATION_HOME) {
        if (editor->adjusting) {
            restore(editor);
        } else if (editor->filter >= 0 && intent != NAVIGATION_HOME) {
            int previous = editor->filter;
            editor->filter = -1;
            texts(editor);
            list_view_select(&editor->list, previous, now_ms);
        } else {
            restore(editor);
            return intent == NAVIGATION_HOME ? screen_action_pop_to_root() : screen_action_pop();
        }
    }
    return screen_action_none();
}

static void summary(const ParametricScreen *editor, StringBuilder *builder)
{
    int row = editor->list.selected;
    if (!editor->shaping_mode && editor->filter < 0 && row < editor->working.count) {
        const ParametricFilter *filter = &editor->working.filters[row];
        string_builder_append(builder, editor->details[row]);
        string_builder_append_char(builder, ' ');
        char gain[24];
        equalizer_plot_gain(gain, sizeof gain, filter->gain);
        string_builder_append(builder, gain);
        string_builder_append_char(builder, ' ');
        string_builder_append(builder, i18n_text(STR_PEQ_Q));
        string_builder_append_char(builder, ' ');
        format_q(builder, filter->q);
    } else {
        string_builder_append(builder, editor->details[row]);
    }
}

FooterHints parametric_screen_hints(bool adjusting)
{
    static const FooterHint EDIT_HINTS[] = {{FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                            {FOOTER_KEY_PLAY, STR_HINT_KEEP},
                                            {FOOTER_KEY_CANCEL, STR_CANCEL}};
    static const FooterHint BROWSE_HINTS[] = {{FOOTER_KEY_VOL, STR_HINT_CHOOSE},
                                              {FOOTER_KEY_PLAY, STR_HINT_ADJUST}};
    const FooterHint *browse = BOARD_COMPACT_DISPLAY ? BROWSE_HINTS + 1 : BROWSE_HINTS;
    uint8_t browse_count = BOARD_COMPACT_DISPLAY ? 1 : 2;
    return (FooterHints){.items = adjusting ? EDIT_HINTS : browse,
                         .count = adjusting ? 3 : browse_count,
                         .align = FOOTER_ALIGN_END};
}

static const char *detail_text(const ParametricScreen *editor, char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    summary(editor, &builder);
    int row = editor->list.selected;
    bool portrait = theme_is_portrait(editor->config.theme);
    return portrait && !opens_filter(editor, row) ? editor->details[row] : text;
}

static EqualizerPlotLayout portrait_layout(const Theme *theme, EqualizerPlotLayout layout,
                                           EditorSpacing spacing, int lines)
{
    int pad = theme->metrics.padding;
    int shift = spacing.tight ? pad / 2 : 0;
    layout.list.y -= shift;
    layout.list.height -= spacing.dropped * theme->metrics.row_height;
    layout.primary.y = layout.list.y + layout.list.height + (spacing.tight ? pad / 2 : pad);
    layout.primary.height = 0;
    layout.preamp.y += shift;
    layout.reference.y += shift;
    layout.secondary = (Rect){layout.primary.x, layout.primary.y + layout.primary.height,
                              layout.primary.width, font_line_height(theme->fonts.small) * lines};
    layout.plot.y = layout.secondary.y + layout.secondary.height + (spacing.tight ? 0 : pad / 2);
    layout.plot.height = layout.preamp.y - (spacing.tight ? 0 : pad) - layout.plot.y;
    return layout;
}

static EqualizerPlotLayout wrap_value(EqualizerPlotLayout layout, int small, bool room)
{
    layout.primary.height += small;
    layout.secondary.y += small;
    layout.plot.y += small;
    if (room) {
        layout.plot.height -= small;
    } else {
        layout.reference.width = 0;
    }
    return layout;
}

static EqualizerPlotLayout landscape_layout(const Theme *theme, EqualizerPlotLayout layout,
                                            EditorSpacing spacing, const char *detail)
{
    int pad = theme->metrics.padding;
    int small = font_line_height(theme->fonts.small);
    int shift = spacing.tight ? pad / 2 : 0;
    int end = layout.plot.y + layout.plot.height + 2 * shift;
    layout.primary =
        (Rect){layout.primary.x, layout.primary.y - shift, layout.primary.width, small};
    layout.preamp.y += layout.preamp.y < layout.hint.y ? shift : 0;
    layout.reference.y += shift;
    layout.secondary =
        (Rect){layout.primary.x, layout.primary.y + small, layout.primary.width, small};
    layout.plot.y = layout.primary.y + small + (spacing.tight ? 0 : pad / 2);
    layout.plot.height = end - layout.plot.y;
    bool wraps = label_wrap_count(theme->fonts.small, detail, layout.primary.width) > 1;
    return wraps ? wrap_value(layout, small, layout.plot.height >= 4 * small) : layout;
}

static EqualizerPlotLayout arranged(const ParametricScreen *editor, const char *detail,
                                    EditorSpacing spacing)
{
    const Theme *theme = editor->config.theme;
    EqualizerPlotLayout layout =
        equalizer_plot_layout(theme, parametric_screen_hints(editor->adjusting), true);
    if (!theme_is_portrait(theme)) {
        return landscape_layout(theme, layout, spacing, detail);
    }
    int lines = label_wrap_count(theme->fonts.small, detail, layout.primary.width);
    return portrait_layout(theme, layout, spacing, lines);
}

static bool graph_short(const ParametricScreen *editor, EqualizerPlotLayout layout)
{
    const Theme *theme = editor->config.theme;
    int pad = theme->metrics.padding;
    int small = font_line_height(theme->fonts.small);
    bool portrait = theme_is_portrait(theme);
    int reserved = (portrait && opens_filter(editor, 0) ? SUMMARY_LINES : 1) * small;
    int unused = reserved > layout.secondary.height ? reserved - layout.secondary.height : 0;
    int slider = editor->shaping_mode ? pad + pad / 2 : 0;
    return layout.plot.height - unused - slider < (portrait ? 3 : 2) * small;
}

static bool tighten(const ParametricScreen *editor, EqualizerPlotLayout layout,
                    EditorSpacing *spacing)
{
    const Theme *theme = editor->config.theme;
    if (!spacing->tight) {
        spacing->tight = true;
        return true;
    }
    if (theme_is_portrait(theme) && layout.list.height > theme->metrics.row_height) {
        spacing->dropped++;
        return true;
    }
    return false;
}

static EqualizerPlotLayout editor_layout(const ParametricScreen *editor, const char *detail)
{
    EditorSpacing spacing = {false, 0};
    EqualizerPlotLayout layout = arranged(editor, detail, spacing);
    while (BOARD_COMPACT_DISPLAY && graph_short(editor, layout) &&
           tighten(editor, layout, &spacing)) {
        layout = arranged(editor, detail, spacing);
    }
    return layout;
}

EqualizerPlotLayout parametric_screen_layout(const ParametricScreen *editor)
{
    char text[SUMMARY_CAPACITY];
    return editor_layout(editor, detail_text(editor, text, sizeof text));
}

static void draw_selection(const ParametricScreen *editor, Canvas *canvas,
                           EqualizerPlotLayout layout, const char *detail)
{
    const Theme *theme = editor->config.theme;
    TextStyle accent = {theme->fonts.small, theme->colors.accent, false};
    if (!theme_is_portrait(theme)) {
        label_draw_paragraph(canvas, accent, (Label){layout.primary, detail});
        return;
    }
    label_draw_wrapped(canvas, accent, (Label){layout.secondary, detail});
}

static void draw_graph(const ParametricScreen *editor, Canvas *canvas, EqualizerPlotLayout layout)
{
    const Theme *theme = editor->config.theme;
    if (editor->shaping_mode) {
        layout.plot = sound_shaping_screen_slider(editor, canvas, layout.plot);
    }
    bool owned = equalizer_plot_current(editor);
    if (editor->shaping_mode && editor->notice != STRING_COUNT) {
        label_draw_wrapped(canvas, (TextStyle){theme->fonts.small, theme->colors.danger, false},
                           (Label){layout.plot, i18n_text(editor->notice)});
    } else if (owned) {
        EqualizerPlotView view = {editor->response, -1, editor->adjusting};
        equalizer_plot_draw(canvas, theme, layout.plot, view);
    }
    if (owned) {
        label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_tertiary, true},
                   (Label){layout.reference, i18n_text(STR_EQ_REFERENCE)});
        equalizer_plot_caption(canvas, theme, layout.preamp, editor->response);
    }
}

static void update(void *context, uint32_t now_ms)
{
    ParametricScreen *editor = context;
    editor->now_ms = now_ms;
#if BOARD_INPUT_HAS_WHEEL
    editor->screen.hold_back = editor->adjusting;
#endif
    if (!equalizer_plot_current(editor) || editor->response == NULL) {
        response(editor);
    }
}

static void draw(void *context, Canvas *canvas)
{
    ParametricScreen *editor = context;
    if (editor->response == NULL) {
        response(editor);
    }
    const Theme *theme = editor->config.theme;
    char text[SUMMARY_CAPACITY];
    const char *detail = detail_text(editor, text, sizeof text);
    EqualizerPlotLayout layout = editor_layout(editor, detail);
    canvas_fill_rect(canvas,
                     (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height},
                     theme->colors.background);
    header_draw(canvas, theme, editor->screen.title);
    list_view_fit_rows(&editor->list, layout.list.height / theme->metrics.row_height);
    list_view_draw(&editor->list, canvas, layout.list, editor->now_ms);
    footer_hints_draw(canvas, theme, layout.hint, parametric_screen_hints(editor->adjusting));
    draw_selection(editor, canvas, layout, detail);
    draw_graph(editor, canvas, layout);
}

static void enter(void *context, uint32_t now_ms)
{
    ParametricScreen *editor = context;
    editor->working =
        editor->new_requested ? (ParametricEq){0} : editor->config.settings->parametric;
    editor->new_requested = false;
    editor->kept = editor->working;
    editor->filter = -1;
    editor->now_ms = now_ms;
    editor->adjusting = false;
    editor->previewing = false;
    list_view_select(&editor->list, 0, now_ms);
    editor->shaping_mode = editor->shaping_requested;
    editor->shaping_requested = false;
    editor->screen.title = i18n_text(editor->shaping_mode ? STR_SOUND_SHAPING : STR_PEQ);
    if (editor->shaping_mode) {
        sound_shaping_screen_enter(editor);
    } else {
        response(editor);
    }
}

Screen *parametric_screen_init(ParametricScreen *editor, ParametricScreenConfig config)
{
    *editor = (ParametricScreen){.config = config,
                                 .working = config.settings->parametric,
                                 .kept = config.settings->parametric,
                                 .filter = -1,
                                 .slot = config.slot,
                                 .labels = labels,
                                 .details = details};
    editor->model =
        (ListModel){.context = editor, .count = rows, .label = label, .opens = opens_filter};
    list_view_init(&editor->list, &editor->model, config.theme, 0);
    editor->screen = (Screen){.title = i18n_text(STR_PEQ),
                              .context = editor,
                              .enter = enter,
                              .handle_key = key,
                              .update = update,
                              .draw = draw,
                              .paints_every_pixel = true,
                              .rests = true};
    texts(editor);
    return &editor->screen;
}
