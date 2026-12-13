#pragma once

#include <stddef.h>

#include "core/hash.h"
#include "playback/mix_identity.h"

#include "listening_store.h"

enum {
    SNAPSHOT_BYTES = 3 * LISTENING_TEXT_BYTES
};

typedef struct ListeningSnapshot {
    uint8_t header[STORE_FIELD_BYTES];
    char title[LISTENING_TEXT_BYTES];
    char artist[LISTENING_TEXT_BYTES];
    char album[LISTENING_TEXT_BYTES];
    uint8_t tail[STORE_INLINE_BYTES - SNAPSHOT_BYTES];
} ListeningSnapshot;

_Static_assert(sizeof(ListeningSnapshot) == STORE_BLOCK_BYTES, "one sector per play");

static const StoreKind SNAPSHOT_KIND = {
    .magic = {'D', 'S', 'L', 'N'}, .version = 1, .inline_payload = true};

static inline uint32_t snapshot_binding(const ListeningTrack *track)
{
    return hash_update(HASH_START, track, offsetof(ListeningTrack, index));
}

static inline bool listening_key(const Library *library, const LibraryTrack *record, uint32_t *key)
{
    MixIdentity identity;
    if (mix_identity_of(library, record, &identity) != STORE_READY) {
        return false;
    }
    *key = mix_identity_hash(&identity);
    return true;
}
