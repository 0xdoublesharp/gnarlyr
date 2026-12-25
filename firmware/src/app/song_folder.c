#include "song_folder.h"

#include <stdbool.h>

#include "app_state.h"
#include "browse_screen.h"
#include "core/i18n.h"
#include "hidden_tracks.h"

enum {
    DEEPEST_START = BROWSE_DEPTH - 2
};

static bool find_row(const Library *library, uint16_t folder, uint16_t track, int *row)
{
    LibraryFolder record;
    if (!library_read_folder(library, folder, &record)) {
        return false;
    }
    uint32_t link = record.first_link + record.subfolder_count;
    *row = record.subfolder_count;
    for (uint32_t left = record.track_count; left > 0; left--) {
        uint16_t listed = LIBRARY_NONE;
        (void)library_read_index(library, LIBRARY_LINKS, link++, &listed);
        if (listed == track) {
            return true;
        }
        *row += library_hidden(library, listed) ? 0 : 1;
    }
    return false;
}

static int free_level(const BrowsePool *pool)
{
    int level = 0;
    for (int index = 0; index < app.stack.depth; index++) {
        const Screen *screen = app.stack.screens[index];
        if ((uintptr_t)screen - (uintptr_t)pool->screens < sizeof pool->screens) {
            level = ((const BrowseScreen *)screen->context)->level + 1;
        }
    }
    return level <= DEEPEST_START ? level : 0;
}

Screen *song_folder_open(AppScreens *screens, uint16_t track)
{
    BrowsePool *pool = &screens->browse;
    const Library *library = pool->config.library;
    uint32_t now_ms = pool->song_actions.menu.now_ms;
    int row = 0;
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = hidden_tracks_folder(library, track);
    if (!find_row(library, query.subject, track, &row)) {
        toast_show(screens->context.toast, i18n_text(STR_RESCAN_FIRST), now_ms);
        return NULL;
    }
    Screen *screen = browse_pool_open(pool, free_level(pool), query);
    BrowseScreen *browse = screen->context;
    list_view_select(&browse->list, row, now_ms);
    return screen;
}
