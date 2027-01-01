#pragma once

#include "mixtape_ui.h"

#define MIX_NAME_CHARACTERS " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.!&()"

enum {
    MIXTAPE_LIST,
    MIXTAPE_ACTIONS,
    MIXTAPE_NAME,
    MIXTAPE_CONFIRM_DELETE,
    MIXTAPE_FORMAT,
    MIXTAPE_PICK,
    MIXTAPE_SIDE,
    MIXTAPE_DISC_GAPS,
    MIXTAPE_CONFIRM_FINALIZE,
    MIXTAPE_EDIT,
    MIXTAPE_TRACK,
    MIXTAPE_DISCARD,
    MIXTAPE_FILES
};
enum {
    MIX_DISC_PLAY,
    MIX_DISC_SHUFFLE_PLAY,
    MIX_DISC_INTRO_PLAY,
    MIX_DISC_BURN,
    MIX_DISC_COPY,
    MIX_DISC_EDIT_GAPS,
    MIX_EXPORT_PLAYLIST,
    MIX_EDIT
};
enum {
    MIXTAPE_SNAPSHOT = 1,
    MIXTAPE_STORE,
    MIXTAPE_OPEN,
    MIXTAPE_RESOLVE,
    MIXTAPE_COPY,
    MIXTAPE_EXPORT
};
enum {
    MIX_HEAD_PLAYLISTS,
    MIX_HEAD_NEW,
    MIX_HEAD_SAVE_QUEUE,
    MIX_HEAD_ROWS,
    MIX_ACTION_SAVE = 4
};

void mixtape_draw(void *context, Canvas *canvas);
void mixtape_mode(MixtapeUi *ui, uint8_t mode);
uint16_t mixtape_free_slot(MixtapeUi *ui, bool disc, bool tape);
void mixtape_snapshot(MixtapeUi *ui);
bool playlist_edit_begin(MixtapeUi *ui);
bool playlist_edit_new_group(MixtapeUi *ui);
bool playlist_edit_save(MixtapeUi *ui);
void playlist_refresh_rows(MixtapeUi *ui);
int playlist_edit_count(const MixtapeUi *ui);
const char *playlist_edit_label(const MixtapeUi *ui, int index);
void playlist_edit_select(MixtapeUi *ui, int index);
void playlist_edit_back(MixtapeUi *ui);
void playlist_files_open(MixtapeUi *ui);

Screen *mixtape_ui_add(MixtapeUi *ui, uint16_t track);
bool mixtape_ui_append(MixtapeUi *ui);
bool mixtape_ui_duplicate(MixtapeUi *ui);

Screen *mixtape_ui_init(MixtapeUi *ui, MixtapeUiConfig config);
bool mixtape_ui_busy(const MixtapeUi *ui);
void mixtape_ui_step(MixtapeUi *ui, uint32_t now_ms);
void mixtape_ui_cancel(MixtapeUi *ui);
void mixtape_ui_refresh(MixtapeUi *ui);
void mixtape_ui_message(MixtapeUi *ui, const char *text);
bool mixtape_ui_save(MixtapeUi *ui);
bool mixtape_ui_load(MixtapeUi *ui);

const char *mixtape_ui_name_view(const char *name, const Font *font, int width);
