import importlib.util
import random
import subprocess
import sys
import tempfile
import unittest
from functools import lru_cache
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import cjk_codec
import cjk_tables
import library_index
from identity import IDENTITY

TOOL = None
if "--tool" in sys.argv:
    at = sys.argv.index("--tool")
    TOOL = sys.argv[at + 1]
    del sys.argv[at:at + 2]

CHARSETS = (cjk_codec.LATIN, cjk_codec.UTF8, cjk_codec.GBK, cjk_codec.BIG5)
SPACES = "".join(chr(c) for c in range(0x09, 0x0E)) + "".join(chr(c) for c in range(0x1C, 0x21)) + \
    "\x85\xa0\u1680\u2028\u2029\u202f\u205f\u3000" + "".join(chr(c) for c in range(0x2000, 0x200B))

READINGS = {"安": "an", "静": "jing", "稻": "dao", "香": "xiang", "七": "qi", "里": "li",
            "周": "zhou", "杰": "jie", "伦": "lun", "倫": "lun", "夜": "ye", "曲": "qu",
            "雙": "shuang", "截": "jie", "棍": "gun", "州": "zhou"}

VECTORS = (
    ("c6dfc0efcfe3", "gbk", "七里香"),
    ("d6dcbddcc2d7", "gbk", "周杰伦"),
    ("d2b9c7fa", "gbk", "夜曲"),
    ("b5becfe3", "gbk", "稻香"),
    ("b0b2beb2", "gbk", "安静"),
    ("4a617920d6dcbddcc2d7", "gbk", "Jay 周杰伦"),
    ("c6dfc0efcfe3a3a86c697665a3a9", "gbk", "七里香（live）"),
    ("c2f9ba49b4d2", "big5", "雙截棍"),
    ("c5a5b6fdb6fdaabab8dc", "big5", "聽媽媽的話"),
    ("a950aa4eaddb", "big5", "周杰倫"),
    ("a95da6b1", "big5", "夜曲"),
    ("e4b883e9878ce9a699", "utf-8", "七里香"),
    ("4a617920e591a8e69db0e4bca6", "utf-8", "Jay 周杰伦"),
    ("426af6726b", "latin", "Bj\xf6rk"),
    ("4d6f74f67268656164", "latin", "Mot\xf6rhead"),
    ("436166e9", "latin", "Caf\xe9"),
    ("43686c6fe9", "latin", "Chlo\xe9"),
    ("4e61ef7665", "latin", "Na\xefve"),
    ("4dfc6c6865696d", "latin", "M\xfclheim"),
    ("4672616ee76f6973", "latin", "Fran\xe7ois"),
    ("52656ee965", "latin", "Ren\xe9e"),
    ("dc626572", "latin", "\xdcber"),
    ("4df6746c6579204372fc65", "latin", "M\xf6tley Cr\xfce"),
    ("53696775722052f373209620c167e6746973206279726a756e", "latin",
     "Sigur R\xf3s \x96 \xc1g\xe6tis byrjun"),
    ("43616ee7e36f20646f20436f7261e7e36f", "latin", "Can\xe7\xe3o do Cora\xe7\xe3o"),
    ("c56c6573756e6420c572687573", "latin", "\xc5lesund \xc5rhus"),
    ("4772f6df65", "latin", "Gr\xf6\xdfe"),
    ("c6df", "latin", "\xc6\xdf"),
    ("c6dfc0", "latin", "\xc6\xdf\xc0"),
    ("cae8edee", "latin", "\xca\xe8\xed\xee"),
    ("cde0f3f2e8ebf3f1", "latin", "\xcd\xe0\xf3\xf2\xe8\xeb\xf3\xf1"),
    ("616263", "utf-8", "abc"),
    ("", "utf-8", ""),
)


@lru_cache(maxsize=1)
def table_data():
    return cjk_codec.codec_table_bytes({ord(key): value for key, value in READINGS.items()})


def table():
    return cjk_codec.CjkTable.parse(table_data())


@lru_cache(maxsize=1)
def release_table_data():
    return cjk_tables.build_cjk_table()


def release_table():
    return cjk_codec.CjkTable.parse(release_table_data())


