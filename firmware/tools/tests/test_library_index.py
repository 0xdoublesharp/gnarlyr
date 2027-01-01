import io
import struct
import sys
import unicodedata
import tempfile
import unittest
from unittest import mock
from dataclasses import replace
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import library_index
from library_index import START_DIRECTIVE_TEXT as START
from library_fixture import FIXTURE_TRACKS as SAMPLE_TRACKS

HEADER_SIZE = 128
SECTION_ENTRY = struct.Struct("<IIHH")
TRACK_RECORD = struct.Struct("<IIHHHHIBBHII")
ALBUM_RECORD = struct.Struct("<IHHHHHH")
GROUP_RECORD = struct.Struct("<IIHH")
FOLDER_RECORD = struct.Struct("<IHHIHH")


def write_silent_flac(path, seconds):
    sample_rate, channels, bits = 44100, 2, 16
    packed = (sample_rate << 44) | ((channels - 1) << 41) | ((bits - 1) << 36)
    packed |= sample_rate * seconds
    info = struct.pack(">HH", 4096, 4096) + bytes(6) + packed.to_bytes(8, "big") + bytes(16)
    header = bytes([0x80]) + len(info).to_bytes(3, "big")
    path.write_bytes(b"fLaC" + header + info)


class SortKeyTest(unittest.TestCase):
    def test_untagged_dsd_uses_the_artist_folder_only_with_an_album_below_it(self):
        for path, expected_artist, expected_album in (
                ("Music/Björk/Debut/01.DSF", "Björk", "Debut"),
                ("Miles Davis/Kind of Blue/01.dff", "Miles Davis", "Kind of Blue"),
                ("Artist/Album/CD1/01.dsf", "Artist", "Album"),
                ("Artist/Album/Disc 2/01.dsf", "Artist", "Album"),
                ("Artist/Album/Disk_03/01.dff", "Artist", "Album"),
                ("Artist/Album/DSD128/CD 1/01.dsf", "Artist", "Album"),
                ("DSD64/Album/01.dsf", "Unknown Artist", "Album"),
                ("SACD/Album/01.dsf", "Unknown Artist", "Album"),
                ("DSF/Album/01.dsf", "Unknown Artist", "Album"),
                ("DFF/Album/01.dff", "Unknown Artist", "Album"),
                ("DSD256/Album/01.dsf", "Unknown Artist", "Album"),
                ("DSD512/Album/01.dsf", "Unknown Artist", "Album"),
                ("CD1/01.dsf", "Unknown Artist", "Unknown Album"),
                ("Music/Album/x.dsf", "Unknown Artist", "Album"),
                ('"/Album/x.dff', "Unknown Artist", "Album"),
                ("DSD/Album/x.dff", "Unknown Artist", "Album"),
                ("Album/x.dsf", "Unknown Artist", "Album"),
                ("Other/Album/x.flac", "Unknown Artist", "Album")):
            track = library_index.track_from_tags(path, {}, 1)
            self.assertEqual((track.artist, track.album_artist, track.album),
                             (expected_artist, expected_artist, expected_album), path)
        tagged = library_index.track_from_tags("Guess/Album/x.dsf", {"albumartist": ["Credit"]}, 1)
        self.assertEqual(tagged.artist, "Credit")

    def test_case_is_ignored(self):
        self.assertEqual(library_index.sort_key("abba"), library_index.sort_key("ABBA"))

    def test_a_leading_the_is_ignored(self):
        self.assertEqual("beatles", library_index.sort_key("The Beatles"))
        self.assertEqual("theatre", library_index.sort_key("Theatre"))
        self.assertEqual("the", library_index.sort_key("The"))

    def test_accents_are_ignored(self):
        self.assertEqual("bjork", library_index.sort_key("Björk"))


class TagParsingTest(unittest.TestCase):
    def test_numbers_take_the_leading_integer(self):
        self.assertEqual(1, library_index.parse_number("1/10"))
        self.assertEqual(7, library_index.parse_number("07"))
        self.assertEqual(8, library_index.parse_number("\t8"))
        self.assertEqual(10, library_index.parse_number("\x1c10"))
        self.assertEqual(12, library_index.parse_number("\xa012"))
        self.assertEqual(0, library_index.parse_number(""))
        self.assertEqual(0, library_index.parse_number("x"))
        self.assertEqual(0, library_index.parse_number("０３"))
        self.assertEqual(0, library_index.parse_number("٢"))
        self.assertEqual(0, library_index.parse_number("\u30003"))

    def test_years_take_the_first_four_digits(self):
        self.assertEqual(1980, library_index.parse_year("1980-08-01"))
        self.assertEqual(2025, library_index.parse_year("2025"))
        self.assertEqual(0, library_index.parse_year(""))
        self.assertEqual(0, library_index.parse_year("19"))
        self.assertEqual(0, library_index.parse_year("２０２６"))
        self.assertEqual(0, library_index.parse_year("20２６"))

    def test_file_names_can_carry_disc_and_track_numbers(self):
        self.assertEqual((1, 7), library_index.numbers_from_filename("1-07 - Get It Hot"))
        self.assertEqual((0, 7), library_index.numbers_from_filename("07 - Shoots"))
        self.assertEqual((0, 7), library_index.numbers_from_filename("07\xa0-\xa0Shoots"))
        self.assertEqual((0, 0), library_index.numbers_from_filename("Intro"))
        self.assertEqual((0, 0), library_index.numbers_from_filename("０７ - Shoots"))
        self.assertEqual((0, 0), library_index.numbers_from_filename("１-０７ - Get It Hot"))

    def test_titles_from_file_names_drop_the_number_prefix(self):
        self.assertEqual("Get It Hot", library_index.title_from_filename("1-07 - Get It Hot"))
        self.assertEqual("Shoots", library_index.title_from_filename("07 - Shoots"))
        self.assertEqual("Intro", library_index.title_from_filename("Intro"))
        self.assertEqual("０７ - Shoots", library_index.title_from_filename("０７ - Shoots"))


class TrackFromTagsTest(unittest.TestCase):
    def test_tags_are_used_when_present(self):
        tags = {"title": ["Hells Bells"], "artist": ["AC/DC"], "albumartist": ["AC/DC"],
                "album": ["Back In Black"], "genre": ["Metal"], "date": ["1980-08-01"],
                "discnumber": ["1"], "tracknumber": ["1/10"]}
        track = library_index.track_from_tags("AC DC/Back In Black/x.flac", tags, 312.8)
        self.assertEqual(("Hells Bells", "AC/DC", "AC/DC"),
                         (track.title, track.artist, track.album_artist))
        self.assertEqual(("Back In Black", "Metal", 1980), (track.album, track.genre, track.year))
        self.assertEqual((1, 1, 312800), (track.disc, track.number, track.duration_ms))

    def test_missing_tags_fall_back_to_the_path(self):
        track = library_index.track_from_tags("Artist/Some Album/1-03 - A Song.flac", {}, 1.0)
        self.assertEqual("A Song", track.title)
        self.assertEqual("Some Album", track.album)
        self.assertEqual("Unknown Artist", track.artist)
        self.assertEqual("Unknown Artist", track.album_artist)
        self.assertEqual("Unknown Genre", track.genre)
        self.assertEqual((1, 3), (track.disc, track.number))

    def test_artists_fill_in_for_each_other(self):
        only_album_artist = library_index.track_from_tags("a/b/c.flac", {"albumartist": ["X"]}, 1)
        only_artist = library_index.track_from_tags("a/b/c.flac", {"artist": ["Y"]}, 1)
        self.assertEqual("X", only_album_artist.artist)
        self.assertEqual("Y", only_artist.album_artist)


class BuildLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library(SAMPLE_TRACKS)

    def album_titles(self, indices):
        return [self.library.albums[index].title for index in indices]

    def test_albums_are_sorted_by_title(self):
        titles = [album.title for album in self.library.albums]
        self.assertEqual(["Back In Black", "The Best of Something", "High Voltage", "Homogenic",
                          "This Won't Be The Last Time"], titles)

    def test_album_tracks_are_contiguous_and_in_track_order(self):
        album = self.library.albums[0]
        tracks = self.library.tracks[album.first_track:album.first_track + album.track_count]
        self.assertEqual(["Hells Bells", "Shoot to Thrill"], [track.title for track in tracks])

    def test_artists_are_sorted_and_list_albums_chronologically(self):
        names = [artist.name for artist in self.library.artists]
        self.assertEqual(["AC/DC", "acloudyskye", "The Beatles", "Björk"], names)
        bjork = self.library.artists[3]
        self.assertEqual(["Homogenic", "The Best of Something"], self.album_titles(bjork.albums))
        self.assertEqual(["High Voltage", "Back In Black"],
                         self.album_titles(self.library.artists[0].albums))

    def test_album_artists_group_compilations(self):
        names = [group.name for group in self.library.album_artists]
        self.assertEqual(["AC/DC", "acloudyskye", "Björk", "Various Artists"], names)

    def test_genres_include_unknown_genre(self):
        names = [genre.name for genre in self.library.genres]
        self.assertEqual(["Electronic", "Metal", "Pop", "Unknown Genre"], names)
        self.assertEqual(["Back In Black", "High Voltage"],
                         self.album_titles(self.library.genres[1].albums))

    def test_title_order_sorts_all_songs(self):
        titles = [self.library.tracks[index].title for index in self.library.title_order]
        self.assertEqual(["Army of Me", "Hells Bells", "Help!", "Hunter",
                          "It's a Long Way to the Top", "Jóga", "Shoot to Thrill", "Shoots"],
                         titles)

    def test_folders_form_a_sorted_tree(self):
        root = self.library.folders[0]
        self.assertEqual("", root.name)
        names = [self.library.folders[index].name for index in root.subfolders]
        self.assertEqual(["AC DC", "acloudyskye", "Björk", "Various Artists"], names)
        homogenic = next(folder for folder in self.library.folders if folder.name == "Homogenic")
        self.assertEqual(["Hunter", "Jóga"],
                         [self.library.tracks[index].title for index in homogenic.tracks])


def numbered_track(path, number):
    return library_index.TrackInfo(path=path, title=path, artist="A", album_artist="A",
                                   album=path.split("/")[0], genre="Pop", year=0, disc=1,
                                   number=number, duration_ms=1000)


class CappedTrackNumberTest(unittest.TestCase):
    def test_tracks_past_the_highest_number_follow_their_file_names(self):
        tracks = [replace(numbered_track(f"Bible/{name}.mp3", number), title=name[4:].strip())
                  for name, number in (("254 Ruth", 254), ("255 Judges", 255),
                                       ("256 Joshua", 255), ("1000 Exodus", 255))]
        library = library_index.build_library(list(reversed(tracks)))
        self.assertEqual([track.path for track in tracks],
                         [track.path for track in library.tracks])


class FolderFileOrderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library([
            numbered_track("Beta Checks/15 AIFF.aiff", 0),
            numbered_track("Beta Checks/16 WMA.wma", 1),
            numbered_track("Beta Checks/17 APE.ape", 0),
            numbered_track("Numbered/a.flac", 3),
            numbered_track("Numbered/b.flac", 1),
            numbered_track("Numbered/c.flac", 2),
            numbered_track("Untagged/c.flac", 0),
            numbered_track("Untagged/a.flac", 0),
            numbered_track("Untagged/b.flac", 0),
        ])

    def files_of(self, name):
        folder = next(folder for folder in self.library.folders if folder.name == name)
        return [self.library.tracks[index].path for index in folder.tracks], folder.flags

    def test_folder_and_file_numbers_sort_naturally_after_track_tags(self):
        library = library_index.build_library([
            numbered_track("Disc 10/Track 1.flac", 3),
            numbered_track("Disc 10/Track 10.flac", 1),
            numbered_track("Disc 10/Track 2.flac", 1),
            numbered_track("Disc 2/Side 1 Track 10.flac", 0),
            numbered_track("Disc 2/Side 1 Track 02.flac", 0),
            numbered_track("Disc 2/Side 1 Track 2.flac", 0),
        ])
        self.assertEqual(["", "Disc 2", "Disc 10"], [f.name for f in library.folders])
        self.assertEqual(["Disc 2/Side 1 Track 2.flac", "Disc 2/Side 1 Track 02.flac",
                          "Disc 2/Side 1 Track 10.flac", "Disc 10/Track 2.flac",
                          "Disc 10/Track 10.flac", "Disc 10/Track 1.flac"],
                         [library.tracks[i].path for f in library.folders for i in f.tracks])

    def test_path_sort_preserves_folding_and_handles_unbounded_numbers(self):
        names = ["a-", "The Á0", "a00", "a2", "A11", "a" + "9" * 25,
                 "a1" + "0" * 25, "a!z"]
        self.assertEqual(["a!z", *names[:-1]],
                         sorted(reversed(names), key=library_index.path_sort_key))

    def test_one_unnumbered_file_puts_the_folder_in_name_order(self):
        self.assertEqual((["Beta Checks/15 AIFF.aiff", "Beta Checks/16 WMA.wma",
                           "Beta Checks/17 APE.ape"], library_index.FOLDER_NAMED),
                         self.files_of("Beta Checks"))

    def test_a_folder_of_numbered_files_keeps_track_order(self):
        self.assertEqual((["Numbered/b.flac", "Numbered/c.flac", "Numbered/a.flac"], 0),
                         self.files_of("Numbered"))

    def test_a_folder_of_unnumbered_files_is_in_name_order(self):
        self.assertEqual((["Untagged/a.flac", "Untagged/b.flac", "Untagged/c.flac"],
                          library_index.FOLDER_NAMED | library_index.FOLDER_TITLED),
                         self.files_of("Untagged"))


