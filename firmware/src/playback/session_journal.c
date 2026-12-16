#include "playback/session_journal.h"

#include <stddef.h>
#include <string.h>

#include "core/hash.h"
#include "core/seam.h"

enum {
    ORDER_FIELD = RESUME_STATE_SIZE + UP_NEXT_STATE_SIZE,
    KIND_FIELD = ORDER_FIELD + 4,
    CASSETTE_FIELD = ORDER_FIELD + 8,
    PAYLOAD_BYTES = CASSETTE_FIELD + 12,
    DISC_MARKER = 0xD1,
    DISC_TRAILER = STORE_FIELD_BYTES + PAYLOAD_BYTES,
    DISC_HASH = DISC_TRAILER + 12 + DISC_TITLE_BYTES
};

_Static_assert(DISC_HASH + 4 <= SESSION_RECORD_BYTES, "disc state fits in the session sector");

const char SESSION_JOURNAL_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/session.bin";

static const StoreKind KIND = {.magic = {'D', 'S', 'S', 'J'}, .version = 1, .inline_payload = true};

typedef struct Reader {
    const SessionJournalConfig *config;
    const uint32_t *older_than;
    SessionState state;
} Reader;

static StoreSlot slot_of(const SessionJournalConfig *config, uint8_t bank)
{
    return (StoreSlot){
        .file = &config->file, .kind = &KIND, .offset = (uint32_t)bank * SESSION_RECORD_BYTES};
}

static bool config_valid(const SessionJournalConfig *config)
{
    return config->file.source.read != NULL && config->file.size >= SESSION_FILE_BYTES &&
           config->track_limit <= UINT16_MAX;
}

__attribute__((noinline)) static bool ids_valid(const SessionJournalConfig *config,
                                                const SessionState *state)
{
    if (state->resume.track >= config->track_limit || state->up_next.count > UP_NEXT_CAPACITY) {
        return false;
    }
    for (uint16_t index = 0; index < state->up_next.count; index++) {
        if (state->up_next.tracks[index] >= config->track_limit) {
            return false;
        }
    }
    return true;
}

static bool kind_valid(const SessionState *state)
{
    switch (state->queue_kind) {
    case SESSION_QUEUE_GENERATED:
        return state->order_generation == 0;
    case SESSION_QUEUE_STORED:
        return !state->resume.from_up_next && state->resume.cursor.album_track == 0 &&
               state->up_next.count == 0;
    case SESSION_QUEUE_EMPTY:
        return state->resume.from_up_next && state->order_generation == 0;
    }
    return false;
}

static bool cassette_valid(const SessionState *state)
{
    const CassetteState *tape = &state->cassette;
    if (!tape->active) {
        return tape->generation == 0 && tape->count == 0 && tape->split == 0 && tape->slot == 0 &&
               tape->side == 0 && !tape->flip;
    }
    return state->queue_kind == SESSION_QUEUE_STORED && tape->slot < 32 && tape->side < 2 &&
           tape->split > 0 && tape->split < tape->count && tape->split <= CASSETTE_SIDE_CAPACITY &&
           tape->count - tape->split <= CASSETTE_SIDE_CAPACITY &&
           cassette_contains(tape, state->resume.cursor.position) &&
           (!tape->flip ||
            state->resume.cursor.position + 1u == (tape->side == 0 ? tape->split : tape->count));
}

static bool decode_cassette(const uint8_t *bytes, CassetteState *tape)
{
    *tape = (CassetteState){.generation = store_get32(bytes),
                            .count = store_get16(bytes + 4),
                            .split = store_get16(bytes + 6),
                            .slot = bytes[8],
                            .side = bytes[9],
                            .active = (bytes[10] & 1) != 0,
                            .flip = (bytes[10] & 2) != 0};
    return bytes[10] <= 3 && bytes[11] == 0;
}

static void encode_cassette(const CassetteState *tape, uint8_t *bytes)
{
    store_put32(bytes, tape->generation);
    store_put16(bytes + 4, tape->count);
    store_put16(bytes + 6, tape->split);
    bytes[8] = tape->slot;
    bytes[9] = tape->side;
    bytes[10] = (uint8_t)((tape->active ? 1 : 0) | (tape->flip ? 2 : 0));
}

