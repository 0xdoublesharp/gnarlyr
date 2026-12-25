#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "library/cjk_tables.h"
#include "library/playlist_reader.h"
#include "memory_source.h"
#include "tags_internal.h"

enum {
    LINE_CAPACITY = 8192
};

static uint8_t *read_file(const char *path, uint32_t *size)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    uint8_t *bytes = malloc(length > 0 ? (size_t)length : 1);
    *size = bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length
                ? (uint32_t)length
                : 0;
    fclose(file);
    return bytes;
}

static uint32_t unhex(const char *text, uint8_t *bytes)
{
    uint32_t count = 0;
    unsigned value = 0;
    while (text[0] != '\0' && text[1] != '\0' && sscanf(text, "%2x", &value) == 1) {
        bytes[count++] = (uint8_t)value;
        text += 2;
    }
    return count;
}

static void put_hex(const char *bytes, size_t length)
{
    for (size_t index = 0; index < length; index++) {
        printf("%02x", (unsigned char)bytes[index]);
    }
}

static void decode_tag(const uint8_t *bytes, uint32_t length)
{
    char out[TRACK_TAG_TEXT_CAPACITY];
    tag_decode(out, bytes, length, TAG_LATIN1);
    printf("%d ", (int)cjk_detect(bytes, length));
    put_hex(out, strlen(out));
}

static void read_playlist(const uint8_t *bytes, uint32_t length)
{
    static PlaylistReader reader;
    static char entry[PLAYLIST_ENTRY_CAPACITY];
    MemorySource memory = {.bytes = bytes, .size = length};
    playlist_reader_open(&reader, memory_source(&memory), length);
    printf("%d", (int)reader.legacy);
    while (playlist_reader_next(&reader, entry, sizeof entry)) {
        printf(" ");
        put_hex(entry, strlen(entry));
    }
}

static void reading_key(const uint8_t *bytes, uint32_t length)
{
    static char text[SORT_KEY_CAPACITY];
    static char key[SORT_KEY_CAPACITY];
    static char scratch[SORT_KEY_CAPACITY];
    memcpy(text, bytes, length);
    text[length] = '\0';
    put_hex(key, cjk_reading_key(text, key, sizeof key, scratch));
}

static void run_command(const char *line)
{
    static uint8_t bytes[LINE_CAPACITY / 2];
    uint32_t length = unhex(line + 2, bytes);
    if (line[0] == 't') {
        decode_tag(bytes, length);
    } else if (line[0] == 'p') {
        read_playlist(bytes, length);
    } else if (line[0] == 'k') {
        reading_key(bytes, length < SORT_KEY_CAPACITY ? length : SORT_KEY_CAPACITY - 1);
    }
    printf("\n");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    uint32_t size = 0;
    uint8_t *table = argc == 2 ? read_file(argv[1], &size) : NULL;
    MemorySource memory = {.bytes = table, .size = size};
    if (table == NULL || !cjk_table_attach(memory_source(&memory), size)) {
        fprintf(stderr, "usage: cjk_codec_tool TABLE\n");
        return 2;
    }
    static char line[LINE_CAPACITY];
    while (fgets(line, sizeof line, stdin) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        run_command(line);
    }
    free(table);
    return 0;
}
