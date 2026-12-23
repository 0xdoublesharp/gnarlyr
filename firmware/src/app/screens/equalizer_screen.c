#include "equalizer_screen.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "equalizer_plot.h"
#include "parametric_screen.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"
#include "ui/navigation.h"

static char text[EQUALIZER_SCREEN_ROWS][EQUALIZER_SCREEN_TEXT_CAPACITY];
static char title[EQUALIZER_SCREEN_TITLE_CAPACITY];

enum {
    SAVE_ROW = SETTINGS_EQUALIZER_BANDS
};

static void format_slot(EqualizerScreen *equalizer)
{
    StringBuilder builder =
        string_builder_make(equalizer->text[SAVE_ROW], EQUALIZER_SCREEN_TEXT_CAPACITY);
    uint32_t number = (uint32_t)equalizer->slot + 1;
    if (equalizer->config.slot_used(equalizer->config.context, equalizer->slot)) {
        i18n_format_counts(&builder, STR_EQ_SLOT_USED, number, 0);
    } else {
        string_builder_append_unsigned(&builder, number);
    }
}

static SettingsEqualizerCurve edited_curve(const EqualizerScreen *equalizer)
{
    Settings visual = equalizer->working;
    visual.equalizer = EQUALIZER_CUSTOM;
    return settings_equalizer_curve(&visual);
}

static void refresh_text(EqualizerScreen *equalizer)
{
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        equalizer_plot_gain(equalizer->text[band], sizeof equalizer->text[band],
                            5 * equalizer->working.equalizer_gains[band]);
    }
    format_slot(equalizer);
    SettingsEqualizerCurve edited = edited_curve(equalizer);
    SettingsEqualizerCurve curve = equalizer_compare_curve(equalizer->config.compare, &edited);
    equalizer->response = equalizer_plot_response(equalizer);
    equalizer_response_make(equalizer->response, &curve);
}

static int band_count(const void *context)
{
    (void)context;
    return EQUALIZER_SCREEN_ROWS;
}

static const char *band_label(const void *context, int index)
{
    (void)context;
    return index == SAVE_ROW ? i18n_text(STR_EQ_SAVE_TO_SLOT) : equalizer_plot_band_name(index);
}

static const char *band_gain(const void *context, int index)
{
    const EqualizerScreen *equalizer = context;
    return equalizer->text[index];
}

static void adjusting_title(EqualizerScreen *equalizer, int index)
{
    StringBuilder builder = string_builder_make(equalizer->title, EQUALIZER_SCREEN_TITLE_CAPACITY);
    i18n_format_text(&builder, STR_EQ_ADJUSTING, band_label(equalizer, index));
}

static ScreenAction start_adjusting(void *context, int index)
{
    EqualizerScreen *equalizer = context;
    adjusting_title(equalizer, index);
    equalizer->adjusting = true;
    return screen_action_none();
}

static void refit(EqualizerScreen *equalizer)
{
    refresh_text(equalizer);
    if (equalizer->adjusting) {
        adjusting_title(equalizer, equalizer->list.selected);
    }
}

static void change_gain(EqualizerScreen *equalizer, int step)
{
    Settings *settings = &equalizer->working;
    int8_t *gain = &settings->equalizer_gains[equalizer->list.selected];
    int next = *gain + step;
    if (next < -SETTINGS_EQUALIZER_GAIN_MAX || next > SETTINGS_EQUALIZER_GAIN_MAX) {
        return;
    }
    *gain = (int8_t)next;
    settings->equalizer = EQUALIZER_CUSTOM;
    equalizer_compare_edited(equalizer->config.compare);
    refresh_text(equalizer);
    if (equalizer->config.preview != NULL) {
        SettingsEqualizerCurve curve = settings_equalizer_curve(settings);
        curve.preview = true;
        equalizer->config.preview(equalizer->config.context, &curve);
        equalizer->previewing = true;
    }
}

static void change_slot(EqualizerScreen *equalizer, int step)
{
    int next = equalizer->slot + step;
    if (next >= 0 && next < EQUALIZER_SLOT_COUNT) {
        equalizer->slot = next;
        format_slot(equalizer);
    }
}

static void change_value(EqualizerScreen *equalizer, int step)
{
    if (equalizer->list.selected == SAVE_ROW) {
        change_slot(equalizer, step);
    } else {
        change_gain(equalizer, step);
    }
}

