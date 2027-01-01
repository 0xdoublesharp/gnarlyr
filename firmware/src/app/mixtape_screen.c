#include "mixtape_ui_private.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "ui/list_navigation.h"

static const StringId ACTIONS[] = {STR_PLAY,   STR_EDIT_PLAYLIST, STR_REPLACE_QUEUE,
                                   STR_RENAME, STR_SAVE_M3U8,     STR_EDIT_IN_UP_NEXT,
                                   STR_DELETE};
static const StringId FORMATS[] = {STR_MIX_PLAIN, STR_TAPE_C60, STR_TAPE_C90, STR_DISC_CD74,
                                   STR_DISC_CD80};
static const StringId FORMAT_DETAILS[] = {STR_MIX_PLAIN, STR_TAPE_30, STR_TAPE_45, STR_DISC_TIME74,
                                          STR_DISC_TIME80};
static const uint8_t FORMAT_MINUTES[] = {0, 30, 45, 74, 80};

static void name_copy(char *to, const char *from)
{
    StringBuilder builder = string_builder_make(to, MIX_NAME_BYTES);
    string_builder_append(&builder, from);
}

static bool finalized(const MixtapeUi *ui)
{
    return (ui->flags & MIX_DISC_FINALIZED) != 0;
}

static StringId disc_action(const MixtapeUi *ui, int index)
{
    static const StringId draft[] = {STR_PLAY,      STR_DISC_SHUFFLE,  STR_DISC_INTRO,
                                     STR_DISC_GAPS, STR_DISC_FINALIZE, STR_RENAME,
                                     STR_DELETE};
    static const StringId burned[] = {STR_PLAY,           STR_DISC_SHUFFLE, STR_DISC_INTRO,
                                      STR_DISC_DUPLICATE, STR_RENAME,       STR_DELETE};
    return finalized(ui) ? burned[index] : draft[index];
}

static int list_prefix(const MixtapeUi *ui)
{
    return ui->mode == MIXTAPE_PICK ? 0 : 2 + (ui->config.open_playlists != NULL);
}

static int row_count(const void *context)
{
    const MixtapeUi *ui = context;
    if (ui->mode >= MIXTAPE_EDIT) {
        return playlist_edit_count(ui);
    }
    switch (ui->mode) {
    case MIXTAPE_SIDE:
    case MIXTAPE_DISC_GAPS:
    case MIXTAPE_CONFIRM_DELETE:
    case MIXTAPE_CONFIRM_FINALIZE:
        return 2;
    case MIXTAPE_FORMAT:
        return 5;
    case MIXTAPE_ACTIONS:
        return mix_is_disc(ui->slot) ? (finalized(ui) ? 6 : 7) : ui->side_minutes == 0 ? 7 : 5;
    default:
        return ui->count + (ui->mode == MIXTAPE_PICK ? 1 : list_prefix(ui)) +
               (ui->config.open_playlists != NULL);
    }
}

