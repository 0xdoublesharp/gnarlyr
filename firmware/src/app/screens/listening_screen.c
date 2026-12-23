#include "listening_screen.h"
#include "listening_work.h"
#include "recap_cards.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "ink_contrast.h"
#include "playback/listening_stats.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

enum {
    MODE_MENU,
    MODE_TOP,
    MODE_TOTALS,
    MODE_EXPORT,
    MODE_CONFIRM,
    MODE_PERIODS,
    MODE_RECAP,
    MENU_ROWS = 5,
    RECAP_ROW = 0,
    TOTAL_CARDS = 3,
    STAT_GAP = 8,
    EXPORT_MEASURE,
    EXPORT_WRITE,
    EXPORT_DONE,
    EXPORT_EMPTY,
    EXPORT_FAILED,
    EXPORT_STEPS = 16,
    EXPORT_BUDGET_MS = 12,
    NAMES_BUDGET_MS = 12,
    NAMES_STEPS = 64,
    CLEAR_EXPORT = 1,
    CLEAR_NOW = 2,
    PERCENT = 100,
    DETAIL_BYTES = 160
};

typedef struct ListeningTotalCard {
    const char *label;
    char value[LISTENING_VALUE_BYTES];
} ListeningTotalCard;

static ListeningWork *const work = &listening_module_work.as.listening;
static Toast *toast;
static const bool *scanning;

static const StringId MENU[MENU_ROWS] = {
    STR_RECAP, STR_TOP_ARTISTS, STR_TOP_ALBUMS, STR_TOP_SONGS, STR_EXPORT_PLAYS,
};

static const StringId PERIODS[LISTENING_PERIOD_COUNT] = {STR_RECAP_THIS_MONTH, STR_RECAP_LAST_MONTH,
                                                         STR_RECAP_THIS_YEAR, STR_RECAP_ALL_TIME};

static StringId title_id(const ListeningScreen *screen)
{
    if (screen->mode == MODE_TOP) {
        return screen->group == LISTENING_BY_ARTIST  ? STR_TOP_ARTISTS
               : screen->group == LISTENING_BY_ALBUM ? STR_TOP_ALBUMS
                                                     : STR_TOP_SONGS;
    }
    if (screen->mode == MODE_CONFIRM) {
        return STR_CLEAR_HISTORY_QUESTION;
    }
    if (screen->mode == MODE_PERIODS || screen->mode == MODE_RECAP) {
        return screen->mode == MODE_RECAP ? recap_cards_title(screen) : STR_RECAP;
    }
    return screen->mode == MODE_TOTALS   ? STR_LISTENING_TOTALS
           : screen->mode == MODE_EXPORT ? STR_EXPORT_PLAYS
                                         : STR_LISTENING;
}

void listening_screen_format_time(char *text, size_t capacity, uint64_t millis)
{
    uint64_t minutes = millis / 60000;
    uint32_t hours = minutes / 60 > UINT32_MAX ? UINT32_MAX : (uint32_t)(minutes / 60);
    StringBuilder builder = string_builder_make(text, capacity);
    i18n_format_counts(&builder, STR_LISTENING_HOURS, hours, (uint32_t)(minutes % 60));
}

static int row_count(const void *context)
{
    const ListeningScreen *screen = context;
    if (screen->mode == MODE_PERIODS || screen->mode == MODE_RECAP) {
        return screen->mode == MODE_PERIODS ? LISTENING_PERIOD_COUNT : 0;
    }
    return screen->mode == MODE_MENU ? MENU_ROWS + (screen->moments != NULL) : work->top.count;
}

static const char *row_label(const void *context, int index)
{
    const ListeningScreen *screen = context;
    if (screen->mode == MODE_PERIODS) {
        return i18n_text(PERIODS[index]);
    }
    return screen->mode == MODE_MENU ? i18n_text(index == MENU_ROWS ? STR_MOMENTS : MENU[index])
                                     : work->names[index];
}

static const char *row_detail(const void *context, int index)
{
    const ListeningScreen *screen = context;
    return screen->mode == MODE_TOP ? work->times[index] : NULL;
}

