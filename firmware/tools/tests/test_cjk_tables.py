import contextlib
import hashlib
import io
import json
import os
import struct
import sys
import tempfile
import unittest
import urllib.error
import zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))

import cjk_tables
import fnv

LETTER_STARTS = {"a": 0xB0A1, "b": 0xB0C5, "c": 0xB2C1, "d": 0xB4EE, "e": 0xB6EA, "f": 0xB7A2,
                 "g": 0xB8C1, "h": 0xB9FE, "j": 0xBBF7, "k": 0xBFA6, "l": 0xC0AC, "m": 0xC2E8,
                 "n": 0xC4C3, "o": 0xC5B6, "p": 0xC5BE, "q": 0xC6DA, "r": 0xC8BB, "s": 0xC8F6,
                 "t": 0xCBFA, "w": 0xCDDA, "x": 0xCEF4, "y": 0xD1B9, "z": 0xD4D1}
READING_FIELDS = ("kMandarin", "kTGHZ2013", "kXHC1983", "kHanyuPinyin", "kHanyuPinlu")
TABLE = None


def offline_table():
    global TABLE
    if TABLE is None:
        TABLE = cjk_tables.build_cjk_table()
    return TABLE


def gb2312(code):
    return ord(bytes((code >> 8, code & 0xFF)).decode("gb2312"))


def level_one_codes():
    return [(lead << 8) | trail for lead in range(0xB0, 0xD8) for trail in range(0xA1, 0xFF)
            if (lead << 8) | trail <= 0xD7F9]


def resealed(data):
    data = bytearray(data)
    struct.pack_into("<I", data, 44, fnv.fnv1a(bytes(data[:44]) + bytes(data[48:])))
    return bytes(data)


def unihan_cache():
    try:
        import font_recipe
    except ImportError:
        return None
    path = font_recipe.cache_directory() / cjk_tables.UNIHAN_FILE
    return path if path.is_file() else None


def all_readings(archive):
    readings = {}
    with zipfile.ZipFile(archive) as bundle, bundle.open(cjk_tables.READINGS_FILE) as source:
        for line in io.TextIOWrapper(source, encoding="utf-8"):
            parts = line.rstrip("\n").split("\t")
            if len(parts) != 3 or parts[1] not in READING_FIELDS:
                continue
            found = readings.setdefault(int(parts[0][2:], 16), set())
            for word in parts[2].replace(",", " ").replace(":", " ").split():
                with contextlib.suppress(cjk_tables.CJKTableError):
                    found.add(cjk_tables.plain_syllable(word.split(".")[-1]))
    return readings


class LayoutTest(unittest.TestCase):
    def test_the_header_matches_the_wire_layout_byte_for_byte(self):
        data = offline_table()
        self.assertEqual(48, cjk_tables.HEADER.size)
        self.assertEqual(b"CJKT", data[:4])
        version, flags, size, gbk_offset, gbk_count, big5_offset, big5_count = struct.unpack_from(
            "<HHIIIII", data, 4)
        index_offset, index_count, strings_offset, strings_count, reserved, checksum = struct.unpack_from(
            "<IIIHHI", data, 28)
        self.assertEqual((1, 0, len(data)), (version, flags, size))
        self.assertEqual((48, 24066, 48180, 19782), (gbk_offset, gbk_count, big5_offset, big5_count))
        self.assertEqual((87744, 20992, 129728, 0), (index_offset, index_count, strings_offset, reserved))
        self.assertEqual(129728 + 8 * strings_count, len(data))
        self.assertEqual(fnv.fnv1a(data[:44] + data[48:]), checksum)

    def test_syllables_are_sorted_length_prefixed_eight_byte_slots(self):
        data = offline_table()
        count = struct.unpack_from("<H", data, 40)[0]
        slots = [data[129728 + 8 * number:][:8] for number in range(count)]
        self.assertIn(b"\x04zhou\x00\x00\x00", slots)
        words = [slot[1:1 + slot[0]] for slot in slots]
        self.assertEqual(sorted(set(words)), words)
        number = struct.unpack_from("<H", data, 87744 + 2 * (ord("周") - 0x4E00))[0]
        self.assertEqual(b"\x04zhou\x00\x00\x00", slots[number - 1])

    def test_an_intact_table_verifies_and_reports_what_it_maps(self):
        summary = cjk_tables.verify_cjk_table(offline_table())
        self.assertEqual(3755, summary["readings"])
        self.assertGreater(summary["gbk"], 21000)
        self.assertGreater(summary["big5"], 13000)
        self.assertEqual(len(offline_table()), summary["bytes"])


