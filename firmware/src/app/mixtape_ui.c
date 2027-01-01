#include "mixtape_ui_private.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/i18n.h"

#include "hal/clock.h"
#include "hal/system.h"
#include "library/spoken_path.h"
#include "player_private.h"

static const MixtapeUiApi API = {.init = mixtape_ui_init,
                                 .busy = mixtape_ui_busy,
                                 .step = mixtape_ui_step,
                                 .cancel = mixtape_ui_cancel,
                                 .add = mixtape_ui_add};

const MixtapeUiApi *mixtape_ui_api(void)
{
    return &API;
}

bool mixtape_ui_busy(const MixtapeUi *ui)
{
    return ui->stage != 0;
}

void mixtape_ui_message(MixtapeUi *ui, const char *text)
{
    toast_show(ui->config.toast, text, ui->now_ms);
}

static void return_scratch(MixtapeUi *ui)
{
    if (ui->borrowed) {
        hal_system_return_scratch();
        ui->borrowed = false;
    }
}

static void select_changed_mix(MixtapeUi *ui)
{
    int first = 2 + (ui->config.open_playlists != NULL);
    for (int row = 0; ui->mode == MIXTAPE_LIST && row < ui->count; row++) {
        if (ui->slots[row] == ui->slot) {
            list_view_select(&ui->list, first + row, ui->now_ms);
        }
    }
}

static void finish(MixtapeUi *ui, const char *message)
{
    ui->destination = NULL;
    return_scratch(ui);
    ui->stage = 0;
    if (ui->purpose == MIX_EXPORT_PLAYLIST ||
        (ui->purpose == MIX_EDIT && ui->mode != MIXTAPE_NAME && ui->mode != MIXTAPE_EDIT)) {
        ui->purpose = MIX_DISC_PLAY;
    }
    if (ui->appending) {
        ui->adding = false;
        ui->appending = false;
    }
    if (ui->adding) {
        /* Only a tape is saved without its song, which still has to go on a side. */
        ui->mode = ui->mode == MIXTAPE_LIST ? MIXTAPE_SIDE : MIXTAPE_PICK;
    }
    if (ui->resume && ui->config.player->state == PLAYER_PAUSED) {
        player_toggle_pause(ui->config.player);
    }
    ui->resume = false;
    mixtape_ui_refresh(ui);
    select_changed_mix(ui);
    mixtape_ui_message(ui, message);
}

void mixtape_ui_cancel(MixtapeUi *ui)
{
    ui->destination = NULL;
    ui->adding = false;
    ui->appending = false;
    ui->add_requested = false;
    if (mixtape_ui_busy(ui)) {
        if (ui->stage == MIXTAPE_SNAPSHOT) {
            player_queue_cancel(ui->config.player);
        }
        mixtape_store_cancel(&ui->store);
        if (ui->stage == MIXTAPE_COPY) {
            track_order_job_abort(&ui->writer);
        }
        ui->mode = MIXTAPE_LIST;
        finish(ui, i18n_text(STR_CANCELLED));
    }
}

static bool read_queue(void *context, uint16_t index, MixIdentity *identity)
{
    const Player *player = context;
    uint16_t track = 0;
    return track_order_read(&player->storage.order, index, 1, &track) &&
           mix_identity_read(player->library, track, identity) == STORE_READY;
}

static bool read_first(void *context, uint16_t index, MixIdentity *identity)
{
    *identity = ((const MixtapeUi *)context)->add_identity;
    return index == 0;
}

static bool begin_save(MixtapeUi *ui)
{
    Player *player = ui->config.player;
    bool first = !ui->renaming && (mix_is_disc(ui->slot) ||
                                   (ui->adding && !ui->save_queue && ui->side_minutes == 0));
    MixSource source = first ? (MixSource){read_first, ui, 1}
                       : ui->save_queue
                           ? (MixSource){read_queue, player, player->storage.order.count}
                           : (MixSource){0};
    MixtapeChange change = {.operation = ui->renaming ? MIXTAPE_RENAME : MIXTAPE_SAVE,
                            .slot = ui->slot,
                            .name = ui->name,
                            .source = source,
                            .side_minutes = ui->side_minutes,
                            .side_a_count = ui->side_a_count,
                            .flags = ui->flags};
    if (!mixtape_store_change(&ui->store, change)) {
        return false;
    }
    ui->appending = first && ui->adding;
    ui->stage = MIXTAPE_STORE;
    return true;
}

