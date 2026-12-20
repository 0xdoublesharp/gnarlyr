import hashlib
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import library_index as index
import pinyin_index as pinyin


def table():
    return pinyin.readings_table([
        "U+5F20\tkMandarin\tzhāng",
        "U+7AE0\tkMandarin\tzhāng",
        "U+674E\tkMandarin\tlǐ",
        "U+738B\tkMandarin\twáng",
        "U+7565\tkMandarin\tlüè",
        "U+5973\tkMandarin\tnǚ",
        "U+957F\tkMandarin\tzhǎng cháng",
        "U+554A\tkMandarin\tā",
        "U+5F20\tkJapaneseOn\tCHOU",
    ])


class PinyinTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name).resolve()
        self.path = self.root / index.IDENTITY.data_directory / "pinyin.bin"

    def test_first_reading_without_tones_and_umlaut_as_v(self):
        data = table()
        self.assertEqual(index.PINYIN_FILE_SIZE, len(data))
        for text, expected in (("The 张", "zhang"), ("王", "wang"), ("李", "li"),
                               ("略", "lve"), ("女", "nv"), ("长", "zhang"), ("啊", "a"),
                               ("あ", ""), ("云", ""), ("", ""), ("The Lion", "")):
            self.assertEqual(expected, index.title_reading(data, text))

    def scan(self):
        root = self.root
        songs = ["章", "张", "王", "李", "Lion", "Zebra", "Ω"]
        for title in songs:
            (root / (title + ".mp3")).touch()

        def track(folder, path, table=None):
            return index.TrackInfo(path.name, path.stem, "A", "A", "B", "Pop", 2001, 1, 0, 0)

        with mock.patch.object(index, "read_track", side_effect=track):
            found, lists, errors = index.scan(root)
        self.assertEqual([], errors)
        return index.build_library(found, lists)

    def test_toggle_all_songs_preserves_album_order_and_stores_jump_letters(self):
        plain = self.scan()
        data = table()
        with mock.patch.object(pinyin, "generate", return_value=data) as generate, \
                mock.patch.object(pinyin, "PINYIN_HASH", hashlib.sha256(data).hexdigest()):
            pinyin.set_pinyin(self.path, False, None)
            pinyin.set_pinyin(self.path, False, None)
            generate.assert_called_once_with(None)
            self.assertEqual(pinyin.LICENSE.read_bytes(),
                             self.path.with_name("pinyin.bin.LICENSE").read_bytes())
            sorted_model = self.scan()
            self.assertEqual([t.title for t in plain.tracks], [t.title for t in sorted_model.tracks])
            titles = [sorted_model.tracks[n].title for n in sorted_model.title_order]
            self.assertEqual(["李", "Lion", "王", "Zebra", "张", "章", "Ω"], titles)
            encoded = index.encode_library(sorted_model)
            offset = index.SECTION_ENTRY.unpack_from(encoded, index.HEADER_PREFIX.size)[0]
            initials = bytes(encoded[offset + n * index.TRACK_RECORD.size + 22]
                             for n in sorted_model.title_order)
            self.assertEqual(b"llwzzz" + "ω".encode()[:1], initials)
            pinyin.set_pinyin(self.path, True, None)
            self.assertFalse(self.path.exists())
            self.assertEqual(index.encode_library(plain), index.encode_library(self.scan()))

    def test_bad_tables_are_ignored_and_unknown_files_preserved(self):
        self.path.parent.mkdir()
        for invalid in (b"PY01", bytes(index.PINYIN_FILE_SIZE)):
            self.path.write_bytes(invalid)
            self.assertIsNone(index.pinyin_table(self.root))
            for disable in (False, True):
                with self.assertRaises(ValueError):
                    pinyin.set_pinyin(self.path, disable, None)
                self.assertEqual(invalid, self.path.read_bytes())
        damaged = bytearray(table())
        damaged[4 + (ord("张") - index.PINYIN_FIRST) * index.PINYIN_BYTES] = 0xFF
        self.assertEqual("", index.title_reading(damaged, "张"))

    def test_unexpected_archive_is_rejected_before_writing(self):
        archive = self.root / "Unihan.zip"
        archive.write_bytes(b"wrong")
        with self.assertRaisesRegex(ValueError, "Unicode"):
            pinyin.set_pinyin(self.path, False, archive)
        self.assertFalse(self.path.exists())


if __name__ == "__main__":
    unittest.main()