def loose_song(path, title, album, number, disc=1):
    return replace(numbered_track(path, number), title=title, album=album, disc=disc)


class LooseFolderTest(unittest.TestCase):
    def folder(self, songs):
        library = library_index.build_library(songs)
        folder = library.folders[-1]
        names = [library.tracks[index].path.split("/")[-1] for index in folder.tracks]
        titles = [library.tracks[index].title for index in folder.titled]
        return names, titles, folder.flags

    def test_songs_of_several_albums_ignore_their_track_numbers(self):
        names, titles, flags = self.folder([
            loose_song("Mix/Cher - Believe.mp3", "Believe", "Believe", 1),
            loose_song("Mix/Abba - Waterloo.mp3", "Waterloo", "Waterloo", 1),
            loose_song("Mix/Blur - Song 2.mp3", "Song 2", "Blur", 2),
            loose_song("Mix/Dido - Hunter.mp3", "Hunter", "No Angel", 2),
        ])
        self.assertEqual(["Abba - Waterloo.mp3", "Blur - Song 2.mp3", "Cher - Believe.mp3",
                          "Dido - Hunter.mp3"], names)
        self.assertEqual(["Believe", "Hunter", "Song 2", "Waterloo"], titles)
        self.assertEqual(library_index.FOLDER_NAMED | library_index.FOLDER_TITLED, flags)

    def test_a_folder_name_is_not_an_album_tag(self):
        def singles(numbers, tagged):
            songs = []
            for index, (artist, title) in enumerate((("Aqua", "Zulu"), ("Blue", "Amber"),
                                                     ("Cedar", "Zenith"), ("Dune", "Cloud"))):
                tags = {"artist": [artist], "title": [title], "tracknumber": [str(numbers[index])]}
                if index in tagged:
                    tags["album"] = ["Mix"]
                songs.append(library_index.track_from_tags(f"Mix/{artist} - {title}.mp3", tags, 60))
            return songs

        for tagged in ((), (0, 1, 2)):
            songs = singles((1, 2, 2, 1), tagged)
            self.assertEqual({"Mix"}, {song.album for song in songs})
            names, titles, flags = self.folder(songs)
            self.assertEqual(library_index.FOLDER_NAMED | library_index.FOLDER_TITLED, flags)
            self.assertEqual(["Aqua - Zulu.mp3", "Blue - Amber.mp3", "Cedar - Zenith.mp3",
                              "Dune - Cloud.mp3"], names)
            self.assertEqual(["Amber", "Cloud", "Zenith", "Zulu"], titles)
        self.assertEqual(0, self.folder(singles((1, 2, 2, 1), range(4)))[2])
        self.assertEqual(0, self.folder(singles((4, 2, 3, 1), ()))[2])

    def test_an_album_keeps_its_track_order_with_songs_missing_or_doubled(self):
        names, titles, flags = self.folder([
            loose_song("Album/a.mp3", "A", "The Album", 9),
            loose_song("Album/b.mp3", "B", "the album", 4),
            loose_song("Album/c.mp3", "C", "Album", 4),
        ])
        self.assertEqual((["b.mp3", "c.mp3", "a.mp3"], [], 0), (names, titles, flags))

    def test_a_set_counts_through_its_discs(self):
        again = [loose_song(f"Set/{name}.mp3", name, f"Disc {disc}", number, disc)
                 for name, disc, number in (("d", 1, 1), ("c", 1, 2), ("b", 2, 1), ("a", 2, 2))]
        self.assertEqual((["d.mp3", "c.mp3", "b.mp3", "a.mp3"], [], 0), self.folder(again))
        onward = [replace(song, number=number) for song, number in zip(again, (1, 2, 3, 4))]
        self.assertEqual((["d.mp3", "c.mp3", "b.mp3", "a.mp3"], [], 0), self.folder(onward))

    def test_a_gap_a_repeat_or_a_late_start_makes_a_folder_loose(self):
        for numbers in ((1, 2, 4), (1, 2, 2), (2, 3, 4)):
            songs = [loose_song(f"Mix/{name}.mp3", name, name, number)
                     for name, number in zip("cba", numbers)]
            names, titles, flags = self.folder(songs)
            self.assertEqual((["a.mp3", "b.mp3", "c.mp3"], ["a", "b", "c"]), (names, titles))
            self.assertEqual(library_index.FOLDER_NAMED | library_index.FOLDER_TITLED, flags)

    def test_numbered_file_names_give_the_order_in_both_views(self):
        names, titles, flags = self.folder([
            loose_song("Mix/1 - Queen - Innuendo.mp3", "Innuendo", "Innuendo", 7),
            loose_song("Mix/2 - Abba - Waterloo.mp3", "Waterloo", "Waterloo", 1),
            loose_song("Mix/10 - Blur - Beetlebum.mp3", "Beetlebum", "Blur", 1),
        ])
        self.assertEqual(["1 - Queen - Innuendo.mp3", "2 - Abba - Waterloo.mp3",
                          "10 - Blur - Beetlebum.mp3"], names)
        self.assertEqual(([], library_index.FOLDER_NAMED), (titles, flags))

    def test_most_names_decide_whether_they_are_numbered(self):
        album = [loose_song(f"Album/0{number} {title}.mp3", title, "Album", number)
                 for number, title in ((1, "Zulu"), (2, "Yankee"), (3, "X-ray"))]
        bonus = loose_song("Album/Bonus.mp3", "Bonus", "Album", 0)
        names, titles, flags = self.folder([*album, bonus])
        self.assertEqual(["01 Zulu.mp3", "02 Yankee.mp3", "03 X-ray.mp3", "Bonus.mp3"], names)
        self.assertEqual(([], library_index.FOLDER_NAMED), (titles, flags))
        more = [replace(bonus, path=f"Album/{name}.mp3", title=name) for name in ("Demo", "Echo")]
        self.assertEqual(library_index.FOLDER_NAMED | library_index.FOLDER_TITLED,
                         self.folder([*album, bonus, *more])[2])

    def test_a_number_that_comes_back_is_no_numbering(self):
        names, titles, flags = self.folder([
            loose_song("Mix/01 Zebra.mp3", "Zebra", "One", 1),
            loose_song("Mix/01 Apple.mp3", "Apple", "Two", 1),
            loose_song("Mix/02 Mango.mp3", "Mango", "Three", 2),
            loose_song("Mix/02 Lemon.mp3", "Lemon", "Four", 2),
        ])
        self.assertEqual(["01 Apple.mp3", "01 Zebra.mp3", "02 Lemon.mp3", "02 Mango.mp3"], names)
        self.assertEqual(["Apple", "Lemon", "Mango", "Zebra"], titles)

    def test_name_numbers_end_at_the_first_letter(self):
        for name in ("Song 1.mp3", "", "\u0661 Song.mp3"):
            self.assertEqual(0, library_index.name_number(name), name)
        for name in ("00 Intro.mp3", "7 Rings.mp3", "1-02 Song 9.mp3", "255.mp3",
                     "12 \u00e94.mp3"):
            self.assertNotEqual(0, library_index.name_number(name), name)
        self.assertEqual(library_index.name_number("00 Intro.mp3"),
                         library_index.name_number("0 Intro.mp3"))
        self.assertEqual(library_index.name_number("01 Zebra.mp3"),
                         library_index.name_number("1 Zebra.mp3"))
        self.assertEqual(library_index.name_number("12 \u00e94.mp3"),
                         library_index.name_number("12 a.mp3"))
        self.assertNotEqual(library_index.name_number("00 Intro.mp3"),
                            library_index.name_number("255.mp3"))
        self.assertNotEqual(library_index.name_number("1 Zebra.mp3"),
                            library_index.name_number("256 Apple.mp3"))
        self.assertNotEqual(library_index.name_number("01-02 Zebra.mp3"),
                            library_index.name_number("10-02 Apple.mp3"))

    def test_equal_titles_follow_the_artist_and_numbers_sort_by_value(self):
        songs = [replace(loose_song(f"Mix/{artist} {title}.mp3", title, artist, 1), artist=artist)
                 for artist, title in (("B", "Part 10"), ("C", "Part 2"), ("D", "Intro"),
                                       ("A", "Part 10"))]
        library = library_index.build_library(songs)
        listed = [(library.tracks[index].title, library.tracks[index].artist)
                  for index in library.folders[-1].titled]
        self.assertEqual([("Intro", "D"), ("Part 2", "C"), ("Part 10", "A"), ("Part 10", "B")],
                         listed)
        self.assertEqual(library.folders[-1].titled, library.title_order)

    def test_files_split_by_a_sheet_come_before_the_titles_by_name(self):
        songs = [loose_song("Mix/Zoo - Zebra.mp3", "Aardvark", "One", 1)]
        for name, title in (("Mix 10.flac", "Alpha"), ("Mix 9.flac", "Omega")):
            first = replace(loose_song(f"Mix/{name}", title, name, 1), sheet=f"{name}.cue",
                            end_ms=60000)
            songs += [first, replace(first, title="Later", number=2, part=1, start_ms=60000,
                                     end_ms=0)]
        library = library_index.build_library(songs)
        mix = next(folder for folder in library.folders if folder.name == "Mix")
        self.assertEqual(library_index.FOLDER_NAMED | library_index.FOLDER_TITLED, mix.flags)
        self.assertEqual(["Mix 9.flac", "Mix 10.flac", "Zoo - Zebra.mp3"],
                         [library.tracks[index].path.split("/")[-1] for index in mix.titled])

    def test_spoken_folders_never_list_by_title(self):
        songs = [loose_song(f"Audiobooks/Book/{name}.mp3", title, name, 1)
                 for name, title in (("a", "Two"), ("b", "One"))]
        names, titles, flags = self.folder(songs)
        self.assertEqual((["a.mp3", "b.mp3"], [], library_index.FOLDER_NAMED),
                         (names, titles, flags))

    def test_the_title_list_follows_the_file_list_with_its_own_subfolders(self):
        library = library_index.build_library([
            loose_song("Mix/Cher - Believe.mp3", "Believe", "Believe", 1),
            loose_song("Mix/Abba - Waterloo.mp3", "Waterloo", "Waterloo", 1),
            loose_song("Mix/Sub/x.mp3", "X", "X", 1),
        ])
        links = []
        records = library_index.encode_folders(library.folders, library_index.StringTable(), links)
        _, _, subfolders, first, tracks, flags = FOLDER_RECORD.unpack_from(records,
                                                                           FOLDER_RECORD.size)
        self.assertEqual((1, 2, library_index.FOLDER_NAMED | library_index.FOLDER_TITLED),
                         (subfolders, tracks, flags))
        paths = [library.tracks[index].path for index in links[first + 1:first + 3] +
                 links[first + 4:first + 6]]
        self.assertEqual(["Mix/Abba - Waterloo.mp3", "Mix/Cher - Believe.mp3",
                          "Mix/Cher - Believe.mp3", "Mix/Abba - Waterloo.mp3"], paths)
        self.assertEqual([2, 2], [links[first], links[first + 3]])


def guessed_track(path, artist, album):
    return library_index.TrackInfo(path=path, title="Song", artist=artist, album_artist=artist,
                                   album=album, genre="Pop", year=2025, disc=1, number=1,
                                   duration_ms=1000, album_artist_guessed=True)


class GuessedAlbumArtistTest(unittest.TestCase):
    def album_artists_of(self, tracks):
        library = library_index.build_library(tracks)
        return [(album.title, library.album_artists[album.album_artist].name, album.track_count)
                for album in library.albums]

    def test_a_missing_album_artist_tag_is_marked(self):
        untagged = library_index.track_from_tags("a/b/c.flac", {"artist": ["Y"]}, 1)
        tagged = library_index.track_from_tags("a/b/c.flac", {"albumartist": ["X"]}, 1)
        self.assertTrue(untagged.album_artist_guessed)
        self.assertFalse(tagged.album_artist_guessed)

    def test_a_featured_artist_stays_with_the_album(self):
        albums = self.album_artists_of([
            guessed_track("W/Hurry Up Tomorrow/01.flac", "The Weeknd & Justice",
                          "Hurry Up Tomorrow"),
            guessed_track("W/Hurry Up Tomorrow/02.flac", "The Weeknd", "Hurry Up Tomorrow"),
            guessed_track("W/Hurry Up Tomorrow/03.flac", "The Weeknd", "Hurry Up Tomorrow"),
        ])
        self.assertEqual([("Hurry Up Tomorrow", "The Weeknd", 3)], albums)

    def test_a_tie_goes_to_the_artist_first_in_order(self):
        albums = self.album_artists_of([
            guessed_track("D/Split/01.flac", "Second", "Split"),
            guessed_track("D/Split/02.flac", "First", "Split"),
        ])
        self.assertEqual([("Split", "First", 2)], albums)

    def test_other_folders_keep_their_albums(self):
        albums = self.album_artists_of([
            guessed_track("A/Same Name/01.flac", "Alpha", "Same Name"),
            guessed_track("B/Same Name/01.flac", "Beta", "Same Name"),
        ])
        self.assertEqual(2, len(albums))


def spoken_test_track(path, title, artist, album):
    return library_index.TrackInfo(path=path, title=title, artist=artist, album_artist=artist,
                                   album=album, genre="Rock", year=0, disc=1, number=1,
                                   duration_ms=1000)


class SpokenWordTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library([
            spoken_test_track("Audiobooks/Book/01 Chapter.mp3", "Chapter", "Narrator", "Book"),
            spoken_test_track("Music/Audiobooks/Song.mp3", "Song", "Narrator", "Book"),
            spoken_test_track("podcast/Show/Episode.mp3", "Episode", "Host", "Show"),
        ])
        cls.data = library_index.encode_library(cls.library)

    def test_only_the_first_folder_makes_a_track_spoken(self):
        self.assertEqual([0, 1, 1], [library_index.spoken_of(track)
                                     for track in self.library.tracks])
        self.assertEqual(0, library_index.spoken_of(spoken_test_track("Podcasts.mp3", "", "",
                                                                      "")))

    def test_m4b_files_are_spoken_outside_the_named_folders(self):
        tracks = [spoken_test_track(path, "Book", "Reader", "Book") for path in
                  ("Book.m4b", "Downloads/Writer/Book.M4B", "Music/Album/Book.m4a",
                   "Downloads/Book.m4b.mp3")]
        self.assertEqual([1, 1, 0, 0], [library_index.spoken_of(track) for track in tracks])
        model = library_index.build_library(tracks)
        self.assertEqual(2, model.music_tracks)
        self.assertEqual(4, len(model.tracks))

    def test_spoken_word_sorts_after_the_music(self):
        self.assertEqual(["Song", "Chapter", "Episode"],
                         [track.title for track in self.library.tracks])
        self.assertEqual(["Book", "Book", "Show"], [album.title for album in self.library.albums])
        self.assertEqual(["Narrator", "Host", "Narrator"],
                         [artist.name for artist in self.library.artists])
        self.assertEqual([0], self.library.artists[0].albums)

    def test_the_header_counts_the_music(self):
        music = [SECTION_ENTRY.unpack_from(self.data, 8 + number * SECTION_ENTRY.size)[3]
                 for number in range(10)]
        self.assertEqual([1, 1, 1, 1, 1, 0, 1, 0, 0, 0], music)


class CueFolderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        music = TOOLS_DIRECTORY.parent / "tests" / "fixtures" / "cue_music"
        tracks, _, _ = library_index.scan(music)
        cls.library = library_index.build_library(tracks)

    def folder(self, name):
        return next(folder for folder in self.library.folders if folder.name == name)

    def test_a_cue_backed_file_is_one_entry_of_its_folder(self):
        album = self.folder("Cue Album")
        self.assertEqual(["Opening"], [self.library.tracks[index].title for index in album.tracks])
        self.assertEqual(["Cue Album.cue"],
                         [self.library.folders[index].name for index in album.subfolders])

    def test_the_sheet_is_a_folder_of_its_tracks(self):
        sheet = self.folder("Cue Album.cue")
        self.assertEqual(library_index.FOLDER_SHEET, sheet.flags)
        self.assertEqual(["Opening", "Middle Part", "Closing"],
                         [self.library.tracks[index].title for index in sheet.tracks])
        self.assertEqual([], sheet.subfolders)

    def test_sheet_tracks_belong_to_the_folder_of_their_file(self):
        album = self.library.folders.index(self.folder("Cue Album"))
        sheet = self.folder("Cue Album.cue")
        self.assertEqual({album},
                         {self.library.track_folders[index] for index in sheet.tracks})

    def test_albums_keep_every_cue_track(self):
        album = next(album for album in self.library.albums if album.title == "Cue Album")
        self.assertEqual(3, album.track_count)


class M4bTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixtures = TOOLS_DIRECTORY.parent / "tests" / "fixtures"
        cls.tracks, _, cls.failures = library_index.scan(cls.fixtures / "m4b_music")

    def book(self, name):
        return sorted((track for track in self.tracks if Path(track.path).name == name),
                      key=lambda track: track.start_ms)

    def test_chpl_and_text_chapters_survive_desktop_indexing(self):
        self.assertEqual([], self.failures)
        self.assertEqual(16, len(self.tracks))
        self.assertEqual(["Opening", "The Middle", "Finale"],
                         [track.title for track in self.book("Chpl Book.m4b")])
        self.assertEqual([0, 100000, 220000],
                         [track.start_ms for track in self.book("Chpl Book.m4b")])
        self.assertEqual([100000, 220000, 0],
                         [track.end_ms for track in self.book("Chpl Book.m4b")])
        self.assertEqual([100000, 120000, 80000],
                         [track.duration_ms for track in self.book("Chpl Book.m4b")])
        self.assertEqual([1, 2, 3], [track.number for track in self.book("Chpl Book.m4b")])

    def test_chpl_without_a_reserved_word_and_text_samples_are_supported(self):
        self.assertEqual(["Part One", "Part Two"],
                         [track.title for track in self.book("Nero Book.m4b")])
        self.assertEqual([0, 50000], [track.start_ms for track in self.book("Nero Book.m4b")])
        self.assertEqual(["One", "Two", "Three", "Four"],
                         [track.title for track in self.book("Track Book.m4b")])
        self.assertEqual([0, 60000, 120000, 210000],
                         [track.start_ms for track in self.book("Track Book.m4b")])

    def test_unusable_chapter_metadata_preserves_the_whole_book(self):
        for name in ["Plain Book.m4b", "Single Chapter.m4b", "Broken Chpl.m4b",
                     "Broken Track.m4b"]:
            with self.subTest(name=name):
                tracks = self.book(name)
                self.assertEqual(1, len(tracks))
                self.assertEqual((0, 0, ""),
                                 (tracks[0].start_ms, tracks[0].end_ms, tracks[0].sheet))

    def test_repeated_backwards_and_late_chapters_match_player_cleanup(self):
        tracks = self.book("Messy Chpl.m4b")
        self.assertEqual([0, 100000, 150000], [track.start_ms for track in tracks])
        self.assertEqual(["A", "é" * 31, "Chapter 3"], [track.title for track in tracks])
        self.assertEqual([100000, 50000, 150000], [track.duration_ms for track in tracks])

    def test_chapter_folders_hide_the_duplicate_whole_file_row(self):
        model = library_index.build_library(self.tracks)
        shelf = next(folder for folder in model.folders if folder.name == "Audiobooks")
        self.assertEqual(4, len(shelf.tracks))
        self.assertEqual(4, len(shelf.subfolders))
        book = next(folder for folder in model.folders if folder.name == "Chpl Book")
        self.assertEqual(3, book.flags)
        self.assertEqual(["Opening", "The Middle", "Finale"],
                         [model.tracks[index].title for index in book.tracks])
        self.assertEqual([], book.subfolders)
        self.assertEqual({model.folders.index(shelf)},
                         {model.track_folders[index] for index in book.tracks})

    def test_real_ffmpeg_chapters_match_the_player_for_both_styles(self):
        tracks, _, failures = library_index.scan(self.fixtures / "m4b_real")
        self.assertEqual([], failures)
        self.assertEqual(6, len(tracks))
        for name in ["Real Book.m4b", "Real Track.m4b"]:
            book = sorted((track for track in tracks if Path(track.path).name == name),
                          key=lambda track: track.start_ms)
            self.assertEqual([0, 400, 700], [track.start_ms for track in book])
            self.assertEqual(["Intro", "Middle", "End"], [track.title for track in book])

    def test_bad_chpl_metadata_still_uses_a_valid_referenced_text_track(self):
        raw = bytearray((self.fixtures / "m4b_real/Audiobooks/Real Book.m4b").read_bytes())
        at = raw.index(b"chpl")
        raw[at + 12] = 255
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "Book.m4b").write_bytes(raw)
            tracks, _, failures = library_index.scan(root)
        self.assertEqual([], failures)
        self.assertEqual([0, 400, 700], [track.start_ms for track in tracks])

    def test_music_m4a_chapters_are_not_split_into_audiobook_parts(self):
        raw = (self.fixtures / "m4b_real/Audiobooks/Real Book.m4b").read_bytes()
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "Music.m4a").write_bytes(raw)
            tracks, _, failures = library_index.scan(root)
        self.assertEqual([], failures)
        self.assertEqual(1, len(tracks))
        self.assertEqual((0, 0, ""), (tracks[0].start_ms, tracks[0].end_ms, tracks[0].sheet))


class EncodeLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library(SAMPLE_TRACKS)
        cls.data = library_index.encode_library(cls.library)

    def section(self, number):
        return SECTION_ENTRY.unpack_from(self.data, 8 + number * SECTION_ENTRY.size)

    def string_at(self, offset):
        strings_offset = self.section(9)[0]
        start = strings_offset + offset
        return self.data[start:self.data.index(b"\0", start)].decode("utf-8")

    def test_the_header_identifies_the_format(self):
        magic, version, sections = struct.unpack_from("<4sHH", self.data, 0)
        self.assertEqual((b"DSDB", 2, 10), (magic, version, sections))
        self.assertEqual(HEADER_SIZE, self.section(0)[0])

    def test_sections_declare_their_counts_and_record_sizes(self):
        expected = [(8, 32), (5, 16), (4, 12), (4, 12), (4, 12)]
        for number, (count, size) in enumerate(expected):
            _, actual_count, actual_size, _ = self.section(number)
            self.assertEqual((count, size), (actual_count, actual_size))

    def test_track_records_round_trip(self):
        offset = self.section(0)[0]
        fields = TRACK_RECORD.unpack_from(self.data, offset)
        self.assertEqual("Hells Bells", self.string_at(fields[0]))
        self.assertEqual("AC DC/Back In Black/1-01 - Hells Bells.flac", self.string_at(fields[1]))
        self.assertEqual((0, 0, 1), (fields[2], fields[3], fields[4]))
        self.assertEqual((60000, 1, 1), (fields[6], fields[7], fields[8]))
        self.assertEqual((0, 0), (fields[10], fields[11]))

    def test_album_records_round_trip(self):
        fields = ALBUM_RECORD.unpack_from(self.data, self.section(1)[0] + ALBUM_RECORD.size)
        self.assertEqual("The Best of Something", self.string_at(fields[0]))
        self.assertEqual((3, 2, 2001), (fields[1], fields[2], fields[3]))
        self.assertEqual(0xFFFF, fields[6])

    def test_group_links_point_at_albums(self):
        links_offset = self.section(8)[0]
        name, first_link, count, _ = GROUP_RECORD.unpack_from(
            self.data, self.section(2)[0] + 3 * GROUP_RECORD.size)
        self.assertEqual("Björk", self.string_at(name))
        albums = struct.unpack_from(f"<{count}H", self.data, links_offset + 2 * first_link)
        self.assertEqual((3, 1), albums)

    def test_strings_are_stored_once(self):
        strings_offset, strings_size, _, _ = self.section(9)
        blob = self.data[strings_offset:strings_offset + strings_size]
        self.assertEqual(0, blob[0])
        self.assertEqual(1, blob.count(b"\0AC/DC\0"))


class PlaylistParsingTest(unittest.TestCase):
    def test_entries_skip_comments_and_blank_lines(self):
        text = "#EXTM3U\n#EXTINF:312,AC/DC - Hells Bells\nA/B/one.flac\n\n  A/B/two.flac  \n"
        entries = library_index.parse_m3u(text)
        self.assertEqual(["A/B/one.flac", "A/B/two.flac"], [entry.path for entry in entries])
        self.assertEqual([None, None], [entry.start for entry in entries])

    def test_a_start_directive_belongs_to_the_next_entry_only(self):
        text = f"#EXTM3U\n{START}1500\nA/one.flac\nA/two.flac\n  {START}0  \nA/three.flac\n"
        self.assertEqual([1500, None, 0], [entry.start for entry in library_index.parse_m3u(text)])

    def test_a_malformed_start_directive_is_ignored(self):
        for line in (START, START + "12x", START + "-5", START + "12345678901", START + "4294967295",
                     START.lower() + "5"):
            entries = library_index.parse_m3u(f"{line}\nA/one.flac\n")
            self.assertIsNone(entries[0].start, line)

    def test_the_last_start_directive_before_an_entry_wins(self):
        text = f"{START}10\n{START}20\nA/one.flac\n"
        self.assertEqual(20, library_index.parse_m3u(text)[0].start)

    def test_utf8_with_a_byte_order_mark_is_decoded(self):
        data = "\ufeffBjörk/Homogenic/01 - Hunter.flac\n".encode("utf-8")
        self.assertEqual("Björk/Homogenic/01 - Hunter.flac\n", library_index.decode_playlist(data))

    def test_windows_1252_is_the_fallback(self):
        data = "Björk\\Homogenic\\01 - Hunter.flac".encode("cp1252")
        self.assertEqual("Björk\\Homogenic\\01 - Hunter.flac", library_index.decode_playlist(data))


class PlaylistResolutionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.paths = library_index.PathIndex(SAMPLE_TRACKS)

    def resolve(self, entry, playlist_folder="Playlists"):
        index = self.paths.resolve(library_index.PlaylistEntry(entry), playlist_folder)
        return SAMPLE_TRACKS[index].title if index is not None else None

    def test_paths_relative_to_the_playlist_resolve(self):
        self.assertEqual("Hells Bells",
                         self.resolve("../AC DC/Back In Black/1-01 - Hells Bells.flac"))

    def test_paths_relative_to_the_music_root_resolve(self):
        self.assertEqual("Hunter", self.resolve("Björk/Homogenic/01 - Hunter.flac"))

    def test_absolute_windows_paths_resolve_by_their_ending(self):
        entry = "C:\\Users\\Me\\Music\\AC DC\\Back In Black\\1-01 - Hells Bells.flac"
        self.assertEqual("Hells Bells", self.resolve(entry))

    def test_matching_ignores_case(self):
        self.assertEqual("Hunter", self.resolve("björk/HOMOGENIC/01 - hunter.FLAC"))

    def test_unknown_files_do_not_resolve(self):
        self.assertIsNone(self.resolve("Nobody/Nothing/01 - Silence.flac"))
        self.assertIsNone(self.resolve("http://radio.example/stream"))


class PlaylistPartResolutionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        def part(number, start):
            return replace(SAMPLE_TRACKS[0], path="Cue/Album.flac", title=f"Part {number}",
                           start_ms=start, number=number)
        cls.tracks = [part(1, 0), part(2, 1000), part(3, 2493)]
        cls.paths = library_index.PathIndex(cls.tracks)

    def resolve(self, entry, start):
        index = self.paths.resolve(library_index.PlaylistEntry(entry, start), "")
        return self.tracks[index].title if index is not None else None

    def test_a_start_picks_the_part_that_begins_there(self):
        self.assertEqual("Part 1", self.resolve("Cue/Album.flac", 0))
        self.assertEqual("Part 2", self.resolve("Cue/Album.flac", 1000))

    def test_a_plain_path_keeps_the_last_part(self):
        self.assertEqual("Part 3", self.resolve("Cue/Album.flac", None))

    def test_an_unknown_start_keeps_the_last_part(self):
        self.assertEqual("Part 3", self.resolve("Cue/Album.flac", 7))

    def test_a_start_on_an_unknown_file_resolves_nothing(self):
        self.assertIsNone(self.resolve("Cue/Other.flac", 1000))


class PlaylistLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        playlists = [
            library_index.RawPlaylist("Road Trip", "Playlists", [
                library_index.PlaylistEntry(entry) for entry in (
                    "../acloudyskye/This Won't Be The Last Time/01 - Shoots.flac",
                    "../AC DC/Back In Black/1-01 - Hells Bells.flac",
                    "../Missing/Gone.flac")]),
            library_index.RawPlaylist(
                "Calm", "", [library_index.PlaylistEntry("Björk/Homogenic/02 - Jóga.flac")]),
        ]
        cls.library = library_index.build_library(SAMPLE_TRACKS, playlists)
        cls.data = library_index.encode_library(cls.library)

    def test_playlists_are_sorted_by_name(self):
        self.assertEqual(["Calm", "Road Trip"], [playlist.name for playlist in self.library.playlists])

    def test_playlists_keep_their_resolved_order_and_drop_unknown_entries(self):
        road_trip = self.library.playlists[1]
        self.assertEqual(["Shoots", "Hells Bells"],
                         [self.library.tracks[index].title for index in road_trip.tracks])
        self.assertEqual(1, road_trip.unresolved)

    def test_playlists_are_encoded_with_their_tracks(self):
        offset, count, size, _ = SECTION_ENTRY.unpack_from(self.data, 8 + 7 * SECTION_ENTRY.size)
        self.assertEqual((2, 12), (count, size))
        links_offset = SECTION_ENTRY.unpack_from(self.data, 8 + 8 * SECTION_ENTRY.size)[0]
        _, first_link, track_count, _ = GROUP_RECORD.unpack_from(self.data, offset + GROUP_RECORD.size)
        tracks = struct.unpack_from(f"<{track_count}H", self.data, links_offset + 2 * first_link)
        self.assertEqual(["Shoots", "Hells Bells"], [self.library.tracks[index].title for index in tracks])