class EncodingTest(unittest.TestCase):
    def test_gbk_pairs_map_to_the_characters_gb18030_decodes(self):
        data = offline_table()
        self.assertEqual(ord("啊"), cjk_tables.lookup_gbk(data, 0xB0, 0xA1))
        self.assertEqual(ord("丂"), cjk_tables.lookup_gbk(data, 0x81, 0x40))
        self.assertEqual(ord("齄"), cjk_tables.lookup_gbk(data, 0xF7, 0xFE))
        for lead in range(0x81, 0xFF, 7):
            for trail in range(0x40, 0xFF, 5):
                expected = cjk_tables.decode_pair(("gb18030",), lead, trail)
                self.assertEqual(expected, cjk_tables.lookup_gbk(data, lead, trail))

    def test_unassigned_and_out_of_range_gbk_pairs_are_zero_and_user_areas_keep_the_codec_value(self):
        data = offline_table()
        self.assertEqual(0, cjk_tables.lookup_gbk(data, 0x81, 0x7F))
        self.assertEqual(0xE000, cjk_tables.lookup_gbk(data, 0xAA, 0xA1))
        self.assertEqual(0, cjk_tables.lookup_gbk(data, 0x80, 0x40))
        self.assertEqual(0, cjk_tables.lookup_gbk(data, 0xB0, 0xFF))

    def test_big5_pairs_cover_both_trail_ranges(self):
        data = offline_table()
        self.assertEqual(ord("一"), cjk_tables.lookup_big5(data, 0xA4, 0x40))
        self.assertEqual(0x3000, cjk_tables.lookup_big5(data, 0xA1, 0x40))
        self.assertEqual(ord("丑"), cjk_tables.lookup_big5(data, 0xA4, 0xA1))
        self.assertEqual(ord("籲"), cjk_tables.lookup_big5(data, 0xC6, 0x7E))
        self.assertEqual(0, cjk_tables.lookup_big5(data, 0xA4, 0x7F))
        self.assertEqual(0, cjk_tables.lookup_big5(data, 0xA4, 0xA0))
        self.assertEqual(0, cjk_tables.lookup_big5(data, 0xA4, 0xFF))

    def test_big5_entries_follow_the_codec_and_drop_wide_and_combined_characters(self):
        self.assertEqual(0xE000, cjk_tables.bmp_character("\ue000"))
        self.assertEqual(0, cjk_tables.bmp_character("\U00020000"))
        self.assertEqual(0, cjk_tables.bmp_character("Ê\u0304"))
        data = offline_table()
        for lead in range(0x81, 0xFF, 3):
            for trail in (*range(0x40, 0x7F, 4), *range(0xA1, 0xFF, 4)):
                expected = cjk_tables.decode_pair(cjk_tables.BIG5_CODECS, lead, trail)
                self.assertEqual(expected, cjk_tables.lookup_big5(data, lead, trail))


class ReadingTest(unittest.TestCase):
    def test_offline_every_gb2312_level_one_character_has_its_reading(self):
        data = offline_table()
        readings = {code: cjk_tables.lookup_pinyin(data, gb2312(code)) for code in level_one_codes()}
        self.assertEqual(3755, len(readings))
        self.assertNotIn(None, readings.values())
        self.assertEqual("a", cjk_tables.lookup_pinyin(data, ord("啊")))
        self.assertEqual("zhou", cjk_tables.lookup_pinyin(data, ord("周")))
        self.assertEqual("fo", cjk_tables.lookup_pinyin(data, ord("佛")))
        self.assertEqual("lv", cjk_tables.lookup_pinyin(data, ord("绿")))
        self.assertEqual("zuo", cjk_tables.lookup_pinyin(data, ord("座")))

    def test_offline_readings_start_each_letter_at_the_standard_gb2312_code(self):
        data = offline_table()
        codes = level_one_codes()
        for letter, start in LETTER_STARTS.items():
            self.assertTrue(cjk_tables.lookup_pinyin(data, gb2312(start)).startswith(letter), letter)
            before = codes[codes.index(start) - 1] if start != codes[0] else None
            if before is not None:
                self.assertFalse(cjk_tables.lookup_pinyin(data, gb2312(before)).startswith(letter), letter)

    def test_offline_readings_follow_gb2312_order_with_u_umlaut_beside_u(self):
        data = offline_table()
        order = [cjk_tables.lookup_pinyin(data, gb2312(code)) for code in level_one_codes()]
        keys = [(word.replace("v", "u"), word) for word in order]
        self.assertEqual(sorted(keys), keys)

    def test_characters_outside_level_one_or_the_range_have_no_offline_reading(self):
        data = offline_table()
        self.assertIsNone(cjk_tables.lookup_pinyin(data, gb2312(0xD8A1)))
        self.assertIsNone(cjk_tables.lookup_pinyin(data, 0x3400))
        self.assertIsNone(cjk_tables.lookup_pinyin(data, ord("A")))

    def test_unihan_readings_take_the_first_mandarin_reading_and_fold_tones(self):
        lines = ["# comment", "U+884C\tkMandarin\txíng háng", "U+7EFF\tkMandarin\tlǜ",
                 "U+4E00\tkDefinition\tone", "U+3400\tkMandarin\tqiū", "U+5973\tkMandarin\tnǚ\n"]
        readings = cjk_tables.unihan_readings(lines)
        self.assertEqual({0x884C: "xing", 0x7EFF: "lv", 0x5973: "nv"}, readings)
        data = cjk_tables.build_cjk_table(readings)
        cjk_tables.verify_cjk_table(data)
        self.assertEqual("xing", cjk_tables.lookup_pinyin(data, 0x884C))
        self.assertEqual("a", cjk_tables.lookup_pinyin(data, ord("啊")))

    def test_a_reading_that_is_not_a_syllable_is_refused(self):
        for word in ("zhuangzz", "ab1", "ʔa"):
            with self.assertRaises(cjk_tables.CJKTableError):
                cjk_tables.plain_syllable(word)

    @unittest.skipUnless(unihan_cache(), "the pinned Unihan.zip is not cached")
    def test_offline_readings_are_readings_unihan_gives_every_level_one_character(self):
        readings = all_readings(unihan_cache())
        data = offline_table()
        for code in level_one_codes():
            point = gb2312(code)
            self.assertIn(cjk_tables.lookup_pinyin(data, point), readings[point], hex(code))


