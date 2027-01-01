import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import library_index

FIXTURES = TOOLS_DIRECTORY.parent / "tests" / "fixtures" / "tags"


def synchsafe_bytes(value):
    return bytes([(value >> 21) & 0x7F, (value >> 14) & 0x7F, (value >> 7) & 0x7F, value & 0x7F])


def id3v2_text_tag(frame_id, text, *, footer=False):
    payload = b"\x03" + text.encode("utf-8")
    frame = frame_id.encode("ascii") + synchsafe_bytes(len(payload)) + b"\x00\x00" + payload
    flags = 0x10 if footer else 0
    header = b"ID3\x04\x00" + bytes([flags]) + synchsafe_bytes(len(frame))
    tail = (b"3DI\x04\x00\x10" + synchsafe_bytes(len(frame))) if footer else b""
    return header + frame + tail


def minimal_ape(descriptor_bytes, frames, blocks_per_frame, final_blocks, rate):
    descriptor = bytearray(descriptor_bytes)
    descriptor[0:4] = b"MAC "
    struct.pack_into("<H", descriptor, 4, 3990)
    struct.pack_into("<II", descriptor, 8, descriptor_bytes, 24)
    header = struct.pack("<HHIIIHHI", 2000, 0, blocks_per_frame, final_blocks, frames, 16, 2, rate)
    return bytes(descriptor) + header


def leading_apev2(key, value, *, with_footer=True):
    raw_value = value.encode("utf-8")
    item = struct.pack("<II", len(raw_value), 0) + key.encode("ascii") + b"\x00" + raw_value
    tag_size = len(item) + (32 if with_footer else 0)
    head_flags = 0xA0000000 | (0 if with_footer else 0x40000000)
    head = b"APETAGEX" + struct.pack("<IIII", 2000, tag_size, 1, head_flags) + bytes(8)
    foot = (b"APETAGEX" + struct.pack("<IIII", 2000, tag_size, 1, 0x80000000) + bytes(8)) if with_footer else b""
    return head + item + foot


def id3v1_tag(title, artist, album, year, track, genre):
    data = bytearray(128)
    data[0:3] = b"TAG"
    data[3:3 + len(title)] = title.encode("latin-1")
    data[33:33 + len(artist)] = artist.encode("latin-1")
    data[63:63 + len(album)] = album.encode("latin-1")
    data[93:97] = year.encode("ascii")
    data[126] = track
    data[127] = genre
    return bytes(data)

FULL = {"title": "Svefn-g-englar ✓", "artist": "Sigur Rós", "album_artist": "Sigur Rós & Friends",
        "album": "Ágætis byrjun", "genre": "Post-Rock", "year": 1999, "disc": 1, "number": 4}

def wavpack_block(total, index=0, samples=1, rate_kind=9, metadata=b""):
    return struct.pack("<4sIHBBIIIII", b"wvpk", 24 + len(metadata), 0x410, 0, 0, total, index,
                       samples, rate_kind << 23 | 1, 0) + metadata


EXPECTED = {
    "tagged.flac": dict(FULL, duration_ms=1000),
    "tagged.ogg": dict(FULL, duration_ms=1001),
    "id3v24.mp3": dict(FULL, duration_ms=1045),
    "id3v23_vbr.mp3": dict(FULL, genre="Rock", duration_ms=1032),
    "aac.m4a": dict(FULL, duration_ms=1023),
    "alac.m4a": dict(FULL, duration_ms=1000),
    "tagged.wav": dict(FULL, duration_ms=1000),
    "tagged.wma": dict(FULL, duration_ms=1000),
    "tagged.ape": dict(FULL, duration_ms=3442),
    "tagged.wv": dict(FULL, duration_ms=1000),
    "tagged.dsf": dict(FULL, duration_ms=100),
    "tagged.dff": dict(FULL, duration_ms=100),
    "id3v1_no_xing.mp3": {"title": "Old Song", "artist": "Old Artist", "album_artist": "Old Artist",
                          "album": "Old Album", "genre": "Rock", "year": 1987, "disc": 1,
                          "number": 7, "duration_ms": 947},
    "untagged.flac": {"title": "untagged", "artist": "Unknown Artist",
                      "album_artist": "Unknown Artist", "album": "tags", "genre": "Unknown Genre",
                      "year": 0, "disc": 1, "number": 0, "duration_ms": 1000},
}