static const char *row_label(const void *context, int index)
{
    const MixtapeUi *ui = context;
    switch (ui->mode) {
    case MIXTAPE_EDIT:
    case MIXTAPE_FILES: {
        int row = index - ui->rows_first;
        if (ui->rows_first >= 0 && row >= 0 && row < MIXTAPE_VISIBLE_ROWS && ui->labels[row][0]) {
            return ui->labels[row];
        }
        return playlist_edit_label(ui, index);
    }
    case MIXTAPE_TRACK:
    case MIXTAPE_DISCARD:
        return playlist_edit_label(ui, index);
    case MIXTAPE_FORMAT:
        return i18n_text(FORMATS[index]);
    case MIXTAPE_SIDE:
        return i18n_text(index == 0 ? STR_SIDE_A : STR_SIDE_B);
    case MIXTAPE_CONFIRM_DELETE:
        return i18n_text(index == 0 ? STR_KEEP_MIXTAPE : STR_DELETE_MIXTAPE);
    case MIXTAPE_CONFIRM_FINALIZE:
        return i18n_text(index == 0 ? STR_CANCEL : STR_DISC_FINALIZE);
    case MIXTAPE_DISC_GAPS:
        return i18n_text(index == 0 ? STR_DISC_GAPLESS : STR_DISC_PREGAP);
    case MIXTAPE_ACTIONS:
        if (mix_is_disc(ui->slot)) {
            return i18n_text(disc_action(ui, index));
        }
        if (ui->side_minutes != 0 && index < 3) {
            static const StringId actions[] = {STR_RESUME_TAPE, STR_PLAY_SIDE_A, STR_PLAY_SIDE_B};
            return i18n_text(actions[index]);
        }
        return i18n_text(index == MIX_ACTION_SAVE && ui->side_minutes != 0 ? STR_DELETE
                                                                           : ACTIONS[index]);
    default:
        break;
    }
    if (index == ui->count + list_prefix(ui) + (ui->mode == MIXTAPE_PICK)) {
        return i18n_text(STR_PLAYLIST_FILES);
    }
    int prefix = list_prefix(ui);
    if (ui->mode == MIXTAPE_PICK && index == ui->count) {
        return i18n_text(STR_MIX_NEW);
    }
    if (index < prefix) {
        static const StringId head[] = {STR_PLAYLISTS, STR_MIX_NEW, STR_SAVE_QUEUE};
        return i18n_text(head[index + MIX_HEAD_ROWS - prefix]);
    }
    int row = index - ui->rows_first;
    return row >= 0 && row < MIXTAPE_VISIBLE_ROWS ? ui->labels[row] : "";
}

static bool row_opens(const void *context, int index)
{
    (void)index;
    const MixtapeUi *ui = context;
    return ui->mode == MIXTAPE_LIST || ui->mode == MIXTAPE_PICK;
}

static IconId mix_icon(int minutes)
{
    return minutes == 0 ? ICON_PLAYLIST : minutes > 45 ? ICON_DISC : ICON_MIXTAPE;
}

static IconId row_icon(const void *context, int index)
{
    const MixtapeUi *ui = context;
    if (ui->mode == MIXTAPE_FORMAT) {
        return mix_icon(FORMAT_MINUTES[index]);
    }
    if (index == ui->count + list_prefix(ui) + (ui->mode == MIXTAPE_PICK)) {
        return ICON_PLAYLIST;
    }
    if (ui->mode == MIXTAPE_LIST && index < list_prefix(ui)) {
        static const IconId icons[] = {ICON_PLAYLIST, ICON_MIXTAPE, ICON_QUEUE};
        return icons[index + MIX_HEAD_ROWS - list_prefix(ui)];
    }
    if (ui->mode == MIXTAPE_PICK && index == ui->count) {
        return ui->group ? ICON_PLAYLIST : ICON_MIXTAPE;
    }
    int row = index - ui->rows_first;
    return row >= 0 && row < MIXTAPE_VISIBLE_ROWS ? mix_icon(ui->badges[row]) : ICON_NONE;
}

static void fit_list(MixtapeUi *ui)
{
    ui->model.icon =
        ui->mode == MIXTAPE_PICK || ui->mode == MIXTAPE_LIST || ui->mode == MIXTAPE_FORMAT
            ? row_icon
            : NULL;
    // Measuring every record would reread a whole playlist on each move.
    ui->model.wraps = ui->mode != MIXTAPE_EDIT && ui->mode != MIXTAPE_FILES;
    list_view_measure(&ui->list, theme_content_area(ui->config.theme).width);
    list_view_fit(&ui->list);
}

static const char *row_detail(const void *context, int index)
{
    const MixtapeUi *ui = context;
    if (ui->mode == MIXTAPE_FORMAT) {
        return index == 0 ? NULL : i18n_text(FORMAT_DETAILS[index]);
    }
    if (ui->mode != MIXTAPE_LIST && ui->mode != MIXTAPE_PICK) {
        return NULL;
    }
    int row = index - ui->rows_first;
    if (row >= 0 && row < MIXTAPE_VISIBLE_ROWS) {
        for (unsigned format = 1; format < sizeof FORMAT_MINUTES; format++) {
            if (FORMAT_MINUTES[format] == ui->badges[row]) {
                return i18n_text(FORMATS[format]);
            }
        }
    }
    return NULL;
}

