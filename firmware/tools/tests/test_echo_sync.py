import contextlib
import io
import os
import struct
import sys
import tempfile
import unicodedata
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest import mock

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import cover_export
import echo_sync
import library_index
from test_cover_export import image_bytes
from test_library_index import write_silent_flac

SCAN_RECORD = struct.Struct("<4sIII16sIIIII")
MEBIBYTE = 1024 * 1024
FIXED_UTC = echo_sync.CardVolume("FAT32", True, False, 0, "")
EXFAT = echo_sync.CardVolume("exFAT", True, True, 0, "")


class MemoryCard:
    def __init__(self):
        self.nodes = []

    def add(self, parent, name, directory, size, modified):
        self.nodes.append([parent, name, directory, size, modified])

    def node(self, name):
        return next(node for node in self.nodes if node[1] == name)

    def list_folder(self, path):
        if path != "/" and not any(node[0] == path for node in self.nodes):
            return None
        return [echo_sync.CardEntry(name.encode("utf-8"), directory, size, modified,
                                    echo_sync.child_path(parent.encode(), name.encode()).decode())
                for parent, name, directory, size, modified in self.nodes if parent == path]

    def fingerprint(self):
        return echo_sync.music_fingerprint(self.list_folder, "/")


def players_test_card():
    card = MemoryCard()
    card.add("/", "AC DC", True, 0, 1)
    card.add("/AC DC", "Back In Black", True, 0, 2)
    card.add("/AC DC/Back In Black", "01 - Hells Bells.flac", False, 31000000, 100)
    card.add("/AC DC/Back In Black", "02 - Shoot to Thrill.flac", False, 29000000, 101)
    card.add("/AC DC/Back In Black", "cover.jpg", False, 80000, 102)
    card.add("/", "Mix.m3u8", False, 400, 3)
    card.add("/", echo_sync.DATA_FOLDER, True, 0, 4)
    card.add("/" + echo_sync.DATA_FOLDER, "library.db", False, 4194304, 5)
    return card