static bool row_opens(const void *context, int index)
{
    const ListeningScreen *screen = context;
    (void)index;
    return screen->mode == MODE_MENU || screen->mode == MODE_PERIODS;
}

static void begin_job(ListeningScreen *screen)
{
    if (screen->mode == MODE_RECAP) {
        recap_cards_open(screen, screen->now_ms);
        return;
    }
    *work = (ListeningWork){0};
    listening_module_work.owner = screen;
    if (screen->mode == MODE_TOP) {
        listening_top_begin(&work->top, &screen->store->log, screen->group,
                            (ListeningScratch){work->tallies, LISTENING_TALLY_CAPACITY});
    } else if (screen->mode == MODE_EXPORT) {
        ListeningLookup lookup = {listening_search_text, &work->search};
        listening_export_begin(&work->export_job, &screen->store->log, lookup);
        work->export_stage = EXPORT_MEASURE;
    }
}

static ScreenAction choose_clear(void *context, int index);

static void ask_clear(ListeningScreen *screen)
{
    ConfirmConfig config = {
        .title = i18n_text(STR_CLEAR_HISTORY_QUESTION),
        .sections = {{i18n_text(STR_HISTORY_CLEARS), i18n_text(STR_HISTORY_CLEARS_TEXT)},
                     {i18n_text(STR_HISTORY_KEEPS), i18n_text(STR_HISTORY_KEEPS_TEXT)}},
        .choices = {i18n_text(STR_CANCEL), i18n_text(STR_EXPORT_AND_CLEAR),
                    i18n_text(STR_CLEAR_NOW)},
        .choice_count = 3,
        .first_danger = CLEAR_EXPORT,
        .choose = choose_clear,
        .context = screen,
        .theme = screen->theme};
    confirm_screen_init(&screen->confirm, config);
    screen->confirm.screen.enter(&screen->confirm, screen->now_ms);
}

static void show_mode(ListeningScreen *screen, uint8_t mode)
{
    screen->mode = mode;
    if (mode != MODE_EXPORT) {
        screen->clearing_export = false;
    }
    screen->screen.title = i18n_text(title_id(screen));
#if BOARD_INPUT_HAS_WHEEL
    screen->screen.wheel_pages = mode == MODE_RECAP;
#endif
    begin_job(screen);
    list_view_init(&screen->list, &screen->model, screen->theme, screen->now_ms);
    if (mode == MODE_CONFIRM) {
        ask_clear(screen);
    } else if (mode == MODE_MENU || mode == MODE_PERIODS) {
        list_view_select(&screen->list, mode == MODE_MENU ? screen->selected : screen->period,
                         screen->now_ms);
    }
}

static void show_card(ListeningScreen *screen, int step)
{
    if (recap_cards_turn(screen, step)) {
        screen->screen.title = i18n_text(title_id(screen));
#if BOARD_INPUT_HAS_WHEEL
        list_view_at_edge = false;
#endif
    }
}

static void choose(ListeningScreen *screen)
{
    screen->selected = (uint8_t)screen->list.selected;
    if (screen->selected == RECAP_ROW) {
        show_mode(screen, MODE_PERIODS);
    } else if (screen->selected <= 3) {
        screen->group = screen->selected == 1   ? LISTENING_BY_ARTIST
                        : screen->selected == 2 ? LISTENING_BY_ALBUM
                                                : LISTENING_BY_TRACK;
        show_mode(screen, MODE_TOP);
    } else {
        show_mode(screen, MODE_EXPORT);
    }
}

void listening_screen_cancel_export(const ListeningScreen *screen)
{
    if (screen->mode == MODE_EXPORT && listening_module_work.owner == screen &&
        work->export_stage == EXPORT_WRITE) {
        if (!hal_storage_usb_busy()) {
            (void)hal_file_remove(LISTENING_EXPORT_PATH);
        }
        work->export_stage = EXPORT_FAILED;
    }
}

static void notify(const ListeningScreen *screen, StringId message)
{
    if (toast != NULL) {
        toast_show(toast, i18n_text(message), screen->now_ms);
    }
}

