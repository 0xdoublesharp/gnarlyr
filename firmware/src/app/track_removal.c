#include "track_removal.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "music_check.h"

enum {
    ROOTED_PATH_BYTES = MIX_PATH_BYTES + 1
};

bool track_removal_path_allowed(const char *path)
{
    bool start = true;
    if (path == NULL || path[0] == 0) {
        return false;
    }
    for (const char *at = path; *at != 0; at++) {
        if (*at == '\\' || *at == ':' || (start && (*at == '.' || *at == '/'))) {
            return false;
        }
        start = *at == '/';
    }
    return !start;
}

static bool load_song_before(Player *player)
{
    PlayQueueCursor before = player->queue.cursor;
    bool found = player->from_up_next || play_queue_neighbor(&player->queue, -1, false, &before);
    player->state = PLAYER_PAUSED;
    return found && player_jump_to_queue(player, before);
}

static void unload(Player *player)
{
    player->queue = (PlayQueue){.library = player->library};
    player->cassette = (CassetteState){0};
    player->from_up_next = false;
    player->has_track = false;
    player->state = PLAYER_IDLE;
}

static void leave_track(Player *player, uint16_t track)
{
    player_catch_up(player);
    if (!player->has_track || player->track != track || player->cassette.flip) {
        return;
    }
    player->state = player->state == PLAYER_PLAYING ? PLAYER_PLAYING : PLAYER_PAUSED;
    player->spoken = false;
    player_skip(player, 1);
    if (player->track != track) {
        return;
    }
    player_release_output(player);
    hal_audio_release();
    if (!load_song_before(player)) {
        unload(player);
    }
}

static void drop_up_next(Player *player, uint16_t track)
{
    UpNext *up_next = &player->up_next;
    uint16_t kept = 0;
    for (uint16_t index = 0; index < up_next->count; index++) {
        if (up_next->tracks[index] != track) {
            up_next->tracks[kept++] = up_next->tracks[index];
        }
    }
    player->up_next_revision += kept != up_next->count ? 1u : 0u;
    up_next->count = kept;
}

static HiddenResult publish(HiddenTracks tracks, HiddenTracksHead *head, uint16_t track)
{
    Player *player = tracks.player;
    if (!library_hidden(&tracks.store->library, track) &&
        tracks.store->hidden.count >= LIBRARY_HIDDEN_CAPACITY) {
        return HIDDEN_RESCAN_FIRST;
    }
    leave_track(player, track);
    uint16_t anchor = hidden_tracks_anchor(player);
    hidden_tracks_exclude(tracks, track);
    if (!hidden_tracks_save(tracks, head)) {
        hidden_tracks_include(tracks, track);
        return HIDDEN_FAILED;
    }
    drop_up_next(player, track);
    hidden_tracks_replan(player, anchor);
    return HIDDEN_DONE;
}

HiddenResult track_removal_hide(HiddenTracks tracks, uint16_t track)
{
    HiddenTracksHead head;
    MixIdentity identity;
    if (mix_identity_read(&tracks.store->library, track, &identity) != STORE_READY ||
        !hidden_tracks_prepare(tracks, &head)) {
        return HIDDEN_FAILED;
    }
    if (head.records >= HIDDEN_TRACKS_RECORDS) {
        return HIDDEN_FULL;
    }
    if (!hidden_tracks_write(head.records, &identity)) {
        return HIDDEN_FAILED;
    }
    head.records++;
    return publish(tracks, &head, track);
}

static bool deletable(const MixIdentity *identity)
{
    return identity->start_ms == 0 && identity->end_ms == 0 &&
           track_removal_path_allowed(identity->path);
}

static HiddenResult read_deletable(HiddenTracks tracks, uint16_t track, MixIdentity *identity)
{
    if (mix_identity_read(&tracks.store->library, track, identity) != STORE_READY) {
        return HIDDEN_FAILED;
    }
    return deletable(identity) ? HIDDEN_DONE : HIDDEN_REFUSED;
}

