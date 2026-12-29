#include "sim_storage.h"

#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "core/drive_path.h"
#include "hal/storage.h"
#include "playback/listening_export.h"

enum {
    OPEN_FILE_CAPACITY = 9,
    OPEN_DIR_CAPACITY = HAL_OPEN_DIRS,
    PATH_CAPACITY = 1024
};

static const char SYSTEM_PREFIX[] = "/" FIRMWARE_DATA_DIRECTORY "/";

typedef struct SimStorage {
    const char *card_directory;
    const char *system_directory;
    const char *internal_directory;
    FILE *files[OPEN_FILE_CAPACITY];
    char file_paths[OPEN_FILE_CAPACITY][PATH_CAPACITY];
    bool staged[OPEN_FILE_CAPACITY];
    DIR *dirs[OPEN_DIR_CAPACITY];
    char dir_paths[OPEN_DIR_CAPACITY][PATH_CAPACITY];
    char listed_names[OPEN_DIR_CAPACITY][PATH_CAPACITY];
    bool listed_directories[OPEN_DIR_CAPACITY];
    int listed_slot;
} SimStorage;

static SimStorage storage;

void sim_storage_configure(const char *card_directory, const char *system_directory)
{
    storage.card_directory = card_directory;
    storage.system_directory = system_directory;
}

void sim_storage_configure_internal(const char *internal_directory)
{
    storage.internal_directory = internal_directory;
}

static bool internal_host_path(const char *path, char *buffer, size_t capacity)
{
    int written = storage.internal_directory == NULL
                      ? -1
                      : snprintf(buffer, capacity, "%s%s", storage.internal_directory, path);
    return written > 0 && (size_t)written < capacity;
}

bool sim_storage_host_path(const char *path, char *buffer, size_t capacity)
{
    const char *internal = drive_path_internal(path);
    if (internal != NULL) {
        return internal_host_path(internal, buffer, capacity);
    }
    size_t prefix_length = sizeof SYSTEM_PREFIX - 1;
    static const char themes[] = "/" FIRMWARE_DATA_DIRECTORY "/themes";
    if (storage.card_directory != NULL && strncmp(path, themes, sizeof themes - 1) == 0 &&
        (path[sizeof themes - 1] == '/' || path[sizeof themes - 1] == '\0')) {
        int result = snprintf(buffer, capacity, "%s%s", storage.card_directory, path);
        return result > 0 && (size_t)result < capacity;
    }
    int written = -1;
    if (storage.system_directory != NULL && strncmp(path, SYSTEM_PREFIX, prefix_length) == 0) {
        written =
            snprintf(buffer, capacity, "%s/%s", storage.system_directory, path + prefix_length);
    } else if (storage.card_directory != NULL) {
        written = snprintf(buffer, capacity, "%s%s", storage.card_directory, path);
    }
    return written > 0 && (size_t)written < capacity;
}

static int free_slot(void)
{
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        if (storage.files[slot] == NULL) {
            return slot;
        }
    }
    return -1;
}

static long file_size(FILE *handle)
{
    if (fseek(handle, 0, SEEK_END) != 0) {
        return -1;
    }
    long size = ftell(handle);
    return fseek(handle, 0, SEEK_SET) == 0 ? size : -1;
}

static FILE *file_of(HalFile file)
{
    return file.handle >= 0 && file.handle < OPEN_FILE_CAPACITY ? storage.files[file.handle] : NULL;
}

bool hal_file_open(HalFile *file, const char *path)
{
    char resolved[PATH_CAPACITY];
    int slot = free_slot();
    *file = (HalFile){.handle = -1, .size = 0};
    if (slot < 0 || !sim_storage_host_path(path, resolved, sizeof resolved)) {
        return false;
    }
    FILE *handle = fopen(resolved, "rb");
    if (handle == NULL) {
        return false;
    }
    setvbuf(handle, NULL, _IONBF, 0);
    long size = file_size(handle);
    if (size < 0 || (unsigned long)size > UINT32_MAX) {
        fclose(handle);
        return false;
    }
    storage.files[slot] = handle;
    snprintf(storage.file_paths[slot], PATH_CAPACITY, "%s", path);
    *file = (HalFile){.handle = slot, .size = (uint32_t)size};
    return true;
}

bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t length)
{
    FILE *handle = file_of(file);
    if (handle == NULL || fseek(handle, (long)offset, SEEK_SET) != 0) {
        return false;
    }
    return fread(buffer, 1, length, handle) == length;
}

static HalReserveResult discard_stage(HalFile *file);

void hal_file_close(HalFile *file)
{
    (void)discard_stage(file);
}

static bool is_system_path(const char *path)
{
    return storage.system_directory != NULL &&
           strncmp(path, SYSTEM_PREFIX, sizeof SYSTEM_PREFIX - 1) == 0;
}

static bool replace_file(const char *from, const char *to)
{
#if defined(_WIN32)
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(from, to) == 0;
#endif
}

bool hal_file_write(const char *path, const void *bytes, uint32_t length)
{
    char resolved[PATH_CAPACITY];
    char temporary[PATH_CAPACITY];
    if (!is_system_path(path) || !sim_storage_host_path(path, resolved, sizeof resolved)) {
        return false;
    }
    int count = snprintf(temporary, sizeof temporary, "%s.tmp", resolved);
    FILE *handle = count > 0 && (size_t)count < sizeof temporary ? fopen(temporary, "wb") : NULL;
    if (handle == NULL) {
        return false;
    }
    bool written = fwrite(bytes, 1, length, handle) == length;
    written = fclose(handle) == 0 && written;
    return written && replace_file(temporary, resolved) ? true : ((void)remove(temporary), false);
}

static bool write_source(FILE *file, uint32_t size, const FileSource *source)
{
    uint8_t bytes[512];
    while (size != 0) {
        uint32_t count = size < sizeof bytes ? size : sizeof bytes;
        if (!source->read(source->context, bytes, count) ||
            fwrite(bytes, 1, count, file) != count) {
            return false;
        }
        size -= count;
    }
    return true;
}

static HalReserveResult check_target(const char *resolved, bool replace)
{
    struct stat existing;
    if (stat(resolved, &existing) == 0) {
        return !replace                    ? HAL_RESERVE_EXISTS
               : S_ISDIR(existing.st_mode) ? HAL_RESERVE_FAILED
                                           : HAL_RESERVE_CREATED;
    }
    return replace || errno != ENOENT ? HAL_RESERVE_FAILED : HAL_RESERVE_CREATED;
}

static HalReserveResult finish_temp(const char *temp, const char *resolved, bool replace, bool ok)
{
#if defined(_WIN32)
    bool published = ok && (replace ? replace_file(temp, resolved) : rename(temp, resolved) == 0);
#else
    bool published = ok && (replace ? replace_file(temp, resolved) : link(temp, resolved) == 0);
#endif
    (void)remove(temp);
    return published ? HAL_RESERVE_CREATED : HAL_RESERVE_FAILED;
}

static HalReserveResult publish_file(const char *path, uint32_t size, const FileSource *source,
                                     bool replace)
{
    char resolved[PATH_CAPACITY];
    char temporary[PATH_CAPACITY];
    if (size == 0 || source == NULL || source->read == NULL ||
        !sim_storage_host_path(path, resolved, sizeof resolved)) {
        return HAL_RESERVE_FAILED;
    }
    HalReserveResult check = check_target(resolved, replace);
    if (check != HAL_RESERVE_CREATED) {
        return check;
    }
    int count = snprintf(temporary, sizeof temporary, "%s.tmp", resolved);
    FILE *file = count > 0 && (size_t)count < sizeof temporary ? fopen(temporary, "wbx") : NULL;
    if (file == NULL) {
        return HAL_RESERVE_FAILED;
    }
    bool written = write_source(file, size, source);
    written = fclose(file) == 0 && written;
    return finish_temp(temporary, resolved, replace, written);
}

HalReserveResult hal_file_publish(const char *path, uint32_t size, const FileSource *source)
{
    return publish_file(path, size, source, false);
}