bool mixtape_ui_save(MixtapeUi *ui)
{
    ui->destination = NULL;
    Player *player = ui->config.player;
    if (!ui->save_queue || ui->renaming) {
        return begin_save(ui);
    }
    if (player->disc.minutes != 0) {
        return player->storage.order.count != 0 && begin_save(ui);
    }
    ui->resume = player->state == PLAYER_PLAYING;
    if (player_snapshot_queue(player) != PLAYER_QUEUE_EDIT_WORKING) {
        ui->resume = false;
        return false;
    }
    ui->stage = MIXTAPE_SNAPSHOT;
    return true;
}

static void snapshot(MixtapeUi *ui)
{
    Player *player = ui->config.player;
    player_update(player, ui->now_ms);
    if (player_queue_busy(player)) {
        return;
    }
    if (player->editing.result != PLAYER_QUEUE_EDITED) {
        finish(ui, i18n_text(STR_QUEUE_PREPARE_FAILED));
        return;
    }
    if (player->state == PLAYER_PLAYING) {
        player_toggle_pause(player);
    }
    if (!begin_save(ui)) {
        finish(ui, i18n_text(STR_MIXTAPE_SAVE_FAILED));
    }
}

bool mixtape_ui_load(MixtapeUi *ui)
{
    ui->destination = NULL;
    Player *player = ui->config.player;
    if (!mixtape_store_open(&ui->store, ui->slot)) {
        return false;
    }
    ui->resume = ui->purpose != MIX_EDIT && player->state == PLAYER_PLAYING;
    if (ui->resume) {
        player_toggle_pause(player);
    }
    ui->stage = MIXTAPE_OPEN;
    return true;
}

static bool begin_resolve(MixtapeUi *ui)
{
    Player *player = ui->config.player;
    bool playable = ui->store.tape.count != 0 || ui->adding || ui->purpose == MIX_DISC_EDIT_GAPS;
    if (!playable || (player->has_track && !player_save(player))) {
        return false;
    }
    player_release_output(player);
    uint32_t size = 0;
    void *memory = hal_system_borrow_scratch(&size);
    ui->borrowed = memory != NULL;
    if (!ui->borrowed || !mix_resolve_begin(&ui->resolver, player->library, &ui->store.tape,
                                            (MixMemory){memory, size})) {
        return false;
    }
    ui->resolver.split_entries = ui->side_a_count;
    return true;
}

static bool sides_playable(const MixtapeUi *ui)
{
    return ui->resolver.split != 0 && ui->resolver.split != ui->resolver.count;
}

static void duplicate(MixtapeUi *ui)
{
    if (mixtape_ui_duplicate(ui)) {
        ui->stage = MIXTAPE_STORE;
    } else {
        finish(ui, i18n_text(STR_MIXTAPE_SAVE_FAILED));
    }
}

static void open_tape(MixtapeUi *ui)
{
    StoreResult result = mixtape_store_step(&ui->store);
    if (result == STORE_DONE) {
        if (ui->purpose == MIX_EDIT) {
            ui->stage = 0;
            if (!(ui->adding && !ui->group ? mixtape_ui_append(ui) : playlist_edit_begin(ui))) {
                finish(ui, i18n_text(STR_MIXTAPE_OPEN_FAILED));
            }
            return;
        }
        if (ui->purpose == MIX_EXPORT_PLAYLIST) {
            mixtape_export_begin(&ui->playlist, &ui->store.tape);
            ui->stage = MIXTAPE_EXPORT;
            return;
        }
        if (mix_is_disc(ui->slot) && ui->purpose == MIX_DISC_COPY) {
            duplicate(ui);
            return;
        }
        if (!ui->adding && !mix_is_disc(ui->slot) && ui->side_minutes != 0 &&
            (ui->side_a_count == 0 || ui->side_a_count == ui->store.tape.count)) {
            finish(ui, i18n_text(STR_TAPE_NEEDS_SIDES));
            return;
        }
        if (begin_resolve(ui)) {
            ui->stage = MIXTAPE_RESOLVE;
        } else {
            finish(ui, ui->store.tape.count == 0 ? i18n_text(STR_MIXTAPE_EMPTY)
                                                 : i18n_text(STR_MIXTAPE_OPEN_FAILED));
        }
    } else if (result != STORE_WORKING) {
        finish(ui, i18n_text(STR_MIXTAPE_READ_FAILED));
    }
}

