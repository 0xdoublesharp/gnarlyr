import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import cover_export
import library_index
from library_fixture import FIXTURE_TRACKS
from PIL import Image
from test_library_index import write_silent_flac

HEADER = struct.Struct("<4sHHHHI")
ENTRY = struct.Struct("<II")


def image_bytes(color, size=(40, 40), image_format="PNG"):
    buffer = io.BytesIO()
    Image.new("RGB", size, color).save(buffer, format=image_format)
    return buffer.getvalue()


def add_picture(path, data, picture_type):
    from mutagen.flac import FLAC, Picture
    audio = FLAC(path)
    picture = Picture()
    picture.type = picture_type
    picture.mime = "image/png"
    picture.data = data
    audio.add_picture(picture)
    audio.save()


class DsdMetadataTest(unittest.TestCase):
    def test_diin_fields_fill_missing_id3_and_id3_wins(self):
        from dsd_fixture import dff
        from mutagen.dsdiff import DSDIFF
        from mutagen.id3 import TIT2
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Music.dff"
            path.write_bytes(dff([bytes(32), bytes(32)], 2822400,
                                 artist="DIIN artist", title="DIIN title"))
            track = library_index.read_track(root, path)
            self.assertEqual(("DIIN title", "DIIN artist"), (track.title, track.artist))
            audio = DSDIFF(path)
            audio.add_tags()
            audio.tags.add(TIT2(encoding=3, text=["ID3 title"]))
            audio.save()
            track = library_index.read_track(root, path)
            self.assertEqual(("ID3 title", "DIIN artist"), (track.title, track.artist))

    def test_dsf_and_dff_have_id3_artwork_and_library_parity(self):
        from dsd_fixture import dsf, dff
        from mutagen import File
        from mutagen.id3 import TIT2, TPE1, TALB, APIC
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for suffix, builder in (("dsf", dsf), ("dff", dff)):
                path = root / f"Music.{suffix}"
                path.write_bytes(builder([bytes(35280), bytes(35280)], 2822400))
                audio = File(path)
                audio.add_tags()
                audio.tags.add(TIT2(encoding=3, text=["DSD title"]))
                audio.tags.add(TPE1(encoding=3, text=["Artist"]))
                audio.tags.add(TALB(encoding=3, text=["Album"]))
                art = image_bytes((70, 80, 90))
                audio.tags.add(APIC(encoding=3, mime="image/png", type=3, data=art))
                audio.save()
                track = library_index.read_track(root, path)
                self.assertEqual(("DSD title", "Artist", "Album", 100),
                                 (track.title, track.artist, track.album, track.duration_ms))
                self.assertEqual([(3, art)], cover_export.embedded_pictures(path))


class AiffMetadataTest(unittest.TestCase):
    def test_aiff_is_indexed_with_id3_tags_and_embedded_art(self):
        from mutagen.aiff import AIFF
        from mutagen.id3 import TIT2, TPE1, TALB, APIC
        from pcm_fixture import aiff
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Song.aiff"
            path.write_bytes(aiff(bytes(44100 * 4)))
            audio = AIFF(path)
            audio.add_tags()
            audio.tags.add(TIT2(encoding=3, text=["AIFF title"]))
            audio.tags.add(TPE1(encoding=3, text=["Artist"]))
            audio.tags.add(TALB(encoding=3, text=["Album"]))
            art = image_bytes((20, 40, 60))
            audio.tags.add(APIC(encoding=3, mime="image/png", type=3, data=art))
            audio.save()
            track = library_index.read_track(root, path)
            self.assertEqual(("AIFF title", "Artist", "Album", 1000),
                             (track.title, track.artist, track.album, track.duration_ms))
            self.assertEqual([(3, art)], cover_export.embedded_pictures(path))
            self.assertIn(".aiff", library_index.AUDIO_SUFFIXES)
            self.assertIn(".aif", library_index.AUDIO_SUFFIXES)
            self.assertIn(".aifc", library_index.AUDIO_SUFFIXES)


