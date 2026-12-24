#include "sequential_read.h"

#include <stddef.h>

#include "hal/system.h"

static bool read_open(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const HalFile *file = context;
    bool read = offset <= file->size && length <= file->size - offset &&
                hal_file_read(*file, offset, bytes, length);
    hal_system_keep_alive();
    return read;
}

void sequential_read_begin(SequentialRead *read, StoreFile *file, const char *path)
{
    *read = (SequentialRead){.saved = *file};
    if (path != NULL && file->source.read != NULL && hal_file_open(&read->handle, path)) {
        read->file = file;
        file->source = (ByteSource){read_open, &read->handle};
        file->write = NULL;
    }
}

void sequential_read_end(SequentialRead *read)
{
    if (read->file != NULL) {
        hal_file_close(&read->handle);
        *read->file = read->saved;
    }
}
