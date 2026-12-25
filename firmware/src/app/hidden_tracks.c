#include "hidden_tracks.h"

#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hidden_tracks_io.h"
#include "music_check.h"
#include "player_private.h"

enum {
    SERVICE_EVERY = 1024,
    NO_POSITION = 0xFFFF
};

static bool read_bytes(uint32_t offset, void *bytes, uint32_t length)
{
    HalFile file;
    if (!hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        return false;
    }
    bool read = hal_file_read(file, offset, bytes, length);
    hal_file_close(&file);
    return read;
}

static bool read_header(HiddenTracksHead *head)
{
    HalFile file;
    if (!hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        return false;
    }
    bool read = hidden_header(file, head);
    hal_file_close(&file);
    return read;
}

uint16_t hidden_tracks_read_head(HiddenTracksHead *head)
{
    return read_header(head) ? head->records : 0;
}

bool hidden_tracks_read(uint16_t record, MixIdentity *identity)
{
    uint8_t bytes[HIDDEN_TRACKS_RECORD_BYTES];
    return read_bytes(hidden_offset(record), bytes, sizeof bytes) &&
           mix_identity_decode(bytes, sizeof bytes, identity) != 0;
}

bool hidden_tracks_write(uint16_t record, const MixIdentity *identity)
{
    uint8_t bytes[HIDDEN_TRACKS_RECORD_BYTES] = {0};
    return mix_identity_encode(identity, bytes) != 0 &&
           hal_file_write_at(HIDDEN_TRACKS_PATH, hidden_offset(record), bytes, sizeof bytes);
}

bool hidden_tracks_prepare(HiddenTracks tracks, HiddenTracksHead *head)
{
    LibraryStore *store = tracks.store;
    if (store == NULL || !store->available) {
        return false;
    }
    HalReserveResult reserved = hal_file_reserve(HIDDEN_TRACKS_PATH, HIDDEN_TRACKS_FILE_BYTES);
    if (reserved == HAL_RESERVE_CREATED) {
        *head = (HiddenTracksHead){0};
    } else if (reserved != HAL_RESERVE_EXISTS || !read_header(head)) {
        return false;
    }
    uint32_t fingerprint = library_fingerprint(&store->library);
    if (store->library.hidden != NULL) {
        head->set = store->hidden;
    } else if (head->fingerprint != fingerprint) {
        head->set.count = 0;
    }
    head->magic = HIDDEN_TRACKS_MAGIC;
    head->fingerprint = fingerprint;
    return true;
}

bool hidden_tracks_save(HiddenTracks tracks, HiddenTracksHead *head)
{
    LibraryStore *store = tracks.store;
    HiddenPage page = {.head = *head};
    if (!hal_file_write_at(HIDDEN_TRACKS_PATH, 0, &page, sizeof page)) {
        return false;
    }
    store->hidden = head->set;
    store->library.hidden = &store->hidden;
    return true;
}

static uint16_t title_of(const Library *library, uint16_t track)
{
    uint32_t count = library_count(library, LIBRARY_TITLE_ORDER);
    for (uint32_t position = 0; position < count; position++) {
        uint16_t value = 0;
        if (position % SERVICE_EVERY == 0) {
            hal_audio_service();
        }
        if (library_read_index(library, LIBRARY_TITLE_ORDER, position, &value) && value == track) {
            return (uint16_t)position;
        }
    }
    return NO_POSITION;
}

static bool sheet_lists(const Library *library, uint16_t folder, uint16_t track)
{
    LibraryFolder record;
    if (!library_read_folder(library, folder, &record) ||
        (record.flags & LIBRARY_FOLDER_SHEET) == 0) {
        return false;
    }
    for (uint32_t link = 0; link < record.track_count; link++) {
        uint16_t value = 0;
        if (library_read_index(library, LIBRARY_LINKS,
                               record.first_link + record.subfolder_count + link, &value) &&
            value == track) {
            return true;
        }
    }
    return false;
}

uint16_t hidden_tracks_folder(const Library *library, uint16_t track)
{
    LibraryTrack record;
    LibraryFolder holder;
    if (!library_read_track(library, track, &record) ||
        !library_read_folder(library, record.folder, &holder)) {
        return LIBRARY_NONE;
    }
    for (uint32_t index = 0; index < holder.subfolder_count; index++) {
        uint16_t sheet = 0;
        if (library_read_index(library, LIBRARY_LINKS, holder.first_link + index, &sheet) &&
            sheet_lists(library, sheet, track)) {
            return sheet;
        }
    }
    return record.folder;
}