static bool disc_valid(const SessionState *state)
{
    const DiscState *disc = &state->disc;
    return disc->minutes == 0 ||
           ((disc->minutes == 74 || disc->minutes == 80) && !state->cassette.active &&
            state->queue_kind == SESSION_QUEUE_STORED && disc->slot < 32 &&
            disc->count <= DISC_TRACK_CAPACITY && state->resume.cursor.position < disc->count &&
            disc->flags <= DISC_PLAY_FLAGS && disc->timer <= DISC_REMAINING &&
            disc->title[0] != '\0' && disc->title[DISC_TITLE_BYTES - 1] == '\0' &&
            state->resume.plan.shuffle ==
                ((disc->flags & DISC_PLAY_SHUFFLE) != 0 ? SHUFFLE_SONGS : SHUFFLE_OFF));
}

static uint16_t disc_order_position(const DiscState *disc, const ResumeState *resume)
{
    if ((disc->flags & DISC_PLAY_SHUFFLE) == 0) {
        return resume->cursor.position;
    }
    Permutation order = permutation_make(disc->count, resume->plan.seed);
    return (uint16_t)permutation_at(&order, resume->cursor.position);
}

static bool decode_disc(const uint8_t *block, SessionState *state)
{
    const uint8_t *data = block + DISC_TRAILER;
    uint8_t marker = block[STORE_FIELD_BYTES + KIND_FIELD + 1];
    if (marker == 0) {
        return true;
    }
    if (marker != DISC_MARKER || data[0] != 1 ||
        hash_update(HASH_START, block, DISC_HASH) != store_get32(block + DISC_HASH)) {
        return false;
    }
    DiscState *disc = &state->disc;
    disc->slot = data[1];
    disc->count = data[2];
    disc->minutes = data[3];
    disc->flags = data[4];
    disc->timer = data[5];
    uint16_t order_position = state->resume.cursor.position;
    state->resume.cursor.position = store_get16(data + 6);
    disc->generation = store_get32(data + 8);
    memcpy(disc->title, data + 12, DISC_TITLE_BYTES);
    return disc->minutes != 0 && disc_valid(state) &&
           order_position == disc_order_position(disc, &state->resume);
}

static void encode_disc(const SessionState *state, uint8_t *block)
{
    const DiscState *disc = &state->disc;
    if (disc->minutes == 0) {
        return;
    }
    uint8_t *data = block + DISC_TRAILER;
    data[0] = 1;
    data[1] = disc->slot;
    data[2] = disc->count;
    data[3] = disc->minutes;
    data[4] = disc->flags;
    data[5] = disc->timer;
    store_put16(data + 6, state->resume.cursor.position);
    store_put32(data + 8, disc->generation);
    memcpy(data + 12, disc->title, DISC_TITLE_BYTES);
    store_put32(block + DISC_HASH, hash_update(HASH_START, block, DISC_HASH));
}

CORE_COLD static bool decode_payload(const SessionJournalConfig *config, const uint8_t *block,
                                     SessionState *state)
{
    const uint8_t *bytes = block + STORE_FIELD_BYTES;
    *state = (SessionState){.order_generation = store_get32(bytes + ORDER_FIELD),
                            .queue_kind = (SessionQueueKind)bytes[KIND_FIELD]};
    return resume_state_decode(bytes, RESUME_STATE_SIZE, &state->resume) &&
           state->resume.library_fingerprint == config->fingerprint &&
           up_next_decode(bytes + RESUME_STATE_SIZE, UP_NEXT_STATE_SIZE, config->fingerprint,
                          &state->up_next) &&
           ids_valid(config, state) && kind_valid(state) &&
           decode_cassette(bytes + CASSETTE_FIELD, &state->cassette) && cassette_valid(state) &&
           decode_disc(block, state);
}

static bool wanted(const Reader *reader, const StoreHeader *header)
{
    bool old_enough =
        reader->older_than == NULL || store_newer(*reader->older_than, header->generation);
    return old_enough && header->binding == reader->config->fingerprint;
}

static StoreLoad check_record(void *context, uint8_t bank, const StoreHeader *header)
{
    Reader *reader = context;
    uint8_t block[STORE_BLOCK_BYTES];
    StoreHeader again;
    StoreSlot slot = slot_of(reader->config, bank);
    if (!wanted(reader, header)) {
        return STORE_EMPTY;
    }
    StoreLoad load = store_load(&slot, block, &again);
    if (load != STORE_READY) {
        return load;
    }
    bool decoded = again.generation == header->generation && again.bytes == PAYLOAD_BYTES &&
                   decode_payload(reader->config, block, &reader->state);
    return decoded ? STORE_READY : STORE_CORRUPT;
}

