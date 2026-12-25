#include "listening_work.h"
#include "sequential_read.h"

#include "core/deadline.h"
#include "core/utf8.h"
#include "hal/audio.h"
#include "hal/clock.h"

enum {
    WORK_BUDGET_MS = 12,
    WORK_STEPS = 64
};

ListeningModuleWork listening_module_work;
static ListeningWork *const work = &listening_module_work.as.listening;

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
    bool found = listening_search_shown(&work->search, &rank->track, &text);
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
    for (int step = 0; step < WORK_STEPS && work->rows_named < work->top.count &&
                       !deadline_elapsed(hal_clock_milliseconds(), started_ms, WORK_BUDGET_MS);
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

void listening_work_rank(ListeningScreen *screen)
{
    if (work->top.result == STORE_WORKING) {
        SequentialRead plays;
        sequential_read_begin(&plays, &screen->store->log.file, screen->store->file.path);
        uint32_t start = hal_clock_milliseconds();
        for (int step = 0; step < WORK_STEPS && work->top.result == STORE_WORKING &&
                           !deadline_elapsed(hal_clock_milliseconds(), start, WORK_BUDGET_MS);
             step++) {
            listening_top_step(&work->top);
            hal_audio_service();
        }
        sequential_read_end(&plays);
    } else if (work->top.result == STORE_DONE) {
        name_top(screen);
    }
}