class AlbumKeyTest(unittest.TestCase):
    def test_keys_hash_the_album_artist_a_separator_and_the_title(self):
        expected = cover_export.fnv1a(b"\x1fB", cover_export.fnv1a(b"A"))
        self.assertEqual(expected, cover_export.album_key("A", "B"))

    def test_keys_use_at_most_255_bytes_of_each_name(self):
        long_name = "x" * 300
        self.assertEqual(cover_export.album_key("x" * 255, "t"),
                         cover_export.album_key(long_name, "t"))

    def test_the_empty_hash_is_the_fnv_offset_basis(self):
        self.assertEqual(2166136261, cover_export.fnv1a(b""))


class PixelTest(unittest.TestCase):
    def test_colors_are_packed_as_rgb565(self):
        self.assertEqual(0xF800, cover_export.rgb565(255, 0, 0))
        self.assertEqual(0x07E0, cover_export.rgb565(0, 255, 0))
        self.assertEqual(0x001F, cover_export.rgb565(0, 0, 255))
        self.assertEqual(0xFFFF, cover_export.rgb565(255, 255, 255))

    def test_covers_are_cropped_to_a_centred_square(self):
        image = Image.new("RGB", (30, 10), (0, 0, 255))
        image.paste((255, 0, 0), (10, 0, 20, 10))
        pixels = cover_export.cover_pixels(image, 4)
        self.assertEqual(16, len(pixels))
        self.assertTrue(all(pixel == 0xF800 for pixel in pixels))


class ArtSearchTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        self.album = self.root / "Artist" / "Album"
        self.album.mkdir(parents=True)
        self.track = self.album / "01 - Song.flac"
        write_silent_flac(self.track, 1)

    def tearDown(self):
        self.directory.cleanup()

    def found_color(self):
        data = cover_export.find_art(self.root, ["Artist/Album/01 - Song.flac"])
        return None if data is None else Image.open(io.BytesIO(data)).convert("RGB").getpixel((0, 0))

    def test_an_embedded_front_cover_wins(self):
        add_picture(self.track, image_bytes((0, 255, 0)), 0)
        add_picture(self.track, image_bytes((255, 0, 0)), 3)
        self.assertEqual((255, 0, 0), self.found_color())

    def test_any_embedded_picture_is_used_without_a_front_cover(self):
        add_picture(self.track, image_bytes((0, 255, 0)), 0)
        self.assertEqual((0, 255, 0), self.found_color())

    def test_a_folder_image_is_the_fallback(self):
        (self.album / "Folder.JPG").write_bytes(image_bytes((0, 0, 255), image_format="JPEG"))
        red, green, blue = self.found_color()
        self.assertLess(red, 16)
        self.assertGreater(blue, 240)

    def test_album_and_artwork_folder_names_follow_priority(self):
        (self.album / "artwork.png").write_bytes(image_bytes((0, 0, 255)))
        self.assertEqual((0, 0, 255), self.found_color())
        (self.album / "Album.png").write_bytes(image_bytes((0, 255, 0)))
        self.assertEqual((0, 255, 0), self.found_color())
        (self.album / "albumart.png").write_bytes(image_bytes((255, 0, 0)))
        self.assertEqual((255, 0, 0), self.found_color())

    def test_an_album_without_art_has_none(self):
        self.assertIsNone(self.found_color())

    def test_later_tracks_supply_art_when_the_first_has_none(self):
        second = self.album / "02 - Other.flac"
        write_silent_flac(second, 1)
        add_picture(second, image_bytes((255, 0, 0)), 3)
        data = cover_export.find_art(self.root, ["Artist/Album/01 - Song.flac",
                                                 "Artist/Album/02 - Other.flac"])
        self.assertEqual((255, 0, 0), Image.open(io.BytesIO(data)).getpixel((0, 0)))

    def test_later_embedded_art_precedes_folder_art(self):
        second = self.album / "02 - Other.flac"
        write_silent_flac(second, 1)
        add_picture(second, image_bytes((255, 0, 0)), 3)
        (self.album / "cover.png").write_bytes(image_bytes((0, 0, 255)))
        data = cover_export.find_art(self.root, ["Artist/Album/01 - Song.flac",
                                                 "Artist/Album/02 - Other.flac"])
        self.assertEqual((255, 0, 0), Image.open(io.BytesIO(data)).getpixel((0, 0)))

    def test_a_later_track_replaces_undecodable_embedded_art(self):
        add_picture(self.track, b"not an image", 3)
        second = self.album / "02 - Other.flac"
        write_silent_flac(second, 1)
        add_picture(second, image_bytes((255, 0, 0)), 3)
        data = cover_export.find_art(self.root, ["Artist/Album/01 - Song.flac",
                                                 "Artist/Album/02 - Other.flac"])
        self.assertEqual((255, 0, 0), Image.open(io.BytesIO(data)).getpixel((0, 0)))

    def test_folder_images_are_ordered_by_their_name_bytes_as_on_the_player(self):
        (self.album / "folder.jpg").write_bytes(image_bytes((0, 0, 255), image_format="JPEG"))
        (self.album / "Folder.png").write_bytes(image_bytes((255, 0, 0)))
        if len(list(self.album.glob("*older*"))) < 2:
            self.skipTest("the file system folds case")
        self.assertEqual("Folder.png", cover_export.folder_image(self.album).name)

    def test_a_folder_image_replaces_embedded_art_that_does_not_decode(self):
        add_picture(self.track, image_bytes((0, 255, 0))[:30], 3)
        (self.album / "cover.png").write_bytes(image_bytes((0, 0, 255)))
        self.assertEqual((0, 0, 255), self.found_color())

    def test_embedded_art_the_player_cannot_decode_falls_back_too(self):
        add_picture(self.track, image_bytes((0, 255, 0), image_format="GIF"), 3)
        (self.album / "cover.png").write_bytes(image_bytes((0, 0, 255)))
        self.assertEqual((0, 0, 255), self.found_color())

    def test_unusable_art_without_a_folder_image_is_no_art(self):
        add_picture(self.track, b"not an image", 3)
        self.assertIsNone(self.found_color())

    def test_a_missing_track_counts_as_no_art(self):
        (self.album / "Folder.JPG").write_bytes(image_bytes((0, 0, 255), image_format="JPEG"))
        data = cover_export.find_art(self.root, ["Artist/Album/missing.flac"])
        self.assertIsNotNone(data)