class PlayerFingerprintTest(unittest.TestCase):
    def test_the_players_test_card_gives_the_fingerprint_the_player_stores(self):
        self.assertEqual(echo_sync.Fingerprint(True, 3518657026, 2077149385, 6),
                         players_test_card().fingerprint())

    def test_folders_that_cannot_be_opened_count_as_empty_as_on_the_player(self):
        card = players_test_card()
        card.add("/", "Empty", True, 0, 6)
        card.add("/AC DC", "Live", True, 0, 7)
        self.assertEqual(echo_sync.Fingerprint(True, 732559337, 1706284886, 8),
                         card.fingerprint())

    def test_hidden_entries_do_not_count(self):
        card = players_test_card()
        before = card.fingerprint()
        card.add("/", ".fseventsd", True, 0, 9)
        card.add("/.fseventsd", "0000000001", False, 77, 9)
        card.add("/AC DC/Back In Black", "._01 - Hells Bells.flac", False, 4096, 9)
        card.node("library.db")[4] = 999
        self.assertEqual(before, card.fingerprint())

    def test_files_the_library_ignores_do_not_count(self):
        card = players_test_card()
        before = card.fingerprint()
        card.add("/", "probe1.bin", False, 65536, 9)
        card.add("/AC DC/Back In Black", "notes.txt", False, 120, 9)
        card.add("/AC DC/Back In Black", "scan 01.jpg", False, 900000, 9)
        card.add("/", "System Volume Information", True, 0, 9)
        card.add("/System Volume Information", "WPSettings.dat", False, 12, 9)
        self.assertEqual(before, card.fingerprint())

    def test_the_counted_names_are_the_players(self):
        counted = ["a.flac", "a.ogg", "a.opus", "a.mp3", "a.m4a", "a.m4b", "a.wav", "a.wma", "a.ape", "a.wv", "a.dsf",
                   "a.dff", "a.aiff", "a.aif", "a.aifc", "A.FLAC", "b.m3u", "b.M3U8", "c.cue", "C.CUE", "Folder.JPG", "front.png",
                   "albumart.jpeg", "cover.png", "album.jpg", "Artwork.PNG"]
        ignored = ["x.aac", "x.txt", "x.mp4", "x.flac.txt", "scan 01.jpg",
                   "covers.jpg", "folder.gif"]
        for name in counted:
            self.assertTrue(echo_sync.fingerprint_counts(name.encode(), False), name)
        for name in ignored:
            self.assertFalse(echo_sync.fingerprint_counts(name.encode(), False), name)
        self.assertTrue(echo_sync.fingerprint_counts(b"notes.txt", True))
        self.assertFalse(echo_sync.fingerprint_counts(b"SYSTEM VOLUME INFORMATION", True))

    def test_a_changed_stamp_size_or_name_changes_it(self):
        before = players_test_card().fingerprint()
        for index, field in ((2, 4), (4, 3)):
            card = players_test_card()
            card.nodes[index][field] += 1
            self.assertNotEqual(before, card.fingerprint())
        card = players_test_card()
        card.node("Mix.m3u8")[1] = "Mix 2.m3u8"
        self.assertNotEqual(before, card.fingerprint())

    def test_a_card_deeper_than_the_player_walks_is_incomplete(self):
        card = MemoryCard()
        parent = "/"
        for _ in range(16):
            card.add(parent, "d", True, 0, 1)
            parent = echo_sync.child_path(parent.encode(), b"d").decode()
        self.assertFalse(card.fingerprint().complete)

    def test_the_deepest_folder_the_player_walks_is_complete(self):
        card = MemoryCard()
        parent = "/"
        for _ in range(15):
            card.add(parent, "d", True, 0, 1)
            parent = echo_sync.child_path(parent.encode(), b"d").decode()
        self.assertTrue(card.fingerprint().complete)

    def test_a_path_longer_than_the_player_holds_is_incomplete(self):
        card = MemoryCard()
        card.add("/", "a" * 1022, True, 0, 1)
        self.assertTrue(card.fingerprint().complete)
        card = MemoryCard()
        card.add("/", "a" * 1023, True, 0, 1)
        self.assertFalse(card.fingerprint().complete)

    def test_a_card_without_a_root_is_incomplete(self):
        self.assertFalse(echo_sync.music_fingerprint(lambda location: None, "/").complete)