void hidden_tracks_exclude(HiddenTracks tracks, LibraryHidden *set, uint16_t track)
{
    const Library *library = &tracks.store->library;
    if (set->count >= LIBRARY_HIDDEN_CAPACITY) {
        return;
    }
    for (uint16_t index = 0; index < set->count; index++) {
        if (set->tracks[index] == track) {
            return;
        }
    }
    uint16_t title = title_of(library, track);
    uint16_t at = set->count;
    for (; at > 0 && set->titles[at - 1] > title; at--) {
        set->titles[at] = set->titles[at - 1];
    }
    set->titles[at] = title;
    set->tracks[set->count] = track;
    set->folders[set->count++] = hidden_tracks_folder(library, track);
}

static void include_at(HiddenTracks tracks, LibraryHidden *set, uint16_t index)
{
    uint16_t title = title_of(&tracks.store->library, set->tracks[index]);
    set->count--;
    set->tracks[index] = set->tracks[set->count];
    set->folders[index] = set->folders[set->count];
    bool found = false;
    for (uint16_t at = 0; at < set->count; at++) {
        found = found || set->titles[at] == title;
        if (found) {
            set->titles[at] = set->titles[at + 1];
        }
    }
}

void hidden_tracks_include(HiddenTracks tracks, LibraryHidden *set, uint16_t track)
{
    for (uint16_t index = 0; index < set->count; index++) {
        if (set->tracks[index] == track) {
            include_at(tracks, set, index);
            return;
        }
    }
}

uint16_t hidden_tracks_anchor(const Player *player)
{
    uint16_t anchor = player->track;
    (void)play_queue_track_at(&player->queue, player->queue.cursor, &anchor);
    return anchor;
}

void hidden_tracks_replan(Player *player, uint16_t anchor)
{
    player_queue_cancel(player);
    if (!player->has_track) {
        return;
    }
    if (player->queue.stored_order == NULL && player->queue.count != 0) {
        PlayQueuePlan plan = player->queue.plan;
        plan.anchor_track = anchor;
        (void)play_queue_build(&player->queue, player->library, plan);
    }
    player_requeue(player);
    (void)player_save(player);
}

static HiddenResult release(HiddenTracks tracks, LibraryHidden *set, const MixIdentity *identity)
{
    for (uint16_t index = 0; index < set->count; index++) {
        MixIdentity listed;
        if (mix_identity_read(&tracks.store->library, set->tracks[index], &listed) != STORE_READY) {
            return HIDDEN_FAILED;
        }
        if (mix_identity_equal(&listed, identity)) {
            include_at(tracks, set, index);
            return HIDDEN_DONE;
        }
    }
    return HIDDEN_REFUSED;
}

static bool compact(HalFile file, uint16_t record, uint16_t last)
{
    uint8_t bytes[HIDDEN_TRACKS_RECORD_BYTES];
    if (!hal_file_read(file, hidden_offset(record), bytes, sizeof bytes) ||
        !hal_file_write_open(file, sizeof(HiddenPage), bytes, sizeof bytes)) {
        return false;
    }
    HiddenUndo undo = {.magic = HIDDEN_UNDO_MAGIC, .first = record};
    for (undo.last = record; undo.last < last; undo.last++) {
        if (!hidden_progress(file, &undo) ||
            !hidden_move(file, hidden_offset((uint16_t)(undo.last + 1)), undo.last)) {
            return false;
        }
    }
    return true;
}

static bool forget_record(HiddenTracksHead *head, uint16_t record)
{
    if (--head->records == record) {
        return true;
    }
    HalFile file;
    if (!hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        return false;
    }
    bool moved = compact(file, record, head->records);
    hal_file_close(&file);
    return moved;
}

static void ask_for_rescan(void)
{
    static const uint8_t unknown[sizeof(uint32_t)] = {0};
    (void)hal_file_write_at(MUSIC_CHECK_PATH, 0, unknown, sizeof unknown);
}

HiddenResult hidden_tracks_unhide(HiddenTracks tracks, uint16_t record)
{
    HiddenTracksHead head;
    MixIdentity identity;
    if (!hidden_tracks_prepare(tracks, &head) || record >= head.records ||
        !hidden_tracks_read(record, &identity)) {
        return HIDDEN_FAILED;
    }
    uint16_t anchor = hidden_tracks_anchor(tracks.player);
    HiddenResult shown = release(tracks, &head.set, &identity);
    if (shown == HIDDEN_FAILED || !forget_record(&head, record) ||
        !hidden_tracks_save(tracks, &head)) {
        return HIDDEN_FAILED;
    }
    if (shown == HIDDEN_REFUSED) {
        ask_for_rescan();
        return HIDDEN_REFUSED;
    }
    hidden_tracks_replan(tracks.player, anchor);
    return HIDDEN_DONE;
}

void hidden_tracks_file_name(const char *path, char *name, size_t capacity)
{
    const char *start = path;
    for (const char *at = path; *at != 0; at++) {
        start = *at == '/' ? at + 1 : start;
    }
    StringBuilder builder = string_builder_make(name, capacity);
    string_builder_append(&builder, start);
}