HalReserveResult hal_file_replace(const char *path, uint32_t size, const FileSource *source)
{
    return publish_file(path, size, source, true);
}

static void make_parents(char *resolved);

static uint32_t stage_nonce;

static FILE *open_unique_stage(const char *resolved, char *out, size_t capacity)
{
    const char *slash = strrchr(resolved, '/');
    int dir_len = slash != NULL ? (int)(slash - resolved) : 0;
    for (int tries = 0; tries < 64; tries++) {
        int len = snprintf(out, capacity, "%.*s%s.sim-stage-%u.tmp", dir_len, resolved,
                           slash != NULL ? "/" : "", ++stage_nonce);
        if (len <= 0 || (size_t)len >= capacity) {
            return NULL;
        }
        FILE *handle = fopen(out, "w+bx");
        if (handle != NULL || errno != EEXIST) {
            return handle;
        }
    }
    return NULL;
}

static HalReserveResult stage_open(HalFile *file, const char *path, uint32_t size, bool replace)
{
    char resolved[PATH_CAPACITY];
    *file = (HalFile){.handle = -1, .size = 0};
    int slot = free_slot();
    if (slot < 0 || size == 0 || path == NULL ||
        !sim_storage_host_path(path, resolved, sizeof resolved) ||
        (replace && check_target(resolved, true) != HAL_RESERVE_CREATED)) {
        return HAL_RESERVE_FAILED;
    }
    make_parents(resolved);
    FILE *handle = open_unique_stage(resolved, storage.file_paths[slot], PATH_CAPACITY);
    if (handle == NULL) {
        return HAL_RESERVE_FAILED;
    }
    setvbuf(handle, NULL, _IONBF, 0);
    if (ftruncate(fileno(handle), (off_t)size) != 0) {
        int err = errno;
        fclose(handle);
        (void)remove(storage.file_paths[slot]);
        return err == ENOSPC ? HAL_RESERVE_NO_SPACE : HAL_RESERVE_FAILED;
    }
    storage.files[slot] = handle;
    storage.staged[slot] = true;
    *file = (HalFile){.handle = slot, .size = size};
    return HAL_RESERVE_CREATED;
}

static HalReserveResult discard_stage(HalFile *file)
{
    FILE *handle = file_of(*file);
    if (handle != NULL) {
        fclose(handle);
        if (storage.staged[file->handle]) {
            (void)remove(storage.file_paths[file->handle]);
            storage.staged[file->handle] = false;
        }
        storage.files[file->handle] = NULL;
    }
    file->handle = -1;
    return HAL_RESERVE_CREATED;
}

HalReserveResult hal_file_stage(HalFile *file, const char *path, uint32_t size,
                                HalStageAction action)
{
    if (action == HAL_STAGE_OPEN || action == HAL_STAGE_OPEN_REPLACE) {
        return stage_open(file, path, size, action == HAL_STAGE_OPEN_REPLACE);
    }
    if (action == HAL_STAGE_DISCARD) {
        return discard_stage(file);
    }
    char resolved[PATH_CAPACITY];
    if (action == HAL_STAGE_CHECK) {
        return path != NULL && sim_storage_host_path(path, resolved, sizeof resolved)
                   ? check_target(resolved, false)
                   : HAL_RESERVE_FAILED;
    }
    FILE *handle = file_of(*file);
    if (handle == NULL || !storage.staged[file->handle] || path == NULL ||
        !sim_storage_host_path(path, resolved, sizeof resolved)) {
        return (void)discard_stage(file), HAL_RESERVE_FAILED;
    }
    bool replace = action == HAL_STAGE_COMMIT_REPLACE;
    HalReserveResult check = check_target(resolved, replace);
    if (check != HAL_RESERVE_CREATED) {
        return check == HAL_RESERVE_EXISTS ? check
                                           : ((void)discard_stage(file), HAL_RESERVE_FAILED);
    }
    int slot = file->handle;
    bool ok = fclose(handle) == 0;
    storage.files[slot] = NULL;
    storage.staged[slot] = false;
    file->handle = -1;
    return finish_temp(storage.file_paths[slot], resolved, replace, ok);
}