USER_AREA_SAMPLES = ("aaa1", "aaa1aaa2a1a3", "f8a1f8a2a1a3", "a140a141", "fea1fea2fea3",
                     "aaa1c6dfc0efcfe3", "c6dfaaa1c0ef", "d6dcf8a1bddcc2d7")


def vectors():
    return [(bytes.fromhex(hexed), charset, text) for hexed, charset, text in VECTORS]


class TableTest(unittest.TestCase):
    def test_header_matches_the_shared_layout(self):
        data = table_data()
        self.assertEqual(b"CJKT", data[:4])
        self.assertEqual((48, 48180, 87744, 129728),
                         (cjk_codec.GBK_OFFSET, cjk_codec.BIG5_OFFSET,
                          cjk_codec.PINYIN_INDEX_OFFSET, cjk_codec.PINYIN_STRINGS_OFFSET))
        self.assertEqual(129728 + 8 * len(set(READINGS.values())), len(data))

    def test_damaged_or_truncated_tables_are_ignored(self):
        data = bytearray(table_data())
        self.assertIsNotNone(cjk_codec.CjkTable.parse(bytes(data)))
        for index in (0, 4, 8, 47, 48, 50000, len(data) - 1):
            damaged = bytearray(data)
            damaged[index] ^= 0x01
            self.assertIsNone(cjk_codec.CjkTable.parse(bytes(damaged)), index)
        self.assertIsNone(cjk_codec.CjkTable.parse(bytes(data[:-1])))
        self.assertIsNone(cjk_codec.CjkTable.parse(b""))

    def test_lookups_follow_the_lead_and_trail_slots(self):
        loaded = table()
        self.assertEqual(ord("七"), loaded.code_point(cjk_codec.GBK, 0xC6, 0xDF))
        self.assertEqual(ord("雙"), loaded.code_point(cjk_codec.BIG5, 0xC2, 0xF9))
        self.assertEqual(ord("截"), loaded.code_point(cjk_codec.BIG5, 0xBA, 0x49))
        self.assertEqual(0, loaded.code_point(cjk_codec.GBK, 0xC6, 0x7F))
        self.assertEqual(0, loaded.code_point(cjk_codec.BIG5, 0xC2, 0x80))
        self.assertEqual("zhou", loaded.syllable(ord("周")))
        self.assertEqual("", loaded.syllable(ord("A")))
        self.assertEqual("", loaded.syllable(ord("話")))

    def test_table_is_found_on_internal_storage_before_the_card(self):
        with tempfile.TemporaryDirectory() as card, tempfile.TemporaryDirectory() as internal:
            for root in (card, internal):
                path = Path(root, library_index.IDENTITY.data_directory, "fonts", "cjk.tbl")
                path.parent.mkdir(parents=True)
                path.write_bytes(table_data() if root == internal else b"bad")
            self.assertIsNotNone(cjk_codec.load_table(internal, card))
            self.assertIsNone(cjk_codec.load_table(card))
            self.assertIsNone(cjk_codec.load_table(None))


class DetectionTest(unittest.TestCase):
    def test_shared_vectors_pick_the_expected_charset_and_text(self):
        loaded = table()
        for data, charset, text in vectors():
            with self.subTest(data=data.hex()):
                self.assertEqual(charset, cjk_codec.detect(data, loaded))
                self.assertEqual(text, cjk_codec.decode_tag(data, loaded))

    def test_western_names_stay_latin1(self):
        loaded = table()
        for name in ("Björk", "Motörhead", "Café", "Chloé", "Naïve", "Mülheim", "François",
                     "Renée", "Über", "Mötley Crüe", "Sigur Rós – Ágætis byrjun",
                     "Canção do Coração", "Ålesund Århus", "Größe Straße", "Éléonore",
                     "Hüsker Dü", "Queensrÿche", "Beyoncé – Déjà Vu", "Señor Café Olé"):
            with self.subTest(name=name):
                self.assertEqual(cjk_codec.LATIN, cjk_codec.detect(name.encode("cp1252"), loaded))
                self.assertEqual(name.encode("cp1252").decode("latin-1"),
                                 cjk_codec.decode_tag(name.encode("cp1252"), loaded))

    def test_without_a_table_only_utf8_is_recognised(self):
        self.assertEqual("七里香", cjk_codec.decode_tag("七里香".encode(), None))
        self.assertEqual("\xc6\xdf\xc0\xef\xcf\xe3",
                         cjk_codec.decode_tag("七里香".encode("gbk"), None))

    def test_one_ideograph_needs_cjk_punctuation(self):
        loaded = table()
        self.assertEqual(cjk_codec.LATIN, cjk_codec.detect("周".encode("gbk"), loaded))
        self.assertEqual(cjk_codec.GBK, cjk_codec.detect("周。".encode("gbk"), loaded))


