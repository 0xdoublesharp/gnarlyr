#include <string.h>

#include "check.h"
#include "library/track_fields.h"

static TrackTags empty_tags(void)
{
    TrackTags tags;
    memset(&tags, 0, sizeof tags);
    return tags;
}

static void numbers_take_the_leading_integer(void)
{
    CHECK_EQUAL(1u, track_fields_number("1/10"));
    CHECK_EQUAL(7u, track_fields_number("07"));
    CHECK_EQUAL(7u, track_fields_number("  7 of 9"));
    CHECK_EQUAL(0u, track_fields_number(""));
    CHECK_EQUAL(0u, track_fields_number("x"));
    CHECK_EQUAL(8u, track_fields_number("\t8"));
    CHECK_EQUAL(9u, track_fields_number("\r9"));
    CHECK_EQUAL(10u, track_fields_number("\x1c"
                                         "10"));
    CHECK_EQUAL(11u, track_fields_number("\x1f"
                                         "11"));
    CHECK_EQUAL(12u, track_fields_number("\xc2\xa0"
                                         "12"));
}

static void years_take_the_first_four_digits(void)
{
    CHECK_EQUAL(1980u, track_fields_year("1980-08-01"));
    CHECK_EQUAL(2025u, track_fields_year("2025"));
    CHECK_EQUAL(0u, track_fields_year(""));
    CHECK_EQUAL(0u, track_fields_year("19"));
    CHECK_EQUAL(1999u, track_fields_year(" 19990"));
}

static void tags_are_used_when_present(void)
{
    TrackTags tags = empty_tags();
    strcpy(tags.text[TAG_TITLE], "Hells Bells");
    strcpy(tags.text[TAG_ARTIST], "AC/DC");
    strcpy(tags.text[TAG_ALBUM_ARTIST], "AC/DC");
    strcpy(tags.text[TAG_ALBUM], "Back In Black");
    strcpy(tags.text[TAG_GENRE], "Metal");
    strcpy(tags.text[TAG_DATE], "1980-08-01");
    strcpy(tags.text[TAG_DISC], "1");
    strcpy(tags.text[TAG_TRACK], "1/10");
    tags.duration_ms = 312800;
    static TrackFields fields;
    track_fields_from_tags("AC DC/Back In Black/x.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Hells Bells", fields.track.title));
    CHECK_EQUAL(0, strcmp("AC/DC", fields.track.artist));
    CHECK_EQUAL(0, strcmp("AC/DC", fields.track.album_artist));
    CHECK_EQUAL(0, strcmp("Back In Black", fields.track.album));
    CHECK_EQUAL(0, strcmp("Metal", fields.track.genre));
    CHECK_EQUAL(1980, fields.track.year);
    CHECK_EQUAL(1, fields.track.disc);
    CHECK_EQUAL(1, fields.track.number);
    CHECK_EQUAL(312800u, fields.track.duration_ms);
    CHECK_EQUAL(0, strcmp("AC DC/Back In Black/x.flac", fields.track.path));
}

static void missing_tags_fall_back_to_the_path(void)
{
    TrackTags tags = empty_tags();
    static TrackFields fields;
    track_fields_from_tags("Artist/Some Album/1-03 - A Song.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("A Song", fields.track.title));
    CHECK_EQUAL(0, strcmp("Some Album", fields.track.album));
    CHECK_EQUAL(0, strcmp("Unknown Artist", fields.track.artist));
    CHECK_EQUAL(0, strcmp("Unknown Artist", fields.track.album_artist));
    CHECK_EQUAL(0, strcmp("Unknown Genre", fields.track.genre));
    CHECK_EQUAL(1, fields.track.disc);
    CHECK_EQUAL(3, fields.track.number);
}

static void artists_fill_in_for_each_other(void)
{
    TrackTags tags = empty_tags();
    static TrackFields fields;
    strcpy(tags.text[TAG_ALBUM_ARTIST], "X");
    track_fields_from_tags("a/b/c.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("X", fields.track.artist));
    tags = empty_tags();
    strcpy(tags.text[TAG_ARTIST], "Y");
    track_fields_from_tags("a/b/c.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Y", fields.track.album_artist));
}

static void a_file_at_the_top_of_internal_storage_is_in_no_folder_album(void)
{
    TrackTags tags = empty_tags();
    static TrackFields fields;
    track_fields_from_tags("\"/Intro.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Unknown Album", fields.track.album));
    CHECK_EQUAL(0, strcmp("\"/Intro.flac", fields.track.path));
    track_fields_from_tags("\"/Live/Intro.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Live", fields.track.album));
}

static void file_names_give_titles_and_numbers(void)
{
    TrackTags tags = empty_tags();
    static TrackFields fields;
    track_fields_from_tags("x/07 - Shoots.mp3", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Shoots", fields.track.title));
    CHECK_EQUAL(1, fields.track.disc);
    CHECK_EQUAL(7, fields.track.number);
    track_fields_from_tags("x/07.Shoots.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Shoots", fields.track.title));
    track_fields_from_tags("Intro.flac", &tags, &fields);
    CHECK_EQUAL(0, strcmp("Intro", fields.track.title));
    CHECK_EQUAL(0, strcmp("Unknown Album", fields.track.album));
    CHECK_EQUAL(0, fields.track.number);
    track_fields_from_tags("a/2-11 -Last.flac", &tags, &fields);
    CHECK_EQUAL(2, fields.track.disc);
    CHECK_EQUAL(11, fields.track.number);
    CHECK_EQUAL(0, strcmp("Last", fields.track.title));
}