HiddenResult track_removal_delete(HiddenTracks tracks, uint16_t track)
{
    HiddenTracksHead head;
    MixIdentity identity;
    char path[ROOTED_PATH_BYTES];
    HiddenResult result = read_deletable(tracks, track, &identity);
    if (result != HIDDEN_DONE) {
        return result;
    }
    if (!hidden_tracks_prepare(tracks, &head)) {
        return HIDDEN_FAILED;
    }
    StringBuilder builder = string_builder_make(path, sizeof path);
    string_builder_append_char(&builder, '/');
    string_builder_append(&builder, identity.path);
    result = publish(tracks, &head, track);
    if (result == HIDDEN_DONE && !hal_file_remove(path)) {
        uint16_t anchor = hidden_tracks_anchor(tracks.player);
        hidden_tracks_include(tracks, track);
        (void)hidden_tracks_save(tracks, &head);
        hidden_tracks_replan(tracks.player, anchor);
        result = HIDDEN_FAILED;
    }
    if (result == HIDDEN_DONE) {
        music_check_note_change(identity.path);
    }
    return result;
}

static void tell(const TrackRemoval *removal, StringId text)
{
    if (removal->toast != NULL) {
        toast_show(removal->toast, i18n_text(text), hal_clock_milliseconds());
    }
}

static const StringId HIDE_TEXT[] = {STR_TRACK_HIDDEN, STR_HIDDEN_FULL, STR_HIDE_FAILED,
                                     STR_HIDE_FAILED, STR_RESCAN_FIRST};
static const StringId DELETE_TEXT[] = {STR_FILE_DELETED, STR_HIDDEN_FULL, STR_DELETE_PART_REFUSED,
                                       STR_DELETE_FILE_FAILED, STR_RESCAN_FIRST};

static ScreenAction answer_delete(void *context, int index)
{
    TrackQuestion *question = context;
    const TrackRemoval *removal = &question->removal;
    if (index == CONFIRM_CANCEL) {
        MenuScreen *menu = &removal->actions->menu;
        list_view_select(&menu->list, menu->config.item_count - 2, hal_clock_milliseconds());
        return screen_action_replace(&menu->screen);
    }
    tell(removal, DELETE_TEXT[track_removal_delete(removal->tracks, question->track)]);
    return screen_action_pop();
}

static bool names_only_the_file(const char *title, const char *file)
{
    size_t stem = 0;
    size_t length = 0;
    for (; file[length] != 0; length++) {
        stem = file[length] == '.' ? length : stem;
    }
    stem = stem == 0 ? length : stem;
    size_t title_length = 0;
    while (title[title_length] != 0) {
        title_length++;
    }
    if (title_length == 0 || title_length > stem) {
        return title_length == 0;
    }
    const char *tail = file + stem - title_length;
    for (size_t index = 0; index < title_length; index++) {
        if (tail[index] != title[index]) {
            return false;
        }
    }
    return true;
}

static ConfirmConfig delete_question(const TrackRemoval *removal, const char *file)
{
    const char *title = removal->actions != NULL ? removal->actions->title : "";
    bool once = names_only_the_file(title, file);
    return (ConfirmConfig){.title = i18n_text(STR_DELETE_FILE_QUESTION),
                           .subject = once ? file : title,
                           .sections = {{NULL, once ? i18n_text(STR_DELETE_FILE_NOTE) : file},
                                        {NULL, once ? NULL : i18n_text(STR_DELETE_FILE_NOTE)}},
                           .choices = {i18n_text(STR_CANCEL), i18n_text(STR_DELETE_FILE)},
                           .choice_count = 2,
                           .first_danger = 1,
                           .theme = removal->theme};
}

static Screen *ask_delete(const TrackRemoval *removal, uint16_t track)
{
    TrackQuestion *question = removal->question;
    MixIdentity identity;
    HiddenResult result = read_deletable(removal->tracks, track, &identity);
    if (result != HIDDEN_DONE) {
        tell(removal, DELETE_TEXT[result]);
        return NULL;
    }
    hidden_tracks_file_name(identity.path, question->file, sizeof question->file);
    question->removal = *removal;
    question->track = track;
    ConfirmConfig config = delete_question(removal, question->file);
    config.choose = answer_delete;
    config.context = question;
    return confirm_screen_init(&question->confirm, config);
}

Screen *track_removal_manage(TrackRemoval removal, uint16_t track, SongManage manage)
{
    switch (manage) {
    case SONG_MANAGE_HIDE:
        tell(&removal, HIDE_TEXT[track_removal_hide(removal.tracks, track)]);
        return NULL;
    case SONG_MANAGE_ASK:
        return ask_delete(&removal, track);
    case SONG_MANAGE_DELETE:
        tell(&removal, DELETE_TEXT[track_removal_delete(removal.tracks, track)]);
        return NULL;
    case SONG_MANAGE_TAPE:
    case SONG_MANAGE_FAVORITE:
        break;
    }
    return NULL;
}
