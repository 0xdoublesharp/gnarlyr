#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/i18n.h"
#include "hal/storage.h"
#include "library/lyrics.h"
#include "library/lyrics_embed.h"
#include "listening_export_file.h"
#include "listening_screen.h"
#include "listening_search.h"
#include "playback/listening_export.h"
#include "playback/listening_recap.h"
#include "playback/listening_stats.h"
#include "playback/moments.h"
#include "player.h"
#include "screens/smart_list_work.h"
#include "theme_picker.h"
#include "ui/wire_motion.h"

enum {
    LISTENING_NAME_BYTES = 128,
    LISTENING_VALUE_BYTES = 32,
    LISTENING_TALLY_CAPACITY = 482,
    LYRICS_VISIBLE_LINES = 3,
    LYRICS_LINE_BYTES = 192,
    RECAP_NAME_BYTES = 96,
    RECAP_NAMED_GROUPS = 2
};

typedef struct ListeningWork {
    ListeningTop top;
    ListeningExport export_job;
    PathFile export_file;
    char export_path[LISTENING_VALUE_BYTES];
    ListeningCursor ahead;
    uint16_t window;
    union {
        ListeningTally tallies[LISTENING_TALLY_CAPACITY];
        ListeningSearch search;
        ListeningExportCommit export_commit;
    };
    char names[LISTENING_TOP_COUNT][LISTENING_NAME_BYTES];
    char times[LISTENING_TOP_COUNT][LISTENING_VALUE_BYTES];
    StringId export_reason;
    uint8_t export_stage;
    uint8_t rows_named;
    uint8_t rows_added;
    bool named;
    bool committing;
} ListeningWork;

typedef struct RecapWork {
    ListeningRecapJob job;
    ListeningLog log;
    union {
        ListeningTally tallies[LISTENING_TALLY_CAPACITY];
        ListeningSearch search;
    };
    PathFile cache;
    WireMotion still;
    char names[LISTENING_RECAP_GROUPS][LISTENING_RECAP_TOP][RECAP_NAME_BYTES];
    char artists[RECAP_NAMED_GROUPS][LISTENING_RECAP_TOP][RECAP_NAME_BYTES];
    uint16_t albums[LISTENING_RECAP_TOP];
    uint8_t group;
    uint8_t entry;
    uint8_t covers;
    uint8_t stage;
    bool flourished;
} RecapWork;

/* `path` is the file that holds the lyrics: the one beside the track, or the track itself. */
typedef struct LyricsWork {
    LyricsIndex index;
    LyricsEmbedSource embed;
    char path[PLAYER_PATH_CAPACITY];
    char lines[LYRICS_VISIBLE_LINES][LYRICS_LINE_BYTES];
    int center;
    bool timed;
    bool ready;
} LyricsWork;

typedef struct MomentsWork {
    Moments moments;
    MomentsJob job;
    Moment moment;
    MomentResolve resolve;
    char labels[THEME_MAX_ROWS][MOMENT_LABEL_BYTES];
    int first;
    StoreLoad load;
} MomentsWork;

typedef struct ListeningModuleWork {
    const void *owner;
    union {
        ListeningWork listening;
        RecapWork recap;
        SmartListWork smart;
        MomentsWork moments;
    } as;
} ListeningModuleWork;

_Static_assert(sizeof(ListeningSearch) <= sizeof(ListeningTally) * LISTENING_TALLY_CAPACITY,
               "lookup reuses the ranking scratch space");
_Static_assert(sizeof(SmartListWork) <= sizeof(RecapWork),
               "Smart Lists work fits beside the Recap work");

extern ListeningModuleWork listening_module_work;

void listening_work_rank(ListeningScreen *screen);