class FormatPictureTest(unittest.TestCase):
    TAGS = TOOLS_DIRECTORY.parent / "tests" / "fixtures" / "tags"

    def test_art_inside_mp4_ape_and_wma_files_is_found_as_a_front_cover(self):
        from tag_fixture import cover_jpeg
        for name in ("aac.m4a", "alac.m4a", "tagged.ape", "tagged.wv", "tagged.wma"):
            with self.subTest(name=name):
                pictures = cover_export.embedded_pictures(self.TAGS / name)
                self.assertEqual([(cover_export.FRONT_COVER, cover_jpeg())], pictures)

    def test_ogg_and_opus_pictures_are_read_from_their_comments(self):
        from tag_fixture import cover_jpeg
        for name in ("tagged.ogg", "tagged.opus"):
            with self.subTest(name=name):
                pictures = cover_export.embedded_pictures(self.TAGS / name)
                self.assertEqual([(cover_export.FRONT_COVER, cover_jpeg())], pictures)

    def test_ogg_pictures_that_are_not_base64_are_skipped(self):
        self.assertEqual([], cover_export.ogg_pictures({"metadata_block_picture": ["%%%"]}))

    def test_an_ape_back_cover_is_not_a_front_cover(self):
        self.assertEqual((cover_export.OTHER_PICTURE, b"jpeg"),
                         cover_export.ape_picture("Cover Art (Back)", b"back.jpg\x00jpeg"))
        self.assertIsNone(cover_export.ape_picture("Cover Art (Front)", b"no terminator"))

    def test_prefixed_and_extended_ape_files_keep_apev2_then_id3v2_cover_precedence(self):
        from mutagen.id3 import ID3, APIC
        from tag_fixture import cover_jpeg
        from test_track_tags import minimal_ape
        tagged = (self.TAGS / "tagged.ape").read_bytes()
        id3_art = image_bytes((10, 20, 30))
        lead_art = image_bytes((40, 50, 60))
        id3_buf = io.BytesIO()
        id3 = ID3()
        id3.add(APIC(encoding=3, mime="image/png", type=3, data=id3_art))
        id3.save(id3_buf)
        id3_bytes = id3_buf.getvalue()
        item_val = b"cover.png\x00" + lead_art
        item = struct.pack("<II", len(item_val), 2) + b"Cover Art (Front)\x00" + item_val
        lead_ape = (b"APETAGEX" + struct.pack("<IIII", 2000, len(item), 1, 0xE0000000)
                    + bytes(8) + item)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            both = root / "both.ape"
            both.write_bytes(id3_bytes + tagged)
            self.assertEqual(cover_jpeg(),
                             cover_export.chosen_picture(cover_export.embedded_pictures(both)))

            id3_only = root / "id3_only.ape"
            id3_only.write_bytes(id3_bytes + minimal_ape(64, 1, 44100, 44100, 44100))
            self.assertEqual([(cover_export.FRONT_COVER, id3_art)],
                             cover_export.embedded_pictures(id3_only))

            leading = root / "leading.ape"
            leading.write_bytes(lead_ape + minimal_ape(64, 1, 44100, 44100, 44100))
            self.assertEqual([(cover_export.FRONT_COVER, lead_art)],
                             cover_export.embedded_pictures(leading))

    def test_a_wma_picture_skips_its_mime_type_and_description(self):
        mime = "image/png".encode("utf-16-le") + b"\x00\x00"
        description = "x".encode("utf-16-le") + b"\x00\x00"
        data = struct.pack("<BI", 4, 3) + mime + description + b"png"
        self.assertEqual((4, b"png"), cover_export.asf_picture(data))
        self.assertIsNone(cover_export.asf_picture(struct.pack("<BI", 3, 99) + mime + b"\x00\x00"))


