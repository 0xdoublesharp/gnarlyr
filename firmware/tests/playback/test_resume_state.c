#include <string.h>

#include "check.h"
#include "core/hash.h"
#include "playback/resume_state.h"

enum {
    SHUFFLE_FIELD = 6,
    CHECKSUM_FIELD = 40
};

static ResumeState sample_state(void)
{
    return (ResumeState){
        .library_fingerprint = 0xCAFEF00Du,
        .plan =
            {
                .source = {.kind = BROWSE_GROUP_ALBUMS,
                           .group = LIBRARY_GENRES,
                           .subject = 3,
                           .artist = LIBRARY_NONE},
                .anchor_track = 1234,
                .shuffle = SHUFFLE_ALBUMS,
                .seed = 0x12345678u,
            },
        .repeat = REPEAT_ALL,
        .volume = 37,
        .cursor = {.position = 17, .album_track = 4},
        .track = 1240,
        .position_ms = 183456,
    };
}

static void rewrite_checksum(uint8_t *bytes)
{
    uint32_t checksum = hash_update(HASH_START, bytes, CHECKSUM_FIELD);
    for (int index = 0; index < 4; index++) {
        bytes[CHECKSUM_FIELD + index] = (uint8_t)(checksum >> (8 * index));
    }
}

static void a_state_survives_a_round_trip(void)
{
    ResumeState original = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(original.library_fingerprint, decoded.library_fingerprint);
    CHECK_EQUAL(original.plan.source.kind, decoded.plan.source.kind);
    CHECK_EQUAL(original.plan.source.group, decoded.plan.source.group);
    CHECK_EQUAL(original.plan.source.subject, decoded.plan.source.subject);
    CHECK_EQUAL(original.plan.source.artist, decoded.plan.source.artist);
    CHECK_EQUAL(0, decoded.plan.source.genre_plus_one);
    CHECK_EQUAL(original.plan.anchor_track, decoded.plan.anchor_track);
    CHECK_EQUAL(original.plan.shuffle, decoded.plan.shuffle);
    CHECK_EQUAL(original.plan.seed, decoded.plan.seed);
    CHECK_EQUAL(original.repeat, decoded.repeat);
    CHECK_EQUAL(original.volume, decoded.volume);
    CHECK_EQUAL(original.cursor.position, decoded.cursor.position);
    CHECK_EQUAL(original.cursor.album_track, decoded.cursor.album_track);
    CHECK_EQUAL(original.track, decoded.track);
    CHECK_EQUAL(original.position_ms, decoded.position_ms);
    CHECK(!decoded.from_up_next);
}

static void an_album_source_keeps_its_genre_filter(void)
{
    ResumeState original = sample_state();
    original.plan.source = browse_root_query(BROWSE_ALBUM_TRACKS);
    original.plan.source.artist = 2;
    original.plan.source.genre_plus_one = 65321;
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(65321, decoded.plan.source.genre_plus_one);
    CHECK_EQUAL(2, decoded.plan.source.artist);
}

static void a_single_book_source_keeps_its_track_and_resume_position(void)
{
    ResumeState original = sample_state();
    original.plan.source = browse_root_query(BROWSE_SINGLE_TRACK);
    original.plan.source.subject = original.track;
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(BROWSE_SINGLE_TRACK, decoded.plan.source.kind);
    CHECK_EQUAL(original.track, decoded.plan.source.subject);
    CHECK_EQUAL(original.position_ms, decoded.position_ms);
}

static void a_song_from_up_next_is_remembered(void)
{
    ResumeState original = sample_state();
    original.from_up_next = true;
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK(decoded.from_up_next);
}

static void a_wrong_magic_is_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[0] = 'X';
    rewrite_checksum(bytes);
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void a_corrupted_byte_fails_the_checksum(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[33] ^= 0x01;
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void a_short_file_is_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    CHECK(!resume_state_decode(bytes, RESUME_STATE_SIZE - 1, &state));
}

static void unknown_modes_are_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[SHUFFLE_FIELD] = 9;
    rewrite_checksum(bytes);
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void playlist_sources_are_accepted(void)
{
    ResumeState state = sample_state();
    state.plan.source = (BrowseQuery){.kind = BROWSE_PLAYLIST_TRACKS,
                                      .group = LIBRARY_PLAYLISTS,
                                      .subject = 0,
                                      .artist = LIBRARY_NONE};
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&state, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(BROWSE_PLAYLIST_TRACKS, decoded.plan.source.kind);
    CHECK_EQUAL(LIBRARY_PLAYLISTS, decoded.plan.source.group);
}

static const uint8_t GOLDEN_RESUME[] = {
    0x44, 0x53, 0x52, 0x53, 0x01, 0x00, 0x02, 0x02, 0x0D, 0xF0, 0xFE, 0xCA, 0x78, 0x56, 0x34,
    0x12, 0x05, 0x04, 0x03, 0x00, 0xFF, 0xFF, 0xD2, 0x04, 0x11, 0x00, 0x04, 0x00, 0xD8, 0x04,
    0x25, 0x00, 0xA0, 0xCC, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5A, 0x20, 0x4E, 0x7A,
};
static void the_stored_bytes_stay_those_of_the_first_layout(void)
{
    ResumeState sample = sample_state();
    sample.from_up_next = true;
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&sample, bytes);
    CHECK_EQUAL(sizeof GOLDEN_RESUME, sizeof bytes);
    CHECK(memcmp(GOLDEN_RESUME, bytes, sizeof bytes) == 0);
    ResumeState decoded;
    CHECK(resume_state_decode(GOLDEN_RESUME, sizeof GOLDEN_RESUME, &decoded));
    CHECK_EQUAL(sample.position_ms, decoded.position_ms);
    CHECK_EQUAL(sample.plan.seed, decoded.plan.seed);
    CHECK(decoded.from_up_next);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_stored_bytes_stay_those_of_the_first_layout),
        TEST_CASE(a_state_survives_a_round_trip),
        TEST_CASE(a_single_book_source_keeps_its_track_and_resume_position),
        TEST_CASE(an_album_source_keeps_its_genre_filter),
        TEST_CASE(a_wrong_magic_is_rejected),
        TEST_CASE(a_corrupted_byte_fails_the_checksum),
        TEST_CASE(a_short_file_is_rejected),
        TEST_CASE(unknown_modes_are_rejected),
        TEST_CASE(playlist_sources_are_accepted),
        TEST_CASE(a_song_from_up_next_is_remembered),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
