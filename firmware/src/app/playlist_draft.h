#pragma once

#include "mixtape_ui_private.h"

// A record in the source tape, a byte range in an M3U, or a library track.
typedef struct PlaylistRow {
    uint32_t offset;
    uint32_t length;
} PlaylistRow;

typedef struct PlaylistDraft {
    uint16_t count;
    uint16_t selected;
    uint16_t original;
    bool dirty;
    bool external;
    char title[MIX_NAME_BYTES];
} PlaylistDraft;

extern PlaylistDraft draft;
void draft_reset(MixtapeUi *ui, bool external);
bool draft_push(PlaylistRow row);
bool draft_get(uint16_t index, PlaylistRow *row);
bool draft_change(uint16_t index, int direction);
bool draft_add_selection(MixtapeUi *ui);
bool draft_identity(const MixtapeUi *ui, PlaylistRow row, MixIdentity *identity);
void playlist_file_rows(MixtapeUi *ui);
int playlist_file_count(void);
const char *playlist_file_name(int index);
void playlist_file_select(MixtapeUi *ui, int index);
void playlist_file_back(MixtapeUi *ui);
bool playlist_file_label(PlaylistRow row, char *label);
bool playlist_file_save(MixtapeUi *ui, bool copy);