class DecodableTest(unittest.TestCase):
    def jpeg_with_frame(self, marker, precision=8, components=3):
        frame = bytes([precision, 0, 8, 0, 8, components])
        return b"\xff\xd8\xff\xe0\x00\x04ab\xff" + bytes([marker]) + b"\x00\x0b" + frame

    def test_baseline_extended_and_progressive_jpeg_and_png_are_decodable(self):
        for marker in (0xC0, 0xC1, 0xC2):
            self.assertTrue(cover_export.player_decodable(self.jpeg_with_frame(marker)))
        self.assertTrue(cover_export.player_decodable(image_bytes((1, 2, 3))))
        self.assertTrue(cover_export.player_decodable(self.jpeg_with_frame(0xC0, components=4)))

    def test_lossless_arithmetic_and_twelve_bit_jpeg_are_not(self):
        for marker in (0xC3, 0xC9, 0xCA):
            self.assertFalse(cover_export.player_decodable(self.jpeg_with_frame(marker)))
        self.assertFalse(cover_export.player_decodable(self.jpeg_with_frame(0xC0, precision=12)))
        self.assertFalse(cover_export.player_decodable(self.jpeg_with_frame(0xC0, components=2)))

    def test_other_formats_are_not(self):
        self.assertFalse(cover_export.player_decodable(image_bytes((1, 2, 3), image_format="GIF")))
        self.assertFalse(cover_export.player_decodable(b""))


class OrientationTest(unittest.TestCase):
    def test_jpeg_exif_orientation_is_applied(self):
        image = Image.new("RGB", (40, 20), (255, 0, 0))
        exif = Image.Exif()
        exif[0x0112] = 6
        buffer = io.BytesIO()
        image.save(buffer, "JPEG", exif=exif.tobytes())
        self.assertEqual((20, 40), cover_export.load_image(buffer.getvalue()).size)


