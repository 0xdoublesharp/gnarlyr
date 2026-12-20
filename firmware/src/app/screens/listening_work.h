#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/i18n.h"
#include "hal/storage.h"
#include "library/lyrics.h"
#include "listening_store.h"
#include "playback/listening_export.h"
#include "playback/listening_recap.h"
#include "playback/listening_stats.h"
#include "playback/moments.h"
#include "screens/smart_list_work.h"
#include "theme_picker.h"
#include "ui/wire_motion.h"

enum {
    LISTENING_NAME_BYTES = 128,
    LISTENING_VALUE_BYTES = 32,
    LISTENING_TALLY_CAPACITY = 512,
    LYRICS_VISIBLE_LINES = 3,
    LYRICS_LINE_BYTES = 192,
    RECAP_NAME_BYTES = 96,
    RECAP_NAMED_GROUPS = 2
};

_Static_assert(sizeof(ListeningNames) <= sizeof(ListeningTally) * LISTENING_TALLY_CAPACITY,
               "Name searches reuse the ranking workspace");
_Static_assert((int)LISTENING_TOP_COUNT <= (int)LISTENING_NAME_LIMIT && LISTENING_NAME_LIMIT <= 32,
               "All ranked rows fit in one search");

typedef struct ListeningWork {
    ListeningTop top;
    ListeningExport export_job;
    PathFile export_file;
    union {
        ListeningTally tallies[LISTENING_TALLY_CAPACITY];
        ListeningNames lookup;
    };
    char names[LISTENING_TOP_COUNT][LISTENING_NAME_BYTES];
    char times[LISTENING_TOP_COUNT][LISTENING_VALUE_BYTES];
    StringId export_reason;
    uint8_t export_stage;
    uint8_t rows_named;
    bool naming;
    bool named;
} ListeningWork;

typedef struct RecapWork {
    ListeningRecapJob job;
    ListeningLog log;
    HalFile handle;
    union {
        ListeningTally tallies[LISTENING_TALLY_CAPACITY];
        ListeningNames lookup;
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

typedef struct LyricsWork {
    LyricsIndex index;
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

_Static_assert(sizeof(SmartListWork) <= sizeof(RecapWork),
               "Smart Lists work fits beside the Recap work");

extern ListeningModuleWork listening_module_work;