static bool session_writable(Player *player)
{
    HalFile file;
    const SessionJournal *journal = &player->storage.journal;
    bool fresh = !player->has_track && !journal->valid && journal->config.file.size == 0;
    if (journal->config.file.source.read == NULL || (fresh && journal->needs_reload)) {
        SessionState state;
        (void)player_storage_load(&player->storage, player->fingerprint,
                                  library_count(player->library, LIBRARY_TRACKS), &state);
    }
    if (!hal_file_open(&file, PLAYER_SESSION_PATH)) {
        return true;
    }
    hal_file_close(&file);
    return !player->storage.journal.needs_reload;
}

static bool begin_copy(MixtapeUi *ui)
{
    Player *player = ui->config.player;
    if (ui->resolver.count == 0 || !session_writable(player)) {
        return false;
    }
    StoreLoad load = STORE_READY;
    if (player->queue.stored_order != NULL) {
        ui->pending = player->storage.order;
    } else {
        load = player_storage_order(&player->storage, &ui->pending, NULL);
    }
    TrackOrderSource source = mix_resolve_source(&ui->resolver);
    return (load == STORE_READY || load == STORE_EMPTY) &&
           track_order_job_begin(&ui->writer, &ui->pending, source,
                                 (TrackOrderEdit){.operation = TRACK_ORDER_COPY});
}

static const char *disc_error(const MixtapeUi *ui)
{
    uint16_t tracks = (uint16_t)(ui->resolver.count + ui->adding);
    if (ui->resolver.missing != 0) {
        return i18n_text(STR_DISC_UNKNOWN_DURATION);
    }
    if (tracks > MIX_DISC_TRACKS) {
        return i18n_text(STR_DISC_FULL);
    }
    uint32_t remaining = (uint32_t)ui->side_minutes * 60000u;
    if ((ui->flags & MIX_DISC_PREGAP) != 0 && tracks > 1) {
        remaining -= (uint32_t)(tracks - 1u) * 2000u;
    }
    for (uint16_t index = 0; index < tracks; index++) {
        uint16_t track = index < ui->resolver.count ? ui->resolver.tracks[index] : ui->add_track;
        LibraryTrack row;
        if (!library_read_track(ui->config.player->library, track, &row) || row.duration_ms == 0) {
            return i18n_text(STR_DISC_UNKNOWN_DURATION);
        }
        if (row.duration_ms > remaining) {
            return i18n_text(STR_DISC_FULL);
        }
        remaining -= row.duration_ms;
    }
    return NULL;
}

static bool change_disc(MixtapeUi *ui)
{
    MixtapeOperation op = ui->purpose == MIX_DISC_BURN ? MIXTAPE_FINALIZE : MIXTAPE_DISC_GAP;
    if (!mixtape_store_change(
            &ui->store, (MixtapeChange){.operation = op, .slot = ui->slot, .flags = ui->flags})) {
        return false;
    }
    ui->stage = MIXTAPE_STORE;
    return true;
}

static void resolve(MixtapeUi *ui)
{
    StoreResult result = mix_resolve_step(&ui->resolver);
    if (result == STORE_DONE) {
        bool disc = mix_is_disc(ui->slot);
        const char *error = disc ? disc_error(ui) : NULL;
        if (error != NULL) {
            finish(ui, error);
            return;
        }
        if (disc && (ui->purpose == MIX_DISC_BURN || ui->purpose == MIX_DISC_EDIT_GAPS)) {
            if (!change_disc(ui)) {
                finish(ui, i18n_text(STR_MIXTAPE_SAVE_FAILED));
            }
            return;
        }
        if (ui->adding) {
            if (!mixtape_ui_append(ui)) {
                finish(ui, i18n_text(STR_TAPE_ADD_FAILED));
            }
        } else if (!disc && ui->side_minutes != 0 && !sides_playable(ui)) {
            finish(ui, i18n_text(STR_SONGS_UNAVAILABLE));
        } else if (begin_copy(ui)) {
            ui->stage = MIXTAPE_COPY;
        } else {
            finish(ui, ui->resolver.count == 0 ? i18n_text(STR_SONGS_UNAVAILABLE)
                                               : i18n_text(STR_QUEUE_SAVE_FAILED));
        }
    } else if (result != STORE_WORKING) {
        finish(ui, i18n_text(STR_SONGS_NOT_FOUND));
    }
}

