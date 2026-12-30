#include "playlist_draft.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/audio.h"

static bool read_row(void *context, uint16_t index, MixIdentity *identity)
{
    PlaylistRow row;
    return draft_get(index, &row) && draft_identity(context, row, identity);
}

static bool save_native(MixtapeUi *ui)
{
    MixtapeChange change = {.operation = MIXTAPE_SAVE,
                            .slot = ui->slot,
                            .name = ui->name,
                            .source = {read_row, ui, draft.count}};
    if (!mixtape_store_change(&ui->store, change)) {
        return false;
    }
    ui->stage = MIXTAPE_STORE;
    ui->appending = ui->adding;
    return true;
}

bool playlist_edit_begin(MixtapeUi *ui)
{
    draft_reset(ui, false);
    mixtape_snapshot(ui);
    MixTapeCursor cursor;
    mix_tape_cursor(&cursor, &ui->append_tape);
    while (cursor.index < ui->append_tape.count) {
        hal_audio_service();
        MixIdentity track;
        if (!draft_push((PlaylistRow){cursor.offset, 0}) ||
            mix_tape_next(&cursor, &track) != STORE_READY) {
            return false;
        }
    }
    if (ui->adding) {
        return draft_add_selection(ui) && save_native(ui);
    }
    mixtape_mode(ui, MIXTAPE_EDIT);
    return true;
}

bool playlist_edit_new_group(MixtapeUi *ui)
{
    draft_reset(ui, false);
    return draft_add_selection(ui) && save_native(ui);
}

bool playlist_edit_save(MixtapeUi *ui)
{
    // An evicted views overlay loses its draft. Never publish an empty replacement.
    if (!draft.title[0] || !ui->name[0]) {
        return false;
    }
    if (!draft.external) {
        return save_native(ui);
    }
    if (!playlist_file_save(ui, ui->mode == MIXTAPE_NAME)) {
        return false;
    }
    ui->adding = false;
    ui->purpose = MIX_DISC_PLAY;
    mixtape_mode(ui, MIXTAPE_LIST);
    mixtape_ui_refresh(ui);
    mixtape_ui_message(ui, i18n_text(STR_PLAYLIST_EXPORTED));
    return true;
}

int playlist_edit_count(const MixtapeUi *ui)
{
    if (ui->mode == MIXTAPE_FILES) {
        return playlist_file_count();
    }
    if (ui->mode == MIXTAPE_EDIT) {
        return draft.count + 2;
    }
    return ui->mode == MIXTAPE_TRACK ? 3 : 2;
}

const char *playlist_edit_label(const MixtapeUi *ui, int index)
{
    static const StringId actions[] = {STR_PLAYLIST_MOVE_EARLIER, STR_PLAYLIST_MOVE_LATER,
                                       STR_PLAYLIST_REMOVE};
    if (ui->mode == MIXTAPE_FILES) {
        return playlist_file_name(index);
    }
    if (ui->mode == MIXTAPE_TRACK) {
        return i18n_text(actions[index]);
    }
    if (ui->mode == MIXTAPE_DISCARD) {
        return i18n_text(index ? STR_DISCARD_CHANGES : STR_CANCEL);
    }
    if (index < 2) {
        return i18n_text(index ? STR_SAVE_NEW_PLAYLIST : STR_SAVE_CHANGES);
    }
    PlaylistRow row;
    static MixIdentity track;
    if (!draft_get((uint16_t)(index - 2), &row)) {
        return i18n_text(STR_MIXTAPE_READ_FAILED);
    }
    if (draft.external && row.offset != UINT32_MAX) {
        return playlist_file_label(row, track.path) ? track.path
                                                    : i18n_text(STR_MIXTAPE_READ_FAILED);
    }
    if (!draft_identity(ui, row, &track)) {
        return i18n_text(STR_MIXTAPE_READ_FAILED);
    }
    const char *name = track.path;
    for (const char *p = name; *p; p++) {
        if (*p == '/') {
            name = p + 1;
        }
    }
    return name;
}

void playlist_refresh_rows(MixtapeUi *ui)
{
    if (ui->mode == MIXTAPE_FILES) {
        playlist_file_rows(ui);
        return;
    }
    int count = playlist_edit_count(ui);
    for (int row = 0; row < MIXTAPE_VISIBLE_ROWS && ui->rows_first + row < count; row++) {
        hal_audio_service();
        StringBuilder b = string_builder_make(ui->labels[row], MIX_NAME_BYTES);
        string_builder_append(&b, playlist_edit_label(ui, ui->rows_first + row));
        if (b.overflowed) {
            ui->labels[row][0] = 0;
        }
    }
}

static void focus(MixtapeUi *ui)
{
    mixtape_mode(ui, MIXTAPE_EDIT);
    int index = draft.selected < draft.count ? draft.selected + 2 : draft.count + 1;
    list_view_select(&ui->list, index, ui->now_ms);
}

static void leave(MixtapeUi *ui)
{
    ui->purpose = MIX_DISC_PLAY;
    if (draft.external) {
        playlist_file_back(ui);
    } else {
        mixtape_mode(ui, MIXTAPE_ACTIONS);
    }
}

void playlist_edit_back(MixtapeUi *ui)
{
    if (ui->mode == MIXTAPE_FILES) {
        playlist_file_back(ui);
    } else if (ui->mode == MIXTAPE_NAME) {
        __builtin_memcpy(ui->name, draft.title, sizeof ui->name);
        ui->slot = draft.original;
        mixtape_mode(ui, MIXTAPE_EDIT);
    } else if (ui->mode != MIXTAPE_EDIT) {
        focus(ui);
    } else if (draft.dirty) {
        mixtape_mode(ui, MIXTAPE_DISCARD);
    } else {
        leave(ui);
    }
}

void playlist_edit_select(MixtapeUi *ui, int index)
{
    if (ui->mode == MIXTAPE_FILES) {
        playlist_file_select(ui, index);
    } else if (ui->mode == MIXTAPE_DISCARD) {
        if (index) {
            leave(ui);
        } else {
            focus(ui);
        }
    } else if (ui->mode == MIXTAPE_TRACK) {
        if (!draft_change(draft.selected, index == 0 ? -1 : index == 1 ? 1 : 0)) {
            leave(ui);
            mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_READ_FAILED));
        } else {
            focus(ui);
        }
    } else if (index >= 2) {
        draft.selected = (uint16_t)(index - 2);
        mixtape_mode(ui, MIXTAPE_TRACK);
    } else if (index == 0) {
        if (!playlist_edit_save(ui)) {
            mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_SAVE_FAILED));
        }
    } else {
        if (!draft.external) {
            uint16_t slot = mixtape_free_slot(ui, false, false);
            if (slot == MIX_SLOT_COUNT) {
                return;
            }
            ui->slot = slot;
        }
        StringBuilder name = string_builder_make(ui->name, sizeof ui->name);
        string_builder_append(&name, i18n_text(STR_MIX_PLAIN));
        string_builder_append_char(&name, ' ');
        string_builder_append_unsigned(&name, ui->slot + 1u);
        mixtape_mode(ui, MIXTAPE_NAME);
    }
}