class TrackTagsTest(unittest.TestCase):
    def test_every_stock_format_is_listed(self):
        for suffix in (".flac", ".ogg", ".mp3", ".m4a", ".wav", ".wma", ".ape", ".wv", ".dsf", ".dff"):
            self.assertIn(suffix, library_index.AUDIO_SUFFIXES)

    def test_each_format_reads_its_tags_and_duration(self):
        for name, expected in EXPECTED.items():
            with self.subTest(name=name):
                track = library_index.read_track(FIXTURES.parent, FIXTURES / name)
                self.assertEqual(f"tags/{name}", track.path)
                for field_name, value in expected.items():
                    self.assertEqual(value, getattr(track, field_name), field_name)

    def test_ape_with_id3v2_prefix_footer_leading_apev2_id3v1_and_extended_descriptor(self):
        tagged = (FIXTURES / "tagged.ape").read_bytes()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            prefixed = root / "prefixed.ape"
            prefixed.write_bytes(id3v2_text_tag("TIT2", "From ID3") + tagged)
            track = library_index.read_track(root, prefixed)
            self.assertEqual((FULL["title"], 3442), (track.title, track.duration_ms))

            stacked = root / "stacked.ape"
            stacked.write_bytes(
                id3v2_text_tag("TIT2", "Footer Title", footer=True)
                + id3v2_text_tag("TPE1", "Stacked Artist")
                + minimal_ape(52, 2, 44100, 44100, 44100)
            )
            track = library_index.read_track(root, stacked)
            self.assertEqual(("Footer Title", "Stacked Artist", 2000),
                             (track.title, track.artist, track.duration_ms))

            for index, with_footer in enumerate((False, True)):
                lead = root / f"leading_{index}.ape"
                lead.write_bytes(
                    leading_apev2("Title", "Leading Title", with_footer=with_footer)
                    + minimal_ape(52, 1, 44100, 44100, 44100)
                    + id3v1_tag("V1 Title", "V1 Artist", "V1 Album", "1995", 5, 17)
                )
                track = library_index.read_track(root, lead)
                self.assertEqual(("Leading Title", "V1 Artist", "V1 Album", 1995, 5, "Rock", 1000),
                                 (track.title, track.artist, track.album, track.year,
                                  track.number, track.genre, track.duration_ms))

            extended = root / "extended.ape"
            extended.write_bytes(minimal_ape(64, 3, 73728, 30000, 44100))
            track = library_index.read_track(root, extended)
            self.assertEqual(4024, track.duration_ms)


    def test_wavpack_custom_rates_missing_totals_and_id3v2_prefixes(self):
        custom = bytes([0x02, 1, 0, 0, 0x67, 2, 0x10, 0xB1, 0x02, 0])
        cases = {
            "custom.wv": (wavpack_block(352800, rate_kind=15, metadata=custom), "custom", 2000),
            "counted.wv": (b"".join(wavpack_block(0xFFFFFFFF, index * 44100, 44100)
                                    for index in range(3)), "counted", 3000),
            "piped.wv": (wavpack_block(0, 0, 0) + wavpack_block(0, 0, 44100)
                         + wavpack_block(0, 44100, 44100), "piped", 2000),
            "prefixed.wv": (id3v2_text_tag("TIT2", "From ID3") + wavpack_block(88200),
                            "From ID3", 2000),
            "leading_ape.wv": (leading_apev2("Title", "Leading WV") + wavpack_block(88200),
                               "Leading WV", 2000),
        }
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, (data, title, duration) in cases.items():
                with self.subTest(name=name):
                    (root / name).write_bytes(data)
                    track = library_index.read_track(root, root / name)
                    self.assertEqual((title, duration), (track.title, track.duration_ms))
            truncated = root / "truncated.wv"
            truncated.write_bytes(wavpack_block(88200, metadata=bytes(8))[:32])
            with truncated.open("rb") as handle:
                with self.assertRaises(ValueError):
                    library_index.ape_tag_objects(handle)


if __name__ == "__main__":
    unittest.main()
