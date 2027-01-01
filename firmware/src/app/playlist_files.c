#include "playlist_draft.h"

#include "core/drive_path.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/system.h"
#include "library/playlist_reader.h"

// Keep the real directory and filename. Library titles are not unique and
// cannot safely identify the file to replace.
static char path[HAL_NAME_CAPACITY];
static unsigned folder;
static int entries;
static uint32_t prefix, suffix, fingerprint, size;
static uint8_t buffer[512];

static bool matches(const char *a, const char *b)
{
    while (*a && *b && (*a | 32) == (*b | 32)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

static bool playlist(const char *name)
{
    const char *ext = name;
    for (const char *p = name; *p; p++) {
        if (*p == '.') {
            ext = p;
        }
    }
    return matches(ext, ".m3u") || matches(ext, ".m3u8");
}

static bool internal_row(void)
{
    return folder == 1 && hal_file_combined();
}

static int listing(int wanted, HalDirEntry *entry, MixtapeUi *ui)
{
    int count = 0;
    HalDir dir;
    if (!hal_dir_open(&dir, path)) {
        return -1;
    }
    while (hal_dir_next(&dir, entry)) {
        hal_audio_service();
        if (entry->hidden || entry->name[0] == '.' ||
            (!entry->directory && !playlist(entry->name))) {
            continue;
        }
        if (ui && count >= ui->rows_first) {
            int row = count - ui->rows_first;
            if (row >= MIXTAPE_VISIBLE_ROWS) {
                break;
            }
            StringBuilder b = string_builder_make(ui->labels[row], MIX_NAME_BYTES);
            string_builder_append(&b, entry->name);
            if (entry->directory) {
                string_builder_append_char(&b, '/');
            }
            if (b.overflowed) {
                ui->labels[row][0] = 0;
            }
        }
        if (count++ == wanted) {
            break;
        }
    }
    bool failed = dir.failed;
    hal_dir_close(&dir);
    return failed ? -1 : count;
}

static void show_folder(MixtapeUi *ui)
{
    HalDirEntry entry;
    path[folder] = 0;
    entries = listing(-1, &entry, NULL);
    if (entries < 0) {
        entries = 0;
        mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_READ_FAILED));
    }
    mixtape_mode(ui, MIXTAPE_FILES);
    ui->screen.title = i18n_text(STR_PLAYLIST_FILES);
}

void playlist_files_open(MixtapeUi *ui)
{
    path[0] = '/';
    folder = 1;
    show_folder(ui);
}

void playlist_file_back(MixtapeUi *ui)
{
    if (ui->mode == MIXTAPE_FILES) {
        if (folder <= 1) {
            mixtape_mode(ui, ui->adding ? MIXTAPE_PICK : MIXTAPE_LIST);
            return;
        }
        while (folder > 1 && path[--folder] != '/') {
        }
    }
    show_folder(ui);
}

void playlist_file_rows(MixtapeUi *ui)
{
    HalDirEntry entry;
    for (int row = 0; row < MIXTAPE_VISIBLE_ROWS; row++) {
        ui->labels[row][0] = 0;
    }
    (void)listing(-1, &entry, ui);
}

int playlist_file_count(void)
{
    return entries + internal_row();
}

const char *playlist_file_name(int index)
{
    static HalDirEntry entry;
    if (index == entries && internal_row()) {
        return i18n_text(STR_FOLDER_INTERNAL);
    }
    if (listing(index, &entry, NULL) != index + 1) {
        return "";
    }
    if (entry.directory) {
        unsigned n = 0;
        while (entry.name[n]) {
            n++;
        }
        if (n + 1 < sizeof entry.name) {
            entry.name[n] = '/';
            entry.name[n + 1] = 0;
        }
    }
    return entry.name;
}

static uint32_t digest(uint32_t value, uint8_t byte)
{
    return (value ^ byte) * 16777619u;
}