static bool clear_allowed(const ListeningScreen *screen)
{
    if (hal_storage_usb_busy()) {
        notify(screen, STR_HISTORY_UNAVAILABLE);
        return false;
    }
    if (scanning != NULL && *scanning) {
        notify(screen, STR_SCANNING);
        return false;
    }
    if (screen->mode == MODE_EXPORT && work->export_stage <= EXPORT_WRITE) {
        notify(screen, STR_EXPORT_WORKING);
        return false;
    }
    return true;
}

static void clear_history(ListeningScreen *screen)
{
    if (!clear_allowed(screen)) {
        return;
    }
    StoreResult result = listening_store_clear(screen->store);
    if (result == STORE_DONE) {
        show_mode(screen, MODE_MENU);
        notify(screen, STR_HISTORY_CLEARED);
    } else {
        screen->clearing_export = false;
        notify(screen, STR_HISTORY_UNAVAILABLE);
    }
}

static ScreenAction choose_clear(void *context, int index)
{
    ListeningScreen *screen = context;
    if (index == CONFIRM_CANCEL) {
        show_mode(screen, MODE_MENU);
    } else if (clear_allowed(screen)) {
        if (index == CLEAR_EXPORT) {
            show_mode(screen, MODE_EXPORT);
            screen->clearing_export = true;
        } else {
            clear_history(screen);
        }
    }
    return screen_action_none();
}

static ScreenAction go_back(ListeningScreen *screen)
{
    if (screen->mode == MODE_MENU) {
        return screen_action_pop();
    }
    show_mode(screen, screen->mode == MODE_RECAP ? MODE_PERIODS : MODE_MENU);
    return screen_action_none();
}

static void open_period(ListeningScreen *screen)
{
    screen->period = (uint8_t)screen->list.selected;
    screen->card = 0;
    show_mode(screen, MODE_RECAP);
}

static void move(ListeningScreen *screen, int step, bool wrap, uint32_t now_ms)
{
    if (screen->mode == MODE_RECAP) {
        show_card(screen, step);
    } else {
        list_view_move(&screen->list, step, wrap, now_ms);
    }
}

static ScreenAction select_row(ListeningScreen *screen)
{
    if (screen->mode == MODE_PERIODS) {
        open_period(screen);
    } else if (screen->mode == MODE_RECAP) {
        show_card(screen, 1);
    } else if (screen->mode == MODE_MENU) {
        if (screen->list.selected == MENU_ROWS && screen->moments != NULL) {
            screen->selected = MENU_ROWS;
            return screen_action_push(screen->moments);
        }
        choose(screen);
    }
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    ListeningScreen *screen = context;
    screen->now_ms = now_ms;
    if (screen->mode == MODE_CONFIRM) {
        return screen->confirm.screen.handle_key(&screen->confirm, event, now_ms);
    }
    Navigation navigation = navigation_from_key(event);
    if (navigation.intent == NAVIGATION_HOME || navigation.intent == NAVIGATION_BACK) {
        listening_screen_cancel_export(screen);
    }
    if (navigation.intent == NAVIGATION_HOME) {
        return screen_action_pop_to_root();
    }
    if (navigation.intent == NAVIGATION_BACK) {
        return go_back(screen);
    }
    if (navigation.intent == NAVIGATION_OPTIONS) {
        if (clear_allowed(screen)) {
            show_mode(screen, MODE_CONFIRM);
        }
    } else if (navigation.intent == NAVIGATION_NEXT || navigation.intent == NAVIGATION_PREVIOUS) {
        move(screen, navigation.intent == NAVIGATION_NEXT ? 1 : -1, !event.wheel, now_ms);
    } else if (navigation.intent == NAVIGATION_SELECT) {
        return select_row(screen);
    }
    return screen_action_none();
}

static void copy_name(char *target, const char *source)
{
    size_t index = 0;
    while (index + 1 < LISTENING_NAME_BYTES && source[index] != '\0') {
        target[index] = source[index];
        index++;
    }
    target[utf8_complete_length(target, index)] = '\0';
}

