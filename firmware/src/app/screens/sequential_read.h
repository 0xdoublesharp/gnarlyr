#pragma once

#include "hal/storage.h"
#include "playback/store.h"

typedef struct SequentialRead {
    StoreFile *file;
    StoreFile saved;
    HalFile handle;
} SequentialRead;

// Between begin and end, reads of the file go through one open handle instead of opening the path
// for each block. The pair must stay inside one screen update: USB and a rescan invalidate handles.
// The file refuses writes meanwhile, because a store's writes share the context of its reads.
void sequential_read_begin(SequentialRead *read, StoreFile *file, const char *path);
void sequential_read_end(SequentialRead *read);
