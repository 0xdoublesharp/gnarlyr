import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import MUSIC_ALL_SONGS_ROW, PlayerImageHarness, IDENTITY, main, settings_file

import cover_export
import echo_sync
import library_index
from player_emulator.fat_volume import FIXED_DATE, FIXED_TIME, Fat32Volume
from player_emulator.playback import Rig
from player_emulator.power import DecoderLoad
from test_44_high_rate_feed import EASY_THEN_BUSY, encode, flac, price_core_0

ARTIST = "SkiiTour"
ALBUM = "Bluetard Bliss Vol 1"
TITLE = "SkiiTour - Bluetard Bliss Vol 1"
COVER_FULL_STYLE_BYTE = 0x44
PANEL_WIDTH = 480
PANEL_HEIGHT = 222
FIRST_VISIBLE_ROW = 49
COVER_SIZE = 222
LEGACY_FULL_SIZE = 112
LEGACY_HALF_SIZE = 56
CHECK_A = 0xF800
CHECK_B = 0x07E0
LEGACY_COLOR = 0x07E0
HOME_ART_LEFT = 340
BUTTON_HINT_MS = 3200
# In portrait the title scrolls past once before the screen settles.
TITLE_PASS_MS = 6200
HOME_CAPTION_TOP = 152
HOME_CAPTION_BOTTOM = 218


def wav_track():
    rate = 8000
    pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * (rate * 12 // 8)
    wave = (
        b"WAVE"
        + struct.pack("<4sIHHIIHH4sI", b"fmt ", 16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm))
        + pcm
    )
    return struct.pack("<4sI", b"RIFF", len(wave)) + wave


def checkerboard_record():
    full = bytearray(COVER_SIZE * COVER_SIZE * 2)
    for y in range(COVER_SIZE):
        for x in range(COVER_SIZE):
            color = CHECK_A if (x + y) & 1 else CHECK_B
            struct.pack_into("<H", full, (y * COVER_SIZE + x) * 2, color)
    half = struct.pack("<H", CHECK_A) * (LEGACY_HALF_SIZE * LEGACY_HALF_SIZE)
    return bytes(full) + half


def legacy_112_cache(key):
    header = struct.pack("<4sHHHHI", b"DSCV", 1, 1, LEGACY_FULL_SIZE, LEGACY_HALF_SIZE, 0)
    entry = struct.pack("<II", key, 24)
    pixels = struct.pack("<H", LEGACY_COLOR) * (
        LEGACY_FULL_SIZE * LEGACY_FULL_SIZE + LEGACY_HALF_SIZE * LEGACY_HALF_SIZE
    )
    return header + entry + pixels


def list_folder(node):
    stamp = FIXED_DATE << 16 | FIXED_TIME
    return [
        echo_sync.CardEntry(
            child.name.encode(),
            child.directory,
            0 if child.directory else child.size,
            stamp,
            child,
        )
        for child in node.children
    ]


def build_volume(tag, orientation, covers_bytes, media_name="01 Track.wav", media_bytes=None):
    volume = Fat32Volume()
    data = wav_track() if media_bytes is None else media_bytes
    volume.add_directory(ARTIST)
    folder = ARTIST + "/" + ALBUM
    volume.add_directory(ALBUM, ARTIST)
    volume.add_file(media_name, data, None, folder, long_name=True)
    track = library_index.TrackInfo(
        path=folder + "/" + media_name,
        title=TITLE,
        artist=ARTIST,
        album_artist=ARTIST,
        album=ALBUM,
        genre="Electronic",
        year=2024,
        disc=1,
        number=1,
        duration_ms=12000,
    )
    database = library_index.encode_library(library_index.build_library([track]))
    card_print = echo_sync.music_fingerprint(lambda _: [], None)
    internal_print = echo_sync.music_fingerprint(list_folder, volume.root)
    snapshot = echo_sync.ScanSnapshot(card_print, internal_print, 0)
    version = (IDENTITY.version + "-" + tag).encode()[:15].ljust(16, b"\0")
    scan = echo_sync.scan_record(snapshot, version).ljust(4096, b"\0")
    volume.add_directory(IDENTITY.data_directory)
    volume.add_file("library.db", database, None, IDENTITY.data_directory, long_name=True)
    volume.add_file("scan.bin", scan, None, IDENTITY.data_directory, long_name=True)
    volume.add_file("covers.bin", covers_bytes, None, IDENTITY.data_directory, long_name=True)
    volume.add_file(
        "settings.bin",
        settings_file(orientation, guide_seen=True, b58=COVER_FULL_STYLE_BYTE),
        None,
        IDENTITY.data_directory,
        long_name=True,
    )
    return volume


def checkerboard_ratio(frame, x_range, y_range):
    alternations = 0
    pairs = 0
    colors = set()
    for y in y_range:
        for x in x_range:
            pixel = frame[y * PANEL_WIDTH + x]
            colors.add(pixel)
            if x + 1 in x_range:
                pairs += 1
                if pixel != frame[y * PANEL_WIDTH + x + 1]:
                    alternations += 1
            if y + 1 in y_range:
                pairs += 1
                if pixel != frame[(y + 1) * PANEL_WIDTH + x]:
                    alternations += 1
    return alternations / pairs, colors