static void name_row(const ListeningScreen *screen, uint8_t index)
{
    ListeningText text;
    const ListeningRanked *rank = &work->top.top[index];
    bool found = listening_search_text(&work->search, &rank->track, &text);
    const char *name = !found                                 ? i18n_text(STR_HISTORY_UNAVAILABLE)
                       : screen->group == LISTENING_BY_ARTIST ? text.artist
                       : screen->group == LISTENING_BY_ALBUM  ? text.album
                                                              : text.title;
    copy_name(work->names[index], name);
    listening_screen_format_time(work->times[index], LISTENING_VALUE_BYTES,
                                 rank->tally.listened_ms);
}

static void name_top(ListeningScreen *screen)
{
    uint32_t started_ms = hal_clock_milliseconds();
    for (int step = 0; step < NAMES_STEPS && work->rows_named < work->top.count &&
                       !deadline_elapsed(hal_clock_milliseconds(), started_ms, NAMES_BUDGET_MS);
         step++) {
        if (work->rows_added < work->top.count) {
            if (work->rows_added == 0) {
                listening_search_begin(&work->search, screen->store);
            }
            listening_search_add(&work->search, &work->top.top[work->rows_added++].track);
        } else if (listening_search_step(&work->search)) {
            name_row(screen, work->rows_named++);
        }
    }
    work->named = work->rows_named == work->top.count;
    if (work->named) {
        list_view_fit(&screen->list);
    }
}

static void fail_export(StringId reason)
{
    work->export_stage = EXPORT_FAILED;
    work->export_reason = reason;
}

static bool export_file_size(uint32_t *size)
{
    HalFile file;
    if (!hal_file_open(&file, LISTENING_EXPORT_PATH)) {
        return false;
    }
    *size = file.size;
    hal_file_close(&file);
    return true;
}

static bool prepare_export_file(uint32_t bytes)
{
    uint32_t size = 0;
    bool exists = export_file_size(&size);
    if (exists && size != bytes) {
        exists = !hal_file_remove(LISTENING_EXPORT_PATH);
    }
    if (!exists && hal_file_reserve(LISTENING_EXPORT_PATH, bytes) == HAL_RESERVE_NO_SPACE) {
        fail_export(STR_STORAGE_FULL);
        return false;
    }
    if (!export_file_size(&size) || size != bytes) {
        fail_export(STR_EXPORT_WRITE_FAILED);
        return false;
    }
    return true;
}

static void start_export_write(void)
{
    ListeningExport *job = &work->export_job;
    uint32_t bytes =
        job->bytes < LISTENING_EXPORT_FILE_BYTES ? job->bytes : LISTENING_EXPORT_FILE_BYTES;
    if (job->plays == 0) {
        work->export_stage = EXPORT_EMPTY;
    } else if (prepare_export_file(bytes) &&
               listening_export_write(
                   job, listening_store_file(&work->export_file, LISTENING_EXPORT_PATH, bytes))) {
        work->export_stage = EXPORT_WRITE;
    } else if (work->export_stage != EXPORT_FAILED) {
        fail_export(STR_EXPORT_WRITE_FAILED);
    }
}

static void collect_play(void *context, const ListeningRecord *record)
{
    listening_search_add(context, &record->play.track);
}

static StoreResult export_step(ListeningScreen *screen)
{
    ListeningExport *job = &work->export_job;
    ListeningCursor *ahead = &work->ahead;
    uint16_t position = job->cursor.position;
    if (position == job->cursor.kept) {
        return listening_export_step(job);
    }
    if (ahead->log == NULL || position < work->window ||
        position - work->window >= LISTENING_SEARCH_WINDOW) {
        *ahead = job->cursor;
        work->window = position;
        listening_search_begin(&work->search, screen->store);
    }
    if (ahead->position == position ||
        (work->search.pending != 0 && ahead->position < ahead->kept &&
         ahead->position - work->window < LISTENING_SEARCH_WINDOW)) {
        if (listening_cursor_step(ahead, (ListeningVisitor){collect_play, &work->search}) ==
            STORE_FAILED) {
            return STORE_FAILED;
        }
        if (work->search.pending != 0) {
            return STORE_WORKING;
        }
    }
    return listening_search_step(&work->search) ? listening_export_step(job) : STORE_WORKING;
}

