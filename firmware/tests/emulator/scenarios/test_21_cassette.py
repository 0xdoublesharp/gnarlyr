import json
import statistics
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, struct, IDENTITY, fnv1a
import cover_export
import echo_sync
import library_index
import test_44_high_rate_feed as high_rate
from test_21_theme_packs import selection
from test_22_meter_styles import MovingFlac
from test_45_cover_full_and_home import list_folder
from PIL import Image, ImageDraw
import theme_pack
from unicorn.arm_const import UC_ARM_REG_LR

# The panel moves pixels in pairs, so each hub is sent an even number of columns wide.
HUB_COLUMNS = {"echo": ((51, 116), (365, 430)), "mini": ((15, 64), (257, 306))}
HUB_ROWS = {"echo": 51, "mini": 33}
LEAST_FRAMES_PER_S = 15
MEASURE_MS = 3000
MOST_CORE_0_POINTS = 20
CASSETTE_STYLE = {"b51": 1 << 5}
APPEARANCE_FIELD, SLEEVE = 27, 6
LABEL_COVER = {"echo": 70, "mini": 52}
COVER_SIDES = (112, 56)
ALBUMS = (("Pacaya", "Night", "A Delicate Dare"), ("Wes", "Shore", "Palm Breezy"))
ALBUM_COLORS = (0x8923, 0x0AC9)
ALBUM_SONG_MS = 180000
STEADY_96_KHZ = (96000, high_rate.SWEEP + "|" + high_rate.SWEEP)


def trial_cassette_pack():
    root = Path(__file__).resolve().parents[4]
    manifest = json.loads((root / "examples/themes/pocket-scope/theme.json").read_text())
    manifest.update(id="9d777625-0fda-49ed-b9de-ca7aca9bfeb9", name="Animated Cassette Trial",
                    style=[{"kind": "now_playing", "target": "fullscreen_cassette", "value": 1}],
                    assets=[])
    with tempfile.TemporaryDirectory() as directory:
        folder = Path(directory)

        def add(slot, image):
            image.save(folder / f"{slot}.png")
            manifest["assets"].append({"slot": slot, "file": f"{slot}.png",
                                       "orientation": "landscape"})

        shell = Image.new("RGB", theme_pack.PANEL_SIZES[0], "#101814")
        draw = ImageDraw.Draw(shell)
        draw.rounded_rectangle((12, 25, 467, 162), radius=13, fill="#395348",
                               outline="#8bafa1", width=2)
        draw.rounded_rectangle((66, 27, 415, 153), radius=9, fill="#17251f")
        draw.rounded_rectangle((162, 60, 320, 119), radius=8, fill="#101814",
                               outline="#608676", width=2)
        draw.line((206, 143, 273, 143), fill="#bc8248", width=3)
        for x in (25, 454):
            for y in (41, 147):
                draw.ellipse((x - 3, y - 3, x + 3, y + 3), fill="#17251f")
                draw.line((x - 2, y, x + 2, y), fill="#8bafa1")
        add("cassette_shell", shell)

        for side, inner in enumerate((16, 28)):
            reel = Image.new("RGB", theme_pack.CASSETTE_REEL_SIZE, "#17251f")
            draw = ImageDraw.Draw(reel)
            draw.ellipse((8, 8, 115, 115), fill="#231813", outline="#bc8248", width=2)
            for margin in range(14, inner + 1, 2):
                draw.ellipse((margin, margin, 123 - margin, 123 - margin), outline="#745137")
            draw.ellipse((34, 34, 89, 89), fill="#b2d4ad", outline="#395348", width=3)
            draw.ellipse((45, 45, 78, 78), fill="#17251f")
            teeth = Image.new("RGBA", reel.size)
            marks = ImageDraw.Draw(teeth)
            marks.rounded_rectangle((58, 39, 65, 57), radius=2, fill="#eff8e9")
            marks.rounded_rectangle((44, 64, 59, 71), radius=2, fill="#8bafa1")
            marks.rounded_rectangle((65, 65, 80, 72), radius=2, fill="#8bafa1")
            for phase in range(theme_pack.CASSETTE_REEL_FRAMES):
                frame = reel.copy()
                animated = teeth.rotate(phase * -30, resample=Image.Resampling.BICUBIC)
                frame.paste(animated, mask=animated.getchannel("A"))
                add(f"cassette_reel_{side}_{phase:02d}", frame)

        (folder / "theme.json").write_text(json.dumps(manifest))
        return theme_pack.build(folder)


def plain_cover(color):
    return [struct.pack("<H", color) * (side * side) for side in COVER_SIDES]


