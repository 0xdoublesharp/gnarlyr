#include "playlist_draft.h"

#include "hal/audio.h"
#include "hal/system.h"

// Keep small edits in the views overlay. Larger drafts page through a private
// scratch file. No player queue or decoder memory is borrowed.
enum {
    PAGE_ROWS = 64
};
PlaylistDraft draft;
static PlaylistRow page[PAGE_ROWS];
static PathFile spill;
static uint16_t first;
static bool dirty;

void draft_reset(MixtapeUi *ui, bool external)
{
    draft = (PlaylistDraft){.external = external, .original = ui->slot};
    __builtin_memcpy(draft.title, ui->name, sizeof draft.title);
    first = 0;
    dirty = false;
    spill = (PathFile){.path = "/" FIRMWARE_DATA_DIRECTORY "/pl-edit.tmp"};
}

static bool load_page(uint16_t index)
{
    uint16_t base = (uint16_t)(index & ~(PAGE_ROWS - 1u));
    if (first == base) {
        return true;
    }
    hal_audio_service();
    if (dirty) {
        uint32_t size = (first + PAGE_ROWS) * sizeof(PlaylistRow);
        if (size > spill.size) {
            size = (size + 4095u) & ~4095u;
            if (!path_file_prepare(&spill, size) &&
                (spill.size == 0 || hal_file_grow(spill.path, size) != HAL_RESERVE_CREATED)) {
                return false;
            }
            spill.size = size;
        }
        if (!path_file_write(&spill, first * sizeof(PlaylistRow), page, sizeof page)) {
            return false;
        }
    }
    dirty = false;
    first = base;
    if (base < draft.count &&
        !path_file_read(&spill, base * sizeof(PlaylistRow), page, sizeof page)) {
        first = UINT16_MAX;
        return false;
    }
    return true;
}

static bool put(uint16_t index, PlaylistRow row)
{
    if (!load_page(index)) {
        return false;
    }
    page[index - first] = row;
    dirty = true;
    return true;
}

bool draft_push(PlaylistRow row)
{
    if (draft.count == UINT16_MAX || !put(draft.count, row)) {
        return false;
    }
    draft.count++;
    return true;
}

bool draft_get(uint16_t index, PlaylistRow *row)
{
    if (index >= draft.count || !load_page(index)) {
        return false;
    }
    *row = page[index - first];
    return true;
}

bool draft_change(uint16_t index, int direction)
{
    PlaylistRow row, other;
    if (!draft_get(index, &row)) {
        return false;
    }
    if (direction != 0) {
        uint16_t target = (uint16_t)(index + direction);
        if (target >= draft.count) {
            return true;
        }
        if (!draft_get(target, &other) || !put(index, other) || !put(target, row)) {
            return false;
        }
        draft.selected = target;
    } else {
        for (uint16_t i = index; i + 1u < draft.count; i++) {
            if (!draft_get((uint16_t)(i + 1), &other) || !put(i, other)) {
                return false;
            }
        }
        draft.count--;
    }
    draft.dirty = true;
    return true;
}

static bool add_tracks(const Library *library, BrowseQuery query)
{
    uint32_t count = browse_count(library, query);
    for (uint32_t i = 0; i < count; i++) {
        hal_audio_service();
        BrowseItem item;
        if (!browse_item(library, query, i, &item) || item.kind != BROWSE_ITEM_TRACK ||
            !draft_push((PlaylistRow){UINT32_MAX, item.index})) {
            return false;
        }
    }
    return true;
}

bool draft_add_selection(MixtapeUi *ui)
{
    if (!ui->group) {
        return draft_push((PlaylistRow){UINT32_MAX, ui->add_track});
    }
    const Library *library = ui->config.player->library;
    BrowseQuery query = ui->group_query;
    uint16_t before = draft.count;
    if (query.kind == BROWSE_GROUP_ALBUMS) {
        uint32_t count = browse_count(library, query);
        for (uint32_t i = 0; i < count; i++) {
            BrowseItem item;
            BrowseQuery child;
            if (!browse_item(library, query, i, &item) || item.kind != BROWSE_ITEM_ALBUM ||
                !browse_child(query, item, &child) || !add_tracks(library, child)) {
                return false;
            }
        }
    } else if (!add_tracks(library, query)) {
        return false;
    }
    return draft.count > before;
}

bool draft_identity(const MixtapeUi *ui, PlaylistRow row, MixIdentity *identity)
{
    if (row.offset == UINT32_MAX) {
        return mix_identity_read(ui->config.player->library, (uint16_t)row.length, identity) ==
               STORE_READY;
    }
    MixTapeCursor cursor = {.tape = &ui->append_tape, .offset = row.offset};
    return mix_tape_next(&cursor, identity) == STORE_READY;
}