static void advance_export(ListeningScreen *screen)
{
    ListeningExport *job = &work->export_job;
    bool writing = work->export_stage == EXPORT_WRITE;
    if (!listening_cursor_current(&job->cursor)) {
        if (writing && !hal_file_remove(LISTENING_EXPORT_PATH)) {
            fail_export(STR_EXPORT_WRITE_FAILED);
            return;
        }
        work->ahead = (ListeningCursor){0};
        listening_export_begin(job, job->cursor.log, job->lookup);
        work->export_stage = EXPORT_MEASURE;
        return;
    }
    StoreResult result = export_step(screen);
    if (result == STORE_WORKING) {
        return;
    }
    if (result != STORE_DONE) {
        if (writing) {
            (void)hal_file_remove(LISTENING_EXPORT_PATH);
        }
        fail_export(writing ? STR_EXPORT_WRITE_FAILED : STR_HISTORY_UNAVAILABLE);
    } else if (writing) {
        work->export_stage = EXPORT_DONE;
    } else {
        start_export_write();
    }
}

static void update_export(ListeningScreen *screen)
{
    uint32_t started_ms = hal_clock_milliseconds();
    for (int step = 0; step < EXPORT_STEPS && work->export_stage <= EXPORT_WRITE &&
                       !deadline_elapsed(hal_clock_milliseconds(), started_ms, EXPORT_BUDGET_MS);
         step++) {
        advance_export(screen);
        hal_audio_service();
    }
}

static uint32_t export_percent(void)
{
    const ListeningCursor *cursor = &work->export_job.cursor;
    uint32_t kept = cursor->kept;
    uint32_t done = cursor->position + (work->export_stage == EXPORT_WRITE ? kept : 0u);
    return kept == 0 ? 0 : done * PERCENT / (2u * kept);
}

static void follow_motion(ListeningScreen *screen, uint32_t now_ms)
{
    if (screen->mode == MODE_RECAP) {
        recap_cards_motion(screen, now_ms);
        return;
    }
    WireMotion *motion = screen->motion;
    bool exporting = screen->mode == MODE_EXPORT && work->export_stage <= EXPORT_WRITE;
    bool ranking = screen->mode == MODE_TOP && !work->named && work->top.result != STORE_FAILED;
    if (!exporting && !ranking) {
        wire_motion_end(motion, screen);
        return;
    }
    wire_motion_run(motion, screen, exporting ? WIRE_SHAPE_CASSETTE : WIRE_SHAPE_DISC, now_ms);
    if (exporting) {
        wire_motion_progress(motion, export_percent(), PERCENT);
    }
}

static void update(void *context, uint32_t now_ms)
{
    ListeningScreen *screen = context;
    screen->now_ms = now_ms;
    if (listening_module_work.owner != screen) {
        begin_job(screen);
    }
    if (screen->mode == MODE_RECAP) {
        recap_cards_update(screen, now_ms);
        screen->screen.title = i18n_text(title_id(screen));
    } else if (screen->mode == MODE_TOP && !work->named &&
               listening_top_step(&work->top) == STORE_DONE) {
        name_top(screen);
    } else if (screen->mode == MODE_EXPORT && !hal_storage_usb_busy()) {
        update_export(screen);
        if (screen->clearing_export &&
            (work->export_stage == EXPORT_DONE || work->export_stage == EXPORT_EMPTY)) {
            clear_history(screen);
        }
    }
    follow_motion(screen, now_ms);
    hal_audio_service();
}

static bool read_totals(const ListeningStore *store, ListeningTotalCard *cards)
{
    ListeningTotals totals = listening_store_totals(store);
    cards[0].label = i18n_text(STR_TOTAL_LISTENING);
    cards[1].label = i18n_text(STR_LISTENING_PLAYS);
    cards[2].label = i18n_text(STR_LISTENING_SKIPS);
    listening_screen_format_time(cards[0].value, sizeof cards[0].value, totals.listened_ms);
    StringBuilder plays = string_builder_make(cards[1].value, sizeof cards[1].value);
    StringBuilder skips = string_builder_make(cards[2].value, sizeof cards[2].value);
    string_builder_append_unsigned(&plays, totals.plays);
    string_builder_append_unsigned(&skips, totals.skips);
    return totals.listened_ms || totals.plays || totals.skips;
}