static void compare(EqualizerScreen *equalizer)
{
    EqualizerCompare *sides = equalizer->config.compare;
    if (sides == NULL || equalizer->config.preview == NULL) {
        return;
    }
    SettingsEqualizerCurve edited = edited_curve(equalizer);
    SettingsEqualizerCurve saved = settings_equalizer_curve(equalizer->config.settings);
    bool playing = equalizer->previewing || equalizer_compare_same(&edited, &saved);
    equalizer_compare_flip(sides, playing);
    SettingsEqualizerCurve curve = equalizer_compare_curve(sides, &edited);
    equalizer->config.preview(equalizer->config.context, &curve);
    equalizer->previewing = true;
    if (sides->side == EQUALIZER_COMPARE_EDITED) {
        equalizer->working.equalizer = EQUALIZER_CUSTOM;
    }
    refresh_text(equalizer);
}

static void restore(EqualizerScreen *equalizer)
{
    equalizer_compare_end(equalizer->config.compare);
    equalizer->working = *equalizer->config.settings;
    refresh_text(equalizer);
    if (equalizer->previewing && equalizer->config.preview != NULL) {
        SettingsEqualizerCurve curve = settings_equalizer_curve(equalizer->config.settings);
        equalizer->config.preview(equalizer->config.context, &curve);
    }
    equalizer->previewing = false;
    equalizer->adjusting = false;
}

static ScreenAction confirm(EqualizerScreen *equalizer)
{
    if (equalizer->list.selected == SAVE_ROW) {
        equalizer->config.save_slot(equalizer->config.context, equalizer->slot);
        restore(equalizer);
        return screen_action_none();
    }
    bool before = equalizer_compare_end(equalizer->config.compare);
    Settings *settings = equalizer->config.settings;
    settings->equalizer = equalizer->working.equalizer;
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        settings->equalizer_gains[band] = equalizer->working.equalizer_gains[band];
    }
    equalizer->config.changed(equalizer->config.context, true);
    equalizer->previewing = false;
    equalizer->adjusting = false;
    if (before) {
        refresh_text(equalizer);
    }
    return screen_action_none();
}

static ScreenAction adjust(EqualizerScreen *equalizer, NavigationIntent intent)
{
    switch (intent) {
    case NAVIGATION_NEXT:
    case NAVIGATION_PREVIOUS:
        change_value(equalizer, intent == NAVIGATION_NEXT ? 1 : -1);
        return screen_action_none();
    case NAVIGATION_SELECT:
        return confirm(equalizer);
    case NAVIGATION_BACK:
        restore(equalizer);
        return screen_action_none();
    case NAVIGATION_HOME:
        restore(equalizer);
        return screen_action_pop_to_root();
    case NAVIGATION_OPTIONS:
    case NAVIGATION_NONE:
        break;
    }
    return screen_action_none();
}

static void follow_mode(EqualizerScreen *equalizer)
{
    EqualizerCompare *compared = equalizer->config.compare;
    SettingsEqualizerCurve edited = {0};
    if (compared != NULL && compared->side == EQUALIZER_COMPARE_BEFORE) {
        edited = edited_curve(equalizer);
    }
    equalizer_compare_show(compared, &equalizer->screen, equalizer->config.theme, &edited);
}

static ScreenAction handle_event(EqualizerScreen *equalizer, KeyEvent event, uint32_t now_ms)
{
    NavigationIntent intent = navigation_from_key(event).intent;
    if (equalizer->adjusting) {
        return adjust(equalizer, intent);
    }
    if (equalizer->previewing && (intent == NAVIGATION_BACK || intent == NAVIGATION_HOME)) {
        restore(equalizer);
    }
    ListSelection selection = {.select = start_adjusting, .hold = NULL, .context = equalizer};
    return list_navigation_handle(&equalizer->list, event, now_ms, selection);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    EqualizerScreen *equalizer = context;
    ScreenAction action = screen_action_none();
    if (navigation_from_key(event).intent == NAVIGATION_OPTIONS) {
        compare(equalizer);
    } else {
        action = handle_event(equalizer, event, now_ms);
    }
    follow_mode(equalizer);
    return action;
}

static void enter(void *context, uint32_t now_ms)
{
    EqualizerScreen *equalizer = context;
    equalizer->now_ms = now_ms;
    list_view_select(&equalizer->list, 0, now_ms);
    equalizer->adjusting = false;
    equalizer->previewing = false;
    equalizer->working = *equalizer->config.settings;
    equalizer_compare_begin(equalizer->config.compare, equalizer->config.settings);
    refresh_text(equalizer);
}