static void refresh_labels(MixtapeUi *ui)
{
    if (ui->rows_first == ui->list.top) {
        return;
    }
    if (ui->mode == MIXTAPE_EDIT || ui->mode == MIXTAPE_FILES) {
        ui->rows_first = ui->list.top;
        playlist_refresh_rows(ui);
        return;
    }
    if (ui->mode != MIXTAPE_LIST && ui->mode != MIXTAPE_PICK) {
        return;
    }
    ui->rows_first = ui->list.top;
    int prefix = list_prefix(ui);
    for (int row = 0; row < MIXTAPE_VISIBLE_ROWS; row++) {
        int index = ui->rows_first + row - prefix;
        ui->labels[row][0] = 0;
        ui->badges[row] = 0;
        MixEntry entry;
        if (index >= 0 && index < ui->count &&
            mixtape_store_read(&ui->store, ui->slots[index], &entry)) {
            name_copy(ui->labels[row], entry.name);
            ui->badges[row] = entry.side_minutes;
        }
    }
}

static void follow_mode(MixtapeUi *ui)
{
    uint8_t mode = ui->mode;
#if BOARD_INPUT_HAS_WHEEL
    ui->screen.typing = mode == MIXTAPE_NAME;
#endif
    ui->screen.title = mode == MIXTAPE_FORMAT                           ? i18n_text(STR_MIX_FORMAT)
                       : (mode == MIXTAPE_LIST || mode == MIXTAPE_PICK) ? i18n_text(STR_MIXTAPES)
                       : mode == MIXTAPE_NAME             ? i18n_text(STR_MIXTAPE_NAME)
                       : mode == MIXTAPE_DISC_GAPS        ? i18n_text(STR_DISC_GAPS)
                       : mode == MIXTAPE_CONFIRM_FINALIZE ? i18n_text(STR_DISC_FINALIZE_TITLE)
                                                          : ui->name;
    ui->rows_first = -1;
}

void mixtape_ui_refresh(MixtapeUi *ui)
{
    mixtape_store_init(&ui->store);
    ui->count = 0;
    ui->total = 0;
    for (uint16_t slot = 0; slot < MIX_SLOT_COUNT; slot++) {
        MixEntry entry;
        if (mixtape_store_read(&ui->store, slot, &entry) && entry.active) {
            ui->total++;
            if (!ui->adding || (ui->group ? entry.side_minutes == 0 && !mix_is_disc(slot)
                                          : (entry.flags & MIX_DISC_FINALIZED) == 0)) {
                ui->slots[ui->count++] = (uint8_t)slot;
            }
        }
    }
    follow_mode(ui);
    list_view_select(&ui->list, ui->list.selected, ui->now_ms);
    refresh_labels(ui);
    fit_list(ui);
}

void mixtape_mode(MixtapeUi *ui, uint8_t mode)
{
    ui->mode = mode;
    ui->character = 1;
    follow_mode(ui);
    list_view_init(&ui->list, &ui->model, ui->config.theme, ui->now_ms);
    refresh_labels(ui);
    fit_list(ui);
}

uint16_t mixtape_free_slot(MixtapeUi *ui, bool disc, bool tape)
{
    if (ui->total >= MIX_SLOT_COUNT) {
        mixtape_ui_message(ui, i18n_text(STR_MIXTAPES_FULL));
        return MIX_SLOT_COUNT;
    }
    uint16_t first = disc ? MIX_DISC_SLOT_BASE : 0;
    for (uint16_t slot = first; slot < (disc   ? MIX_SLOT_COUNT
                                        : tape ? MIX_CATALOG_SLOTS
                                               : MIX_DISC_SLOT_BASE);
         slot++) {
        MixEntry entry;
        if (!mixtape_store_read(&ui->store, slot, &entry)) {
            break;
        }
        if (!entry.active) {
            return slot;
        }
    }
    mixtape_ui_message(ui, i18n_text(STR_MIXTAPES_FULL));
    return MIX_SLOT_COUNT;
}

