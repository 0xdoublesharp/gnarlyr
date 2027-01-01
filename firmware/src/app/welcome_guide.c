#include "settings_screens.h"

#include "core/i18n.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/icons.h"
#include "ui/label.h"

enum {
    GUIDE_ROWS = 3,
    // Most tips are two string IDs. These resolve controls at draw time.
    TIP_QUICK_KEY = STRING_COUNT,
    TIP_QUICK_ICONS,
    TIP_PLAYBACK
};

typedef struct GuideTip {
    uint16_t key;
    uint16_t action;
} GuideTip;

typedef struct GuidePage {
    uint8_t revision;
    uint16_t title;
    GuideTip tips[GUIDE_ROWS];
} GuidePage;

#define MOVE_KEY (BOARD_INPUT_HAS_WHEEL ? STR_CHIP_WHEEL : STR_CHIP_VOL)
#define ACCEPT_KEY (BOARD_INPUT_HAS_WHEEL ? STR_CHIP_CENTER : STR_CHIP_PLAY)
#define HOLD_KEY (BOARD_INPUT_HAS_WHEEL ? STR_CHIP_HOLD_CENTER : STR_CHIP_HOLD_PLAY)

// Append new pages in revision order. A skipped release still gets all its unseen tips.
static const GuidePage PAGES[] = {
    {1,
     STR_WELCOME,
     {{MOVE_KEY, STR_GUIDE_MOVE},
      {ACCEPT_KEY, STR_HINT_CHOOSE},
      {BOARD_INPUT_HAS_WHEEL ? STR_BUTTON_DOUBLE_CENTER : STR_CHIP_BACK, STR_HINT_GO_BACK}}},
    {1,
     STR_NOW_PLAYING,
     {{ACCEPT_KEY, TIP_PLAYBACK + PLAYBACK_PLAY_TAP},
      {HOLD_KEY, TIP_PLAYBACK + PLAYBACK_PLAY_HOLD},
      {BOARD_INPUT_HAS_WHEEL ? STR_SIDE_CW : STR_CHIP_MENU, TIP_PLAYBACK + PLAYBACK_MENU_TAP}}},
    {1,
     STR_QUICK_MENU,
     {{TIP_QUICK_KEY, STR_HINT_OPEN}, {TIP_QUICK_ICONS, 0}, {ACCEPT_KEY, STR_HINT_CHOOSE}}},
    {1,
     STR_SETTINGS_BUTTONS,
     {{STR_GUIDE_POWER, STR_GUIDE_LOCK},
      {STR_CHIP_VOL, STR_VOLUME},
      {STR_SETTINGS, STR_SETTINGS_BUTTONS}}},
    {1,
     STR_HOME,
     {{STR_MUSIC, STR_ALBUMS}, {STR_USB, STR_PLUG_DAC_SHORT}, {STR_SETTINGS, STR_QUICK_GUIDE}}}};

enum {
    GUIDE_COUNT = sizeof PAGES / sizeof PAGES[0]
};
_Static_assert(GUIDE_REVISION <= 31, "guide history fits in settings");

static void select_page(SettingsScreens *screens, int page)
{
    screens->guide_page = (uint8_t)page;
    screens->guide.title = i18n_text((StringId)PAGES[page].title);
    screens->guide.redraw = true;
}

static ScreenAction replay(void *context)
{
    SettingsScreens *screens = context;
    screens->guide_first = 0;
    select_page(screens, 0);
    return screen_action_push(&screens->guide);
}

static void enter(void *context, uint32_t now_ms)
{
    SettingsScreens *screens = context;
    SettingsStore *store = screens->context.store;
    if (store->settings.guide_revision < GUIDE_REVISION) {
        store->settings.guide_revision = GUIDE_REVISION;
        if (!settings_store_save(store)) {
            toast_show(screens->context.toast, i18n_text(STR_SETTINGS_NOT_SAVED), now_ms);
        }
    }
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    SettingsScreens *screens = context;
    (void)now_ms;
    int page = screens->guide_page;
    if (event.key == KEY_BACK || event.key == KEY_MENU || event.gesture == KEY_GESTURE_LONG_PRESS ||
        (event.key == KEY_PLAY && page + 1 == GUIDE_COUNT)) {
        return screen_action_pop();
    }
    if (event.key == KEY_VOLUME_DOWN) {
        if (page > screens->guide_first) {
            select_page(screens, page - 1);
        }
    } else if (page + 1 < GUIDE_COUNT) {
        select_page(screens, page + 1);
    }
    return screen_action_none();
}

static Rect draw_footer(Canvas *canvas, const SettingsScreens *screens, Rect content)
{
    bool done = screens->guide_page + 1 == GUIDE_COUNT;
    const FooterHint actions[] = {{FOOTER_KEY_PLAY, done ? STR_DONE : STR_HINT_NEXT},
                                  {FOOTER_KEY_CANCEL, STR_HINT_CLOSE}};
    FooterHints hints = {.items = actions, .count = 2, .align = FOOTER_ALIGN_CENTER};
    // The footer is the guide's own Next / Close control, even with button hints disabled.
    Theme theme = *screens->theme;
    theme.hide_hints = false;
    Rect footer = footer_hints_area(&theme, content, hints);
    footer_hints_draw(canvas, &theme, footer, hints);
    content.height = footer.y - content.y;
    return content;
}