class StampTest(unittest.TestCase):
    def test_dates_and_times_pack_like_a_fat_directory_entry(self):
        seconds = int(datetime(2026, 1, 1, tzinfo=timezone.utc).timestamp())
        self.assertEqual(0x5C210000, echo_sync.dos_stamp(seconds))
        seconds = int(datetime(2024, 7, 9, 13, 45, 59, tzinfo=timezone.utc).timestamp())
        expected = ((2024 - 1980) << 9 | 7 << 5 | 9) << 16 | 13 << 11 | 45 << 5 | 29
        self.assertEqual(expected, echo_sync.dos_stamp(seconds))

    def test_times_fat_cannot_hold_are_zero(self):
        self.assertEqual(0, echo_sync.dos_stamp(0))
        self.assertEqual(0, echo_sync.dos_stamp(-11644473600))

    def test_a_fixed_offset_shifts_utc_to_the_cards_clock(self):
        volume = echo_sync.CardVolume("FAT32", True, False, 3600, "")
        stat = FakeStat(datetime(2025, 3, 1, 10, 0, 0, tzinfo=timezone.utc))
        entry = echo_sync.host_entry(FakeEntry("a.flac", stat), volume)
        self.assertEqual(echo_sync.dos_stamp(stat.st_mtime_ns // 10 ** 9 + 3600), entry.modified)

    def test_hundredths_of_a_second_are_dropped_as_the_player_does(self):
        written = datetime(2025, 3, 1, 10, 0, 0, tzinfo=timezone.utc)
        exact = echo_sync.host_entry(FakeEntry("a.flac", FakeStat(written)), FIXED_UTC)
        later = FakeStat(written, extra_ns=1_990_000_000)
        self.assertEqual(exact.modified,
                         echo_sync.host_entry(FakeEntry("a.flac", later), FIXED_UTC).modified)

    def test_exfat_times_are_utc_half_seconds_as_the_player_computes(self):
        written = datetime(2026, 7, 11, 13, 32, 22, tzinfo=timezone.utc)
        entry = echo_sync.host_entry(FakeEntry("a.flac", FakeStat(written)), EXFAT)
        self.assertEqual(891888371, entry.modified)
        later = FakeStat(written, extra_ns=1_990_000_000)
        self.assertEqual(891888371, echo_sync.host_entry(FakeEntry("a.flac", later), EXFAT).modified)

    def test_exfat_needs_no_time_zone_guess_on_any_computer(self):
        for platform in ("win32", "darwin", "linux"):
            volume = echo_sync.card_volume("exFAT", "", platform)
            self.assertTrue(volume.exfat)
            self.assertEqual("", volume.caveat)

    def test_exfat_files_of_4_gib_or_more_are_left_out_as_the_player_does(self):
        volume = EXFAT
        stat = FakeStat(datetime(2025, 1, 1, tzinfo=timezone.utc), size=1 << 32)
        self.assertIsNone(echo_sync.host_entry(FakeEntry("big.wav", stat), volume))
        self.assertIsNotNone(echo_sync.host_entry(FakeEntry("big.wav", stat), FIXED_UTC))

    def test_folders_count_with_size_zero(self):
        stat = FakeStat(datetime(2025, 1, 1, tzinfo=timezone.utc), size=4096)
        entry = echo_sync.host_entry(FakeEntry("Album", stat, directory=True), FIXED_UTC)
        self.assertEqual((True, 0), (entry.directory, entry.size))


class FakeStat:
    def __init__(self, moment, size=1000, birth=None, extra_ns=0):
        self.st_mtime_ns = int(moment.timestamp()) * 10 ** 9 + extra_ns
        self.st_mtime = self.st_mtime_ns / 10 ** 9
        self.st_birthtime = self.st_mtime if birth is None else birth
        self.st_size = size


class FakeEntry:
    def __init__(self, name, stat, directory=False):
        self.name, self.path, self.stat_result, self.directory = name, name, stat, directory

    def stat(self, follow_symlinks=True):
        return self.stat_result

    def is_dir(self, follow_symlinks=True):
        return self.directory


class NameTest(unittest.TestCase):
    def test_names_are_utf8(self):
        self.assertEqual("Ältere.m3u".encode("utf-8"), echo_sync.card_name("Ältere.m3u", "win32"))

    def test_a_mac_lists_names_decomposed_and_they_are_recomposed(self):
        decomposed = unicodedata.normalize("NFD", "Ältere.m3u")
        self.assertEqual("Ältere.m3u".encode("utf-8"), echo_sync.card_name(decomposed, "darwin"))

    def test_an_unpaired_surrogate_is_encoded_as_the_player_does(self):
        self.assertEqual(b"a\xed\xa0\x80", echo_sync.card_name("a\ud800", "win32"))


class HostCardTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)

    def tearDown(self):
        self.directory.cleanup()

    def make(self, relative, data=b"x", moment=datetime(2024, 5, 6, 7, 8, 10, tzinfo=timezone.utc)):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        seconds = moment.timestamp()
        os.utime(path, (seconds, seconds))
        return path

    def listed_card(self):
        card = MemoryCard()
        folders = [(str(self.root), "/")]
        while folders:
            folder, card_folder = folders.pop(0)
            for entry in os.scandir(folder):
                stat = entry.stat()
                modified = echo_sync.dos_stamp(stat.st_mtime_ns // 10 ** 9)
                card.add(card_folder, entry.name, entry.is_dir(),
                         0 if entry.is_dir() else stat.st_size, modified)
                if entry.is_dir():
                    path = echo_sync.child_path(card_folder.encode(), entry.name.encode())
                    folders.append((entry.path, path.decode()))
        return card

    def test_a_folder_on_disk_gives_the_fingerprint_of_its_listing(self):
        self.make("Artist/Album/01 - Song.flac", b"12345")
        self.make("Artist/Album/cover.jpg", b"123")
        self.make("Artist/Album/notes.txt")
        self.make(echo_sync.DATA_FOLDER + "/library.db")
        self.make("Mix.m3u8", b"#EXTM3U")
        computed = echo_sync.card_fingerprint(self.root, FIXED_UTC)
        self.assertEqual(self.listed_card().fingerprint(), computed)
        self.assertEqual(5, computed.entries)


class CardFileTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.path = Path(self.directory.name) / "file.bin"
        self.card_file = echo_sync.CardFile("file.bin", 64 * 1024, 16)

    def tearDown(self):
        self.directory.cleanup()

    def test_the_standard_sizes_are_the_ones_the_player_reserves(self):
        self.assertEqual(4 * MEBIBYTE, echo_sync.LIBRARY_FILE.standard_size)
        self.assertEqual(80 * MEBIBYTE, echo_sync.COVERS_FILE.standard_size)
        self.assertEqual(4096, echo_sync.SCAN_FILE.standard_size)

    def test_a_missing_file_is_created_at_the_standard_size(self):
        data = bytes(range(40))
        self.assertEqual(64 * 1024, echo_sync.write_card_file(self.path, data, self.card_file))
        written = self.path.read_bytes()
        self.assertEqual(64 * 1024, len(written))
        self.assertEqual(data, written[:40])
        self.assertEqual(bytes(64 * 1024 - 40), written[40:])

    def test_an_existing_file_is_written_in_place_and_keeps_its_size(self):
        self.path.write_bytes(b"\xAA" * 100_000)
        data = bytes(range(1, 41))
        self.assertEqual(100_000, echo_sync.write_card_file(self.path, data, self.card_file))
        written = self.path.read_bytes()
        self.assertEqual(100_000, len(written))
        self.assertEqual(data, written[:40])
        self.assertEqual(b"\xAA" * (100_000 - 40), written[40:])

    def test_a_file_too_small_for_the_data_grows_to_the_standard_size(self):
        self.path.write_bytes(b"\xAA" * 10)
        echo_sync.write_card_file(self.path, bytes(range(1, 41)), self.card_file)
        self.assertEqual(64 * 1024, self.path.stat().st_size)

    def test_data_bigger_than_the_standard_size_gets_a_file_of_its_size(self):
        data = b"\x01" * (100 * 1024)
        echo_sync.write_card_file(self.path, data, self.card_file)
        self.assertEqual(data, self.path.read_bytes())


class AlbumPathTest(unittest.TestCase):
    def test_a_library_holding_internal_storage_is_refused_for_covers_from_the_card(self):
        import cover_export
        with tempfile.TemporaryDirectory() as directory:
            card = Path(directory)
            source = cover_export.AlbumSource(key=1, title="Album", artist="A",
                                              paths=['"/Music/01 Song.flac'])
            with self.assertRaises(echo_sync.SyncError):
                echo_sync.check_album_paths(card, [source])
            echo_sync.check_album_paths(card, [cover_export.AlbumSource(key=1, artist="A",
                title="Album", paths=["Music/01 Song.flac"])])


class ScanRecordTest(unittest.TestCase):
    def test_the_record_holds_the_magic_both_hashes_the_count_the_firmware_tag_and_an_unknown_internal_half(self):
        tag = b"0.1.0".ljust(16, b"\0")
        snapshot = echo_sync.ScanSnapshot(echo_sync.Fingerprint(True, 0x11223344, 5, 6))
        record = echo_sync.scan_record(snapshot, tag)
        self.assertEqual(b"DSS2" + bytes([0x44, 0x33, 0x22, 0x11]) + struct.pack("<II", 5, 6) + tag +
                         struct.pack("<IIIII", 0, 0, 0, 2, 0), record[:SCAN_RECORD.size])

    def test_a_verified_record_identifies_the_dual_folder_order(self):
        snapshot = echo_sync.ScanSnapshot(echo_sync.Fingerprint(True, 1, 2, 3))
        record = echo_sync.scan_record(snapshot, bytes(16))
        self.assertEqual(struct.pack("<I", 3), record[SCAN_RECORD.size:])

    def test_a_stored_record_reads_back(self):
        snapshot = echo_sync.ScanSnapshot(echo_sync.Fingerprint(True, 1, 2, 3))
        record = echo_sync.scan_record(snapshot, bytes(16))
        self.assertEqual(snapshot, echo_sync.stored_snapshot(record))
        self.assertIsNone(echo_sync.stored_snapshot(bytes(32)))

    def test_the_firmware_tag_is_kept_or_empty(self):
        record = SCAN_RECORD.pack(b"DSS2", 1, 2, 3, b"tag".ljust(16, b"\0"), 0, 0, 0, 2, 0)
        self.assertEqual(b"tag".ljust(16, b"\0"), echo_sync.stored_version(record))
        self.assertEqual(bytes(16), echo_sync.stored_version(b""))


class SyncTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.card = Path(self.directory.name)
        self.folder = self.card / echo_sync.DATA_FOLDER
        album = self.card / "Artist" / "Album"
        album.mkdir(parents=True)
        write_silent_flac(album / "01 - Song.flac", 1)
        (album / "cover.png").write_bytes(image_bytes((255, 0, 0)))

    def tearDown(self):
        self.directory.cleanup()

    def run_sync(self, *arguments):
        output = io.StringIO()
        with (contextlib.redirect_stdout(output), contextlib.redirect_stderr(output),
              mock.patch.object(echo_sync, "mounted_player_drives", return_value=[])):
            status = echo_sync.main([str(self.card), *arguments])
        return status, output.getvalue()

    def prepare_echo(self, covers_size=MEBIBYTE):
        self.folder.mkdir()
        (self.folder / "covers.bin").write_bytes(bytes(covers_size))

    def test_a_sync_writes_the_library_the_covers_and_the_fingerprint(self):
        self.prepare_echo()
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        library = (self.folder / "library.db").read_bytes()
        expected = library_index.encode_library(library_index.build_library(
            *library_index.scan(self.card)[:2]))
        self.assertEqual(4 * MEBIBYTE, len(library))
        self.assertEqual(expected, library[:len(expected)])
        covers = (self.folder / "covers.bin").read_bytes()
        self.assertEqual(MEBIBYTE, len(covers))
        self.assertEqual((b"DSCV", 1, 1), struct.unpack_from("<4sHH", covers))
        scan = (self.folder / "scan.bin").read_bytes()
        self.assertEqual(4096, len(scan))
        volume = echo_sync.detect_volume(self.card)
        self.assertEqual(echo_sync.card_fingerprint(self.card, volume),
                         echo_sync.stored_snapshot(scan).card)
        self.assertIn("Eject the card safely", output.replace("eject", "Eject"))
        self.assertEqual(0, self.run_sync("--check")[0])

    def test_a_matching_fingerprint_with_the_old_folder_order_needs_a_rebuild(self):
        self.prepare_echo()
        self.assertEqual(0, self.run_sync()[0])
        record = self.folder / "scan.bin"
        before = record.read_bytes()
        for suffix in (b"", bytes(4), struct.pack("<I", 1), struct.pack("<I", 2)):
            record.write_bytes(before[:SCAN_RECORD.size] + suffix)
            status, output = self.run_sync("--check")
            self.assertEqual(1, status, output)
            self.assertIn("rebuild", output)

    def test_check_says_a_rebuild_is_needed_when_the_library_is_not_the_current_version(self):
        self.prepare_echo()
        self.assertEqual(0, self.run_sync()[0])
        library = self.folder / "library.db"
        data = bytearray(library.read_bytes())
        struct.pack_into("<H", data, 4, library_index.VERSION - 1)
        library.write_bytes(bytes(data))
        status, output = self.run_sync("--check")
        self.assertEqual(1, status, output)
        self.assertNotIn("won't rescan", output)
        self.assertIn("rebuild", output)

    def test_covers_use_the_players_layout_for_the_cards_file(self):
        self.prepare_echo()
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        covers = (self.folder / "covers.bin").read_bytes()
        slots, stamps_start, records_start = cover_export.stamped_layout(MEBIBYTE)
        self.assertEqual(stamps_start, struct.unpack_from("<I", covers, 12)[0])
        self.assertEqual(records_start, struct.unpack_from("<I", covers, 20)[0])
        art = cover_export.locate_art(self.card, ["Artist/Album/01 - Song.flac"])
        describe = echo_sync.art_describer(echo_sync.detect_volume(self.card))
        stamp = cover_export.stamp_for(art, describe)
        self.assertEqual(stamp, struct.unpack_from("<I", covers, stamps_start)[0])

    def test_sync_preserves_the_neo_cover_size_and_stamp_layout(self):
        self.prepare_echo()
        path = self.folder / "covers.bin"
        stride = (240 * 240 + 56 * 56) * 2
        slots = (MEBIBYTE - 16) // (stride + 12)
        stamps = 16 + 8 * slots
        first = stamps + 4 * slots
        with path.open("r+b") as file:
            file.write(struct.pack("<4sHHHHI", b"DSCV", 1, 0, 240, 56, stamps))
        for args in ((), ("--covers-only",)):
            status, output = self.run_sync(*args)
            self.assertEqual(0, status, output)
            data = path.read_bytes()
            self.assertEqual(MEBIBYTE, len(data))
            self.assertEqual((b"DSCV", 1, 1, 240, 56, stamps), cover_export.HEADER.unpack_from(data))
            self.assertEqual(first, struct.unpack_from("<I", data, 20)[0])
            self.assertEqual(0xF800, struct.unpack_from("<H", data, first + stride - 2)[0])
            art = cover_export.locate_art(self.card, ["Artist/Album/01 - Song.flac"])
            describe = echo_sync.art_describer(echo_sync.detect_volume(self.card))
            stamp = cover_export.stamp_for(art, describe)
            self.assertEqual(stamp, struct.unpack_from("<I", data, stamps)[0])

    def test_cover_files_are_described_with_the_players_name_and_time(self):
        image = self.card / "Artist" / "Album" / "cover.png"
        describe = echo_sync.art_describer(FIXED_UTC)
        expected = echo_sync.card_stamp(image.stat(), FIXED_UTC)
        self.assertEqual((b"cover.png", expected), describe(image))
        unsupported = echo_sync.CardVolume("NTFS", False, False, 0, "")
        self.assertIsNone(echo_sync.art_describer(unsupported))

    def test_the_firmware_tag_in_scan_bin_is_kept(self):
        self.prepare_echo()
        tag = b"0.1.0-abc".ljust(16, b"\0")
        (self.folder / "scan.bin").write_bytes(SCAN_RECORD.pack(b"DSS2", 1, 2, 3, tag, 0, 0, 0, 2, 0) + bytes(4044))
        self.run_sync()
        scan = (self.folder / "scan.bin").read_bytes()
        self.assertEqual(tag, scan[16:32])
        self.assertEqual(4096, len(scan))

    def scan_file_with_a_guard(self):
        record = SCAN_RECORD.pack(b"DSS2", 1, 2, 3, b"tag".ljust(16, b"\0"), 0, 0, 0, 2, 0)
        guard = b"DSSG" + bytes([1, 2, 0, 1]) + struct.pack("<II4I", 7, 8, 9, 10, 11, 12)
        data = bytearray(4096)
        data[:len(record)] = record
        data[512:512 + len(guard)] = guard
        data[600] = 0x5A
        (self.folder / "scan.bin").write_bytes(bytes(data))
        return bytes(data)

    def test_a_sync_clears_the_scan_guard_and_keeps_the_rest_of_scan_bin(self):
        self.prepare_echo()
        before = self.scan_file_with_a_guard()
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        scan = (self.folder / "scan.bin").read_bytes()
        self.assertEqual(bytes(32), scan[512:544])
        self.assertEqual(before[544:], scan[544:])
        self.assertEqual(b"tag".ljust(16, b"\0"), scan[16:32])

    def test_without_a_fingerprint_the_guard_is_still_cleared(self):
        self.prepare_echo()
        before = self.scan_file_with_a_guard()
        status, output = self.run_sync("--no-fingerprint", "--no-covers")
        self.assertEqual(0, status, output)
        scan = (self.folder / "scan.bin").read_bytes()
        self.assertEqual(before[16:512], scan[16:512])
        self.assertEqual(bytes(32), scan[512:544])
        self.assertEqual(before[544:], scan[544:])

    def test_a_covers_only_sync_clears_the_guard_and_keeps_the_fingerprint(self):
        self.prepare_echo()
        self.assertEqual(0, self.run_sync("--no-covers")[0])
        scan = bytearray((self.folder / "scan.bin").read_bytes())
        scan[512:516] = b"DSSG"
        scan[516] = 1
        (self.folder / "scan.bin").write_bytes(bytes(scan))
        status, output = self.run_sync("--covers-only")
        self.assertEqual(0, status, output)
        after = (self.folder / "scan.bin").read_bytes()
        self.assertEqual(bytes(scan[:512]), after[:512])
        self.assertEqual(bytes(32), after[512:544])

    def test_a_dry_run_leaves_the_guard(self):
        self.prepare_echo()
        before = self.scan_file_with_a_guard()
        self.run_sync("--dry-run")
        self.assertEqual(before, (self.folder / "scan.bin").read_bytes())

    def test_a_dry_run_writes_nothing(self):
        self.prepare_echo()
        status, output = self.run_sync("--dry-run")
        self.assertEqual(0, status, output)
        self.assertEqual(["covers.bin"], sorted(path.name for path in self.folder.iterdir()))
        self.assertEqual(bytes(MEBIBYTE), (self.folder / "covers.bin").read_bytes())

    def assert_unverified_scan(self, tag=bytes(16)):
        path = self.folder / "scan.bin"
        self.assertTrue(path.is_file())
        self.assertEqual((b"DSS2", 0, 0, 0, tag, 0, 0, 0, 2, 0),
                         SCAN_RECORD.unpack_from(path.read_bytes()))
        self.assertTrue((self.folder / "library.db").exists())

    def test_no_fingerprint_replaces_a_previous_known_internal_record(self):
        self.prepare_echo()
        tag = b"tag".ljust(16, b"\0")
        record = SCAN_RECORD.pack(b"DSS2", 1, 2, 3, tag, 4, 5, 6, 1, 7)
        (self.folder / "scan.bin").write_bytes(record)
        status, output = self.run_sync("--no-fingerprint", "--no-covers")
        self.assertEqual(0, status, output)
        self.assert_unverified_scan(tag)

    def test_an_incomplete_card_fingerprint_leaves_a_valid_unknown_scan_record(self):
        self.prepare_echo()
        before = echo_sync.Fingerprint(False, 1, 2, 3)
        with mock.patch.object(echo_sync, "take_fingerprint", return_value=before):
            status, output = self.run_sync("--no-covers")
        self.assertEqual(0, status, output)
        self.assert_unverified_scan()

    def test_a_card_change_during_publication_leaves_a_valid_unknown_scan_record(self):
        self.prepare_echo()
        self.assertEqual(0, self.run_sync("--no-covers")[0])
        write = echo_sync.write_card_file

        def change_music(path, data, specification):
            result = write(path, data, specification)
            if path.name == "library.db":
                (self.card / "Added.m3u").write_bytes(b"Artist/Album/01 - Song.flac\n")
            return result

        with mock.patch.object(echo_sync, "write_card_file", side_effect=change_music):
            status, output = self.run_sync("--no-covers")
        self.assertEqual(0, status, output)
        self.assertIn("changed while this ran", output)
        self.assert_unverified_scan()

    def test_a_cover_write_failure_leaves_a_valid_startup_record_for_the_written_library(self):
        self.prepare_echo()
        write = echo_sync.write_card_file

        def fail_covers(path, data, specification):
            if path.name == "covers.bin":
                raise OSError("cover write failed")
            return write(path, data, specification)

        with mock.patch.object(echo_sync, "write_card_file", side_effect=fail_covers):
            status, output = self.run_sync()
        self.assertEqual(2, status, output)
        self.assert_unverified_scan()

    def test_a_failed_fingerprint_promotion_restores_the_unknown_startup_record(self):
        self.prepare_echo()
        write = echo_sync.write_card_file

        def fail_promotion(path, data, specification):
            if path.name == "scan.bin" and SCAN_RECORD.unpack_from(data)[1:4] != (0, 0, 0):
                path.write_bytes(bytes(4096))
                raise OSError("fingerprint write failed")
            return write(path, data, specification)

        with mock.patch.object(echo_sync, "write_card_file", side_effect=fail_promotion):
            status, output = self.run_sync("--no-covers")
        self.assertEqual(2, status, output)
        self.assert_unverified_scan()

    def test_covers_only_uses_the_cards_library(self):
        self.prepare_echo()
        self.run_sync("--no-covers")
        self.assertEqual(bytes(MEBIBYTE), (self.folder / "covers.bin").read_bytes())
        original = library_index.scan
        library_index.scan = lambda *_: self.fail("scanned the music again")
        try:
            status, output = self.run_sync("--covers-only")
        finally:
            library_index.scan = original
        self.assertEqual(0, status, output)
        self.assertEqual(b"DSCV", (self.folder / "covers.bin").read_bytes()[:4])

    def test_a_folder_that_is_not_a_card_is_refused(self):
        status, output = self.run_sync()
        self.assertEqual(2, status)
        self.assertIn("isn't the top of a memory card", output)
        self.assertFalse(self.folder.exists())


class PlaylistLimitTest(unittest.TestCase):
    def test_an_oversized_playlist_returns_a_sync_error(self):
        track = echo_sync.library_index.track_from_tags("Song.flac", {}, 1)
        raw = echo_sync.library_index.RawPlaylist(
            "Oversized", "", [echo_sync.library_index.PlaylistEntry("Song.flac", None)] * 65536)
        with mock.patch.object(echo_sync.library_index, "scan", return_value=([track], [raw], [])):
            with self.assertRaisesRegex(echo_sync.SyncError, "Oversized.*65536"):
                echo_sync.build_library(Path("music"))


class AskForCardTest(unittest.TestCase):
    def test_dragged_and_quoted_paths_are_cleaned_up(self):
        self.assertEqual("E:\\Music", echo_sync.typed_path('  "E:\\Music" ', "win32"))
        self.assertEqual("/Volumes/MY CARD", echo_sync.typed_path("/Volumes/MY\\ CARD ", "darwin"))
        self.assertEqual("/Volumes/MY CARD", echo_sync.typed_path("'/Volumes/MY CARD'", "darwin"))

    def test_only_folders_with_an_echo_folder_are_offered(self):
        with tempfile.TemporaryDirectory() as directory:
            player, other = Path(directory, "player"), Path(directory, "other")
            (player / echo_sync.DATA_FOLDER).mkdir(parents=True)
            other.mkdir()
            self.assertEqual([player], echo_sync.player_cards([other, player,
                                                               Path(directory, "missing")]))

    def test_one_known_card_is_the_default(self):
        card = Path("/Volumes/CARD")
        self.assertEqual(str(card), echo_sync.ask_for_card([card], read=lambda prompt: ""))
        self.assertEqual("/elsewhere",
                         echo_sync.ask_for_card([card], read=lambda prompt: "/elsewhere"))

    def test_an_empty_answer_without_a_known_card_writes_nothing(self):
        with self.assertRaises(echo_sync.SyncError):
            echo_sync.ask_for_card([], read=lambda prompt: " ")

    def test_the_card_can_be_left_out_of_the_command(self):
        self.assertIsNone(echo_sync.parse_arguments([]).card)


if __name__ == "__main__":
    unittest.main()