static int totals_width(const Theme *theme, const ListeningTotalCard *cards, int width)
{
    int panel = width - width * 3 / 5;
    int margins = 2 * theme->metrics.padding + 2 * (theme->metrics.padding / 2);
    const Font *font = theme->fonts.small;
    for (int index = 0; index < TOTAL_CARDS; index++) {
        int label = text_width(font, cards[index].label) + margins;
        int value = text_width(font, cards[index].value) + margins;
        panel = label > panel ? label : panel;
        panel = value > panel ? value : panel;
    }
    return panel > width / 2 ? width / 2 : panel;
}

static void draw_total(Canvas *canvas, const Theme *theme, Rect card,
                       const ListeningTotalCard *total)
{
    int inset = theme->metrics.padding / 2;
    int width = card.width - 2 * inset;
    const Font *small = theme->fonts.small;
    const Font *value = theme->fonts.title;
    int line = font_line_height(small);
    if (font_line_height(value) + line > card.height || text_width(value, total->value) > width) {
        value = small;
    }
    int y = card.y + (card.height - line - font_line_height(value)) / 2;
    const ThemeColors *colors = &theme->colors;
    Color fill = colors->header_background;
    canvas_fill_rect(canvas, card, fill);
    label_draw(canvas,
               (TextStyle){small,
                           ink_contrast_pick(fill, colors->text_secondary, colors->header_text),
                           false},
               (Label){{card.x + inset, y, width, line}, total->label});
    label_draw(
        canvas,
        (TextStyle){value, ink_contrast_pick(fill, colors->text, colors->header_text), false},
        (Label){{card.x + inset, y + line, width, font_line_height(value)}, total->value});
}

static void draw_totals(Canvas *canvas, const Theme *theme, Rect area,
                        const ListeningTotalCard *cards)
{
    int padding = theme->metrics.padding;
    int minimum = 2 * font_line_height(theme->fonts.small);
    int room = (area.height - TOTAL_CARDS * minimum) / (TOTAL_CARDS + 1);
    int gap = room < 0 ? 0 : room < STAT_GAP ? room : STAT_GAP;
    int height = (area.height - (TOTAL_CARDS + 1) * gap) / TOTAL_CARDS;
    for (int index = 0; index < TOTAL_CARDS; index++) {
        Rect card = {area.x + padding, area.y + gap + index * (height + gap),
                     area.width - 2 * padding, height};
        draw_total(canvas, theme, card, &cards[index]);
    }
}

static const FooterHint OPTIONS_HINTS[] = {{FOOTER_KEY_HOLD_PLAY, STR_CLEAR_HISTORY}};
static const FooterHints OPTIONS_FOOTER = {
    .items = OPTIONS_HINTS, .count = 1, .align = FOOTER_ALIGN_START};

static void draw_empty_history(Canvas *canvas, const Theme *theme, Rect panel)
{
    int pad = theme->metrics.padding;
    panel.x += pad;
    panel.width -= 2 * pad;
    panel.y += pad;
    panel.height -= 2 * pad;
    canvas_fill_rect(canvas, panel, theme->colors.header_background);
    panel.height /= 2;
    TextStyle style = {theme->fonts.small, theme->colors.accent, false};
    label_draw_wrapped(canvas, style, (Label){panel, i18n_text(STR_LISTENING_EMPTY)});
    panel.y += panel.height;
    style.color = theme->colors.text_secondary;
    label_draw_wrapped(canvas, style, (Label){panel, i18n_text(STR_LISTENING_HINT)});
}