class PlaylistFailureTest(unittest.TestCase):
    def test_unreadable_playlist_is_reported_and_other_playlists_survive(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            broken = root / "Broken.m3u"
            broken.touch()
            (root / "Good.m3u").write_text("Music/Song.flac\n")
            original = Path.read_bytes

            def read_bytes(path):
                if path == broken:
                    raise PermissionError("permission denied")
                return original(path)

            with mock.patch.object(Path, "read_bytes", read_bytes):
                _, playlists, failures = library_index.scan(root)
            self.assertEqual(["Good"], [playlist.name for playlist in playlists])
            self.assertEqual(["Broken.m3u: permission denied"], failures)

    def test_hidden_tracks_and_playlists_are_skipped_during_the_shared_walk(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / ".Trash").mkdir()
            (root / ".Trash" / "deleted.flac").write_bytes(b"damaged")
            (root / ".draft.m3u8").write_text("deleted.flac\n")
            write_silent_flac(root / "song.flac", 1)
            tracks, playlists, failures = library_index.scan(root)
        self.assertEqual(["song.flac"], [track.path for track in tracks])
        self.assertEqual(([], []), (playlists, failures))

    def test_cli_keeps_the_existing_database_when_a_playlist_cannot_be_encoded(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_silent_flac(root / "song.flac", 1)
            (root / "Oversized.m3u8").write_text("song.flac\n" * 65536)
            output = root / "library.db"
            output.write_bytes(b"previous")
            args = ["library_index", "--music", str(root), "--output", str(output)]
            with mock.patch.object(sys, "argv", args), mock.patch.object(sys, "stderr", io.StringIO()) as error:
                self.assertEqual(1, library_index.main())
            self.assertRegex(error.getvalue(), "cannot build library: .*Oversized.*65536")
            self.assertEqual(b"previous", output.read_bytes())

    def test_oversized_playlist_has_a_format_error_naming_the_playlist(self):
        model = library_index.build_library(SAMPLE_TRACKS)
        model.playlists = [library_index.Playlist("Oversized", [0] * 65536)]
        with self.assertRaisesRegex(ValueError, "Oversized.*65536"):
            library_index.encode_library(model)


class ReadTrackTest(unittest.TestCase):
    @staticmethod
    def chunk(name, value):
        return name + struct.pack("<I", len(value)) + value + bytes(len(value) % 2)

    def wav_with_info(self, info):
        chunk = self.chunk
        fmt = struct.pack("<HHIIHH", 1, 1, 8000, 16000, 2, 16)
        return chunk(b"RIFF", b"WAVE" + chunk(b"fmt ", fmt) + chunk(b"data", bytes(16000)) +
                     chunk(b"LIST", b"adtl") + chunk(b"LIST", b"INFO" + info))

    def test_wav_info_fills_fields_missing_from_id3(self):
        from mutagen.id3 import TPE1
        from mutagen.wave import WAVE
        info = b"".join(self.chunk(key, text) for key, text in (
            (b"JUNK", b"x"), (b"IART", b"Caf\xe9\0x"), (b"INAM", b"Song\0"),
            (b"IPRD", b"Album\0"), (b"IGNR", b"Jazz\0"), (b"ICRD", b"1992\0"), (b"ITRK", b"3\0")))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Track.WAV"
            path.write_bytes(self.wav_with_info(info))
            track = library_index.read_track(root, path)
            self.assertEqual(("Café", "Song", "Album", "Jazz", 1992, 3, 1000),
                             (track.artist, track.title, track.album, track.genre, track.year,
                              track.number, track.duration_ms))
            audio = WAVE(path)
            audio.add_tags()
            audio.tags.add(TPE1(encoding=3, text=["ID3 artist"]))
            audio.save()
            track = library_index.read_track(root, path)
            self.assertEqual(("ID3 artist", "Song"), (track.artist, track.title))

    def test_wav_info_respects_the_container_list_and_subchunk_sizes(self):
        info = self.chunk(b"IART", "Björk".encode())
        wav = self.wav_with_info(info)
        self.assertEqual({"artist": "Björk"}, library_index.wav_info(io.BytesIO(wav), None))
        for broken in (b"", b"RIFF....AVI ", b"RIFF\x04\0\0\0" + wav[8:],
                       wav[:-1], self.wav_with_info(info[:8])):
            self.assertEqual({}, library_index.wav_info(io.BytesIO(broken), None))
        self.assertEqual([], list(library_index.wav_chunks(io.BytesIO(b"LIST"), 0, 8)))

    def test_tags_and_duration_are_read_from_a_flac_file(self):
        from mutagen.flac import FLAC
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Artist" / "Album" / "01 - Song.flac"
            path.parent.mkdir(parents=True)
            write_silent_flac(path, 3)
            audio = FLAC(path)
            audio["title"] = "Tagged Title"
            audio["artist"] = "Tagged Artist"
            audio.save()
            track = library_index.read_track(root, path)
        self.assertEqual("Artist/Album/01 - Song.flac", track.path)
        self.assertEqual(("Tagged Title", "Tagged Artist"), (track.title, track.artist))
        self.assertEqual(3000, track.duration_ms)


class UnicodeFormTest(unittest.TestCase):
    def test_decomposed_file_names_are_stored_composed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Sigur Ro\u0301s" / "A\u0301gætis byrjun" / "01 Intro.flac"
            path.parent.mkdir(parents=True)
            write_silent_flac(path, 1)
            track = library_index.read_track(root, path)
        self.assertEqual("Sigur R\u00f3s/\u00c1gætis byrjun/01 Intro.flac", track.path)
        self.assertTrue(unicodedata.is_normalized("NFC", track.path))

    def test_decomposed_tags_are_stored_composed(self):
        from mutagen.flac import FLAC
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "song.flac"
            write_silent_flac(path, 1)
            audio = FLAC(path)
            audio["artist"] = "Bjo\u0308rk"
            audio.save()
            track = library_index.read_track(root, path)
        self.assertEqual("Bj\u00f6rk", track.artist)

    def test_decomposed_playlist_entries_and_folders_are_composed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Lists Ro\u0301s" / "mix.m3u"
            path.parent.mkdir()
            path.write_text("Bjo\u0308rk/Homogenic/01 - Hunter.flac\n", encoding="utf-8")
            playlist = library_index.read_playlist(root, path)
        self.assertEqual("Lists R\u00f3s", playlist.folder)
        self.assertEqual([("Bj\u00f6rk/Homogenic/01 - Hunter.flac", None)], playlist.entries)


if __name__ == "__main__":
    unittest.main()


class CombinedLibraryTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        root = Path(self.directory.name)
        self.card, self.internal = root / "card", root / "internal"

    def song(self, drive, path):
        target = drive / path
        target.parent.mkdir(parents=True, exist_ok=True)
        write_silent_flac(target, 1)

    def playlist(self, drive, path, *lines):
        target = drive / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text("\n".join(lines) + "\n", encoding="utf-8")

    def scanned(self):
        tracks, playlists, failures = library_index.scan(self.card, self.internal)
        self.assertEqual(failures, [])
        return tracks, playlists

    def test_the_marker_matches_the_firmware_constant(self):
        header = (TOOLS_DIRECTORY.parent / "src" / "core" / "include" / "core" /
                  "drive_path.h").read_text(encoding="utf-8")
        self.assertIn("#define DRIVE_PATH_INTERNAL '%s'" % library_index.INTERNAL_MARKER, header)

    def test_internal_tracks_carry_the_marker_and_card_tracks_do_not(self):
        self.song(self.card, "Card/01 Card.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        tracks, _ = self.scanned()
        self.assertEqual(sorted(track.path for track in tracks),
                         ["\"/Inside/01 Inside.flac", "Card/01 Card.flac"])

    def test_the_card_copy_of_a_relative_path_wins_with_ascii_case_ignored(self):
        self.song(self.card, "Shared/01 Same.flac")
        self.song(self.internal, "SHARED/01 same.flac")
        self.song(self.internal, "Other/02 Other.flac")
        tracks, _ = self.scanned()
        self.assertEqual(sorted(track.path for track in tracks),
                         ["\"/Other/02 Other.flac", "Shared/01 Same.flac"])

    def test_without_an_internal_root_nothing_changes(self):
        self.song(self.card, "Card/01 Card.flac")
        self.assertEqual(library_index.scan(self.card), library_index.scan(self.card, None))

    def test_an_internal_audiobooks_folder_is_spoken_word(self):
        self.song(self.internal, "Audiobooks/Book/01 Part.flac")
        self.song(self.internal, "Music/01 Song.flac")
        tracks, _ = self.scanned()
        spoken = {track.path: library_index.spoken_of(track) for track in tracks}
        self.assertEqual(spoken, {"\"/Audiobooks/Book/01 Part.flac": 1, "\"/Music/01 Song.flac": 0})

    def test_the_internal_folder_is_the_first_folder_of_the_root(self):
        self.song(self.card, "!Bang/01 Bang.flac")
        self.song(self.card, "0 Zero/01 Zero.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        root = model.folders[0]
        self.assertEqual(model.folders[root.subfolders[0]].name, library_index.INTERNAL_MARKER)

    def test_an_internal_playlist_resolves_against_its_own_drive_first(self):
        self.song(self.card, "Album/01 Song.flac")
        self.song(self.internal, "Album/02 Song.flac")
        self.song(self.internal, "Lists/Here.flac")
        self.playlist(self.internal, "Lists/Mine.m3u", "Here.flac", "Album/02 Song.flac",
                      "/Album/02 Song.flac", "01 Song.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        mine = next(playlist for playlist in model.playlists if playlist.name == "Mine")
        self.assertEqual([model.tracks[index].path for index in mine.tracks],
                         ["\"/Lists/Here.flac", "\"/Album/02 Song.flac",
                          "\"/Album/02 Song.flac", "Album/01 Song.flac"])

    def test_a_suffix_tie_prefers_the_playlist_drive(self):
        self.song(self.card, "One/Song.flac")
        self.song(self.internal, "Two/Song.flac")
        self.playlist(self.card, "Card.m3u", "Elsewhere/Song.flac")
        self.playlist(self.internal, "Inside.m3u", "Elsewhere/Song.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        found = {playlist.name: [model.tracks[index].path for index in playlist.tracks]
                 for playlist in model.playlists}
        self.assertEqual(found, {"Card": ["One/Song.flac"], "Inside": ["\"/Two/Song.flac"]})

    def test_same_named_playlists_at_the_top_of_both_drives_are_one_playlist_card_first(self):
        self.song(self.card, "Card/01 Card.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        self.playlist(self.card, "Favorite Tracks.m3u", "Card/01 Card.flac")
        self.playlist(self.internal, "favorite tracks.m3u", "Inside/01 Inside.flac")
        self.playlist(self.internal, "Lists/Favorite Tracks.m3u", "../Inside/01 Inside.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        named = [(playlist.name, [model.tracks[index].path for index in playlist.tracks])
                 for playlist in model.playlists]
        self.assertEqual(sorted(named), sorted([
            ("Favorite Tracks", ["Card/01 Card.flac", "\"/Inside/01 Inside.flac"]),
            ("Favorite Tracks", ["\"/Inside/01 Inside.flac"])]))

    def test_an_internal_favorite_list_joins_only_the_first_matching_card_one(self):
        self.song(self.card, "Card/01 First.flac")
        self.song(self.card, "Card/02 Second.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        self.playlist(self.card, "Favorite Tracks.m3u", "Card/01 First.flac")
        self.playlist(self.card, "favorite tracks.m3u8", "Card/02 Second.flac")
        self.playlist(self.internal, "FAVORITE TRACKS.m3u", "Inside/01 Inside.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        named = sorted((playlist.name, [model.tracks[index].path for index in playlist.tracks])
                       for playlist in model.playlists)
        self.assertEqual(named, [("Favorite Tracks", ["Card/01 First.flac",
                                                      "\"/Inside/01 Inside.flac"]),
                                 ("favorite tracks", ["Card/02 Second.flac"])])

    def test_other_same_named_top_playlists_stay_separate(self):
        self.song(self.card, "Card/01 First.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        self.playlist(self.card, "Road.m3u", "Card/01 First.flac")
        self.playlist(self.internal, "Road.m3u", "Inside/01 Inside.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        named = sorted((playlist.name, [model.tracks[index].path for index in playlist.tracks])
                       for playlist in model.playlists)
        self.assertEqual(named, [("Road", ["\"/Inside/01 Inside.flac"]),
                                 ("Road", ["Card/01 First.flac"])])
    def test_a_parent_entry_cannot_leave_internal_storage_for_the_card(self):
        self.song(self.card, "Song.flac")
        self.song(self.internal, "Music/Song.flac")
        self.playlist(self.internal, "Up.m3u", "../Song.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        up = next(playlist for playlist in model.playlists if playlist.name == "Up")
        self.assertEqual([model.tracks[index].path for index in up.tracks], ["\"/Music/Song.flac"])

    def test_a_card_folder_named_like_the_marker_is_refused(self):
        marker = self.card / library_index.INTERNAL_MARKER
        is_dir = Path.is_dir
        with (mock.patch.object(Path, "is_dir", lambda path: path == marker or is_dir(path)),
              self.assertRaisesRegex(ValueError, "marks internal storage")):
            library_index.scan(self.card, self.internal)

    def test_the_internal_folder_comes_before_a_card_folder_whose_key_is_also_empty(self):
        self.song(self.card, " ́/01 Accent.flac")
        self.song(self.internal, "Inside/01 Inside.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        root = model.folders[0]
        self.assertEqual(model.folders[root.subfolders[0]].name, library_index.INTERNAL_MARKER)

    def test_unreadable_pinyin_table_is_ignored(self):
        table = self.card / library_index.IDENTITY.data_directory / "pinyin.bin"
        table.parent.mkdir(parents=True, exist_ok=True)
        table.write_bytes(library_index.PINYIN_MAGIC + bytes(library_index.PINYIN_FILE_SIZE - 4))
        original_open = Path.open

        def fail_pinyin(path, *args, **kwargs):
            if path == table:
                raise PermissionError("unreadable")
            return original_open(path, *args, **kwargs)

        with mock.patch.object(Path, "open", fail_pinyin):
            self.assertIsNone(library_index.pinyin_table(self.card))
        with mock.patch.object(Path, "lstat", side_effect=OSError("io error")):
            self.assertIsNone(library_index.pinyin_table(self.card))

    def test_pinyin_table_validation_and_scan_order(self):
        self.card.mkdir(parents=True, exist_ok=True)
        data_dir = self.card / library_index.IDENTITY.data_directory
        data_dir.write_bytes(b"not a directory")
        self.assertIsNone(library_index.pinyin_table(self.card))
        data_dir.unlink()
        data_dir.mkdir(parents=True)
        table = data_dir / "pinyin.bin"
        table.write_bytes(b"short")
        self.assertIsNone(library_index.pinyin_table(self.card))
        table.write_bytes(bytes(library_index.PINYIN_FILE_SIZE))
        self.assertIsNone(library_index.pinyin_table(self.card))
        table.unlink()
        table.mkdir()
        self.assertIsNone(library_index.pinyin_table(self.card))
        table.rmdir()

        payload = bytearray(library_index.PINYIN_MAGIC + bytes(library_index.PINYIN_FILE_SIZE - 4))
        for glyph, reading in (("张", b"zhang"), ("李", b"li"), ("王", b"BAD")):
            offset = len(library_index.PINYIN_MAGIC) + (ord(glyph) - library_index.PINYIN_FIRST) * library_index.PINYIN_BYTES
            payload[offset:offset + len(reading)] = reading
        table.write_bytes(payload)
        loaded = library_index.pinyin_table(self.card)
        self.assertEqual(bytes(payload), loaded)
        self.assertEqual("", library_index.title_reading(loaded, ""))
        self.assertEqual("", library_index.title_reading(loaded, "The Lion"))
        self.assertEqual("zhang", library_index.title_reading(loaded, "The 张"))
        self.assertEqual("li", library_index.title_reading(loaded, "李"))
        self.assertEqual("", library_index.title_reading(loaded, "王"))
        self.assertEqual("", library_index.title_reading(loaded, "云"))

        self.song(self.card, "张.flac")
        self.song(self.card, "李.flac")
        self.song(self.card, "Lion.flac")
        tracks, playlists = self.scanned()
        model = library_index.build_library(tracks, playlists)
        titles = [model.tracks[index].title for index in model.title_order]
        self.assertEqual(["李", "Lion", "张"], titles)
        encoded = library_index.encode_library(model)
        offset = library_index.SECTION_ENTRY.unpack_from(encoded, library_index.HEADER_PREFIX.size)[0]
        initials = bytes(encoded[offset + n * library_index.TRACK_RECORD.size + 22] for n in model.title_order)
        self.assertEqual(b"llz", initials)
        self.assertEqual(0, library_index.title_initial(library_index.TrackInfo("a.flac", "", "A", "A", "B", "", 0, 0, 0, 0, title_reading="")))

    def test_cjk_table_scan_and_latin1_unicode_passthrough(self):
        import cjk_codec
        self.assertEqual("七里香", library_index.latin1_text("七里香", None))
        table_file = self.card / library_index.IDENTITY.data_directory / "fonts" / "cjk.tbl"
        table_file.parent.mkdir(parents=True, exist_ok=True)
        table_file.write_bytes(cjk_codec.table_bytes({}, {}, {ord("张"): "zhang", ord("李"): "li"}))
        self.song(self.card, "张.flac")
        self.song(self.card, "Lion.flac")
        tracks, _ = self.scanned()
        by_title = {track.title: track.title_reading for track in tracks}
        self.assertEqual("zhang", by_title["张"])
        self.assertEqual("", by_title["Lion"])

    def test_ape_id3_and_wavpack_header_edge_cases(self):
        import io
        import struct
        from mutagen.apev2 import APEv2

        # id3v2_prefix_spans: short file, ID3v2.4 footer, >8 empty tags
        self.assertEqual(([], 0), library_index.id3v2_prefix_spans(io.BytesIO(b"short"), 5))
        v24_footer = b"ID3\x04\x00\x10\x00\x00\x00\x00" + bytes(10)
        self.assertEqual(([(0, 20)], 20), library_index.id3v2_prefix_spans(io.BytesIO(v24_footer), 20))
        nine_empty = b"ID3\x03\x00\x00\x00\x00\x00\x00" * 9
        spans, end = library_index.id3v2_prefix_spans(io.BytesIO(nine_empty), len(nine_empty))
        self.assertEqual(8, len(spans))
        self.assertEqual(80, end)

        # leading_ape_span: too short, bad version/flags/size, valid
        self.assertIsNone(library_index.leading_ape_span(io.BytesIO(b"short"), 0, 5))
        bad_ape = b"APETAGEX" + struct.pack("<IIII", 1000, 32, 0, 0) + bytes(40)
        self.assertIsNone(library_index.leading_ape_span(io.BytesIO(bad_ape), 0, len(bad_ape)))

        # trailing_ape_blob: short, ID3v1 without APE, ID3v1 after APE, bad size, header-flag start<32 & start>=32, no-header
        self.assertIsNone(library_index.trailing_ape_blob(io.BytesIO(b"x" * 10), 10))
        self.assertIsNone(library_index.trailing_ape_blob(io.BytesIO(b"x" * 200), 200))
        bad_size_footer = b"APETAGEX" + struct.pack("<IIII", 2000, 16, 0, 0) + bytes(8)
        self.assertIsNone(library_index.trailing_ape_blob(io.BytesIO(bad_size_footer), 32))
        hdr_flag_footer = b"APETAGEX" + struct.pack("<IIII", 2000, 32, 0, 0x80000000) + bytes(8)
        self.assertEqual(bytes(32) + hdr_flag_footer,
                         library_index.trailing_ape_blob(io.BytesIO(hdr_flag_footer), 32))
        self.assertEqual(b"X" * 32 + hdr_flag_footer,
                         library_index.trailing_ape_blob(io.BytesIO(b"X" * 32 + hdr_flag_footer), 64))
        no_hdr_footer = b"APETAGEX" + struct.pack("<IIII", 2000, 32, 0, 0) + bytes(8)
        self.assertEqual(no_hdr_footer,
                         library_index.trailing_ape_blob(io.BytesIO(no_hdr_footer), 32))
        with_v1 = no_hdr_footer + b"TAG" + bytes(125)
        self.assertEqual(no_hdr_footer, library_index.trailing_ape_blob(io.BytesIO(with_v1), len(with_v1)))

        # ape_duration_at: short, non-MAC, v3980 bad descriptor/short info, legacy versions, zero rate
        self.assertIsNone(library_index.ape_duration_at(io.BytesIO(b"MAC "), 0, 4))
        self.assertIsNone(library_index.ape_duration_at(io.BytesIO(b"NOPE" + bytes(40)), 0, 44))
        bad_desc = b"MAC " + struct.pack("<HHI", 3990, 0, 40) + bytes(60)
        self.assertIsNone(library_index.ape_duration_at(io.BytesIO(bad_desc), 0, len(bad_desc)))
        short_info = b"MAC " + struct.pack("<HHI", 3990, 0, 52) + bytes(60)
        self.assertIsNone(library_index.ape_duration_at(io.BytesIO(short_info), 0, 100))
        with mock.patch.object(library_index, "read_handle_at", side_effect=[b"MAC " + struct.pack("<HHI", 3990, 0, 52) + bytes(20), b"short"]):
            self.assertIsNone(library_index.ape_duration_at(io.BytesIO(b""), 0, 200))
        for version, comp, rate, frames, final, expected in (
            (3950, 2000, 44100, 2, 100, (73728 * 4 + 100) / 44100),
            (3900, 2000, 44100, 2, 100, (73728 + 100) / 44100),
            (3700, 2000, 44100, 2, 100, (9216 + 100) / 44100),
            (3700, 2000, 0, 0, 0, 0.0),
        ):
            hdr = b"MAC " + struct.pack("<HHHHI8xII", version, comp, 0, 0, rate, frames, final)
            self.assertAlmostEqual(expected, library_index.ape_duration_at(io.BytesIO(hdr), 0, len(hdr)))

        # wavpack_block, wavpack_custom_rate, wavpack_duration_at
        def wv_blk(total, first, frames, flags, payload=b""):
            return b"wvpk" + struct.pack("<IHBBIIIII", 24 + len(payload), 0x0410, 0, 0, total, first, frames, flags, 0) + payload

        self.assertIsNone(library_index.wavpack_block(io.BytesIO(b"wvpk"), 0, 4))
        bad_len = b"wvpk" + struct.pack("<I", 10) + bytes(24)
        self.assertIsNone(library_index.wavpack_block(io.BytesIO(bad_len), 0, len(bad_len)))
        self.assertEqual(0, library_index.wavpack_custom_rate(io.BytesIO(b""), 0, 1, 1))
        self.assertEqual(0, library_index.wavpack_custom_rate(io.BytesIO(bytes([0x80, 0, 0])), 0, 3, 3))
        self.assertEqual(0, library_index.wavpack_custom_rate(io.BytesIO(bytes([0x27, 4, 0, 0])), 0, 4, 4))
        # Large sub-block skip + odd 3-byte custom rate (96000) + invalid 2-byte custom rate + >32 sub-blocks
        sub_skip = bytes([0x81, 0, 0, 0])
        sub_rate3 = bytes([0x67, 2]) + (96000).to_bytes(3, "little") + b"\x00"
        blob = sub_skip + sub_rate3
        self.assertEqual(96000, library_index.wavpack_custom_rate(io.BytesIO(blob), 0, len(blob), len(blob)))
        bad_rate = bytes([0x27, 1, 0, 0])
        self.assertEqual(0, library_index.wavpack_custom_rate(io.BytesIO(bad_rate), 0, 4, 4))
        many_subs = bytes([0x01, 0]) * 33
        self.assertEqual(0, library_index.wavpack_custom_rate(io.BytesIO(many_subs), 0, len(many_subs), len(many_subs)))

        # Custom rate in duration + unknown-length scan with meta block + zero-rate + loop exhaustion
        custom_wv = wv_blk(0, 0, 0, 15 << 23) + wv_blk(0, 0, 48000, 15 << 23, sub_rate3) + wv_blk(0, 48000, 0, 15 << 23) + wv_blk(0, 48000, 48000, 15 << 23)
        self.assertAlmostEqual(1.0, library_index.wavpack_duration_at(io.BytesIO(custom_wv), 0, len(custom_wv)))
        zero_rate_wv = wv_blk(100, 0, 100, 15 << 23)
        self.assertEqual(0.0, library_index.wavpack_duration_at(io.BytesIO(zero_rate_wv), 0, len(zero_rate_wv)))
        zero_hdr = wv_blk(0, 0, 0, 9 << 23)
        with mock.patch.object(library_index, "wavpack_block", return_value=(zero_hdr, 0)):
            self.assertIsNone(library_index.wavpack_duration_at(io.BytesIO(b""), 0, 64))
        audio_hdr = wv_blk(0, 0, 10, 9 << 23)
        with mock.patch.object(library_index, "wavpack_block", return_value=(audio_hdr, 0)):
            self.assertEqual(0.0, library_index.wavpack_duration_at(io.BytesIO(b""), 0, 64))
        exact_limit = iter([(audio_hdr, 0)] * ((1 << 16) + 1) + [None])
        with mock.patch.object(library_index, "wavpack_block", side_effect=lambda *_: next(exact_limit)):
            self.assertAlmostEqual(10 / 44100, library_index.wavpack_duration_at(io.BytesIO(b""), 0, 64))

        # parse_apev2_blob / parse_id3_blob / ape_tag_objects / merge_tag_objects edge cases
        self.assertIsNone(library_index.parse_apev2_blob(b""))
        self.assertIsNone(library_index.parse_apev2_blob(b"corrupt"))
        self.assertIsNone(library_index.parse_id3_blob(b""))
        self.assertIsNone(library_index.parse_id3_blob(b"corrupt"))

        # Leading + trailing + unsupported ID3v2.5 + ID3v1 on a .wv file
        ape_buf = io.BytesIO()
        tag = APEv2()
        tag["Title"] = "First"
        tag["Artist"] = "   "
        tag.save(ape_buf)
        ape_bytes = ape_buf.getvalue()
        lead_size = len(ape_bytes)
        lead_hdr = b"APETAGEX" + struct.pack("<IIII", 2000, lead_size, 2, 0xA0000000) + bytes(8)
        bad_id3 = b"ID3\x05\x00\x00\x00\x00\x00\x00"
        wv_body = wv_blk(44100, 0, 44100, 9 << 23)
        v1 = b"TAG" + b"V1Title".ljust(30, b"\x00") + bytes(95)
        combo = bad_id3 + lead_hdr + ape_bytes + wv_body + ape_bytes + v1
        dur, sets = library_index.ape_tag_objects(io.BytesIO(combo), include_v1=True)
        self.assertAlmostEqual(1.0, dur)
        merged = library_index.merge_tag_objects(sets)
        self.assertEqual(["First"], merged["title"])
        # Bad leading APE payload (parse_apev2_blob returns None) + APETAG blocking v1
        bad_lead_hdr = b"APETAGEX" + struct.pack("<IIII", 2000, 32, 1, 0x20000000) + bytes(8)
        combo2 = bad_lead_hdr + bytes(32) + wv_body + b"APE" + v1
        _, sets2 = library_index.ape_tag_objects(io.BytesIO(combo2), include_v1=True)
        self.assertEqual([], sets2)
        with mock.patch.object(library_index, "parse_id3_blob", return_value=None):
            _, sets3 = library_index.ape_tag_objects(io.BytesIO(wv_body + v1), include_v1=True)
            self.assertEqual([], sets3)

    def test_chapter_book_and_same_named_directory_stay_separate(self):
        tracks = [
            replace(loose_song("Book.m4b", "Ch 1", "Book", 1), artist="Narrator",
                    album_artist="Narrator", genre="Spoken", end_ms=60000, sheet="Book",
                    part=0, chapters=True),
            replace(loose_song("Book.m4b", "Ch 2", "Book", 2), artist="Narrator",
                    album_artist="Narrator", genre="Spoken", start_ms=60000, end_ms=0,
                    sheet="Book", part=1, chapters=True),
            loose_song("Book/song.mp3", "Song", "Single", 1),
        ]
        model = library_index.build_library(tracks)
        self.assertEqual(3, len(model.folders))
        real, sheet = model.folders[1], model.folders[2]
        self.assertEqual(("Book", 0, 1), (real.name, real.flags, len(real.tracks)))
        self.assertEqual(("Book", 3, 2), (sheet.name, sheet.flags, len(sheet.tracks)))
        song_index = next(i for i, t in enumerate(model.tracks) if t.path == "Book/song.mp3")
        self.assertEqual(1, model.track_folders[song_index])
        for idx in sheet.tracks:
            self.assertEqual(0, model.track_folders[idx])

    def test_high_leading_numbers_and_mixed_m4b_folder_ordering(self):
        numbered = [
            loose_song("Mix/1 Zebra.mp3", "Zebra", "One", 0),
            loose_song("Mix/256 Apple.mp3", "Apple", "Two", 0),
        ]
        model = library_index.build_library(numbered)
        self.assertEqual(library_index.FOLDER_NAMED, model.folders[1].flags)
        self.assertEqual(["Mix/1 Zebra.mp3", "Mix/256 Apple.mp3"],
                         [model.tracks[i].path for i in model.folders[1].tracks])

        mixed = [
            loose_song("Mix/Z.flac", "Zed", "Album A", 0),
            loose_song("Mix/A.m4b", "Alpha", "Book A", 0),
        ]
        model2 = library_index.build_library(mixed)
        self.assertEqual(library_index.FOLDER_NAMED, model2.folders[1].flags)
        self.assertEqual(["Mix/A.m4b", "Mix/Z.flac"],
                         [model2.tracks[i].path for i in model2.folders[1].tracks])

    def test_wav_info_accepts_odd_final_list_chunk_and_keeps_inner_pad_strict(self):
        def make_wav(list_body, pad_outer=False, riff_counts_pad=False):
            fmt = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 176400, 4, 16)
            data = b"data" + struct.pack("<I", 4) + bytes(4)
            list_chunk = b"LIST" + struct.pack("<I", len(list_body)) + list_body
            tail = b"\x00" if pad_outer else b""
            riff_len = 4 + len(fmt) + len(data) + len(list_chunk) + (len(tail) if riff_counts_pad else 0)
            return b"RIFF" + struct.pack("<I", riff_len) + b"WAVE" + fmt + data + list_chunk + tail

        # Odd-sized LIST/INFO (INAM of 5 bytes + 1 inner pad = 14 + 4 = 18; add 3-byte odd trailing junk?
        # Even simpler: INAM of 4 bytes ("Song", 12 bytes) + 1 trailing byte -> odd LIST size 17.
        odd_list_body = b"INFO" + b"INAM" + struct.pack("<I", 4) + b"Song" + b"\x00"
        self.assertEqual(1, len(odd_list_body) & 1)
        # Missing pad byte at EOF:
        self.assertEqual({"title": "Song"},
                         library_index.wav_info(io.BytesIO(make_wav(odd_list_body, False, False)), None))
        # Pad byte present at EOF, excluded from RIFF size:
        self.assertEqual({"title": "Song"},
                         library_index.wav_info(io.BytesIO(make_wav(odd_list_body, True, False)), None))
        # Inner INFO subchunk with odd size and missing inner pad byte must still be rejected (matches C):
        unpadded_inner = b"INFO" + b"INAM" + struct.pack("<I", 5) + b"Songs"
        self.assertEqual({},
                         library_index.wav_info(io.BytesIO(make_wav(unpadded_inner, False, False)), None))

    def test_wav_info_matches_firmware_255_byte_utf8_cap(self):
        def make_wav_artist(raw_artist):
            fmt = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 176400, 4, 16)
            data = b"data" + struct.pack("<I", 4) + bytes(4)
            pad = b"\x00" if len(raw_artist) & 1 else b""
            list_body = b"INFO" + b"IART" + struct.pack("<I", len(raw_artist)) + raw_artist + pad
            list_chunk = b"LIST" + struct.pack("<I", len(list_body)) + list_body
            riff_len = 4 + len(fmt) + len(data) + len(list_chunk)
            return b"RIFF" + struct.pack("<I", riff_len) + b"WAVE" + fmt + data + list_chunk

        first = library_index.wav_info(io.BytesIO(make_wav_artist(b"A" * 255 + b"B")), None)
        second = library_index.wav_info(io.BytesIO(make_wav_artist(b"A" * 255 + b"C")), None)
        self.assertEqual("A" * 255, first["artist"])
        self.assertEqual(first["artist"], second["artist"])
        # Match C put_code_point skipping a 2-byte UTF-8 char at 254 bytes while keeping a 1-byte char:
        self.assertEqual("A" * 254 + "x", library_index.fit_tag_text("A" * 254 + "é" + "x"))
        # Vorbis / MP4 / APE cap raw UTF-8 values at 1,024 bytes before fit_tag_text.
        vorbis = library_index.vorbis_values([("TITLE", "A" * 254 + "é" * 385 + "Z")])
        self.assertEqual("A" * 254, library_index.first_tag(vorbis, "title"))
        # Truncated UTF-8 lead byte at byte 1024 matches C next_utf8 semantics.
        split = library_index.cap_utf8_value("A" * 1023 + "é", 1024)
        self.assertEqual("A" * 1023 + chr(0x03), split)
        # ASF caps UTF-16LE values at 1,024 bytes (512 code units).
        asf_val = library_index.cap_utf16le_value("A" * 254 + "é" * 258 + "Z", 1024)
        self.assertEqual("A" * 254, library_index.fit_tag_text(asf_val))

    def test_id3_and_ape_share_1024_byte_frame_budget_across_values(self):
        from mutagen.apev2 import APEv2, APETextValue
        from mutagen.id3 import ID3, TIT2, TCON

        id3 = ID3()
        id3.add(TIT2(encoding=3, text=[" " * 1024, "Visible"]))
        vals = library_index.id3_values(id3)
        self.assertEqual("", library_index.first_tag(vals, "title"))

        # Second value partially inside the 1,023-byte payload budget matches firmware truncation.
        id3_part = ID3()
        id3_part.add(TIT2(encoding=3, text=[" " * 1020, "Visible"]))
        self.assertEqual("Vi", library_index.first_tag(library_index.id3_values(id3_part), "title"))

        # UTF-16 with BOM and UTF-16BE share the 1,023-byte payload budget across values too.
        id3_u16 = ID3()
        id3_u16.add(TIT2(encoding=1, text=[" " * 512, "Visible"]))
        self.assertEqual("", library_index.first_tag(library_index.id3_values(id3_u16), "title"))
        id3_be = ID3()
        id3_be.add(TIT2(encoding=2, text=[" " * 512, "Visible"]))
        self.assertEqual("", library_index.first_tag(library_index.id3_values(id3_be), "title"))

        # TCON genres respect the shared frame budget too.
        id3_genre = ID3()
        id3_genre.add(TCON(encoding=3, text=[" " * 1024, "Rock"]))
        self.assertEqual("", library_index.first_tag(library_index.id3_values(id3_genre), "genre"))

        # APEv2 multi-value items share a 1,024-byte budget including NUL separators.
        ape = APEv2()
        ape["Title"] = APETextValue("\x00".join([" " * 1024, "Visible"]), 0)
        self.assertEqual("", library_index.first_tag(library_index.ape_values(ape), "title"))
        ape["Title"] = APETextValue("\x00".join([" " * 1020, "Visible"]), 0)
        self.assertEqual("Vis", library_index.first_tag(library_index.ape_values(ape), "title"))


class RawTagParityTest(unittest.TestCase):
    @staticmethod
    def synchsafe(value):
        return bytes([(value >> 21) & 0x7F, (value >> 14) & 0x7F, (value >> 7) & 0x7F, value & 0x7F])

    @classmethod
    def id3_frame(cls, frame_id, payload, *, version=4, flags=0, raw_size=None):
        size = len(payload) if raw_size is None else raw_size
        if version == 2:
            return frame_id + size.to_bytes(3, "big") + payload
        size_bytes = cls.synchsafe(size) if version == 4 and raw_size is None else size.to_bytes(4, "big")
        return frame_id + size_bytes + bytes([0, flags]) + payload

    @classmethod
    def id3_tag(cls, body, *, version=4, flags=0, footer=False):
        head = b"ID3" + bytes([version, 0, flags]) + cls.synchsafe(len(body))
        tail = (b"3DI" + bytes([version, 0, flags]) + cls.synchsafe(len(body))) if footer else b""
        return head + body + tail

    @staticmethod
    def mp3_audio():
        return (b"\xff\xfb\x90\x00" + bytes(413)) * 4

    @staticmethod
    def wv_audio(samples=44100):
        return struct.pack("<4sIHBBIIIII", b"wvpk", 24, 0x0410, 0, 0, samples, 0, samples, 9 << 23, 0)

    @staticmethod
    def raw_ape_tag(items, *, header=False, footer=True):
        body = b"".join(
            struct.pack("<II", len(value), flags) + key + b"\x00" + value
            for key, value, flags in items
        )
        tag_size = len(body) + (32 if footer else 0)
        head = (b"APETAGEX" + struct.pack("<IIII", 2000, tag_size, len(items), 0xA0000000) + bytes(8)
                if header else b"")
        foot = (b"APETAGEX" + struct.pack("<IIII", 2000, tag_size, len(items), 0x80000000 if header else 0) + bytes(8)
                if footer else b"")
        return head + body + foot

    def test_whitespace_padded_id3_tcon_genres_match_firmware(self):
        from mutagen.id3 import ID3, TCON

        cases = (
            (" 17 ", "Rock"),
            (" (17) ", "Rock"),
            ("\u300017\u00a0", "Rock"),
            (" CR ", "Cover"),
            (" RX ", "Remix"),
            (" (CR) ", "Cover"),
            (" (RX) ", "Remix"),
            ("((Pop)", "(Pop)"),
            (" ((Pop) ", "(Pop)"),
            (" 256 ", "256"),
            (" 200 ", "Unknown"),
            ("(999)Noise", "Unknown"),
            ("(bad)Text", "(bad)Text"),
            ("(", "("),
            ("((", "("),
            ("()", "()"),
            ("   ", "Unknown Genre"),
        )
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for index, (raw_genre, expected) in enumerate(cases):
                with self.subTest(raw_genre=raw_genre):
                    tag = self.id3_tag(self.id3_frame(b"TCON", b"\x03" + raw_genre.encode("utf-8")))
                    path = root / f"track_{index}.mp3"
                    path.write_bytes(tag + self.mp3_audio())
                    track = library_index.read_track(root, path)
                    self.assertEqual(expected, track.genre)

                    id3 = ID3()
                    id3.add(TCON(encoding=3, text=[raw_genre]))
                    parsed = library_index.first_tag(library_index.id3_values(id3), "genre")
                    self.assertEqual("" if expected == "Unknown Genre" else expected, parsed)

    def test_unsynchronized_utf16_id3v24_caps_raw_payload_before_unsync(self):
        # Raw payload: 1 (enc) + 3 (unsynced BOM) + 1014 (507 spaces) + 2 (NUL) + 3 (unsynced BOM) + 2 ('Z') = 1025 bytes.
        # De-unsynced payload is 1023 bytes (<= 1024), so unsync-before-cap would keep "Z",
        # whereas firmware caps raw payload at 1024 bytes BEFORE remove_unsync, dropping the 2nd byte of 'Z'.
        over_payload = b"\x01\xff\x00\xfe" + b" \x00" * 507 + b"\x00\x00\xff\x00\xfeZ\x00"
        self.assertEqual(1025, len(over_payload))
        fit_payload = b"\x01\xff\x00\xfe" + b" \x00" * 506 + b"\x00\x00\xff\x00\xfeZ\x00"
        self.assertEqual(1023, len(fit_payload))

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            # Frame-level unsync (0x02): 507 spaces + "Z" truncated -> falls back to filename.
            frame_over = root / "unsync_frame_over.mp3"
            frame_over.write_bytes(
                self.id3_tag(self.id3_frame(b"TIT2", over_payload, flags=0x02)) + self.mp3_audio()
            )
            self.assertEqual("unsync_frame_over", library_index.read_track(root, frame_over).title)

            # Tag-level unsync (0x80): identical cap-before-unsync behavior.
            tag_over = root / "unsync_tag_over.mp3"
            tag_over.write_bytes(
                self.id3_tag(self.id3_frame(b"TIT2", over_payload), flags=0x80) + self.mp3_audio()
            )
            self.assertEqual("unsync_tag_over", library_index.read_track(root, tag_over).title)

            # 506 spaces + "Z" (1023 raw bytes) fits inside 1024 raw bytes -> decodes "Z".
            frame_fit = root / "unsync_frame_fit.mp3"
            frame_fit.write_bytes(
                self.id3_tag(self.id3_frame(b"TIT2", fit_payload, flags=0x02)) + self.mp3_audio()
            )
            self.assertEqual("Z", library_index.read_track(root, frame_fit).title)

    def test_id3v24_lone_utf16_surrogate_replaces_with_fffd_across_containers(self):
        from dsd_fixture import dff, dsf
        from pcm_fixture import aiff

        le_payload = b"\x01\xff\xfe" + "Song".encode("utf-16-le") + b"\x3d\xd8"
        be_payload = b"\x02" + "Song".encode("utf-16-be") + b"\xdc\x00"
        pair_payload = b"\x01\xff\xfe" + "Song😀".encode("utf-16-le") + b"\x3d\xd8!\x00"
        id3_le = self.id3_tag(self.id3_frame(b"TIT2", le_payload))
        id3_be = self.id3_tag(self.id3_frame(b"TIT2", be_payload))
        id3_pair = self.id3_tag(self.id3_frame(b"TIT2", pair_payload))

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            # MP3 (UTF-16LE lone high surrogate 0xD83D, UTF-16BE lone low surrogate 0xDC00,
            # valid surrogate pair + lone high surrogate before non-surrogate)
            mp3_le = root / "surr_le.mp3"
            mp3_le.write_bytes(id3_le + self.mp3_audio())
            self.assertEqual("Song\ufffd", library_index.read_track(root, mp3_le).title)

            mp3_be = root / "surr_be.mp3"
            mp3_be.write_bytes(id3_be + self.mp3_audio())
            self.assertEqual("Song\ufffd", library_index.read_track(root, mp3_be).title)

            mp3_pair = root / "surr_pair.mp3"
            mp3_pair.write_bytes(id3_pair + self.mp3_audio())
            self.assertEqual("Song😀\ufffd!", library_index.read_track(root, mp3_pair).title)

            # WAV
            fmt = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, 8000, 16000, 2, 16)
            data = b"data" + struct.pack("<I", 16000) + bytes(16000)
            id3_chunk = b"id3 " + struct.pack("<I", len(id3_le)) + id3_le + bytes(len(id3_le) & 1)
            wav_body = b"WAVE" + fmt + data + id3_chunk
            wav_path = root / "surr.wav"
            wav_path.write_bytes(b"RIFF" + struct.pack("<I", len(wav_body)) + wav_body)
            self.assertEqual("Song\ufffd", library_index.read_track(root, wav_path).title)

            # AIFF
            aiff_raw = bytearray(aiff(bytes(44100 * 4)))
            aiff_raw += b"ID3 " + struct.pack(">I", len(id3_le)) + id3_le + bytes(len(id3_le) & 1)
            struct.pack_into(">I", aiff_raw, 4, len(aiff_raw) - 8)
            aiff_path = root / "surr.aiff"
            aiff_path.write_bytes(aiff_raw)
            self.assertEqual("Song\ufffd", library_index.read_track(root, aiff_path).title)

            # DSF
            dsf_raw = bytearray(dsf([bytes(35280), bytes(35280)], 2822400))
            meta_offset = len(dsf_raw)
            dsf_raw += id3_le
            struct.pack_into("<Q", dsf_raw, 12, len(dsf_raw))
            struct.pack_into("<Q", dsf_raw, 20, meta_offset)
            dsf_path = root / "surr.dsf"
            dsf_path.write_bytes(dsf_raw)
            self.assertEqual("Song\ufffd", library_index.read_track(root, dsf_path).title)

            # DFF
            dff_raw = bytearray(dff([bytes(35280), bytes(35280)], 2822400))
            dff_raw += b"ID3 " + struct.pack(">Q", len(id3_le)) + id3_le + bytes(len(id3_le) & 1)
            struct.pack_into(">Q", dff_raw, 4, len(dff_raw) - 12)
            dff_path = root / "surr.dff"
            dff_path.write_bytes(dff_raw)
            self.assertEqual("Song\ufffd", library_index.read_track(root, dff_path).title)

            # FLAC with leading ID3v2 fallback
            flac_plain = root / "plain.flac"
            write_silent_flac(flac_plain, 1)
            flac_path = root / "surr.flac"
            flac_path.write_bytes(id3_le + flac_plain.read_bytes())
            self.assertEqual("Song\ufffd", library_index.read_track(root, flac_path).title)

            # WavPack with leading ID3v2
            wv_path = root / "surr.wv"
            wv_path.write_bytes(id3_le + self.wv_audio())
            self.assertEqual("Song\ufffd", library_index.read_track(root, wv_path).title)

    def test_apev2_invalid_utf8_preserves_tag_and_valid_fields(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            # Lone continuation byte (0x80) and UTF-8 surrogate (0xED 0xA0 0xBD) decode to U+FFFD
            # preserving surrounding text; 0xFF matches C track_tags.c:next_utf8 verbatim.
            for name, raw_title, expected_title in (
                ("cont.wv", b"Bad\x80Title", "Bad\ufffdTitle"),
                ("surr.wv", b"Bad\xed\xa0\xbdTitle", "Bad\ufffdTitle"),
                ("ff.wv", b"Bad\xffTitle", library_index.decode_c_utf8(b"Bad\xffTitle")),
            ):
                with self.subTest(name=name):
                    ape = self.raw_ape_tag([
                        (b"Cover Art (Front)", b"cover.jpg\x00\xff\xd8", 2),
                        (b"Title", raw_title, 0),
                        (b"Artist", b"Valid Artist", 0),
                        (b"REPLAYGAIN_TRACK_GAIN", b"-2.5 dB", 0),
                    ])
                    wv_path = root / name
                    wv_path.write_bytes(self.wv_audio() + ape)
                    track = library_index.read_track(root, wv_path)
                    self.assertEqual((expected_title, "Valid Artist"), (track.title, track.artist))
                    self.assertGreater(track.replay_gain[0], 0)

                    # Also verify trailing APEv2 on MP3 tolerates invalid UTF-8 without dropping the tag.
                    mp3_path = root / name.replace(".wv", ".mp3")
                    mp3_path.write_bytes(self.mp3_audio() + ape)
                    mp3_track = library_index.read_track(root, mp3_path)
                    self.assertEqual((expected_title, "Valid Artist"), (mp3_track.title, mp3_track.artist))
                    self.assertGreater(mp3_track.replay_gain[0], 0)

    def test_raw_id3_and_ape_parser_versions_flags_and_bounds(self):
        # ID3v2.2 (TT2/TCO/TYE) + tag-level unsync (frame header size is de-unsynced payload size)
        v22_un = (
            self.id3_frame(b"TT2", b"\x01\xff\xfeH\x00i\x00", version=2)
            + self.id3_frame(b"TCO", b"\x00(17)", version=2)
            + self.id3_frame(b"TYE", b"\x001999", version=2)
        ).replace(b"\xff\xfe", b"\xff\x00\xfe")
        v22_tag = self.id3_tag(v22_un, version=2, flags=0x80)
        vals, pres = {}, set()
        self.assertGreater(library_index.read_raw_id3v2(io.BytesIO(v22_tag), 0, len(v22_tag), vals, pres), 0)
        self.assertEqual({"title": ["Hi"], "genre": ["Rock"], "date": ["1999"]}, vals)

        # ID3v2.3: extended header, group flag (0x20), compressed skipped (0x80), TYER vs TDRC priority
        ext23 = struct.pack(">I", 6) + bytes(6)
        v23_body = (
            ext23
            + self.id3_frame(b"TIT2", b"\x03Skip", version=3, flags=0x80)
            + self.id3_frame(b"TIT2", b"\x07\x00Grouped", version=3, flags=0x20)
            + self.id3_frame(b"TYER", b"\x001990", version=3)
            + self.id3_frame(b"TYER", b"\x001991", version=3)
            + self.id3_frame(b"TDRC", b"\x002020", version=3)
            + b"\x00" * 10
        )
        v23_tag = self.id3_tag(v23_body, version=3, flags=0x40)
        vals23, pres23 = {}, set()
        library_index.read_raw_id3v2(io.BytesIO(v23_tag), 0, len(v23_tag), vals23, pres23)
        self.assertEqual({"title": ["Grouped"], "date": ["2020"]}, vals23)

        # ID3v2.4: extended header, footer, group+data-length, compressed skipped, non-synchsafe size heuristic,
        # TXXX ReplayGain (latin1, utf8, utf16le, utf16be, unsynced, invalid/oversized)
        ext24 = self.synchsafe(6) + bytes(2)
        big_payload = b"\x03" + b"a" * 129  # len=130: raw=0x82 (high bit set)
        big256 = b"\x03" + b"b" * 255  # len=256: 0x00 0x00 0x01 0x00 -> sync=128 ('bbbb' rank 0), raw=256 ('TIT2' rank 2)
        gain_u16be = b"\x01\xfe\xff" + "replaygain_album_gain".encode("utf-16-be") + b"\x00\x00\xfe\xff" + "-3 dB".encode("utf-16-be")
        gain_u16le = b"\x01\xff\x00\xfe" + "replaygain_track_peak".encode("utf-16-le") + b"\x00\x00\xff\x00\xfe" + "0.9".encode("utf-16-le")
        gain_u8 = b"\x03replaygain_track_gain\x00-1.5 dB"
        gain_l1 = b"\x00replaygain_album_peak\x000.8"
        v24_body = (
            ext24
            + self.id3_frame(b"TPE1", big256, version=4, raw_size=256)
            + self.id3_frame(b"TIT2", b"\x03Skip", version=4, flags=0x08)
            + self.id3_frame(b"TIT2", b"\x01\x00\x00\x00\x05\x03   \x00Real\x00Later", version=4, flags=0x41)
            + self.id3_frame(b"TALB", big_payload, version=4, raw_size=130)
            + self.id3_frame(b"TCON", b"\x0317\x0018", version=4)
            + self.id3_frame(b"TXXX", gain_u16be, version=4)
            + self.id3_frame(b"TXXX", gain_u16le, version=4, flags=0x02)
            + self.id3_frame(b"TXXX", gain_u8, version=4)
            + self.id3_frame(b"TXXX", gain_l1, version=4)
            + self.id3_frame(b"TXXX", b"\x04bad\x00val", version=4)
            + self.id3_frame(b"TXXX", b"\x01odd", version=4)
            + self.id3_frame(b"TXXX", b"\x03noterm", version=4)
            + self.id3_frame(b"TXXX", b"\x03other\x00val", version=4)
            + self.id3_frame(b"TXXX", b"\x03replaygain_track_gain\x00\x01bad", version=4)
            + self.id3_frame(b"TXXX", b"\x03" + b"x" * 1024, version=4)
            + self.id3_frame(b"COMM", b"\x03ignored", version=4)
        )
        v24_tag = self.id3_tag(v24_body, version=4, flags=0x50, footer=True)
        vals24, pres24 = {}, set()
        self.assertEqual(len(v24_tag), library_index.read_raw_id3v2(io.BytesIO(v24_tag), 0, len(v24_tag), vals24, pres24))
        self.assertEqual(["Real"], vals24["title"])
        self.assertEqual(["b" * 255], vals24["artist"])
        self.assertEqual(["a" * 129], vals24["album"])
        self.assertEqual(["Rock"], vals24["genre"])
        self.assertEqual(["-1.5 dB"], vals24["replaygain_track_gain"])
        self.assertEqual(["-3 dB"], vals24["replaygain_album_gain"])
        self.assertEqual(["0.9"], vals24["replaygain_track_peak"])
        self.assertEqual(["0.8"], vals24["replaygain_album_peak"])

        # Boundary rank + invalid/truncated ID3 & container tags
        self.assertEqual(2, library_index.id3_v24_boundary_rank(lambda *_: b"", 10, 10))
        self.assertEqual(0, library_index.id3_v24_boundary_rank(lambda *_: b"", 10, 12))
        self.assertEqual(1, library_index.id3_v24_boundary_rank(lambda *_: b"\x00\x00", 10, 8))
        self.assertEqual(0, library_index.id3_v24_boundary_rank(lambda *_: b"!!", 10, 8))
        self.assertEqual([], library_index.decode_id3_frame_values(b"", None))
        self.assertEqual(0, library_index.read_raw_id3v2(io.BytesIO(b"short"), 0, 5, {}, set()))
        self.assertEqual(0, library_index.read_raw_id3v2(io.BytesIO(b"ID3\x05\x00\x00\x00\x00\x00\x00"), 0, 10, {}, set()))
        trunc_frame = self.id3_tag(b"TIT2\x00\x00\x00\x20\x00\x00\x03hi")
        library_index.read_raw_id3v2(io.BytesIO(trunc_frame), 0, len(trunc_frame), {}, set())
        self.assertEqual({}, library_index.read_wav_tags(io.BytesIO(b"short")))
        self.assertEqual({}, library_index.read_aiff_tags(io.BytesIO(b"short")))
        self.assertEqual({}, library_index.read_aiff_tags(io.BytesIO(b"FORM\x00\x00\x00\x02AIFF")))
        self.assertEqual({}, library_index.read_aiff_tags(io.BytesIO(b"FORM\x00\x00\x00\x0cAIFFJUNK\x00\x00\x00\x99")))
        self.assertEqual({}, library_index.read_dsf_tags(io.BytesIO(b"short")))
        self.assertEqual({}, library_index.read_dsf_tags(io.BytesIO(b"DSD " + bytes(24))))
        self.assertEqual({}, library_index.read_dff_tags(io.BytesIO(b"short")))
        self.assertEqual({}, library_index.read_dff_tags(io.BytesIO(b"FRM8" + bytes(8) + b"DSD JUNK" + struct.pack(">Q", 99))))
        self.assertEqual({}, library_index.read_mp3_tags(io.BytesIO(b"ID3\x04\x00\x00\x00\x00\x00\x00")))

        # Empty ID3v2 TIT2 marks title present and blocks ID3v1 fallback, while ID3v1 fills missing fields
        v1 = bytearray(128)
        v1[0:3] = b"TAG"
        v1[3:10] = b"V1Title"
        v1[33:41] = b"V1Artist"
        v1[125:128] = bytes([0, 5, 17])
        empty_tit2 = self.id3_tag(self.id3_frame(b"TIT2", b"\x03   "))
        mp3_vals = library_index.read_mp3_tags(io.BytesIO(empty_tit2 + bytes(v1)))
        self.assertNotIn("title", mp3_vals)
        self.assertEqual(["V1Artist"], mp3_vals["artist"])
        self.assertEqual(["5"], mp3_vals["tracknumber"])
        self.assertEqual(["Rock"], mp3_vals["genre"])

        # APETAG blocks ID3v1; trailing APE before ID3v1; bad APE tag size; truncated/malformed APE items
        ape_vals, ape_pres = {}, set()
        library_index.read_raw_id3v1(io.BytesIO(b"APE" + bytes(v1)), 131, ape_vals, ape_pres)
        self.assertEqual({}, ape_vals)
        ape_before_v1 = self.raw_ape_tag([
            (b"Title", b"\x00ApeTitle\x00Second", 0),
            (b"\xffkey", b"ignored", 0),
            (b"REPLAYGAIN_TRACK_GAIN", b"\xff", 0),
            (b"REPLAYGAIN_ALBUM_GAIN", b"x" * 1025, 0),
        ])
        mp3_ape_v1 = library_index.read_mp3_tags(io.BytesIO(ape_before_v1 + bytes(v1)))
        self.assertEqual(["ApeTitle"], mp3_ape_v1["title"])
        self.assertEqual(["V1Artist"], mp3_ape_v1["artist"])
        bad_ape_footer = b"APETAGEX" + struct.pack("<IIII", 2000, 16, 1, 0) + bytes(8)
        library_index.read_raw_trailing_apev2(io.BytesIO(bad_ape_footer), 32, {}, set())
        library_index.read_raw_ape_items(io.BytesIO(b"short"), 0, 5, 1, {}, set())
        library_index.read_raw_ape_items(io.BytesIO(struct.pack("<II", 50, 0) + b"Title\x00x"), 0, 15, 1, {}, set())

        # read_ape_track: leading APE (without and with footer) + invalid ID3 prefix + non-audio error
        lead_ape = self.raw_ape_tag([(b"Title", b"Lead", 0), (b"Link", b"http://x", 4)], header=True, footer=False)
        wv_combo = b"ID3\x05\x00\x00\x00\x00\x00\x00" + lead_ape + self.wv_audio()
        dur, vals_wv = library_index.read_ape_track(io.BytesIO(wv_combo))
        self.assertAlmostEqual(1.0, dur)
        self.assertEqual(["Lead"], vals_wv["title"])
        lead_ape_foot = self.raw_ape_tag([(b"Title", b"FootLead", 0)], header=True, footer=True)
        _, vals_wv_foot = library_index.read_ape_track(io.BytesIO(lead_ape_foot + self.wv_audio()))
        self.assertEqual(["FootLead"], vals_wv_foot["title"])
        with self.assertRaises(ValueError):
            library_index.read_ape_track(io.BytesIO(b"not audio"))
        # 8 stacked ID3v2 tags loop completion in read_mp3_tags + truncated flags frame + UTF-16BE TXXX
        eight_id3 = self.id3_tag(self.id3_frame(b"TIT2", b"\x03First")) + self.id3_tag(b"") * 7 + b"X"
        self.assertEqual(["First"], library_index.read_mp3_tags(io.BytesIO(eight_id3))["title"])
        short_flagged = self.id3_tag(
            self.id3_frame(b"TIT2", b"\x00\x01", version=4, flags=0x41)
            + self.id3_frame(b"TXXX", b"\x02" + "replaygain_track_gain".encode("utf-16-be") + b"\x00\x00" + "-2 dB".encode("utf-16-be"), version=4)
        )
        sf_vals = library_index.read_mp3_tags(io.BytesIO(short_flagged))
        self.assertEqual(["-2 dB"], sf_vals["replaygain_track_gain"])
        # WAV with non-matching chunk before EOF
        wav_plain = b"RIFF" + struct.pack("<I", 12) + b"WAVEJUNK" + struct.pack("<I", 0)
        self.assertEqual({}, library_index.read_wav_tags(io.BytesIO(wav_plain)))
        # Latin-1 helper & Mutagen ID3 encoding=0 non-latin1 fallback
        from mutagen.id3 import ID3, TIT2
        self.assertEqual("Café", library_index.latin1_text("Caf\xe9", None))
        id3_u = ID3()
        id3_u.add(TIT2(encoding=0, text=["\u3000Title"]))
        self.assertEqual(["\u3000Title"], library_index.id3_values(id3_u)["title"])

    def test_dff_diin_decodes_utf8_and_cjk_tags_matching_firmware(self):
        import cjk_codec
        import dsd_metadata
        from dsd_fixture import chunk, dff

        def dff_with_diin(artist_bytes=None, title_bytes=None):
            raw = bytearray(dff([bytes(32), bytes(32)], 2822400))
            entries = b""
            for tag, payload in ((b"DIAR", artist_bytes), (b"DITI", title_bytes)):
                if payload is not None:
                    entries += chunk(tag, struct.pack(">I", len(payload)) + payload)
            raw += chunk(b"DIIN", entries)
            struct.pack_into(">Q", raw, 4, len(raw) - 12)
            return bytes(raw)

        gbk_table = cjk_codec.CjkTable.parse(cjk_codec.table_bytes(
            {
                b"\xd6\xdc": ord("周"), b"\xbd\xdc": ord("杰"), b"\xc2\xd7": ord("伦"),
                b"\xc6\xdf": ord("七"), b"\xc0\xef": ord("里"), b"\xcf\xe3": ord("香"),
            },
            {
                b"\xa9\x50": ord("周"), b"\xaa\x4e": ord("杰"), b"\xad\xdb": ord("倫"),
                b"\xc2\xf9": ord("雙"), b"\xba\x49": ord("截"), b"\xb4\xd2": ord("棍"),
            },
            {},
        ))

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            # UTF-8 DIAR/DITI without ID3 decodes as "Björk" (not mojibake "BjÃ¶rk")
            utf8_dff = dff_with_diin("Björk".encode("utf-8"), "Björk".encode("utf-8"))
            utf8_path = root / "utf8.dff"
            utf8_path.write_bytes(utf8_dff)
            track = library_index.read_track(root, utf8_path)
            self.assertEqual(("Björk", "Björk"), (track.artist, track.title))
            self.assertEqual({"artist": b"Bj\xc3\xb6rk", "title": b"Bj\xc3\xb6rk"},
                             dsd_metadata.diin_raw_tags(io.BytesIO(utf8_dff)))
            self.assertEqual({"artist": "Bj\xc3\xb6rk", "title": "Bj\xc3\xb6rk"},
                             dsd_metadata.diin_tags(io.BytesIO(utf8_dff)))

            # GBK and Big5 DIAR/DITI decode through cjk_codec when table is provided
            gbk_path = root / "gbk.dff"
            gbk_path.write_bytes(dff_with_diin(bytes.fromhex("d6dcbddcc2d7"),
                                               bytes.fromhex("c6dfc0efcfe3")))
            gbk_track = library_index.read_track(root, gbk_path, gbk_table)
            self.assertEqual(("周杰伦", "七里香"), (gbk_track.artist, gbk_track.title))

            big5_path = root / "big5.dff"
            big5_path.write_bytes(dff_with_diin(bytes.fromhex("a950aa4eaddb"),
                                                bytes.fromhex("c2f9ba49b4d2")))
            big5_track = library_index.read_track(root, big5_path, gbk_table)
            self.assertEqual(("周杰倫", "雙截棍"), (big5_track.artist, big5_track.title))

            # Whitespace-only DIAR/DITI fall back cleanly to folder/filename defaults
            blank_path = root / "blank.dff"
            blank_path.write_bytes(dff_with_diin(b"   \x00", "\u3000".encode("utf-8")))
            blank_track = library_index.read_track(root, blank_path)
            self.assertEqual(("Unknown Artist", "blank"), (blank_track.artist, blank_track.title))

    def test_fullwidth_unicode_numeric_tags_fall_back_like_firmware(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            body = (
                self.id3_frame(b"TRCK", b"\x03" + "０３".encode("utf-8"))
                + self.id3_frame(b"TPOS", b"\x03" + "２".encode("utf-8"))
                + self.id3_frame(b"TDRC", b"\x03" + "２０２６".encode("utf-8"))
            )
            path = root / "09 - Song.mp3"
            path.write_bytes(self.id3_tag(body) + self.mp3_audio())
            track = library_index.read_track(root, path)
            self.assertEqual((9, 1, 0), (track.number, track.disc, track.year))
            self.assertEqual("Song", track.title)