static void update(void *context, uint32_t now_ms)
{
    EqualizerScreen *equalizer = context;
    equalizer->now_ms = now_ms;
    if (!equalizer->previewing && equalizer_compare_end(equalizer->config.compare)) {
        refresh_text(equalizer);
    }
    follow_mode(equalizer);
    if (!equalizer_plot_current(equalizer) || equalizer->response == NULL) {
        refit(equalizer);
    }
}

static const Font *fitting_font(const Theme *theme, const char *words, int width)
{
    return text_width(theme->fonts.title, words) <= width ? theme->fonts.title : theme->fonts.small;
}

static void draw_value(const EqualizerScreen *equalizer, Canvas *canvas, EqualizerPlotLayout layout)
{
    const Theme *theme = equalizer->config.theme;
    const char *name = band_label(equalizer, equalizer->list.selected);
    const Font *font = fitting_font(theme, name, layout.primary.width);
    int lines = label_wrap_count(font, name, layout.primary.width);
    if (lines > 1) {
        layout.secondary.y += lines * font_line_height(font) - layout.primary.height;
        layout.primary.height = lines * font_line_height(font);
    }
    label_draw_paragraph(canvas, (TextStyle){font, theme->colors.text, false},
                         (Label){layout.primary, name});
    const char *value = equalizer->text[equalizer->list.selected];
    Color ink = equalizer->adjusting ? theme->colors.accent_alt : theme->colors.accent;
    label_draw(canvas, (TextStyle){fitting_font(theme, value, layout.secondary.width), ink, true},
               (Label){layout.secondary, value});
}

static void draw(void *context, Canvas *canvas)
{
    EqualizerScreen *equalizer = context;
    if (equalizer->response == NULL) {
        refit(equalizer);
    }
    const Theme *theme = equalizer->config.theme;
    static const FooterHint SLOT_HINTS[] = {{FOOTER_KEY_VOL, STR_HINT_CHOOSE},
                                            {FOOTER_KEY_PLAY, STR_HINT_SAVE},
                                            {FOOTER_KEY_BACK, STR_CANCEL}};
    FooterHints hints =
        equalizer->adjusting && equalizer->list.selected == SAVE_ROW
            ? (FooterHints){.items = SLOT_HINTS, .count = 3, .align = FOOTER_ALIGN_END}
            : parametric_screen_hints(theme, equalizer->adjusting ? EDITOR_HINTS_CHANGE
                                                                  : EDITOR_HINTS_BROWSE);
    EqualizerPlotLayout layout = equalizer_plot_layout(theme, hints, false);
    canvas_fill_rect(canvas,
                     (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height},
                     theme->colors.background);
    header_draw(canvas, theme, equalizer->screen.title);
    draw_value(equalizer, canvas, layout);
    footer_hints_draw(canvas, theme, layout.hint, hints);
    if (equalizer_plot_current(equalizer)) {
        equalizer_plot_draw(canvas, theme, layout.plot,
                            (EqualizerPlotView){.response = equalizer->response,
                                                .selected_band = equalizer->list.selected,
                                                .adjusting = equalizer->adjusting});
        label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_tertiary, true},
                   (Label){layout.reference, i18n_text(STR_EQ_REFERENCE)});
        equalizer_compare_caption(&equalizer->screen, canvas, theme,
                                  (EqualizerCaption){layout.preamp, equalizer->response});
    }
}

Screen *equalizer_screen_init(EqualizerScreen *equalizer, EqualizerScreenConfig config)
{
    equalizer->text = text;
    equalizer->title = title;
    equalizer->config = config;
    equalizer->working = *config.settings;
    equalizer->previewing = false;
    equalizer->now_ms = 0;
    equalizer->adjusting = false;
    equalizer->slot = config.slot;
    refresh_text(equalizer);
    equalizer->model = (ListModel){
        .context = equalizer, .count = band_count, .label = band_label, .detail = band_gain};
    list_view_init(&equalizer->list, &equalizer->model, config.theme, 0);
    equalizer->screen = (Screen){
        .title = i18n_text(STR_CUSTOM_EQ),
        .paints_every_pixel = true,
        .rests = true,
        .context = equalizer,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
    };
    return &equalizer->screen;
}