class DamageTest(unittest.TestCase):
    def test_a_changed_byte_size_or_header_field_is_refused(self):
        data = offline_table()
        damaged = bytearray(data)
        damaged[50000] ^= 1
        cases = [bytes(damaged), data[:-8], data + b"\0" * 8, data[:40],
                 resealed(data[:4] + b"\x02\x00" + data[6:]), resealed(data[:6] + b"\x01\x00" + data[8:]),
                 resealed(data[:12] + struct.pack("<I", 64) + data[16:]),
                 resealed(data[:42] + b"\x01\x00" + data[44:])]
        for case in cases:
            with self.assertRaises(cjk_tables.CJKTableError):
                cjk_tables.verify_cjk_table(case)

    def test_a_damaged_syllable_or_a_reading_past_the_last_syllable_is_refused(self):
        data = offline_table()
        count = struct.unpack_from("<H", data, 40)[0]
        bad_slot = bytearray(data)
        bad_slot[129728:129736] = b"\x02A\x00\x00\x00\x00\x00\x00"
        padding = bytearray(data)
        padding[129728 + 7] = ord("x")
        reading = bytearray(data)
        struct.pack_into("<H", reading, 87744, count + 1)
        for case in (bad_slot, padding, reading):
            with self.assertRaises(cjk_tables.CJKTableError):
                cjk_tables.verify_cjk_table(resealed(bytes(case)))


class SourceTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)

    def test_a_readings_file_is_read_and_an_unpinned_archive_is_refused(self):
        text = self.folder / "Unihan_Readings.txt"
        text.write_text("U+5468\tkMandarin\tzhōu\n", encoding="utf-8")
        self.assertEqual({0x5468: "zhou"}, cjk_tables.read_unihan(text))
        archive = self.folder / "Unihan.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Unihan_Readings.txt", "U+5468\tkMandarin\tzhōu\n")
        with self.assertRaises(cjk_tables.CJKTableError):
            cjk_tables.read_unihan(archive)

    def test_offline_without_a_cache_there_are_no_unihan_readings_and_no_download(self):
        def refuse(url):
            raise AssertionError(url)
        self.assertIsNone(cjk_tables.cached_readings(self.folder, False, refuse))

    def test_a_failed_or_unpinned_download_falls_back_and_keeps_nothing(self):
        def offline(url):
            raise urllib.error.URLError("no network")

        def wrong(url):
            return contextlib.closing(io.BytesIO(b"not the archive"))
        for fetch in (offline, wrong):
            self.assertIsNone(cjk_tables.cached_readings(self.folder, True, fetch))
            self.assertEqual([], list(self.folder.iterdir()))

    def test_a_damaged_cached_archive_is_removed(self):
        (self.folder / "Unihan.zip").write_bytes(b"damaged")
        self.assertIsNone(cjk_tables.cached_readings(self.folder, False))
        self.assertFalse((self.folder / "Unihan.zip").exists())

    def test_the_cli_writes_a_verified_table_offline(self):
        output = self.folder / "cjk.tbl"
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            status = cjk_tables.main(["--output", str(output), "--offline", "--cache", str(self.folder / "c")])
        self.assertEqual(0, status)
        self.assertEqual(offline_table(), output.read_bytes())
        report = json.loads(printed.getvalue())
        self.assertEqual("gb2312", report["readings_from"])
        self.assertEqual(hashlib.sha256(output.read_bytes()).hexdigest(), report["sha256"])

    def test_the_cli_reports_errors_without_a_traceback(self):
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            status = cjk_tables.main(["--output", str(self.folder / "x.tbl"),
                                      "--unihan", str(self.folder / "missing.zip")])
        self.assertEqual(1, status)
        self.assertIn("cjk_tables:", errors.getvalue())


if __name__ == "__main__":
    unittest.main()