static Rect draw_menu_rows(ListeningScreen *screen, Canvas *canvas, Rect content,
                           const ListeningTotalCard *cards)
{
    const Theme *theme = screen->theme;
    bool portrait = theme_is_portrait(theme);
    Rect rows = content;
    int row_height = theme->metrics.row_height;
    if (portrait) {
        int room = content.height - 2 * TOTAL_CARDS * font_line_height(theme->fonts.small);
        int shown = room / row_height;
        int count = MENU_ROWS + (screen->moments != NULL);
        rows.height = row_height * (shown < count ? shown : count);
    } else {
        rows.width -= totals_width(theme, cards, content.width);
    }
    Rect panel =
        portrait
            ? (Rect){content.x, rows.y + rows.height, content.width, content.height - rows.height}
            : (Rect){rows.x + rows.width, content.y, content.width - rows.width, content.height};
    list_view_fit_rows(&screen->list, rows.height / row_height);
    list_view_draw(&screen->list, canvas, rows, screen->now_ms);
    return panel;
}

static void draw_menu(ListeningScreen *screen, Canvas *canvas, Rect content)
{
    const Theme *theme = screen->theme;
    ListeningTotalCard cards[TOTAL_CARDS];
    bool history = read_totals(screen->store, cards);
    if (history) {
        Rect footer = footer_hints_area(theme, content, OPTIONS_FOOTER);
        footer_hints_draw(canvas, theme, footer, OPTIONS_FOOTER);
        content.height -= footer.height;
    }
    Rect panel = draw_menu_rows(screen, canvas, content, cards);
    if (history) {
        draw_totals(canvas, theme, panel, cards);
    } else {
        draw_empty_history(canvas, theme, panel);
    }
}

static void write_saved(StringBuilder *builder)
{
    char count[LISTENING_VALUE_BYTES];
    StringBuilder number = string_builder_make(count, sizeof count);
    uint16_t exported = work->export_job.exported;
    string_builder_append_unsigned(&number, exported);
    const char *arguments[] = {count, LISTENING_EXPORT_PATH};
    i18n_format(builder, exported == 1 ? STR_EXPORT_ONE_SAVED : STR_EXPORT_SAVED, arguments, 2);
}

static void write_export_detail(StringBuilder *builder)
{
    uint8_t stage = work->export_stage;
    if (stage <= EXPORT_WRITE) {
        i18n_format_counts(builder, STR_EXPORT_PROGRESS, export_percent(), 0);
    } else if (stage == EXPORT_DONE) {
        write_saved(builder);
    } else if (stage == EXPORT_EMPTY) {
        string_builder_append(
            builder,
            i18n_text(work->export_job.unknown > 0 ? STR_EXPORT_UNKNOWN : STR_LISTENING_HINT));
    } else if (work->export_reason == STR_EXPORT_WRITE_FAILED) {
        i18n_format_text(builder, STR_EXPORT_WRITE_FAILED, LISTENING_EXPORT_PATH);
    } else {
        string_builder_append(builder, i18n_text(work->export_reason));
    }
}

static int wrapped_height(const Font *font, const char *text, int width)
{
    return label_wrap_count(font, text, width) * font_line_height(font);
}

static int draw_motion_above(Canvas *canvas, const Theme *theme, Rect column, WireMotion *motion)
{
    if (motion != NULL) {
        Rect space = column;
        space.height -= STAT_GAP;
        wire_motion_draw(motion, canvas, theme, space);
        if (motion->area.height > 0) {
            return motion->area.y + motion->area.height + STAT_GAP;
        }
    }
    return column.y + column.height / 2;
}

void listening_screen_draw_status(const Theme *theme, Canvas *canvas, Rect area,
                                  ExportStatus status)
{
    const Font *title = theme->fonts.title;
    const Font *body = theme->fonts.body;
    int padding = theme->metrics.padding;
    Rect inner = {area.x + padding, area.y, area.width - 2 * padding, area.height - padding};
    int hint = status.hint != NULL ? font_line_height(theme->fonts.small) : 0;
    int headline = wrapped_height(title, status.headline, inner.width);
    int detail = wrapped_height(body, status.detail, inner.width);
    Rect column = {inner.x, inner.y, inner.width,
                   inner.height - hint - headline - STAT_GAP - detail};
    int top = draw_motion_above(canvas, theme, column, status.motion);
    label_draw_wrapped(canvas, (TextStyle){title, theme->colors.text, false},
                       (Label){{inner.x, top, inner.width, headline}, status.headline});
    label_draw_wrapped(
        canvas, (TextStyle){body, theme->colors.text_secondary, false},
        (Label){{inner.x, top + headline + STAT_GAP, inner.width, detail}, status.detail});
    if (status.hint != NULL) {
        label_draw_wrapped(
            canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
            (Label){{inner.x, inner.y + inner.height - hint, inner.width, hint}, status.hint});
    }
}

