import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, struct, IDENTITY, fnv1a
from test_21_theme_packs import selection
from PIL import Image, ImageDraw
import theme_pack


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


class PlayerImageTest(PlayerImageHarness):
    def cassette_settings(self):
        settings = bytearray(self.saved_settings(4, 15, shuffle=0))
        settings[7] = 6
        settings[38 + 13] = 1 << 5
        checksum = fnv1a(settings[:54])
        settings[54:58] = struct.pack("<I", checksum)
        return bytes(settings)

    def cassette_rig(self, converted, pack=None):
        from player_emulator.playback import Rig
        from player_emulator.real_volume import real_volume
        from player_emulator.fat_volume import Fat32Volume
        if converted:
            rate = 16000
            pattern = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828)
            pcm = pattern * (rate * 60 // 8)
            wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                              16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm
            volume = Fat32Volume()
            volume.add_file("Speech.wav", wav)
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

    def measure_cassette(self, converted):
        rig = self.cassette_rig(converted)
        machine = rig.machine
        idle = self.idle_counter(machine)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        _, stage = self.module(machine, "stage")
        self.assertTrue(stage.loaded(machine))
        since = machine.cycles()
        animated = self.busy_percent(rig, idle, 3000)
        reel_columns = ((110, 165), (314, 369))
        counts = []
        for left, right in reel_columns:
            rows = sum(window.height for window in machine.panel.windows
                       if window.cycles >= since and window.columns == (left, right))
            frames, extra = divmod(rows, right - left + 1)
            self.assertEqual(0, extra)
            self.assertGreaterEqual(frames, 35)
            self.assertLessEqual(frames, 39)
            counts.append(frames)
        self.assertEqual(counts[0], counts[1])
        machine.stub_symbol("cassette_now_playing_animate", lambda machine: 0)
        rig.run_for(200)
        since = machine.cycles()
        still = self.busy_percent(rig, idle, 3000)
        self.assertEqual([], [window for window in machine.panel.windows
                              if window.cycles >= since and window.columns in reel_columns])
        self.assertLess(animated - still, 5)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)
        print("\n[cassette %s] core 0 animated %.1f %%, still %.1f %%, increase %.1f points, "
              "%d frames in 3000 ms, output %d Hz, no underruns" %
              ("16 kHz converted" if converted else "44.1 kHz FLAC", animated, still,
               animated - still, frames, rig.audio.rate))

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
