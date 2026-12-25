#include "mix_identity_fields.h"
#include "playback/mix_identity.h"

uint16_t mix_identity_decode(const uint8_t *bytes, uint32_t available, MixIdentity *identity)
{
    *identity = (MixIdentity){0};
    if (available < MIX_RECORD_MIN) {
        return 0;
    }
    uint16_t length = store_get16(bytes);
    if (length == 0 || length >= MIX_PATH_BYTES || length > available - MIX_RECORD_FIELDS) {
        return 0;
    }
    identity->start_ms = store_get32(bytes + START_FIELD);
    identity->end_ms = store_get32(bytes + END_FIELD);
    for (uint16_t index = 0; index < length; index++) {
        identity->path[index] = (char)bytes[MIX_RECORD_FIELDS + index];
    }
    uint16_t size = mix_identity_size(identity);
    return size == MIX_RECORD_FIELDS + length ? size : 0;
}

bool mix_identity_equal(const MixIdentity *first, const MixIdentity *second)
{
    if (first->start_ms != second->start_ms || first->end_ms != second->end_ms) {
        return false;
    }
    for (int index = 0; index < MIX_PATH_BYTES; index++) {
        if (first->path[index] != second->path[index]) {
            return false;
        }
        if (first->path[index] == 0) {
            return true;
        }
    }
    return false;
}