static bool first_track(MixtapeUi *ui, uint8_t minutes)
{
    Player *player = ui->config.player;
    if (!ui->adding) {
        if (!player->has_track ||
            mix_identity_read(player->library, player->track, &ui->add_identity) != STORE_READY) {
            mixtape_ui_message(ui, i18n_text(STR_DISC_PICK_TRACK));
            return false;
        }
        ui->add_track = player->track;
    }
    LibraryTrack track;
    if (!library_read_track(player->library, ui->add_track, &track) || track.duration_ms == 0) {
        mixtape_ui_message(ui, i18n_text(STR_DISC_UNKNOWN_DURATION));
        return false;
    }
    if (track.duration_ms > (uint32_t)minutes * 60000u) {
        mixtape_ui_message(ui, i18n_text(STR_DISC_FULL));
        return false;
    }
    return true;
}

static bool new_slot(MixtapeUi *ui, int format)
{
    bool disc = format >= 3;
    if (disc && !first_track(ui, FORMAT_MINUTES[format])) {
        return false;
    }
    uint16_t slot = mixtape_free_slot(ui, disc, format == 1 || format == 2);
    if (slot == MIX_SLOT_COUNT) {
        return false;
    }
    ui->slot = slot;
    ui->side_minutes = FORMAT_MINUTES[format];
    ui->side_a_count = 0;
    ui->selected_side = 0;
    ui->flags = 0;
    ui->purpose = MIX_DISC_PLAY;
    ui->renaming = false;
    StringBuilder builder = string_builder_make(ui->name, sizeof ui->name);
    string_builder_append(&builder, i18n_text(disc ? FORMATS[format] : STR_MIXTAPE));
    string_builder_append_char(&builder, ' ');
    string_builder_append_unsigned(&builder, (disc ? slot - MIX_DISC_SLOT_BASE : slot) + 1u);
    return true;
}

static void start_save(MixtapeUi *ui)
{
    if (!(ui->purpose == MIX_EDIT   ? playlist_edit_save(ui)
          : ui->group && ui->adding ? playlist_edit_new_group(ui)
                                    : mixtape_ui_save(ui))) {
        mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_SAVE_FAILED));
    }
}

static void load_mix(MixtapeUi *ui, uint8_t purpose, bool playback)
{
    ui->purpose = purpose;
    ui->loading = playback;
    if (!mixtape_ui_load(ui)) {
        ui->purpose = MIX_DISC_PLAY;
        mixtape_ui_message(ui,
                           i18n_text(ui->adding ? STR_TAPE_ADD_FAILED : STR_MIXTAPE_OPEN_FAILED));
    }
}

static void select_disc_action(MixtapeUi *ui, int index)
{
    StringId action = disc_action(ui, index);
    switch (action) {
    case STR_PLAY:
    case STR_DISC_SHUFFLE:
    case STR_DISC_INTRO:
        load_mix(ui,
                 (uint8_t)(action == STR_DISC_SHUFFLE ? MIX_DISC_SHUFFLE_PLAY
                           : action == STR_DISC_INTRO ? MIX_DISC_INTRO_PLAY
                                                      : MIX_DISC_PLAY),
                 true);
        break;
    case STR_DISC_GAPS:
        ui->purpose = MIX_DISC_EDIT_GAPS;
        mixtape_mode(ui, MIXTAPE_DISC_GAPS);
        list_view_select(&ui->list, (ui->flags & MIX_DISC_PREGAP) != 0, ui->now_ms);
        break;
    case STR_DISC_FINALIZE:
        mixtape_mode(ui, MIXTAPE_CONFIRM_FINALIZE);
        break;
    case STR_DISC_DUPLICATE: {
        uint16_t slot = mixtape_free_slot(ui, true, false);
        if (slot != MIX_SLOT_COUNT) {
            ui->target_slot = (uint8_t)slot;
            load_mix(ui, MIX_DISC_COPY, false);
        }
        break;
    }
    case STR_RENAME:
        ui->renaming = true;
        mixtape_mode(ui, MIXTAPE_NAME);
        break;
    case STR_DELETE:
        mixtape_mode(ui, MIXTAPE_CONFIRM_DELETE);
        break;
    default:
        break;
    }
}