// Keep each path together with its comments, EXTINF and cue directives.
// Never resolve paths through the library. Absent media must survive a save.
static bool scan(HalFile file, bool verify)
{
    uint32_t hash = 2166136261u, start = 0, line = 0;
    bool comment = false, content = false;
    if (!verify) {
        prefix = 0;
    }
    for (uint32_t at = 0; at < file.size;) {
        hal_audio_service();
        hal_system_keep_alive();
        uint32_t n = file.size - at;
        if (n > sizeof buffer) {
            n = sizeof buffer;
        }
        if (!hal_file_read(file, at, buffer, n)) {
            return false;
        }
        if (!at && !verify) {
            if (n >= 3 && buffer[0] == 0xef && buffer[1] == 0xbb && buffer[2] == 0xbf) {
                prefix = 3;
            }
            if (n >= prefix + 7 && __builtin_memcmp(buffer + prefix, PLAYLIST_HEADER, 7) == 0) {
                while (prefix < n && buffer[prefix] != '\n') {
                    prefix++;
                }
                if (prefix == n) {
                    return false;
                }
                prefix++;
            }
            start = line = prefix;
        }
        for (uint32_t i = 0; i < n; i++) {
            uint8_t c = buffer[i];
            if (!c) {
                return false;
            }
            hash = digest(hash, c);
            if (verify || at + i < line) {
                continue;
            }
            if (!content && c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                content = true;
                comment = c == '#';
            }
            if (c == '\n' || at + i + 1 == file.size) {
                line = at + i + 1;
                if (content && !comment) {
                    if (!draft_push((PlaylistRow){start, line - start})) {
                        return false;
                    }
                    start = line;
                }
                content = false;
            }
        }
        at += n;
    }
    if (verify) {
        return file.size == size && fingerprint == hash;
    }
    fingerprint = hash;
    size = file.size;
    suffix = start;
    return true;
}

static bool open_file(MixtapeUi *ui, const char *name)
{
    HalFile file;
    if (!hal_file_open(&file, path)) {
        return false;
    }
    StringBuilder title = string_builder_make(ui->name, sizeof ui->name);
    string_builder_append(&title, name);
    draft_reset(ui, true);
    bool ok = scan(file, false);
    hal_file_close(&file);
    if (!ok || (ui->adding && !draft_add_selection(ui))) {
        return false;
    }
    draft.dirty = ui->adding;
    ui->purpose = MIX_EDIT;
    mixtape_mode(ui, MIXTAPE_EDIT);
    return true;
}

void playlist_file_select(MixtapeUi *ui, int index)
{
    HalDirEntry entry;
    if (!folder) {
        return;
    }
    if (index == entries && internal_row()) {
        path[1] = DRIVE_PATH_INTERNAL;
        folder = 2;
        show_folder(ui);
        return;
    }
    if (listing(index, &entry, NULL) != index + 1) {
        return;
    }
    StringBuilder b = string_builder_make(path + folder, sizeof path - folder);
    if (folder > 1) {
        string_builder_append_char(&b, '/');
    }
    string_builder_append(&b, entry.name);
    if (!b.overflowed && entry.directory) {
        folder += (unsigned)b.length;
        show_folder(ui);
    } else if (b.overflowed || !open_file(ui, entry.name)) {
        path[folder] = 0;
        mixtape_ui_message(ui, i18n_text(STR_MIXTAPE_OPEN_FAILED));
    }
}

bool playlist_file_label(PlaylistRow row, char *label)
{
    uint32_t n = row.length < MIX_PATH_BYTES - 1 ? row.length : MIX_PATH_BYTES - 1;
    PathFile source = {.path = path};
    if (!path_file_read(&source, row.offset + row.length - n, label, n)) {
        return false;
    }
    while (n && (label[n - 1] == '\r' || label[n - 1] == '\n')) {
        n--;
    }
    label[n] = 0;
    while (n && label[n - 1] != '\n' && label[n - 1] != '/' && label[n - 1] != '\\') {
        n--;
    }
    if (n) {
        unsigned i = 0;
        while ((label[i] = label[n + i]) != 0) {
            i++;
        }
    }
    return true;
}

typedef struct Output {
    HalFile file;
    uint32_t bytes;
    bool writing;
    bool newline;
} Output;