class EncodeCoversTest(unittest.TestCase):
    def test_command_can_export_native_neo_pixels_without_an_intermediate_resize(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            album = root / "Artist" / "Album"
            album.mkdir(parents=True)
            write_silent_flac(album / "01 - Song.flac", 1)
            image = Image.new("RGB", (240, 240), "red")
            image.putpixel((238, 239), (0, 0, 255))
            image.save(album / "cover.png")
            output = root / "covers.bin"
            self.assertEqual(0, cover_export.main(["--music", str(root), "--output", str(output),
                                                  "--cover-size", "240"]))
            data = output.read_bytes()
        self.assertEqual((b"DSCV", 1, 1, 240, 56, 0), HEADER.unpack_from(data))
        offset = ENTRY.unpack_from(data, HEADER.size)[1]
        self.assertEqual(offset + (240 * 240 + 56 * 56) * 2, len(data))
        self.assertEqual((0x001F, 0xF800), struct.unpack_from("<HH", data, offset + 240 * 240 * 2 - 4))

    def test_only_a_supported_neo_header_can_select_240_pixel_covers(self):
        capacity = 1024 * 1024
        for header in (b"", b"DSCV", HEADER.pack(b"????", 1, 1, 240, 56, 0),
                       HEADER.pack(b"DSCV", 2, 1, 240, 56, 0),
                       HEADER.pack(b"DSCV", 1, 1, 112, 56, 0),
                       HEADER.pack(b"DSCV", 1, 1, 222, 56, 0),
                       HEADER.pack(b"DSCV", 1, 1, 240, 64, 0),
                       HEADER.pack(b"DSCV", 1, 20, 240, 56, 0),
                       HEADER.pack(b"DSCV", 1, 1, 240, 56, capacity)):
            with self.subTest(header=header):
                self.assertEqual(222, cover_export.cached_cover_size(header, capacity))
        valid = HEADER.pack(b"DSCV", 1, 1, 240, 56, 0)
        self.assertEqual(240, cover_export.cached_cover_size(valid, capacity))

    def test_the_header_and_index_describe_sorted_records(self):
        red = Image.new("RGB", (8, 8), (255, 0, 0))
        blue = Image.new("RGB", (8, 8), (0, 0, 255))
        data = cover_export.encode_covers({900: red, 100: blue})
        magic, version, count, full, half, reserved = HEADER.unpack_from(data, 0)
        self.assertEqual((b"DSCV", 1, 2, 222, 56, 0), (magic, version, count, full, half, reserved))
        first_key, first_offset = ENTRY.unpack_from(data, HEADER.size)
        second_key, second_offset = ENTRY.unpack_from(data, HEADER.size + ENTRY.size)
        self.assertEqual((100, 900), (first_key, second_key))
        record = 222 * 222 * 2 + 56 * 56 * 2
        self.assertEqual(record, second_offset - first_offset)
        self.assertEqual(len(data), second_offset + record)
        self.assertEqual(0x001F, struct.unpack_from("<H", data, first_offset)[0])
        half_start = second_offset + 222 * 222 * 2
        self.assertEqual(0xF800, struct.unpack_from("<H", data, half_start)[0])


class ArtStampTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        self.album = self.root / "Artist" / "Album"
        self.album.mkdir(parents=True)
        self.track = self.album / "01 - Song.flac"
        write_silent_flac(self.track, 1)

    def tearDown(self):
        self.directory.cleanup()

    def expected(self, path, numbers):
        return cover_export.fnv1a(struct.pack("<III", *numbers), cover_export.fnv1a(path))

    def test_embedded_art_is_identified_by_the_picture_bytes(self):
        import zlib
        picture = image_bytes((255, 0, 0))
        add_picture(self.track, picture, 3)
        art = cover_export.locate_art(self.root, ["Artist/Album/01 - Song.flac"])
        self.assertEqual(zlib.crc32(picture), cover_export.stamp_for(art))

    def test_a_cover_file_hashes_its_card_path_size_and_time(self):
        image = self.album / "cover.png"
        image.write_bytes(image_bytes((0, 0, 255)))
        art = cover_export.locate_art(self.root, ["Artist/Album/01 - Song.flac"])
        stamp = cover_export.stamp_for(art, lambda path: (path.name.encode("utf-8"), 77))
        numbers = (image.stat().st_size, 77, cover_export.FILE_ART)
        self.assertEqual(self.expected(b"/Artist/Album/cover.png", numbers), stamp)

    def test_a_cover_file_at_the_top_of_the_card_has_one_slash(self):
        image = self.root / "cover.png"
        image.write_bytes(image_bytes((0, 0, 255)))
        write_silent_flac(self.root / "Song.flac", 1)
        art = cover_export.locate_art(self.root, ["Song.flac"])
        stamp = cover_export.stamp_for(art, lambda path: (path.name.encode("utf-8"), 5))
        numbers = (image.stat().st_size, 5, cover_export.FILE_ART)
        self.assertEqual(self.expected(b"/cover.png", numbers), stamp)

    def test_a_cover_file_without_the_players_time_gets_no_stamp(self):
        (self.album / "cover.png").write_bytes(image_bytes((0, 0, 255)))
        art = cover_export.locate_art(self.root, ["Artist/Album/01 - Song.flac"])
        self.assertEqual(cover_export.UNKNOWN_STAMP, cover_export.stamp_for(art))
        self.assertEqual(cover_export.UNKNOWN_STAMP, cover_export.stamp_for(art, lambda path: None))


class EncodeStampedTest(unittest.TestCase):
    def test_records_sit_in_the_players_slots_with_a_stamp_each(self):
        record = (bytes(range(256)) * 410)[:cover_export.RECORD_BYTES]
        capacity = cover_export.HEADER.size + 5 * cover_export.SLOT_BYTES + 100
        data = cover_export.encode_stamped({900: record, 100: record}, {900: 9, 100: 1}, capacity)
        slots, stamps_start, records_start = cover_export.stamped_layout(capacity)
        self.assertEqual(5, slots)
        self.assertEqual((b"DSCV", 1, 2, 222, 56, stamps_start), HEADER.unpack_from(data, 0))
        self.assertEqual((100, records_start), ENTRY.unpack_from(data, HEADER.size))
        self.assertEqual((900, records_start + cover_export.RECORD_BYTES),
                         ENTRY.unpack_from(data, HEADER.size + ENTRY.size))
        self.assertEqual((1, 9), struct.unpack_from("<II", data, stamps_start))
        self.assertEqual(records_start + 2 * cover_export.RECORD_BYTES, len(data))
        self.assertEqual(record, data[records_start:records_start + cover_export.RECORD_BYTES])

    def test_albums_past_the_last_slot_are_left_out(self):
        record = bytes(cover_export.RECORD_BYTES)
        capacity = cover_export.stamped_size(1)
        data = cover_export.encode_stamped({1: record, 2: record}, {}, capacity)
        self.assertEqual(1, HEADER.unpack_from(data, 0)[2])
        self.assertEqual(capacity, len(data))
        self.assertEqual(0, struct.unpack_from("<I", data, cover_export.stamped_layout(capacity)[1])[0])

    def test_a_record_of_the_wrong_size_is_refused(self):
        with self.assertRaises(ValueError):
            cover_export.encode_stamped({1: b"short"}, {}, cover_export.stamped_size(1))


class AlbumCoversTest(unittest.TestCase):
    def test_track_and_disc_pictures_do_not_split_an_album_or_repeat_its_pixels(self):
        red, blue, green = (image_bytes(color) for color in ((255, 0, 0), (0, 0, 255), (0, 255, 0)))
        album = cover_export.album_key("Artist", "Live")
        files = [f"{i}.flac" for i in range(8)]
        source = cover_export.AlbumSource(album, "Live", "Artist", [files[0], *files],
                                          discs=[1, 1, 1, 1, 2, 2, 2, 3, 3])
        converted = []

        def convert(image):
            converted.append(image.getpixel((0, 0)))
            return cover_export.cover_record(image)

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for path, picture in zip(files, (red, blue, red, None, green, red, red, green)):
                write_silent_flac(root / path, 1)
                if picture:
                    add_picture(root / path, picture, 3)
            covers = cover_export.collect_covers(root, [source, source], convert)
        self.assertEqual([(255, 0, 0), (0, 0, 255), (0, 255, 0)], converted)
        back_to_red = cover_export.track_key(files[5])
        second_disc = cover_export.disc_key(album, 2)
        last = cover_export.track_key(files[7])
        self.assertEqual({album, cover_export.track_key(files[1]), second_disc, back_to_red, last},
                         set(covers.records))
        self.assertEqual([], covers.missing)
        capacity = cover_export.stamped_size(len(covers.records))
        data = cover_export.encode_stamped(covers.records, covers.stamps, capacity)
        offsets = dict(ENTRY.unpack_from(data, HEADER.size + i * ENTRY.size) for i in range(5))
        self.assertEqual(offsets[album], offsets[back_to_red])
        self.assertEqual(offsets[second_disc], offsets[last])
        self.assertEqual(3, len(set(offsets.values())))

    def test_a_damaged_picture_does_not_hide_later_tracks_or_replace_the_album(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            paths = ["1.flac", "2.flac", "3.flac"]
            for path in paths:
                write_silent_flac(root / path, 1)
            add_picture(root / paths[0], b"broken", 3)
            add_picture(root / paths[1], image_bytes((255, 0, 0)), 3)
            add_picture(root / paths[2], image_bytes((0, 0, 255)), 3)
            source = cover_export.AlbumSource(123, "Singles", "Artist", paths)
            covers = cover_export.collect_covers(root, [source])
        self.assertEqual((255, 0, 0), covers.records[123].getpixel((0, 0)))
        self.assertEqual((0, 0, 255), covers.records[cover_export.track_key(paths[2])].getpixel((0, 0)))
        self.assertNotIn(cover_export.track_key(paths[0]), covers.records)

    def test_untagged_files_keep_only_their_own_embedded_pictures(self):
        pictured, bare = "A.flac", "B.flac"
        red = image_bytes((255, 0, 0))
        green = image_bytes((0, 255, 0))
        title = library_index.UNKNOWN_ALBUM
        source = cover_export.AlbumSource(cover_export.album_key("Artist", title), title,
                                          "Artist", [pictured, bare, pictured])
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for path in (pictured, bare):
                write_silent_flac(root / path, 1)
            add_picture(root / pictured, red, 3)
            (root / "cover.png").write_bytes(green)
            covers = cover_export.collect_covers(root, [source], lambda image: image.tobytes())
            self.assertEqual({cover_export.track_key(pictured): Image.open(io.BytesIO(red)).tobytes()}, covers.records)
            self.assertEqual(cover_export.fnv1a(b"\0A.flac"), cover_export.track_key(pictured))
            self.assertEqual(["Artist - B.flac"], covers.missing)

    def test_every_album_gets_its_key_from_the_library_names(self):
        model = library_index.build_library(FIXTURE_TRACKS)
        albums = cover_export.album_sources(model)
        self.assertEqual(len(model.albums), len(albums))
        first = model.albums[0]
        artist = model.album_artists[first.album_artist].name
        self.assertEqual(cover_export.album_key(artist, first.title), albums[0].key)
        self.assertIn("AC DC/Back In Black/1-01 - Hells Bells.flac", albums[0].paths)


class LibraryFileSourcesTest(unittest.TestCase):
    def test_sources_read_from_a_library_file_match_the_scanned_ones(self):
        model = library_index.build_library(FIXTURE_TRACKS)
        data = library_index.encode_library(model)
        self.assertEqual(cover_export.album_sources(model),
                         cover_export.album_sources_from_library(data))

    def test_a_file_that_is_not_a_library_is_refused(self):
        with self.assertRaises(ValueError):
            cover_export.album_sources_from_library(b"NOPE" + bytes(200))

    def test_the_command_uses_the_library_file_instead_of_scanning(self):
        model = library_index.build_library(FIXTURE_TRACKS)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            library = root / "library.db"
            library.write_bytes(library_index.encode_library(model))
            output = root / "covers.bin"
            original = library_index.scan
            library_index.scan = lambda *_: self.fail("scanned the music again")
            try:
                status = cover_export.main(["--music", str(root), "--library", str(library),
                                            "--output", str(output)])
            finally:
                library_index.scan = original
            self.assertEqual(0, status)
            self.assertEqual(b"DSCV", output.read_bytes()[:4])

    def test_unrecognized_ape_or_wavpack_file_returns_no_embedded_pictures(self):
        with tempfile.TemporaryDirectory() as directory:
            broken = Path(directory) / "broken.wv"
            broken.write_bytes(b"not wavpack")
            self.assertEqual([], cover_export.embedded_pictures(broken))


if __name__ == "__main__":
    unittest.main()