static bool publish(MixtapeUi *ui)
{
    Player *player = ui->config.player;
    if (mix_is_disc(ui->slot)) {
        return player_use_disc(
            player, &ui->pending, &ui->store.entry, (uint16_t)(ui->slot - MIX_DISC_SLOT_BASE),
            ui->purpose == MIX_DISC_SHUFFLE_PLAY, ui->purpose == MIX_DISC_INTRO_PLAY);
    }
    if (ui->side_minutes != 0 && !sides_playable(ui)) {
        return false;
    }
    uint16_t position = ui->side_minutes != 0 && ui->selected_side != 0 ? ui->resolver.split : 0;
    CassetteState cassette = {0};
    if (ui->side_minutes != 0) {
        cassette = (CassetteState){.generation = ui->store.entry.generation,
                                   .count = ui->pending.count,
                                   .split = ui->resolver.split,
                                   .slot = (uint8_t)ui->slot,
                                   .side = ui->selected_side,
                                   .active = true};
    }
    return player_use_tape(player, &ui->pending, position, &cassette);
}

static void copy_queue(MixtapeUi *ui)
{
    StoreResult result = track_order_job_step(&ui->writer);
    if (result == STORE_DONE) {
        if (publish(ui)) {
            ui->resume = ui->loading;
            ui->mode = MIXTAPE_LIST;
            finish(ui, ui->resolver.missing == 0 ? i18n_text(STR_MIXTAPE_LOADED)
                                                 : i18n_text(STR_MIXTAPE_PARTIAL));
            ui->destination = ui->loading ? ui->config.now_playing : ui->config.up_next;
        } else {
            finish(ui, i18n_text(STR_QUEUE_SAVE_FAILED));
        }
    } else if (result != STORE_WORKING) {
        finish(ui, i18n_text(STR_QUEUE_SAVE_FAILED));
    }
}

void mixtape_ui_step(MixtapeUi *ui, uint32_t now_ms)
{
    ui->now_ms = now_ms;
    uint32_t started = hal_clock_microseconds();
    for (int work = 0; work < 16 && mixtape_ui_busy(ui); work++) {
        switch (ui->stage) {
        case MIXTAPE_SNAPSHOT:
            snapshot(ui);
            break;
        case MIXTAPE_STORE: {
            StoreResult result = mixtape_store_step(&ui->store);
            if (result != STORE_WORKING) {
                const char *message =
                    ui->mode == MIXTAPE_CONFIRM_DELETE       ? i18n_text(STR_MIXTAPE_DELETED)
                    : ui->purpose == MIX_DISC_BURN           ? i18n_text(STR_DISC_FINALIZED)
                    : ui->purpose == MIX_DISC_COPY           ? i18n_text(STR_DISC_DUPLICATED)
                    : ui->purpose == MIX_DISC_EDIT_GAPS      ? i18n_text(STR_DISC_GAP_SAVED)
                    : ui->appending && mix_is_disc(ui->slot) ? i18n_text(STR_DISC_ADDED)
                    : ui->appending                          ? i18n_text(STR_TAPE_ADDED)
                    : ui->renaming                           ? i18n_text(STR_MIXTAPE_RENAMED)
                                                             : i18n_text(STR_MIXTAPE_SAVED);
                if (result == STORE_DONE) {
                    ui->mode = MIXTAPE_LIST;
                }
                finish(ui, result == STORE_DONE ? message : i18n_text(STR_MIXTAPE_SAVE_FAILED));
            }
            break;
        }
        case MIXTAPE_OPEN:
            open_tape(ui);
            break;
        case MIXTAPE_RESOLVE:
            resolve(ui);
            break;
        case MIXTAPE_COPY:
            copy_queue(ui);
            break;
        case MIXTAPE_EXPORT: {
            StringId message = mixtape_export_step(&ui->playlist, ui->name);
            if (message != STRING_COUNT) {
                ui->now_ms = hal_clock_milliseconds();
                finish(ui, i18n_text(message));
            }
            break;
        }
        }
        if (deadline_elapsed(hal_clock_microseconds(), started, 8000)) {
            break;
        }
    }
}