def cover_cache(records):
    keys = sorted(records)
    first = 16 + 8 * len(keys)
    size = sum(side * side * 2 for side in COVER_SIDES)
    header = struct.pack("<4sHHHHI", b"DSCV", 1, len(keys), *COVER_SIDES, 0)
    entries = [struct.pack("<II", key, first + index * size) for index, key in enumerate(keys)]
    return b"".join([header, *entries, *(part for key in keys for part in records[key])])


def album_track(index, artist, album, title):
    return library_index.TrackInfo(path="%s/%s/%s.flac" % (artist, album, title), title=title,
                                   artist=artist, album_artist=artist, album=album,
                                   genre="Electronic", year=2024, disc=1, number=1,
                                   duration_ms=ALBUM_SONG_MS)


def tone_wav(rate, milliseconds):
    pattern = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828)
    pcm = pattern * (rate * milliseconds // 8000)
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                       16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm


class FrameClock:
    """How long each reel frame takes, counted from the calls that sent pixels to the screen."""

    def __init__(self, machine, observe=None):
        self.machine = machine
        self.observe = observe
        self.entered_us = None
        self.returns = set()
        self.frames = []
        machine.hook_symbol("cassette_now_playing_animate", self.entered)

    def entered(self):
        self.entered_us = self.machine.microseconds(), len(self.machine.panel.windows)
        back = self.machine.reg(UC_ARM_REG_LR) & ~1
        if back not in self.returns:
            self.returns.add(back)
            self.machine.add_address_hook(back, self.returned)

    def returned(self):
        if self.entered_us is not None:
            started_us, windows = self.entered_us
            self.entered_us = None
            if len(self.machine.panel.windows) > windows:
                self.frames.append((self.machine.microseconds() - started_us) / 1000)
                if self.observe is not None:
                    self.observe()


class PlayerImageTest(PlayerImageHarness):
    def cassette_settings(self, appearance=1):
        settings = bytearray(self.saved_settings(4, 15, shuffle=0))
        settings[7] = 6
        settings[APPEARANCE_FIELD] = appearance
        settings[38 + 13] = 1 << 5
        checksum = fnv1a(settings[:54])
        settings[54:58] = struct.pack("<I", checksum)
        return bytes(settings)

    def cassette_rig(self, converted, pack=None):
        from player_emulator.playback import Rig
        from player_emulator.real_volume import real_volume
        from player_emulator.fat_volume import Fat32Volume
        if converted:
            volume = Fat32Volume()
            volume.add_file("Speech.wav", tone_wav(16000, 60000))
        else:
            volume = real_volume(playable=True, album_count=2)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", self.cassette_settings(), directory=IDENTITY.data_directory)
        if pack is not None:
            volume.add_directory("themes", IDENTITY.data_directory)
            volume.add_file("cassette.gtheme", pack, directory=IDENTITY.data_directory + "/themes")
            volume.add_file("theme.bin", selection(pack[20:36]), directory=IDENTITY.data_directory)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs)

    def test_both_hubs_keep_turning_across_gapless_album_tracks(self):
        from player_emulator import music_menu
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig

        volume = Fat32Volume.for_board(self.board)
        for title in ("Alpha", "Beta", "Gamma"):
            volume.add_file(title + ".wav", tone_wav(44100, 3040))
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", self.cassette_settings(SLEEVE), directory=IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs, board=self.board)
        rig.press("play")
        rig.press_many("next", music_menu.row("STR_ALBUMS"))
        rig.press_many("play", 2)
        machine = rig.machine
        starts = machine.trace("dmac_start_loop")
        audible = rig.first_audio_after(rig.play_song(1))
        self.assertIsNotNone(audible)
        rig.run_for(300)
        labels = rig.session.collect_labels()
        panel = machine.panel
        y, radius = (139, 32) if self.shape == "echo" else (105, 23)
        times, changes, previous = [], [[], []], [None, None]

        def observe():
            # Measure how much each hub actually moves, even when identical pixels are sent.
            frame = panel.frame
            times.append(machine.milliseconds())
            for index, (left, right) in enumerate(HUB_COLUMNS[self.shape]):
                x = (left + right) // 2
                pixels = [frame[row * panel.width + x - radius:row * panel.width + x + radius]
                          for row in range(y - radius, y + radius)]
                if previous[index]:
                    changes[index].append(sum(a != b for old, new in zip(previous[index], pixels)
                                              for a, b in zip(old, new)))
                previous[index] = pixels

        FrameClock(machine, observe)
        rig.run_for(6300)
        self.assertIn("Beta", labels)
        self.assertIn("Gamma", labels)
        self.assertGreaterEqual(len(times), 6 * LEAST_FRAMES_PER_S)
        self.assertLess(max(b - a for a, b in zip(times, times[1:])), 120)
        for hub in changes:
            self.assertGreater(min(hub), statistics.median(hub) / 2)
        self.assertEqual(1, len(starts))
        self.assertEqual([], rig.audio.underruns(audible))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_home_and_the_cassette_share_one_loaded_module(self):
        from player_emulator.modules import ModuleWatch
        rig = self.cassette_rig(converted=True)
        watch = ModuleWatch(rig.session)
        rig.open_songs()
        audible = rig.first_audio_after(rig.play_song(1))
        rig.run_for(600)
        rig.press("back")
        rig.press("back")
        rig.press("back")
        for _ in range(2):
            rig.press("menu")
            rig.run_for(600)
            rig.press("back")
            rig.run_for(600)
        loads = [(call["module"], call["loaded"]) for call in watch.loads()]
        requests = {call["module"] for call in watch.calls}
        print(f"\n[Home and cassette] modules asked for {sorted(requests)}, loads {loads}")
        self.assertEqual(loads, [])
        self.assertEqual(len(requests), 1)
        self.assertEqual([], rig.audio.underruns(audible))
        self.assert_healthy(rig.session)

    def measure_cassette(self, converted):
        rig = self.cassette_rig(converted)
        machine = rig.machine
        idle = self.idle_counter(machine)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        animated, still, frames = self.compare_motion(rig, idle)
        self.assertLess(animated - still, MOST_CORE_0_POINTS)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)
        self.report("16 kHz converted" if converted else "44.1 kHz FLAC", rig, animated, still,
                    frames)

    def album_rig(self, covers):
        from player_emulator.playback import Rig
        from player_emulator.fat_volume import Fat32Volume
        volume, tracks, records = Fat32Volume(), [], {}
        for index, ((artist, album, title), cover) in enumerate(zip(ALBUMS, covers)):
            volume.add_directory(artist)
            volume.add_directory(album, artist)
            volume.add_file(title + ".flac", source=MovingFlac(), directory=artist + "/" + album,
                            long_name=True)
            tracks.append(album_track(index, artist, album, title))
            records[cover_export.album_key(artist, album)] = cover
        prints = [echo_sync.music_fingerprint(lambda _: [], None),
                  echo_sync.music_fingerprint(list_folder, volume.root)]
        tag = self.image[0x30:0x38].rstrip(b"\0").decode("ascii", "replace")
        version = (IDENTITY.version + "-" + tag).encode()[:15].ljust(16, b"\0")
        scan = echo_sync.scan_record(echo_sync.ScanSnapshot(*prints, 0), version)
        database = library_index.encode_library(library_index.build_library(tracks))
        volume.add_directory(IDENTITY.data_directory)
        for name, data in (("library.db", database), ("scan.bin", scan.ljust(4096, b"\0")),
                           ("covers.bin", cover_cache(records)),
                           ("settings.bin", self.cassette_settings(SLEEVE))):
            volume.add_file(name, data, None, IDENTITY.data_directory, long_name=True)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs)

    def label_pixels(self, machine):
        panel = machine.panel
        middle = LABEL_COVER[self.shape] // 2
        return tuple(panel.frame[y * panel.width + x]
                     for x, y in ((middle, middle), (panel.width - 2, 1)))

    def test_a_skip_to_another_album_changes_the_cover_and_colors_without_underruns(self):
        rig = self.album_rig([plain_cover(color) for color in ALBUM_COLORS])
        machine = rig.machine
        rig.open_songs()
        started = rig.play_song(1)
        audible = rig.first_audio_after(started)
        self.assertIsNotNone(audible)
        rig.run_for(1000)
        self.assertEqual((ALBUM_COLORS[0],) * 2, self.label_pixels(machine))
        rig.skip("next")
        rig.run_for(1500)
        self.assertEqual((ALBUM_COLORS[1],) * 2, self.label_pixels(machine))
        idle = self.idle_counter(machine)
        since = machine.cycles()
        animated, still, frames = self.compare_motion(rig, idle)
        first_row = machine.panel.visible_row
        label = [window for window in machine.panel.windows if window.cycles >= since and
                 window.rows[0] - first_row < LABEL_COVER[self.shape]]
        self.assertEqual([], label)
        self.assertEqual([], rig.audio.underruns(audible))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)
        self.report("44.1 kHz FLAC with album covers", rig, animated, still, frames)

    def report(self, name, rig, animated, still, frames):
        costs = sorted(self.clock.frames)
        print("\n[cassette %s] core 0 animated %.1f %%, still %.1f %%, frame %.1f ms median and "
              "%.1f ms longest, %.1f frames a second, output %d Hz, no underruns" %
              (name, animated, still, costs[len(costs) // 2], costs[-1],
               frames * 1000 / MEASURE_MS, rig.audio.rate))

    @property
    def shape(self):
        return "echo" if self.board.name == "echo" else "mini"

    def hub_frames(self, machine, since):
        counts = []
        for left, right in HUB_COLUMNS[self.shape]:
            pixels = sum(window.pixels for window in machine.panel.windows
                         if window.cycles >= since and window.columns == (left, right))
            counts.append(pixels / (right - left + 1) / HUB_ROWS[self.shape])
        self.assertLessEqual(abs(counts[0] - counts[1]), 1)
        return min(counts)

    def compare_motion(self, rig, idle):
        machine = rig.machine
        _, tape = self.module(machine, "tape")
        self.assertTrue(tape.loaded(machine))
        self.clock = FrameClock(machine)
        since = machine.cycles()
        animated = self.busy_percent(rig, idle, MEASURE_MS)
        frames = self.hub_frames(machine, since)
        self.assertGreaterEqual(frames * 1000, LEAST_FRAMES_PER_S * MEASURE_MS)
        self.assertLessEqual(frames, MEASURE_MS // 60 + 1)
        machine.stub_symbol("cassette_now_playing_animate", lambda machine: 0)
        rig.run_for(200)
        since = machine.cycles()
        still = self.busy_percent(rig, idle, MEASURE_MS)
        self.assertLess(self.hub_frames(machine, since), 1)
        return animated, still, frames

    def assert_high_rate_plays_under_the_cassette(self, media, sound, preset=0):
        rig = high_rate.PlayerImageTest.start(self, media, sound, preset=preset,
                                              style=CASSETTE_STYLE)
        idle = self.idle_counter(rig.machine)
        first_ms = rig.machine.milliseconds()
        animated, still, frames = self.compare_motion(rig, idle)
        early = [one for one, _ in self.blocks.since(first_ms)]
        self.assertGreaterEqual(min(early), high_rate.READY_EARLY_MS)
        self.assertEqual([], rig.audio.underruns(first_ms))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)
        self.report("%d Hz %s, blocks %.1f ms early" % (sound[0], media[0][-4:], min(early)), rig,
                    animated, still, frames)

    def test_96_khz_flac_plays_without_underruns_under_the_cassette(self):
        self.assert_high_rate_plays_under_the_cassette(high_rate.flac(4096), STEADY_96_KHZ)

    def test_192_khz_flac_plays_without_underruns_under_the_cassette(self):
        self.assert_high_rate_plays_under_the_cassette(high_rate.flac(16384), high_rate.STEADY)

    def test_equalized_192_khz_wav_plays_without_underruns_under_the_cassette(self):
        self.assert_high_rate_plays_under_the_cassette(high_rate.WAV, high_rate.STEADY,
                                                       high_rate.JAZZ)

    def test_fullscreen_cassette_artwork_animates_during_flac_playback(self):
        from player_emulator.panel import FIRST_VISIBLE_ROW, WIDTH

        pack = trial_cassette_pack()
        rig = self.cassette_rig(False, pack)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        machine = rig.machine
        rig.run_for(500)
        self.assertEqual(theme_pack.rgb565("#395348"), machine.panel.frame[50 * WIDTH + 35])
        first_cycle = machine.cycles()
        busy = self.busy_percent(rig, self.idle_counter(machine), 3000)
        counts = [sum(window.cycles >= first_cycle and window.columns == columns and
                      window.rows[0] == 28 + FIRST_VISIBLE_ROW for window in machine.panel.windows)
                  for columns in ((76, 199), (282, 405))]
        print("\n[cassette artwork] %d bytes, core 0 %.1f %%, left %d and right %d frames in 3000 ms"
              % (len(pack), busy, *counts))
        self.assertGreaterEqual(counts[0], 15)
        self.assertGreaterEqual(counts[1], 10)
        self.assertGreater(counts[0], counts[1])
        self.assertLess(busy, 60)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def test_cassette_motion_leaves_core_0_room_with_44_khz_flac(self):
        self.measure_cassette(False)

    def test_cassette_motion_leaves_core_0_room_with_converted_16_khz(self):
        self.measure_cassette(True)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
