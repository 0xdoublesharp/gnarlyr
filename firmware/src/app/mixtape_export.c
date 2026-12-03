#include "mixtape_export.h"

#include "core/drive_path.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/playlist_reader.h"

static const char HEADER[] = PLAYLIST_HEADER;
static const char SUFFIX[] = ".m3u8";

enum {
    LINE_BYTES = MIX_PATH_BYTES + sizeof(PLAYLIST_START_DIRECTIVE) + 16,
    FILENAME_BYTES = 64,
    PATH_BYTES = FILENAME_BYTES + sizeof(DRIVE_PATH_INTERNAL_ROOT) + 1
};

typedef struct PlaylistLine {
    char bytes[LINE_BYTES];
    uint16_t length;
    bool internal;
} PlaylistLine;

typedef struct PlaylistSource {
    MixTapeCursor cursor;
    PlaylistLine line;
    uint32_t remaining;
    uint16_t offset;
    bool internal;
} PlaylistSource;

static bool path_fits_playlist(const char *path)
{
    while (*path != '\0') {
        const char *start = path;
        uint32_t point = utf8_next(&path);
        if (point == 0x85 || point == 0x2028 || point == 0x2029 ||
            (point == UTF8_REPLACEMENT_CHARACTER && path - start == 1)) {
            return false;
        }
    }
    return true;
}

static bool read_line(MixTapeCursor *cursor, PlaylistLine *line)
{
    MixIdentity track;
    if (mix_tape_next(cursor, &track) != STORE_READY || !path_fits_playlist(track.path)) {
        return false;
    }
    line->internal = track.path[0] == DRIVE_PATH_INTERNAL && track.path[1] == '/';
    StringBuilder builder = string_builder_make(line->bytes, sizeof line->bytes);
    if (track.start_ms != 0 || track.end_ms != 0) {
        string_builder_append(&builder, PLAYLIST_START_DIRECTIVE);
        string_builder_append_unsigned(&builder, track.start_ms);
        string_builder_append_char(&builder, '\n');
    }
    string_builder_append(&builder, "./");
    string_builder_append(&builder, track.path + (line->internal ? 2 : 0));
    string_builder_append_char(&builder, '\n');
    line->length = (uint16_t)builder.length;
    return !builder.overflowed;
}

static bool source_read(void *context, void *buffer, uint32_t length)
{
    PlaylistSource *source = context;
    hal_system_keep_alive();
    source->remaining -= length;
    char *out = buffer;
    while (length != 0) {
        if (source->offset == source->line.length) {
            if (!read_line(&source->cursor, &source->line) ||
                source->line.internal != source->internal) {
                return false;
            }
            source->offset = 0;
        }
        *out++ = source->line.bytes[source->offset++];
        length--;
    }
    return source->remaining != 0 || (source->offset == source->line.length &&
                                      source->cursor.index == source->cursor.tape->count);
}

static char safe_filename_byte(char byte)
{
    if (byte < ' ' || byte > '~') {
        return '_';
    }
    for (const char *forbidden = "\"*/:<>?\\|"; *forbidden != '\0'; forbidden++) {
        if (byte == *forbidden) {
            return '_';
        }
    }
    return byte;
}

static void output_path(char *path, const char *name, bool internal)
{
    StringBuilder builder = string_builder_make(path, PATH_BYTES);
    string_builder_append(&builder, internal ? DRIVE_PATH_INTERNAL_ROOT "/" : "/");
    for (unsigned at = 0; name[at] != '\0' && at <= FILENAME_BYTES - sizeof SUFFIX; at++) {
        char byte = safe_filename_byte(name[at]);
        string_builder_append_char(&builder, at == 0 && (byte == '.' || byte == ' ') ? '_' : byte);
    }
    string_builder_append(&builder, SUFFIX);
}

static StringId publish(const MixtapeExport *job, const char *name)
{
    char path[PATH_BYTES];
    output_path(path, name, job->internal);
    PlaylistSource source = {
        .remaining = job->bytes, .internal = job->internal, .line = {.length = sizeof HEADER - 1}};
    mix_tape_cursor(&source.cursor, job->cursor.tape);
    __builtin_memcpy(source.line.bytes, HEADER, sizeof HEADER - 1);
    FileSource input = {.read = source_read, .context = &source};
    HalReserveResult result = hal_file_publish(path, job->bytes, &input);
    return result == HAL_RESERVE_CREATED  ? STR_PLAYLIST_EXPORTED
           : result == HAL_RESERVE_EXISTS ? STR_PLAYLIST_EXPORT_EXISTS
                                          : STR_PLAYLIST_EXPORT_FAILED;
}

void mixtape_export_begin(MixtapeExport *job, const MixTape *tape)
{
    *job = (MixtapeExport){.bytes = sizeof HEADER - 1};
    mix_tape_cursor(&job->cursor, tape);
}

StringId mixtape_export_step(MixtapeExport *job, const char *name)
{
    if (job->cursor.index == job->cursor.tape->count) {
        return job->cursor.index == 0 ? STR_MIXTAPE_EMPTY : publish(job, name);
    }
    PlaylistLine line;
    if (!read_line(&job->cursor, &line)) {
        return STR_PLAYLIST_EXPORT_FAILED;
    }
    if (job->cursor.index == 1) {
        job->internal = line.internal;
    } else if (job->internal != line.internal) {
        return STR_PLAYLIST_EXPORT_MIXED;
    }
    job->bytes += line.length;
    return STRING_COUNT;
}
