#include "folder_view.h"

#include "hidden_tracks.h"
#include "settings_actions.h"
#include "settings_screens.h"

static bool orders_queue(const SettingsContext *settings)
{
    BrowseQuery source = settings->player->queue.plan.source;
    LibraryFolder folder;
    return source.kind == BROWSE_FOLDER_TREE ||
           (source.kind == BROWSE_FOLDER &&
            library_read_folder(&settings->library->library, source.subject, &folder) &&
            (folder.flags & LIBRARY_FOLDER_TITLED) != 0);
}

void folder_view_choose(void *context, int index)
{
    SettingsContext *settings = context;
    LibraryStore *store = settings->library;
    bool files = index == 0;
    uint16_t anchor = hidden_tracks_anchor(settings->player);
    Settings next;
    settings_action_candidate(settings, &next);
    next.folder_titles = !files;
    if (!settings_action_publish(settings, &next) || store->folder_files == files) {
        return;
    }
    store->folder_files = files;
    store->library.folder_files = files;
    if (orders_queue(settings)) {
        hidden_tracks_replan(settings->player, anchor);
    }
}