def caption_bands(frame):
    bands = []
    current = None
    for y in range(HOME_CAPTION_TOP, HOME_CAPTION_BOTTOM):
        background = frame[y * PANEL_WIDTH + HOME_ART_LEFT + 1]
        xs = [
            x
            for x in range(HOME_ART_LEFT + 2, PANEL_WIDTH - 2)
            if frame[y * PANEL_WIDTH + x] != background
        ]
        if xs:
            if current is None:
                current = [y, y, min(xs), max(xs)]
            else:
                current[1] = y
                current[2] = min(current[2], min(xs))
                current[3] = max(current[3], max(xs))
        elif current is not None:
            bands.append(tuple(current))
            current = None
    if current is not None:
        bands.append(tuple(current))
    return bands


class PlayerImageTest(PlayerImageHarness):
    def tag(self):
        return self.image[0x30:0x38].rstrip(b"\0").decode("ascii", "replace")

    def cover_cache_222(self):
        key = cover_export.album_key(ARTIST, ALBUM)
        return cover_export.encode_stamped({key: checkerboard_record()}, {}, 256 * 1024)

    def test_edge_to_edge_renders_native_222_detail_in_landscape_and_home_wraps_long_title(self):
        volume = build_volume(self.tag(), 0, self.cover_cache_222())
        row_reads = []

        def prepare(machine):
            if "covers_read_rows" in machine.symbols:
                machine.hook_symbol("covers_read_rows", lambda: row_reads.append(machine.milliseconds()))

        rig = Rig(
            self.session_module,
            self.image,
            self.elf,
            self.usb_overlay_elf,
            volume=volume,
            module_elfs=self.module_elfs,
            prepare=prepare,
        )
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1600)
        self.assertTrue(rig.audio.audible)

        frame = rig.machine.panel.frame
        ratio, colors = checkerboard_ratio(frame, range(16, 206), range(16, 206))
        self.assertGreater(ratio, 0.99, (ratio, colors))
        self.assertEqual(len(colors), 2, colors)

        rig.run_for(BUTTON_HINT_MS)
        settled_at = rig.machine.milliseconds()
        rig.run_for(2500)
        reads_during_ticks = [stamp for stamp in row_reads if stamp >= settled_at]
        self.assertEqual(reads_during_ticks, [], reads_during_ticks)

        rig.press("back", hold=1300)
        rig.run_for(500)
        bands = caption_bands(rig.machine.panel.frame)
        self.assertEqual(len(bands), 3, bands)
        pane_center = (HOME_ART_LEFT + PANEL_WIDTH) / 2
        for top, bottom, left, right in bands:
            self.assertGreaterEqual(bottom - top, 6, bands)
            center = (left + right) / 2
            self.assertLessEqual(abs(center - pane_center), 6, (top, bottom, left, right, bands))

        self.assert_healthy(rig.session)

    def test_edge_to_edge_renders_native_222_detail_in_portrait(self):
        volume = build_volume(self.tag(), 1, self.cover_cache_222())
        row_reads = []

        def prepare(machine):
            if "covers_read_rows" in machine.symbols:
                machine.hook_symbol(
                    "covers_read_rows", lambda: row_reads.append(machine.milliseconds())
                )

        rig = Rig(
            self.session_module,
            self.image,
            self.elf,
            self.usb_overlay_elf,
            volume=volume,
            module_elfs=self.module_elfs,
            prepare=prepare,
        )
        rig.press("play")
        rig.press_many("previous", MUSIC_ALL_SONGS_ROW)
        rig.press("play")
        rig.press("play")
        rig.run_for(2500)
        self.assertTrue(rig.audio.audible)

        frame = rig.machine.panel.frame
        ratio, colors = checkerboard_ratio(
            frame,
            range(FIRST_VISIBLE_ROW + 16, FIRST_VISIBLE_ROW + 206),
            range(16, 156),
        )
        self.assertGreater(ratio, 0.99, (ratio, colors))
        self.assertEqual(len(colors), 2, colors)

        rig.run_for(TITLE_PASS_MS)
        settled_at = rig.machine.milliseconds()
        rig.run_for(2500)
        reads_during_ticks = [stamp for stamp in row_reads if stamp >= settled_at]
        self.assertEqual(reads_during_ticks, [], reads_during_ticks)
        self.assert_healthy(rig.session)

    def test_edge_to_edge_falls_back_cleanly_on_legacy_112_cover_cache(self):
        key = cover_export.album_key(ARTIST, ALBUM)
        volume = build_volume(self.tag(), 0, legacy_112_cache(key))
        rig = Rig(
            self.session_module,
            self.image,
            self.elf,
            self.usb_overlay_elf,
            volume=volume,
            module_elfs=self.module_elfs,
        )
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(600)
        self.assertTrue(rig.audio.audible)

        frame = rig.machine.panel.frame
        sample = [frame[y * PANEL_WIDTH + x] for y in range(20, 200, 10) for x in range(20, 200, 10)]
        self.assertEqual(len(set(sample)), 1, set(sample))
        self.assertNotEqual(sample[0], 0)
        self.assert_healthy(rig.session)

    def test_edge_to_edge_192k_flac_with_222_cover_has_zero_underruns(self):
        media_name, media_bytes = encode(flac(4096), EASY_THEN_BUSY)
        volume = build_volume(
            self.tag(),
            0,
            self.cover_cache_222(),
            media_name=media_name,
            media_bytes=media_bytes,
        )
        rig = Rig(
            self.session_module,
            self.image,
            self.elf,
            self.usb_overlay_elf,
            volume=volume,
            module_elfs=self.module_elfs,
        )
        DecoderLoad(rig.audio, self.elf.parent)
        price_core_0(rig.machine)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1000)
        self.assertTrue(rig.audio.audible)
        self.assertEqual(rig.audio.rate, 192000)
        since_ms = rig.machine.milliseconds()
        rig.run_for(3500)
        self.assertEqual(rig.audio.underruns(since_ms), [])
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