static bool emit(Output *out, const void *bytes, uint32_t length)
{
    if (UINT32_MAX - out->bytes < length) {
        return false;
    }
    if (out->writing && !hal_file_write_open(out->file, out->bytes, bytes, length)) {
        return false;
    }
    if (length) {
        out->newline = ((const char *)bytes)[length - 1] == '\n';
    }
    out->bytes += length;
    return true;
}

static bool copy_bytes(Output *out, HalFile file, uint32_t at, uint32_t length)
{
    while (length) {
        hal_audio_service();
        uint32_t n = length < sizeof buffer ? length : sizeof buffer;
        if (!hal_file_read(file, at, buffer, n) || !emit(out, buffer, n)) {
            return false;
        }
        length -= n;
        at += n;
    }
    return true;
}

static bool add_path(MixtapeUi *ui, Output *out, PlaylistRow row)
{
    MixIdentity track;
    if (!draft_identity(ui, row, &track)) {
        return false;
    }
    bool internal = track.path[0] == DRIVE_PATH_INTERNAL && track.path[1] == '/';
    if (internal != (path[1] == DRIVE_PATH_INTERNAL)) {
        return false;
    }
    StringBuilder b = string_builder_make((char *)buffer, sizeof buffer);
    if (track.start_ms || track.end_ms) {
        string_builder_append(&b, PLAYLIST_START_DIRECTIVE);
        string_builder_append_unsigned(&b, track.start_ms);
        string_builder_append_char(&b, '\n');
    }
    string_builder_append_char(&b, '/');
    string_builder_append(&b, track.path + (internal ? 2 : 0));
    string_builder_append_char(&b, '\n');
    return !b.overflowed && emit(out, buffer, (uint32_t)b.length);
}

static bool render(MixtapeUi *ui, HalFile file, Output *out)
{
    if (!copy_bytes(out, file, 0, prefix)) {
        return false;
    }
    out->newline = true;
    for (uint16_t i = 0; i < draft.count; i++) {
        hal_audio_service();
        hal_system_keep_alive();
        PlaylistRow row;
        if (!draft_get(i, &row) || (!out->newline && !emit(out, "\n", 1))) {
            return false;
        }
        if (row.offset == UINT32_MAX) {
            if (!add_path(ui, out, row)) {
                return false;
            }
        } else if (!copy_bytes(out, file, row.offset, row.length)) {
            return false;
        }
    }
    if (suffix < size && !out->newline && !emit(out, "\n", 1)) {
        return false;
    }
    if (!copy_bytes(out, file, suffix, size - suffix)) {
        return false;
    }
    return out->bytes || emit(out, PLAYLIST_HEADER, sizeof PLAYLIST_HEADER - 1);
}

bool playlist_file_save(MixtapeUi *ui, bool copy)
{
    char target[HAL_NAME_CAPACITY];
    const char *destination = path;
    if (copy) {
        __builtin_memcpy(target, path, folder);
        StringBuilder b = string_builder_make(target + folder, sizeof target - folder);
        if (folder > 1) {
            string_builder_append_char(&b, '/');
        }
        string_builder_append(&b, ui->name);
        string_builder_append(&b, ".m3u8");
        if (b.overflowed || ui->name[0] == '.') {
            return false;
        }
        destination = target;
    }
    HalFile file;
    if (!hal_file_open(&file, path)) {
        return false;
    }
    Output out = {.file.handle = -1};
    bool ok = scan(file, true) && render(ui, file, &out);
    uint32_t bytes = out.bytes;
    if (ok) {
        ok = hal_file_stage(&out.file, destination, bytes,
                            copy ? HAL_STAGE_OPEN : HAL_STAGE_OPEN_REPLACE) == HAL_RESERVE_CREATED;
    }
    if (ok) {
        out.writing = true;
        out.bytes = 0;
        ok = render(ui, file, &out) && out.bytes == bytes;
    }
    hal_file_close(&file);
    if (ok) {
        ok = hal_file_stage(&out.file, destination, 0,
                            copy ? HAL_STAGE_COMMIT_CREATE : HAL_STAGE_COMMIT_REPLACE) ==
             HAL_RESERVE_CREATED;
    }
    if (!ok && out.file.handle >= 0) {
        (void)hal_file_stage(&out.file, NULL, 0, HAL_STAGE_DISCARD);
    }
    return ok;
}
