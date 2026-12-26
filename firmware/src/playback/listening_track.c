#include "playback/listening_track.h"

#include "playback/mix_identity.h"

StoreLoad listening_track_read(const Library *library, uint16_t track, ListeningTrack *identity)
{
    LibraryTrack record;
    MixIdentity mix;
    *identity = (ListeningTrack){.index = track};
    if (track >= library_count(library, LIBRARY_TRACKS)) {
        return STORE_CORRUPT;
    }
    if (!library_read_track(library, track, &record)) {
        return STORE_UNREADABLE;
    }
    StoreLoad load = mix_identity_of(library, &record, &mix);
    if (load != STORE_READY) {
        return load;
    }
    if (!library_read_album_key(library, record.album, &identity->album) ||
        !library_read_artist_key(library, record.artist, &identity->artist)) {
        return STORE_UNREADABLE;
    }
    identity->key = mix_identity_hash(&mix);
    return STORE_READY;
}