class TextFileTest(unittest.TestCase):
    def test_gbk_cue_sheet_reads_as_chinese_with_a_table(self):
        cue = ('PERFORMER "周杰伦"\nTITLE "七里香"\nFILE "七里香.flac" WAVE\n'
               '  TRACK 01 AUDIO\n    TITLE "夜曲"\n    INDEX 01 00:00:00\n'
               '  TRACK 02 AUDIO\n    TITLE "稻香"\n    INDEX 01 03:00:00\n').encode("gbk")
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory, "a.cue")
            path.write_bytes(cue)
            sheet = library_index.read_cue(path, table())
            plain = library_index.read_cue(path)
        self.assertEqual(("七里香", "周杰伦", "七里香.flac"), (sheet.title, sheet.performer, sheet.file))
        self.assertEqual(["夜曲", "稻香"], [track.title for track in sheet.tracks])
        self.assertEqual(cue.decode("cp1252", errors="replace").split('"')[3], plain.title)

    def test_big5_and_gbk_playlists_resolve_chinese_paths(self):
        for codec, name in (("gbk", "周杰伦/七里香.flac"), ("big5", "周杰倫/雙截棍.flac")):
            with tempfile.TemporaryDirectory() as directory:
                path = Path(directory, "mix.m3u")
                path.write_bytes(("#EXTM3U\n" + name + "\n").encode(codec))
                playlist = library_index.read_playlist(Path(directory), path, table())
            self.assertEqual([name], [entry.path for entry in playlist.entries])

    def test_windows_1252_playlists_are_unchanged(self):
        data = "Björk/Café €.flac\n".encode("cp1252")
        self.assertEqual("Björk/Café €.flac\n", library_index.decode_playlist(data, table()))


@unittest.skipUnless(importlib.util.find_spec("mutagen"), "mutagen is not installed")
class Id3Test(unittest.TestCase):
    def frames(self, frame_type, raw, encoding=0):
        from mutagen.id3 import ID3
        tags = ID3()
        tags.add(frame_type(encoding=encoding, text=raw.decode("latin-1") if encoding == 0 else raw))
        return tags

    def test_latin1_frames_decode_utf8_gbk_and_big5(self):
        from mutagen.id3 import TIT2, TPE1
        loaded = table()
        self.assertEqual(["七里香"], library_index.id3_values(
            self.frames(TIT2, "七里香".encode()), None)["title"])
        self.assertEqual(["七里香"], library_index.id3_values(
            self.frames(TIT2, "七里香".encode("gbk")), loaded)["title"])
        self.assertEqual(["雙截棍"], library_index.id3_values(
            self.frames(TPE1, "雙截棍".encode("big5")), loaded)["artist"])
        self.assertEqual(["Björk"], library_index.id3_values(
            self.frames(TPE1, "Björk".encode("latin-1")), loaded)["artist"])

    def test_text_outside_latin1_is_kept(self):
        self.assertEqual("七", library_index.latin1_text("七", table()))

    def test_unicode_frames_are_left_alone(self):
        from mutagen.id3 import TIT2
        self.assertEqual(["\xc6\xdf\xc0\xef"], library_index.id3_values(
            self.frames(TIT2, "\xc6\xdf\xc0\xef", encoding=1), table())["title"])


