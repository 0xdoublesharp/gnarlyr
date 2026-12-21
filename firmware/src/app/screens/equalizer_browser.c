#include "equalizer_browser.h"

#include <stddef.h>

#include "core/string_builder.h"
#include "equalizer_plot.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/navigation.h"

void equalizer_browser_leave(EqualizerBrowser *browser)
{
    if (browser->previewing && browser->config.preview != NULL) {
        browser->config.preview(browser->config.choice.context, &browser->committed);
    }
    browser->previewing = false;
}

static bool selected_curve(EqualizerBrowser *browser, int option, SettingsEqualizerCurve *curve)
{
    Settings selected = *browser->config.settings;
    if (!equalizer_presets_choose(browser->config.presets, option, &selected)) {
        return false;
    }
    *curve = settings_equalizer_curve(&selected);
    browser->response = equalizer_plot_response(browser);
    return equalizer_response_make(browser->response, curve);
}

void equalizer_browser_refit(EqualizerBrowser *browser)
{
    const EqualizerPresets *presets = browser->config.presets;
    ChoiceScreen *choice = &browser->choice;
    choice->config.options = presets->options;
    choice->config.option_count = presets->option_count;
    if (choice->list.selected >= presets->option_count) {
        list_view_select(&choice->list, presets->option_count - 1, choice->now_ms);
    }
    browser->preview_index = -1;
    SettingsEqualizerCurve curve;
    browser->valid = selected_curve(browser, choice->list.selected, &curve);
}

static const char *preview_label(EqualizerBrowser *browser, int option)
{
    const ChoiceScreen *choice = &browser->choice;
    const char *preview = i18n_text(STR_SCRUB_PREVIEW);
    StringBuilder label =
        string_builder_make(browser->preview_label, sizeof browser->preview_label);
    string_builder_append(&label, preview);
    string_builder_append(&label, " \xC2\xB7 ");
    string_builder_append(&label, choice->model.label(choice->model.context, option));
    const Theme *theme = choice->config.theme;
    if (label.overflowed ||
        text_width(theme->fonts.small, label.buffer) > theme->metrics.screen_width / 2) {
        return preview;
    }
    return label.buffer;
}

static void preview(EqualizerBrowser *browser, int option)
{
    if (browser->preview_index == option) {
        return;
    }
    const ChoiceConfig *choice = &browser->choice.config;
    bool active = choice->current != NULL && option == choice->current(choice->context);
    bool initial = browser->preview_index < 0 && !browser->previewing && active;
    browser->preview_index = option;
    SettingsEqualizerCurve curve;
    browser->valid = selected_curve(browser, option, &curve);
    browser->choice.screen.header_status =
        browser->valid && !active ? preview_label(browser, option) : NULL;
    if (initial || browser->config.preview == NULL) {
        return;
    }
    SettingsEqualizerCurve audition = browser->valid ? curve : browser->committed;
    audition.preview = true;
    browser->config.preview(browser->config.choice.context, &audition);
    browser->previewing = true;
}

static void refresh(EqualizerBrowser *browser)
{
    preview(browser, browser->choice.list.selected);
}

void equalizer_browser_begin(EqualizerBrowser *browser)
{
    browser->committed = settings_equalizer_curve(browser->config.settings);
    browser->preview_index = -1;
}

static void enter(void *context, uint32_t now_ms)
{
    EqualizerBrowser *browser = context;
    equalizer_browser_begin(browser);
    browser->choice_enter(context, now_ms);
    refresh(browser);
}

ScreenAction equalizer_browser_key(EqualizerBrowser *browser, ChoiceScreen *choice, KeyEvent event,
                                   uint32_t now_ms)
{
    NavigationIntent intent = navigation_from_key(event).intent;
    if (intent == NAVIGATION_BACK || intent == NAVIGATION_HOME) {
        equalizer_browser_leave(browser);
    }
    ScreenAction action = browser->choose_key(choice, event, now_ms);
    if (intent == NAVIGATION_SELECT) {
        if (action.type != SCREEN_ACTION_NONE) {
            browser->previewing = false;
        }
        return action;
    }
    if (action.type == SCREEN_ACTION_NONE) {
        preview(browser, choice->list.selected);
    }
    return action;
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    EqualizerBrowser *browser = context;
    if (navigation_from_key(event).intent == NAVIGATION_SELECT && !browser->valid) {
        return screen_action_none();
    }
    return equalizer_browser_key(browser, &browser->choice, event, now_ms);
}

static void update(void *context, uint32_t now_ms)
{
    EqualizerBrowser *browser = context;
    browser->choice.now_ms = now_ms;
    refresh(browser);
    if (browser->valid && !equalizer_plot_current(browser)) {
        SettingsEqualizerCurve curve;
        browser->valid = selected_curve(browser, browser->choice.list.selected, &curve);
    }
}

static Rect plot_area(EqualizerPlotLayout layout)
{
    return (Rect){layout.plot.x, layout.primary.y, layout.plot.width,
                  layout.plot.y + layout.plot.height - layout.primary.y};
}

Rect equalizer_browser_plot_area(const Theme *theme)
{
    return plot_area(equalizer_plot_layout(theme, (FooterHints){0}, true));
}

static void draw_plot(const EqualizerBrowser *browser, Canvas *canvas, EqualizerPlotLayout layout)
{
    const Theme *theme = browser->config.choice.theme;
    if (!browser->valid) {
        label_draw_wrapped(canvas, (TextStyle){theme->fonts.small, theme->colors.danger, false},
                           (Label){layout.plot, i18n_text(STR_EQ_FILE_UNREADABLE)});
    } else if (equalizer_plot_current(browser)) {
        equalizer_plot_draw(
            canvas, theme, layout.plot,
            (EqualizerPlotView){.response = browser->response, .selected_band = -1});
        equalizer_plot_caption(canvas, theme, layout.preamp, browser->response);
        label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                   (Label){layout.reference, i18n_text(STR_EQ_REFERENCE)});
    }
}

static void draw(void *context, Canvas *canvas)
{
    EqualizerBrowser *browser = context;
    const Theme *theme = browser->config.choice.theme;
    EqualizerPlotLayout layout = equalizer_plot_layout(theme, (FooterHints){0}, true);
    layout.plot = plot_area(layout);
    ListView *list = &browser->choice.list;
    list_view_fit_rows(list, list_view_rows_in(list, layout.list.height));
    canvas_fill_rect(canvas,
                     (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height},
                     theme->colors.background);
    header_draw(canvas, theme, browser->choice.screen.title);
    list_view_draw(list, canvas, layout.list, browser->choice.now_ms);
    draw_plot(browser, canvas, layout);
}

Screen *equalizer_browser_init(EqualizerBrowser *browser, EqualizerBrowserConfig config)
{
    browser->config = config;
    Screen *screen = choice_screen_init(&browser->choice, config.choice);
    browser->choose_key = screen->handle_key;
    browser->choice_enter = screen->enter;
    screen->handle_key = handle_key;
    screen->enter = enter;
    screen->update = update;
    screen->draw = draw;
    screen->paints_every_pixel = true;
    browser->choice.model.wraps = false;
    enter(browser, 0);
    return screen;
}