static StoreLoad load_newest(SessionJournal *journal, const uint32_t *older_than,
                             SessionState *state)
{
    Reader reader = {.config = &journal->config, .older_than = older_than};
    StorePair pair = {.file = &journal->config.file,
                      .kind = &KIND,
                      .bank_bytes = SESSION_RECORD_BYTES,
                      .check = check_record,
                      .context = &reader};
    StoreChoice choice;
    StoreLoad load = store_pair_open(&pair, &choice);
    journal->needs_reload |= store_blocking(load);
    if (load == STORE_READY) {
        journal->generation = choice.header.generation;
        journal->bank = choice.bank;
        journal->valid = true;
        *state = reader.state;
    }
    return load;
}

StoreLoad session_journal_open(SessionJournal *journal, SessionJournalConfig config,
                               SessionState *state)
{
    *journal = (SessionJournal){.config = config};
    if (!config_valid(&config)) {
        journal->needs_reload = true;
        return STORE_UNREADABLE;
    }
    return load_newest(journal, NULL, state);
}

StoreLoad session_journal_previous(SessionJournal *journal, SessionState *state)
{
    if (!journal->valid) {
        return STORE_EMPTY;
    }
    uint32_t current = journal->generation;
    StoreLoad load = load_newest(journal, &current, state);
    return load == STORE_READY || store_blocking(load) ? load : STORE_EMPTY;
}

static uint32_t next_generation(const SessionJournal *journal)
{
    return journal->valid ? journal->generation + 1 : 1;
}

static void make_record(const SessionJournal *journal, const SessionState *state, uint8_t *block)
{
    uint8_t *payload = block + STORE_FIELD_BYTES;
    ResumeState resume = state->resume;
    if (state->queue_kind == SESSION_QUEUE_EMPTY) {
        resume.plan.source.group = LIBRARY_ARTISTS;
    }
    if (state->disc.minutes != 0) {
        resume.cursor.position = disc_order_position(&state->disc, &state->resume);
    }
    resume_state_encode(&resume, payload);
    up_next_encode(&state->up_next, journal->config.fingerprint, payload + RESUME_STATE_SIZE);
    store_put32(payload + ORDER_FIELD, state->order_generation);
    payload[KIND_FIELD] = (uint8_t)state->queue_kind;
    payload[KIND_FIELD + 1] = state->disc.minutes != 0 ? DISC_MARKER : 0;
    encode_cassette(&state->cassette, payload + CASSETTE_FIELD);
    StoreHeader header = {.generation = next_generation(journal),
                          .bytes = PAYLOAD_BYTES,
                          .binding = journal->config.fingerprint};
    store_encode(&KIND, &header, block);
    encode_disc(state, block);
}

static bool saveable(const SessionJournal *journal, const SessionState *state)
{
    return !journal->needs_reload && config_valid(&journal->config) &&
           journal->config.file.write != NULL && ids_valid(&journal->config, state) &&
           kind_valid(state) && cassette_valid(state) && disc_valid(state);
}

StoreResult session_journal_save(SessionJournal *journal, const SessionState *state)
{
    uint8_t block[STORE_BLOCK_BYTES] = {0};
    SessionState check;
    if (!saveable(journal, state)) {
        return STORE_FAILED;
    }
    make_record(journal, state, block);
    if (!decode_payload(&journal->config, block, &check)) {
        return STORE_FAILED;
    }
    uint8_t bank = journal->valid ? (uint8_t)(1 - journal->bank) : 0;
    uint32_t generation = next_generation(journal);
    StoreSlot slot = slot_of(&journal->config, bank);
    StoreResult result = store_publish(&slot, block, journal->valid ? &journal->generation : NULL);
    if (result == STORE_DONE && state->disc.minutes != 0 &&
        !decode_payload(&journal->config, block, &check)) {
        result = STORE_UNCERTAIN;
    }
    journal->needs_reload = result == STORE_UNCERTAIN;
    if (result == STORE_DONE) {
        journal->generation = generation;
        journal->bank = bank;
        journal->valid = true;
    }
    return result;
}