static ScreenAction select_action(MixtapeUi *ui, int index)
{
    if (mix_is_disc(ui->slot)) {
        select_disc_action(ui, index);
        return screen_action_none();
    }
    if (ui->side_minutes != 0 && index < 3) {
        Player *player = ui->config.player;
        if (index == 0 && player->cassette.active && player->cassette.slot == ui->slot &&
            player->cassette.generation == ui->store.entry.generation) {
            if (player->state != PLAYER_PLAYING) {
                player_toggle_pause(player);
            }
            return screen_action_push(ui->config.now_playing);
        }
        ui->selected_side = index == 2 ? 1 : 0;
        load_mix(ui, MIX_DISC_PLAY, true);
        return screen_action_none();
    }
    if (index == 1) {
        load_mix(ui, MIX_EDIT, false);
    } else if (index == 0 || index == 5) {
        load_mix(ui, MIX_DISC_PLAY, index == 0);
    } else if (index == 2) {
        ui->save_queue = true;
        ui->renaming = false;
        start_save(ui);
    } else if (index == 3) {
        ui->renaming = true;
        mixtape_mode(ui, MIXTAPE_NAME);
    } else if (index == MIX_ACTION_SAVE && ui->side_minutes == 0) {
        load_mix(ui, MIX_EXPORT_PLAYLIST, false);
    } else {
        mixtape_mode(ui, MIXTAPE_CONFIRM_DELETE);
    }
    return screen_action_none();
}

static void select_mix(MixtapeUi *ui, int row)
{
    ui->slot = ui->slots[row];
    MixEntry entry;
    if (!mixtape_store_read(&ui->store, ui->slot, &entry)) {
        return;
    }
    ui->store.entry = entry;
    name_copy(ui->name, entry.name);
    ui->side_minutes = entry.side_minutes;
    ui->side_a_count = entry.side_a_count;
    ui->flags = entry.flags;
    ui->selected_side = 0;
    ui->renaming = false;
    ui->save_queue = false;
    ui->purpose = MIX_DISC_PLAY;
    if (ui->adding && (mix_is_disc(ui->slot) || ui->side_minutes == 0)) {
        load_mix(ui, ui->side_minutes == 0 && !mix_is_disc(ui->slot) ? MIX_EDIT : MIX_DISC_PLAY,
                 false);
    } else {
        mixtape_mode(ui, ui->adding ? MIXTAPE_SIDE : MIXTAPE_ACTIONS);
    }
}