class PinyinOrderTest(unittest.TestCase):
    def test_romanised_syllables_are_spaced(self):
        loaded = table()
        self.assertEqual("zhou jie lun", cjk_codec.romanize("周杰伦", loaded))
        self.assertEqual("Jay zhou jie lun", cjk_codec.romanize("Jay周杰伦", loaded))
        self.assertEqual("qi li xiang 2", cjk_codec.romanize("七里香2", loaded))
        self.assertEqual("話", cjk_codec.romanize("話", loaded))
        self.assertEqual("zhou jie lun", library_index.full_reading(loaded, "The 周杰伦"))
        self.assertEqual("", library_index.full_reading(loaded, "Lion"))

    def scan(self, root):
        titles = ["周杰伦", "七里香", "Lion", "稻香", "安静", "州", "Zebra", "話"]
        for title in titles:
            (root / (title + ".mp3")).touch()

        def track(folder, path, legacy=None):
            return library_index.TrackInfo(path.name, path.stem, "A", "A", "B", "Pop", 2001, 1, 0,
                                           0)

        with mock.patch.object(library_index, "read_track", side_effect=track):
            found, lists, errors = library_index.scan(root)
        self.assertEqual([], errors)
        return library_index.build_library(found, lists)

    def test_all_songs_follow_full_pinyin_and_store_jump_letters(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / library_index.IDENTITY.data_directory / "fonts" / "cjk.tbl"
            path.parent.mkdir(parents=True)
            path.write_bytes(table_data())
            model = self.scan(root)
        titles = [model.tracks[number].title for number in model.title_order]
        self.assertEqual(["安静", "稻香", "Lion", "七里香", "Zebra", "州", "周杰伦", "話"], titles)
        encoded = library_index.encode_library(model)
        offset = library_index.SECTION_ENTRY.unpack_from(encoded, library_index.HEADER_PREFIX.size)[0]
        initials = bytes(encoded[offset + number * library_index.TRACK_RECORD.size + 22]
                         for number in model.title_order)
        self.assertEqual(b"adlqzzz" + "話".encode()[:1], initials)


def fuzz_samples(seed, count):
    pool = ([bytes([b]) for b in range(0x21, 0x7F)] + [b" "] * 6 +
            [character.encode(codec) for codec, text in (("gbk", "七里香周杰伦夜曲稻香安静（）。"),
                                                         ("big5", "雙截棍聽媽媽的話周杰倫夜曲"))
             for character in text] +
            [bytes([b]) for b in range(0x80, 0x100)] +
            [character.encode() for character in "七里香é€"])
    chooser = random.Random(seed)
    for _ in range(count):
        yield b"".join(chooser.choice(pool) for _ in range(chooser.randint(1, 24)))


class ReleaseTableTest(unittest.TestCase):
    def test_the_release_table_parses_and_decodes_the_shared_vectors(self):
        loaded = release_table()
        self.assertIsNotNone(loaded)
        for data, charset, text in vectors():
            with self.subTest(data=data.hex()):
                self.assertEqual(charset, cjk_codec.detect(data, loaded))
                self.assertEqual(text, cjk_codec.decode_tag(data, loaded))

    def test_western_names_stay_latin1_with_the_release_table(self):
        loaded = release_table()
        for name in ("Björk", "Motörhead", "Mötley Crüe", "Sigur Rós – Ágætis byrjun", "Größe",
                     "Ålesund Århus", "Beyoncé – Déjà Vu", "Señor Café Olé", "Queensrÿche"):
            with self.subTest(name=name):
                self.assertEqual(cjk_codec.LATIN, cjk_codec.detect(name.encode("cp1252"), loaded))

    def test_gbk_user_areas_are_decoded_but_never_count_as_ideographs(self):
        loaded = release_table()
        self.assertEqual(0xE000, loaded.code_point(cjk_codec.GBK, 0xAA, 0xA1))
        self.assertFalse(cjk_codec.is_ideograph(0xE000))
        for hexed in ("f8a1f8a2a1a3", "a140a141", "fea1fea2fea3"):
            with self.subTest(data=hexed):
                self.assertEqual(cjk_codec.LATIN, cjk_codec.detect(bytes.fromhex(hexed), loaded))
        self.assertEqual("\ue000七里香", cjk_codec.decode_tag(bytes.fromhex("aaa1c6dfc0efcfe3"), loaded))

    def test_table_boundary_validation_and_unreadable_table_file(self):
        self.assertIsNone(cjk_codec.big5_slot(0x7F, 0x40))
        self.assertEqual({}, cjk_codec.codec_pairs("latin-1", cjk_codec.big5_slot))
        raw = bytearray(table_data())
        raw[cjk_codec.PINYIN_STRINGS_OFFSET] = 0
        checksum = cjk_codec.fnv1a(bytes(raw[cjk_codec.HEADER_SIZE:]), cjk_codec.fnv1a(bytes(raw[:44])))
        raw[44:48] = checksum.to_bytes(4, "little")
        loaded = cjk_codec.CjkTable.parse(bytes(raw))
        self.assertEqual("", loaded.syllable(ord("安")))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / IDENTITY.data_directory / "fonts" / "cjk.tbl"
            path.parent.mkdir(parents=True)
            path.write_bytes(b"x")
            with mock.patch.object(Path, "read_bytes", side_effect=OSError("io error")):
                self.assertIsNone(cjk_codec.load_table(root))


@unittest.skipIf(TOOL is None, "the C decoder is supplied by CTest")
class ParityTest(unittest.TestCase):
    table_bytes = staticmethod(table_data)
    extra_samples = ()

    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory()
        cls.path = Path(cls.work.name, "cjk.tbl")
        cls.path.write_bytes(cls.table_bytes())
        cls.loaded = cjk_codec.CjkTable.parse(cls.table_bytes())

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def run_tool(self, commands):
        script = "".join(f"{kind} {data.hex()}\n" for kind, data in commands)
        result = subprocess.run([TOOL, str(self.path)], input=script.encode(), capture_output=True,
                                check=True)
        return result.stdout.decode().split("\n")[:len(commands)]

    def test_tag_decoding_matches_the_c_reader(self):
        loaded = self.loaded
        samples = [data for data, _, _ in vectors()] + list(fuzz_samples(1, 4000)) + \
            [bytes.fromhex(hexed) for hexed in self.extra_samples]
        for data, line in zip(samples, self.run_tool([("t", data) for data in samples])):
            charset, _, text = line.partition(" ")
            with self.subTest(data=data.hex()):
                self.assertEqual(cjk_codec.detect(data, loaded), CHARSETS[int(charset)])
                expected = cjk_codec.decode_tag(data, loaded).replace("\0", "").strip(SPACES)
                self.assertEqual(expected, bytes.fromhex(text).decode())

    def test_playlists_match_the_c_reader(self):
        loaded = self.loaded
        samples = [b"#EXTM3U\n" + b"\n".join(lines) for lines in
                   zip(fuzz_samples(2, 600), fuzz_samples(3, 600), fuzz_samples(4, 600))]
        for data, line in zip(samples, self.run_tool([("p", data) for data in samples])):
            fields = line.split(" ")
            text = cjk_codec.decode_text_file(data, loaded)
            with self.subTest(data=data.hex()):
                self.assertEqual(cjk_codec.guess_legacy(data, loaded) if cjk_codec.detect(data, loaded)
                                 != cjk_codec.UTF8 else cjk_codec.LATIN, CHARSETS[int(fields[0])])
                expected = [entry.path for entry in library_index.parse_m3u(text)]
                self.assertEqual(expected, [bytes.fromhex(field).decode() for field in fields[1:]])

    def test_reading_keys_match_the_python_indexer(self):
        loaded = self.loaded
        titles = ["周杰伦", "The 周杰伦", "Jay周杰伦", "七里香2", "安静", "稻香", "Lion", "話", "州",
                  "夜曲 (Live)", "  七 里  ", "Café 稻香", "ÆØÅ 安静"]
        for title, line in zip(titles, self.run_tool([("k", t.encode()) for t in titles])):
            reading = library_index.full_reading(loaded, title)
            expected = reading + "\0" + library_index.sort_key(title) if reading else \
                library_index.sort_key(title)
            with self.subTest(title=title):
                self.assertEqual(expected, bytes.fromhex(line).decode())


class ReleaseTableParityTest(ParityTest):
    table_bytes = staticmethod(release_table_data)
    extra_samples = USER_AREA_SAMPLES


if __name__ == "__main__":
    unittest.main()
