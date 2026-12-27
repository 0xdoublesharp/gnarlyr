#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/favorites.h"
#include "listening_store.h"
#include "order_publish.h"
#include "playback/smart_list.h"
#include "playback/track_keys.h"
#include "screens/smart_list_screen.h"
#include "ui/theme.h"

enum {
    SMART_LIST_WORK_ENTRIES = 960,
    SMART_LIST_TALLIES = 360,
    SMART_LIST_LABEL_BYTES = 128,
    SMART_LIST_DETAIL_BYTES = 48
};

typedef struct SmartListFavorites {
    SmartFavoriteTrack tracks[LIBRARY_EXTRA_CAPACITY];
    SmartFavoriteAlbum albums[FAVORITES_CAPACITY];
} SmartListFavorites;

typedef struct SmartListRanking {
    SmartList list;
    SmartListFavorites favorites;
    SmartListStamp stamp;
} SmartListRanking;

typedef struct SmartListRows {
    char labels[THEME_MAX_ROWS][SMART_LIST_LABEL_BYTES];
    char details[THEME_MAX_ROWS][SMART_LIST_DETAIL_BYTES];
} SmartListRows;

enum {
    RADIO_ARTIST,
    RADIO_GENRE,
    RADIO_FAVORITES,
    RADIO_HISTORY,
    RADIO_STATIONS
};

typedef struct RadioStation {
    SmartListCache songs;
    uint32_t ends[SMART_LIST_CAPACITY];
    uint32_t offset;
    uint16_t position;
} RadioStation;

typedef struct RadioScan {
    RadioStation stations[RADIO_STATIONS];
    uint32_t seed;
    uint32_t next;
    uint32_t total;
    uint32_t second;
    uint16_t artist;
    uint16_t genre;
    uint16_t album;
    bool favorite;
} RadioScan;

typedef struct SmartListWork {
    TrackKeys keys;
    PathFile file;
    union {
        struct {
            TrackKeysUpdate job;
            TrackKey entries[SMART_LIST_WORK_ENTRIES];
        } update;
        struct {
            SmartListRanking ranking;
            union {
                SmartTally tallies[SMART_LIST_TALLIES];
                uint16_t albums[FAVORITES_CAPACITY];
            } scratch;
        } rank;
        struct {
            OrderPublish publish;
            SmartListRows rows;
            RadioScan radio;
        } ready;
    } phase;
    int first;
    uint8_t stage;
    bool rows_ready;
} SmartListWork;

_Static_assert((uint32_t)SMART_LIST_WORK_ENTRIES *TRACK_KEYS_MAX_RUNS >= TRACK_KEYS_CAPACITY,
               "track key update covers the whole library");