static ScreenAction select_row(void *context, int index)
{
    MixtapeUi *ui = context;
    if (ui->mode >= MIXTAPE_EDIT) {
        playlist_edit_select(ui, index);
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_ACTIONS) {
        return select_action(ui, index);
    }
    if (ui->mode == MIXTAPE_FORMAT) {
        ui->save_queue = false;
        if (new_slot(ui, index)) {
            mixtape_mode(ui, mix_is_disc(ui->slot) ? MIXTAPE_DISC_GAPS : MIXTAPE_NAME);
        }
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_SIDE) {
        ui->selected_side = (uint8_t)index;
        load_mix(ui, MIX_DISC_PLAY, false);
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_DISC_GAPS) {
        ui->flags = index == 0 ? 0 : MIX_DISC_PREGAP;
        if (ui->purpose == MIX_DISC_EDIT_GAPS) {
            load_mix(ui, MIX_DISC_EDIT_GAPS, false);
        } else {
            mixtape_mode(ui, MIXTAPE_NAME);
        }
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_CONFIRM_FINALIZE || ui->mode == MIXTAPE_CONFIRM_DELETE) {
        if (index == 0) {
            mixtape_mode(ui, MIXTAPE_ACTIONS);
        } else if (ui->mode == MIXTAPE_CONFIRM_FINALIZE) {
            load_mix(ui, MIX_DISC_BURN, false);
        } else if (mixtape_store_change(&ui->store, (MixtapeChange){.operation = MIXTAPE_DELETE,
                                                                    .slot = ui->slot})) {
            ui->stage = MIXTAPE_STORE;
        } else {
            mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_DELETE_FAILED));
        }
        return screen_action_none();
    }
    int head = index + MIX_HEAD_ROWS - list_prefix(ui);
    if (index == ui->count + list_prefix(ui) + (ui->mode == MIXTAPE_PICK)) {
        playlist_files_open(ui);
    } else if (ui->mode == MIXTAPE_PICK && ui->group && index == ui->count) {
        if (new_slot(ui, 0)) {
            mixtape_mode(ui, MIXTAPE_NAME);
        }
    } else if (head == MIX_HEAD_NEW || (ui->mode == MIXTAPE_PICK && index == ui->count)) {
        mixtape_mode(ui, MIXTAPE_FORMAT);
    } else if (head == MIX_HEAD_SAVE_QUEUE) {
        if (!ui->config.player->has_track) {
            mixtape_ui_message(ui, i18n_text(STR_NOTHING_IS_PLAYING));
        } else if (new_slot(ui, 0)) {
            ui->save_queue = true;
            mixtape_mode(ui, MIXTAPE_NAME);
        }
    } else if (head == MIX_HEAD_PLAYLISTS) {
        return screen_action_push(ui->config.open_playlists(ui->config.playlists_context));
    } else {
        select_mix(ui, index - list_prefix(ui));
    }
    return screen_action_none();
}

static void edit_name(MixtapeUi *ui, KeyEvent event)
{
    if (event.key == KEY_VOLUME_UP || event.key == KEY_VOLUME_DOWN) {
        int direction = event.key == KEY_VOLUME_UP ? 1 : -1;
        int count = (int)sizeof MIX_NAME_CHARACTERS - 1;
#if BOARD_INPUT_HAS_WHEEL
        list_view_at_edge = event.wheel && ui->character == 0 && direction < 0;
        if (list_view_at_edge) {
            return;
        }
#endif
        ui->character = (uint8_t)((ui->character + direction + count) % count);
        return;
    }
    const char *end = ui->name, *last = end;
    while (*end != 0) {
        last = end;
        (void)utf8_next(&end);
    }
    size_t length = (size_t)(end - ui->name);
    if (event.key == KEY_PLAY && event.gesture == KEY_GESTURE_LONG_PRESS) {
        while (length > 0 && ui->name[length - 1] == ' ') {
            ui->name[--length] = 0;
        }
        start_save(ui);
    } else if (event.key == KEY_PLAY && event.gesture == KEY_GESTURE_PRESS &&
               length + 1 < sizeof ui->name) {
        ui->name[length] = MIX_NAME_CHARACTERS[ui->character];
        ui->name[length + 1] = 0;
    } else if (event.key == KEY_MENU && event.gesture == KEY_GESTURE_PRESS) {
        ui->name[last - ui->name] = 0;
    }
}