static void numbers_over_255_are_capped(void)
{
    TrackTags tags = empty_tags();
    static TrackFields fields;
    strcpy(tags.text[TAG_TRACK], "99999999999999999999");
    strcpy(tags.text[TAG_DISC], "300");
    track_fields_from_tags("a.flac", &tags, &fields);
    CHECK_EQUAL(255, fields.track.number);
    CHECK_EQUAL(255, fields.track.disc);
}

static void replay_gain_survives_metadata_conversion_and_clears_for_an_untagged_track(void)
{
    TrackTags tags = empty_tags();
    tags.replay_gain = (ReplayGain){100000, 80000, 50000, 40000};
    static TrackFields fields;
    track_fields_from_tags("a.flac", &tags, &fields);
    CHECK_EQUAL(100000, fields.track.replay_gain.track);
    CHECK_EQUAL(80000, fields.track.replay_gain.album);
    CHECK_EQUAL(50000, fields.track.replay_gain.track_safe);
    CHECK_EQUAL(40000, fields.track.replay_gain.album_safe);
    tags = empty_tags();
    track_fields_from_tags("b.flac", &tags, &fields);
    CHECK_EQUAL(0, fields.track.replay_gain.track);
    CHECK_EQUAL(0, fields.track.replay_gain.album);
    CHECK_EQUAL(0, fields.track.replay_gain.track_safe);
    CHECK_EQUAL(0, fields.track.replay_gain.album_safe);
}

static void missing_dsd_credits_use_artist_album_folders_without_overriding_tags(void)
{
    TrackTags tags = {0};
    static TrackFields fields;
    track_fields_from_tags("Music/Björk/Debut/01 - Human Behaviour.DSF", &tags, &fields);
    CHECK(strcmp("Björk", fields.track.artist) == 0);
    CHECK(strcmp("Björk", fields.track.album_artist) == 0);
    CHECK(strcmp("Debut", fields.track.album) == 0);
    track_fields_from_tags("Miles Davis/Kind of Blue/So What.dff", &tags, &fields);
    CHECK(strcmp("Miles Davis", fields.track.artist) == 0);
    const struct {
        const char *path;
        const char *artist;
        const char *album;
    } disc_cases[] = {
        {"Artist/Album/CD1/01.dsf", "Artist", "Album"},
        {"Artist/Album/Disc 2/01.dsf", "Artist", "Album"},
        {"Artist/Album/Disk_03/01.dff", "Artist", "Album"},
        {"Artist/Album/DSD128/CD 1/01.dsf", "Artist", "Album"},
        {"DSD64/Album/01.dsf", "Unknown Artist", "Album"},
        {"SACD/Album/01.dsf", "Unknown Artist", "Album"},
        {"DSF/Album/01.dsf", "Unknown Artist", "Album"},
        {"DFF/Album/01.dff", "Unknown Artist", "Album"},
        {"DSD256/Album/01.dsf", "Unknown Artist", "Album"},
        {"DSD512/Album/01.dsf", "Unknown Artist", "Album"},
        {"CD1/01.dsf", "Unknown Artist", "Unknown Album"},
    };
    for (size_t i = 0; i < sizeof disc_cases / sizeof disc_cases[0]; i++) {
        track_fields_from_tags(disc_cases[i].path, &tags, &fields);
        CHECK(strcmp(disc_cases[i].artist, fields.track.artist) == 0);
        CHECK(strcmp(disc_cases[i].artist, fields.track.album_artist) == 0);
        CHECK(strcmp(disc_cases[i].album, fields.track.album) == 0);
    }
    const char *paths[] = {"Music/Debut/x.dsf", "DSD/Debut/x.dff", "Debut/x.dsf", "\"/Debut/x.dsf",
                           "x.dsf"};
    for (int i = 0; i < 5; i++) {
        track_fields_from_tags(paths[i], &tags, &fields);
        CHECK(strcmp("Unknown Artist", fields.track.artist) == 0);
    }
    strcpy(tags.text[TAG_ALBUM_ARTIST], "Named artist");
    track_fields_from_tags("Guess/Album/x.dsf", &tags, &fields);
    CHECK(strcmp("Named artist", fields.track.artist) == 0);
    strcpy(tags.text[TAG_ARTIST], "Guest");
    track_fields_from_tags("Guess/Album/x.dff", &tags, &fields);
    CHECK(strcmp("Guest", fields.track.artist) == 0);
    CHECK(strcmp("Named artist", fields.track.album_artist) == 0);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(missing_dsd_credits_use_artist_album_folders_without_overriding_tags),
        TEST_CASE(numbers_take_the_leading_integer),
        TEST_CASE(years_take_the_first_four_digits),
        TEST_CASE(tags_are_used_when_present),
        TEST_CASE(missing_tags_fall_back_to_the_path),
        TEST_CASE(artists_fill_in_for_each_other),
        TEST_CASE(a_file_at_the_top_of_internal_storage_is_in_no_folder_album),
        TEST_CASE(file_names_give_titles_and_numbers),
        TEST_CASE(numbers_over_255_are_capped),
        TEST_CASE(replay_gain_survives_metadata_conversion_and_clears_for_an_untagged_track),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