static void draw_export(const ListeningScreen *screen, Canvas *canvas, Rect area)
{
    const Theme *theme = screen->theme;
    static const StringId HEADLINES[] = {STR_EXPORT_WORKING, STR_EXPORT_WORKING, STR_EXPORT_DONE,
                                         STR_EXPORT_NONE, STR_EXPORT_FAILED};
    char detail[DETAIL_BYTES];
    StringBuilder builder = string_builder_make(detail, sizeof detail);
    uint8_t stage = work->export_stage < EXPORT_MEASURE ? EXPORT_MEASURE : work->export_stage;
    write_export_detail(&builder);
    bool working = stage <= EXPORT_WRITE;
    listening_screen_draw_status(theme, canvas, area,
                                 (ExportStatus){i18n_text(HEADLINES[stage - EXPORT_MEASURE]),
                                                detail,
                                                working ? i18n_text(STR_BACK_CANCELS) : NULL,
                                                working ? screen->motion : NULL});
}

static void draw(void *context, Canvas *canvas)
{
    ListeningScreen *screen = context;
    const Theme *theme = screen->theme;
    Rect content = theme_content_area(theme);
    if (screen->mode == MODE_CONFIRM) {
        screen->confirm.screen.draw(&screen->confirm, canvas);
        return;
    }
    canvas_fill_rect(canvas, content, theme->colors.background);
    header_draw(canvas, theme, screen->screen.title);
    if (screen->mode == MODE_RECAP) {
        recap_cards_draw(screen, canvas, content);
    } else if (screen->mode == MODE_MENU) {
        draw_menu(screen, canvas, content);
    } else if (screen->mode == MODE_TOTALS) {
        ListeningTotalCard cards[TOTAL_CARDS];
        read_totals(screen->store, cards);
        draw_totals(canvas, theme, content, cards);
    } else if (screen->mode == MODE_EXPORT) {
        draw_export(screen, canvas, content);
    } else if (screen->mode != MODE_PERIODS && work->top.result == STORE_FAILED) {
        message_draw(canvas, theme, content, i18n_text(STR_HISTORY_UNAVAILABLE));
    } else if (screen->mode != MODE_PERIODS && !work->named) {
        MessageConfig working = {
            .message = i18n_text(STR_LISTENING_WORKING), .theme = theme, .motion = screen->motion};
        message_draw_working(canvas, content, &working);
    } else if (screen->mode != MODE_PERIODS && work->top.count == 0) {
        message_draw(canvas, theme, content, i18n_text(STR_LISTENING_EMPTY));
    } else {
        list_view_draw(&screen->list, canvas, content, screen->now_ms);
    }
}

static void enter(void *context, uint32_t now_ms)
{
    ListeningScreen *screen = context;
    screen->now_ms = now_ms;
    show_mode(screen, MODE_MENU);
}

Screen *listening_screen_init(ListeningScreen *screen, ListeningScreenConfig config)
{
    *screen =
        (ListeningScreen){.store = config.store, .theme = config.theme, .motion = config.motion};
    toast = config.toast;
    scanning = config.scanning;
    recap_cards_bind(config.covers, config.settings);
    screen->model = (ListModel){.context = screen,
                                .count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .opens = row_opens,
                                .detail_max_width = 96};
    screen->screen = (Screen){.title = i18n_text(STR_LISTENING),
                              .context = screen,
                              .enter = enter,
#if BOARD_INPUT_HAS_WHEEL
                              .wheel_back = true,
#endif
                              .handle_key = handle_key,
                              .update = update,
                              .draw = draw};
    return &screen->screen;
}