static void back_to_parent(MixtapeUi *ui)
{
    uint8_t parent = ui->adding ? MIXTAPE_PICK : MIXTAPE_LIST;
    if (ui->mode == MIXTAPE_NAME && ui->renaming) {
        parent = MIXTAPE_ACTIONS;
    } else if (ui->mode == MIXTAPE_NAME && !ui->save_queue) {
        parent = mix_is_disc(ui->slot) ? MIXTAPE_DISC_GAPS : MIXTAPE_FORMAT;
    } else if (ui->mode == MIXTAPE_DISC_GAPS) {
        parent = ui->purpose == MIX_DISC_EDIT_GAPS ? MIXTAPE_ACTIONS : MIXTAPE_FORMAT;
    } else if (ui->mode == MIXTAPE_CONFIRM_DELETE || ui->mode == MIXTAPE_CONFIRM_FINALIZE) {
        parent = MIXTAPE_ACTIONS;
    }
    if (parent == MIXTAPE_ACTIONS) {
        MixEntry entry;
        if (mixtape_store_read(&ui->store, ui->slot, &entry)) {
            name_copy(ui->name, entry.name);
            ui->flags = entry.flags;
        } else {
            parent = MIXTAPE_LIST;
            mixtape_ui_message(ui, i18n_text(STR_MIXTAPES_READ_FAILED));
        }
    }
    ui->purpose = MIX_DISC_PLAY;
    mixtape_mode(ui, parent);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    MixtapeUi *ui = context;
    ui->now_ms = now_ms;
    if (mixtape_ui_busy(ui)) {
        if (event.key == KEY_BACK && event.gesture == KEY_GESTURE_PRESS) {
            mixtape_ui_cancel(ui);
        }
        return screen_action_none();
    }
    if (event.key == KEY_BACK && event.gesture == KEY_GESTURE_PRESS && ui->mode == MIXTAPE_PICK) {
        ui->adding = false;
        return screen_action_pop();
    }
    if (event.key == KEY_BACK && event.gesture == KEY_GESTURE_PRESS && ui->mode != MIXTAPE_LIST) {
        if (ui->mode >= MIXTAPE_EDIT || ui->purpose == MIX_EDIT) {
            playlist_edit_back(ui);
        } else if (ui->mode == MIXTAPE_NAME && ui->adding && ui->group) {
            mixtape_mode(ui, MIXTAPE_PICK);
        } else {
            back_to_parent(ui);
        }
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_NAME) {
        edit_name(ui, event);
        return screen_action_none();
    }
    if (ui->mode == MIXTAPE_LIST && event.key == KEY_MENU && event.gesture == KEY_GESTURE_PRESS &&
        ui->config.player != NULL && ui->config.player->has_track) {
        return screen_action_push(ui->config.now_playing);
    }
    ListSelection selection = {.select = select_row, .context = ui};
    ScreenAction action = list_navigation_handle(&ui->list, event, now_ms, selection);
    refresh_labels(ui);
    return action;
}

static void enter(void *context, uint32_t now_ms)
{
    MixtapeUi *ui = context;
    ui->now_ms = now_ms;
    if (!mixtape_ui_busy(ui)) {
        ui->purpose = MIX_DISC_PLAY;
        ui->group = ui->group_requested;
        ui->group_requested = false;
        ui->adding = ui->add_requested || ui->group;
        ui->add_requested = false;
        mixtape_mode(ui, ui->adding ? MIXTAPE_PICK : MIXTAPE_LIST);
        mixtape_ui_refresh(ui);
    }
}

static void update(void *context, uint32_t now_ms)
{
    MixtapeUi *ui = context;
    ui->now_ms = now_ms;
    mixtape_ui_step(ui, now_ms);
    refresh_labels(ui);
    if (mixtape_ui_busy(ui)) {
        wire_motion_run(ui->config.motion, ui, WIRE_SHAPE_CASSETTE, now_ms);
    } else {
        wire_motion_end(ui->config.motion, ui);
    }
}

Screen *mixtape_ui_init(MixtapeUi *ui, MixtapeUiConfig config)
{
    *ui = (MixtapeUi){.config = config, .rows_first = -1};
    ui->screen = (Screen){.title = i18n_text(STR_MIXTAPES),
                          .context = ui,
                          .keys = SCREEN_KEYS_ALL,
                          .stays_on_wake = true,
                          .enter = enter,
#if BOARD_INPUT_HAS_WHEEL
                          .wheel_back = true,
#endif
                          .handle_key = handle_key,
                          .update = update,
                          .draw = mixtape_draw};
    ui->model = (ListModel){.context = ui,
                            .count = row_count,
                            .label = row_label,
                            .detail = row_detail,
                            .opens = row_opens,
                            .detail_max_width = 0,
                            .wraps = true};
    list_view_init(&ui->list, &ui->model, config.theme, 0);
    mixtape_ui_refresh(ui);
    return &ui->screen;
}