bool hal_file_write_at(const char *path, uint32_t offset, const void *bytes, uint32_t length)
{
    char resolved[PATH_CAPACITY];
    if (!sim_storage_host_path(path, resolved, sizeof resolved)) {
        return false;
    }
    FILE *handle = fopen(resolved, "r+b");
    if (handle == NULL) {
        return false;
    }
    bool written =
        fseek(handle, (long)offset, SEEK_SET) == 0 && fwrite(bytes, 1, length, handle) == length;
    return fclose(handle) == 0 && written;
}

bool hal_file_write_open(HalFile file, uint32_t offset, const void *bytes, uint32_t length)
{
    FILE *handle = file_of(file);
    return handle == NULL ? false
           : storage.staged[file.handle]
               ? fseek(handle, (long)offset, SEEK_SET) == 0 &&
                     fwrite(bytes, 1, length, handle) == length
               : hal_file_write_at(storage.file_paths[file.handle], offset, bytes, length);
}

HalVolume hal_file_volume(void)
{
    return HAL_VOLUME_CARD;
}
bool hal_file_small_internal(void)
{
    return false;
}

bool hal_file_combined(void)
{
    return storage.internal_directory != NULL;
}

static void make_parents(char *resolved)
{
    for (char *slash = strchr(resolved + 1, '/'); slash != NULL; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        (void)mkdir(resolved, 0755);
        *slash = '/';
    }
}

HalReserveResult hal_file_reserve(const char *path, uint32_t size)
{
    char resolved[PATH_CAPACITY];
    if (size == 0 || !sim_storage_host_path(path, resolved, sizeof resolved)) {
        return HAL_RESERVE_FAILED;
    }
    HalReserveResult check = check_target(resolved, false);
    if (check != HAL_RESERVE_CREATED) {
        return check;
    }
    make_parents(resolved);
    FILE *handle = fopen(resolved, "wbx");
    if (handle == NULL) {
        return errno == EEXIST ? HAL_RESERVE_EXISTS : HAL_RESERVE_FAILED;
    }
    bool sized = ftruncate(fileno(handle), (off_t)size) == 0;
    sized = fclose(handle) == 0 && sized;
    return sized ? HAL_RESERVE_CREATED : ((void)remove(resolved), HAL_RESERVE_FAILED);
}

HalReserveResult hal_file_grow(const char *path, uint32_t size)
{
    char resolved[PATH_CAPACITY];
    struct stat existing;
    if (!sim_storage_host_path(path, resolved, sizeof resolved) || stat(resolved, &existing) != 0 ||
        !S_ISREG(existing.st_mode)) {
        return HAL_RESERVE_FAILED;
    }
    if (existing.st_size >= (off_t)size) {
        return HAL_RESERVE_EXISTS;
    }
    return truncate(resolved, (off_t)size) == 0 ? HAL_RESERVE_CREATED
           : errno == ENOSPC                    ? HAL_RESERVE_NO_SPACE
                                                : HAL_RESERVE_FAILED;
}

bool hal_internal_file_read(const char *path, void *buffer, uint32_t length)
{
    HalFile file;
    bool read =
        hal_file_open(&file, path) && file.size >= length && hal_file_read(file, 0, buffer, length);
    hal_file_close(&file);
    return read;
}

bool hal_internal_file_write(const char *path, const void *bytes, uint32_t length)
{
    return hal_file_write(path, bytes, length);
}

bool hal_internal_file_write_at(const char *path, uint32_t offset, const void *bytes,
                                uint32_t length)
{
    return hal_file_write_at(path, offset, bytes, length);
}

HalReserveResult hal_internal_file_reserve(const char *path, uint32_t size)
{
    return hal_file_reserve(path, size);
}

void sim_storage_close_all(void)
{
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        HalFile file = {.handle = slot};
        (void)discard_stage(&file);
    }
}

static int free_dir_slot(void)
{
    for (int slot = 0; slot < OPEN_DIR_CAPACITY; slot++) {
        if (storage.dirs[slot] == NULL) {
            return slot;
        }
    }
    return -1;
}