static GuideTip tip_for(GuideTip tip, Settings *settings)
{
    if (tip.action >= TIP_PLAYBACK) {
        tip.action = (uint16_t)button_settings_meaning(settings,
                                                       (PlaybackButton)(tip.action - TIP_PLAYBACK));
    } else if (tip.key == TIP_QUICK_KEY) {
        tip.key = (uint16_t)button_settings_quick_key(settings);
        if (tip.key == STR_SETTINGS) {
            tip.action = STR_SETTINGS_BUTTONS;
        }
    }
#if BOARD_INPUT_HAS_WHEEL
    if (tip.key == STR_BUTTON_DOUBLE_CENTER &&
        settings->wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] == BUTTON_ACTION_NONE) {
        tip.key = STR_SIDE_CCW;
    }
#endif
    return tip;
}

static void draw_actions(Canvas *canvas, const Theme *theme, Rect row)
{
    static const uint8_t icons[] = {ICON_TIMEOUT, ICON_PREVIOUS, ICON_PLAY, ICON_NEXT,
                                    ICON_FAVORITE};
    int unit = 28;
    Rect box = {row.x + row.width / 2 - 2 * unit - 8, row.y + row.height / 2 - 8, 16, 16};
    for (unsigned i = 0; i < sizeof icons; i++, box.x += unit) {
        icon_draw(canvas, (IconId)icons[i], box,
                  (IconInk){theme->colors.text, theme->colors.accent});
    }
}

static Rect stack_pair(const Font *font, Rect *row, int width, const char *action)
{
    int line = font_line_height(font);
    Rect chip = *row;
    chip.y += (row->height - 2 * line - 7) / 2;
    chip.width = width < row->width ? width : row->width;
    chip.x += (row->width - chip.width) / 2;
    chip.height = line + 4;
    row->y = chip.y + chip.height + 3;
    row->height = line;
    *row = label_centered_area(font, *row, action);
    return chip;
}

static Rect inline_pair(const Theme *theme, Rect *row, int width, const char *action)
{
    const Font *font = theme->fonts.small;
    int gap = theme->metrics.padding;
    int split = (row->width - gap) / 2;
    int limit = row->width - gap - text_width(font, action);
    if (width < split && limit < split) {
        split = limit > width ? limit : width;
    } else if (width > split && limit > split) {
        split = limit < width ? limit : width;
    }
    int height = font_line_height(font) + 4;
    Rect chip = *row;
    chip.width = width < split ? width : split;
    chip.x += split - chip.width;
    chip.height = height < row->height ? height : row->height;
    chip.y += (row->height - chip.height) / 2;
    row->x += split + gap;
    row->width -= split + gap;
    return chip;
}

static void draw_pair(Canvas *canvas, const Theme *theme, Rect row, GuideTip tip)
{
    const Font *font = theme->fonts.small;
    const char *key = i18n_text((StringId)tip.key);
    const char *action = i18n_text((StringId)tip.action);
    int width = text_width(font, key) + 2 * theme->metrics.padding;
    Rect chip = theme_is_portrait(theme) ? stack_pair(font, &row, width, action)
                                         : inline_pair(theme, &row, width, action);
    canvas_fill_rect(canvas, chip, theme_selection_fill(theme));
    label_draw(canvas, (TextStyle){font, theme->colors.selection_text, false},
               (Label){label_centered_area(font, chip, key), key});
    label_draw(canvas, (TextStyle){font, theme->colors.text, false}, (Label){row, action});
}

static void draw_progress(Canvas *canvas, const SettingsScreens *screens, Rect area)
{
    const ThemeColors *colors = &screens->theme->colors;
    int count = GUIDE_COUNT - screens->guide_first;
    int page = screens->guide_page - screens->guide_first;
    Rect mark = {area.x + (area.width - count * 16) / 2, area.y + 4, 12, 3};
    for (int i = 0; i < count; i++, mark.x += 16) {
        canvas_fill_rect(canvas, mark, i == page ? colors->accent : colors->divider);
    }
}

static void draw(void *context, Canvas *canvas)
{
    const SettingsScreens *screens = context;
    const Theme *theme = screens->theme;
    Rect area = theme_content_area(theme);
    canvas_fill_rect(canvas, area, theme->colors.background);
    header_draw(canvas, theme, screens->guide.title);
    area = draw_footer(canvas, screens, area);
    draw_progress(canvas, screens, area);
    int padding = theme->metrics.padding;
    int height = (area.height - 10) / GUIDE_ROWS;
    Rect row = {area.x + padding, area.y + 10, area.width - 2 * padding, height - 2};
    const GuidePage *page = &PAGES[screens->guide_page];
    for (int i = 0; i < GUIDE_ROWS; i++, row.y += height) {
        GuideTip tip = tip_for(page->tips[i], &screens->context.store->settings);
        if (tip.key == TIP_QUICK_ICONS) {
            draw_actions(canvas, theme, row);
        } else {
            draw_pair(canvas, theme, row, tip);
        }
    }
}

void welcome_guide_bind(SettingsScreens *screens)
{
    screens->groups[SETTINGS_GROUP_GUIDE].select = replay;
    screens->groups[SETTINGS_GROUP_GUIDE].context = screens;
    screens->guide = (Screen){.context = screens,
                              .keys = SCREEN_KEYS_ALL,
                              .rests = true,
                              .enter = enter,
                              .handle_key = handle_key,
                              .draw = draw};
    unsigned seen = screens->context.store->settings.guide_revision;
    uint8_t first = 0;
    while (first + 1 < GUIDE_COUNT && PAGES[first].revision <= seen) {
        first++;
    }
    screens->guide_first = first;
    select_page(screens, first);
}