static bool listed_path(char *resolved)
{
    int parent = storage.listed_slot;
    if (parent < 0 || storage.dirs[parent] == NULL || !storage.listed_directories[parent]) {
        return false;
    }
    int written = snprintf(resolved, PATH_CAPACITY, "%s/%s", storage.dir_paths[parent],
                           storage.listed_names[parent]);
    return written > 0 && written < PATH_CAPACITY;
}

void hal_storage_lend_cache(uint32_t *window, uint32_t sectors)
{
    (void)window;
    (void)sectors;
}

bool hal_dir_open(HalDir *dir, const char *path)
{
    *dir = (HalDir){.handle = -1};
    int slot = free_dir_slot();
    char *resolved = slot >= 0 ? storage.dir_paths[slot] : NULL;
    if (slot < 0 ||
        !(path == NULL ? listed_path(resolved)
                       : sim_storage_host_path(path, resolved, PATH_CAPACITY)) ||
        (storage.dirs[slot] = opendir(resolved)) == NULL) {
        return false;
    }
    dir->handle = slot;
    return true;
}

HalDirPlace hal_dir_place(const HalDir *dir)
{
    (void)dir;
    return (HalDirPlace){.flags = 0};
}

bool hal_dir_open_place(HalDir *dir, const char *path, HalDirPlace place)
{
    (void)place;
    return hal_dir_open(dir, path);
}

static bool is_dot_name(const char *name)
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

static bool describe(int slot, const char *name, HalDirEntry *entry)
{
    char full[PATH_CAPACITY];
    struct stat status;
    int written = snprintf(full, sizeof full, "%s/%s", storage.dir_paths[slot], name);
    size_t name_length = strlen(name);
    if (written <= 0 || (size_t)written >= sizeof full || stat(full, &status) != 0 ||
        name_length >= sizeof entry->name || name_length >= sizeof storage.listed_names[slot]) {
        return false;
    }
    entry->directory = S_ISDIR(status.st_mode);
    entry->hidden = name[0] == '.';
    entry->size =
        entry->directory || (uint64_t)status.st_size > UINT32_MAX ? 0 : (uint32_t)status.st_size;
    entry->modified = (uint32_t)status.st_mtime;
    memcpy(entry->name, name, name_length + 1);
    memcpy(storage.listed_names[slot], name, name_length + 1);
    storage.listed_directories[slot] = entry->directory;
    storage.listed_slot = slot;
    return true;
}

bool hal_dir_next(HalDir *dir, HalDirEntry *entry)
{
    if (dir->handle < 0 || dir->handle >= OPEN_DIR_CAPACITY || storage.dirs[dir->handle] == NULL) {
        return false;
    }
    struct dirent *found = NULL;
    storage.listed_directories[dir->handle] = false;
    while ((found = readdir(storage.dirs[dir->handle])) != NULL) {
        if (!is_dot_name(found->d_name) && describe(dir->handle, found->d_name, entry)) {
            return true;
        }
    }
    return false;
}

void hal_dir_close(HalDir *dir)
{
    if (dir->handle >= 0 && dir->handle < OPEN_DIR_CAPACITY && storage.dirs[dir->handle] != NULL) {
        closedir(storage.dirs[dir->handle]);
        storage.dirs[dir->handle] = NULL;
    }
    dir->handle = -1;
}

bool hal_file_remove(const char *path)
{
    char resolved[PATH_CAPACITY];
    return (is_system_path(path) || strcmp(path, LISTENING_EXPORT_PATH) == 0) &&
           sim_storage_host_path(path, resolved, sizeof resolved) && remove(resolved) == 0;
}

bool hal_storage_usb_busy(void)
{
    return false;
}
HalCardInfo hal_card_info(void)
{
    return (HalCardInfo){0};
}
bool hal_card_needs_format(void)
{
    return false;
}
bool hal_card_eject(bool eject)
{
    return (void)eject, false;
}
bool hal_card_format(HalCardInfo expected, HalCardProgress progress, void *context)
{
    return (void)expected, (void)progress, (void)context, false;
}
