import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, struct, IDENTITY, fnv1a
from player_emulator.flac_image import FlacImage, BLOCK_SAMPLES

VU, SPECTRUM = 2, 3
VU_CONVERTED_BUDGET_AFTER_USB_DAC_STATS = 3.5
CORE0_RISE_BUDGETS = {(VU, "flac44"): 1.10, (SPECTRUM, "flac44"): 3.41,
                      (VU, "flac96_512"): 1.32, (SPECTRUM, "flac96_512"): 3.99}
CORE0_TOTAL_BUDGETS = {(VU, "flac44"): 9.49, (SPECTRUM, "flac44"): 11.81,
                       (VU, "flac96_512"): 13.31, (SPECTRUM, "flac96_512"): 15.97}
CORE0_TOLERANCE = {"flac44": 0.4, "flac96_512": 0.6}
MUSIC_SECONDS = 16
METER_MOVING_PIXELS = 300
METER_SAMPLE_MS = 250
METER_SAMPLES = 7
METER_LIT_PIXELS = 1000
MUSIC = ("0.35*sin(2*PI*55*t)*(0.55+0.45*sin(2*PI*t/0.75))"
         "+0.18*sin(2*PI*110*t)*(0.5+0.5*sin(2*PI*t/1.2))"
         "+0.12*sin(2*PI*660*t)*(0.5+0.5*sin(2*PI*t/1.5))"
         "+0.06*sin(2*PI*2500*t)*(0.5+0.5*sin(2*PI*t/0.6))")


def music_flac(rate, depth, frame):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / ("01 Music %dk.flac" % (rate // 1000))
        right = MUSIC.replace("660", "520")
        format_args = (["-sample_fmt", "s32", "-bits_per_raw_sample", "24"] if depth == 24
                       else ["-sample_fmt", "s16"])
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        "aevalsrc=exprs='%s|%s':s=%d:d=%d" % (MUSIC, right, rate, MUSIC_SECONDS),
                        "-c:a", "flac", *format_args, "-frame_size", str(frame),
                        "-map_metadata", "-1", "-fflags", "+bitexact", str(path)], check=True)
        return path.name, path.read_bytes()


def music_flac_96k():
    return music_flac(96000, 24, 512)


class MovingFlac(FlacImage):
    def __init__(self):
        super().__init__(700)
        original = self.body
        self.profiles = []
        for gain in (1, 2, 4, 8, 12, 8, 4, 2):
            samples = struct.pack(">%dh" % BLOCK_SAMPLES,
                                  *(int.from_bytes(original[1 + 2 * index:3 + 2 * index],
                                                   "big", signed=True) * gain // 12
                                    for index in range(BLOCK_SAMPLES)))
            self.body = (bytes([2]) + samples) * 2
            self.profiles.append((self.body, self.crc_basis()))
        self.last = (None, None)

    def frame(self, number):
        self.body, self.basis = self.profiles[number // 2 % len(self.profiles)]
        return super().frame(number)


class PlayerImageTest(PlayerImageHarness):
    def styled_volume(self, volume, style, speed_step=0):
        settings = bytearray(self.saved_settings(4, 15, shuffle=0, speed_step=speed_step))
        settings[7] = 6
        settings[51] = (style & 1) << 5
        settings[52] = (style >> 1) << 7
        checksum = fnv1a(settings[:54])
        settings[54:58] = struct.pack("<I", checksum)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings, directory=IDENTITY.data_directory)
        return volume

    def tick_timer(self, machine):
        state = {"entry": None, "start": None, "durations": []}

        def entered():
            state["entry"] = machine.microseconds()

        def sampled():
            state["start"] = state["entry"]

        def presented():
            if state["start"] is not None:
                state["durations"].append(machine.microseconds() - state["start"])
                state["start"] = None

        machine.hook_symbol("meter_now_playing_animate", entered)
        machine.hook_symbol("hal_audio_visual_buffer", sampled)
        machine.hook_symbol("hal_display_present", presented)
        return state

    def report(self, result, ticks, pixels):
        result.update(ticks=len(ticks), tick_mean_us=round(sum(ticks) / max(1, len(ticks))),
                      tick_max_us=max(ticks, default=0),
                      pixels_per_tick=round(pixels / max(1, len(ticks))))
        print("\n" + json.dumps(result))
        destination = os.environ.get("ECHO_METER_REPORT")
        if destination:
            with open(destination, "a", encoding="utf-8") as handle:
                handle.write(json.dumps(result) + "\n")

    def visual_rig(self, style, converted, speed_step=0):
        from player_emulator.playback import Rig
        from player_emulator.fat_volume import Fat32Volume
        if converted:
            rate = 16000
            pattern = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828)
            pcm = b"".join(struct.pack("<8h", *(value * ((part // 2) % 8 + 1) // 8
                                               for value in struct.unpack("<8h", pattern))) * (rate // 10 // 8)
                           for part in range(600))
            wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                              16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm
            volume = Fat32Volume()
            volume.add_file("Speech.wav", wav)
        else:
            volume = Fat32Volume()
            volume.add_file("Moving.flac", source=MovingFlac())
        self.styled_volume(volume, style, speed_step)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs)

    def measure_style(self, style, converted, budget=3):
        rig = self.visual_rig(style, converted)
        machine = rig.machine
        idle = self.idle_counter(machine)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        _, stage = self.module(machine, "stage")
        self.assertTrue(stage.loaded(machine))
        rig.run_for(300)
        animated = self.busy_percent(rig, idle, 3000)
        machine.stub_symbol("meter_now_playing_animate", lambda machine: 0)
        rig.run_for(200)
        still = self.busy_percent(rig, idle, 3000)
        self.assertLessEqual(animated - still, budget)
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(32000 if converted else 44100, rig.audio.rate)
        self.assert_healthy(rig.session)
        print("\n[%s %s] core 0 animated %.2f %%, still %.2f %%, increase %.2f points, no underruns" %
              ("VU" if style == 2 else "Spectrum", "16 to 32 kHz" if converted else "44.1 kHz FLAC",
               animated, still, animated - still))

    def flac44_window(self, style, stubbed):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        name, data = music_flac(44100, 16, 4096)
        volume = Fat32Volume()
        volume.add_file(name, data)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=self.styled_volume(volume, style), module_elfs=self.module_elfs)
        machine = rig.machine
        idle = self.idle_counter(machine)
        if stubbed:
            machine.stub_symbol("meter_now_playing_animate", lambda machine: 0)
        timer = self.tick_timer(machine)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        rig.run_for(300)
        reads = machine.trace("hal_audio_visual_buffer")
        since_ms, since = machine.milliseconds(), machine.cycles()
        timer["durations"].clear()
        busy = self.busy_percent(rig, idle, 3000)
        pixels = sum(window.pixels for window in machine.panel.windows
                     if window.cycles >= since and window.width < 300)
        frames = len([stamp for stamp in reads if stamp >= since_ms])
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)
        return {"busy": busy, "ticks": list(timer["durations"]), "pixels": pixels,
                "frames": frames}

    def flac96_window(self, style, stubbed):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from player_emulator.power import DecoderLoad, PowerMeter
        name, data = music_flac_96k()
        volume = Fat32Volume()
        volume.add_file(name, data)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=self.styled_volume(volume, style), module_elfs=self.module_elfs)
        DecoderLoad(rig.audio, self.elf.parent)
        meter = PowerMeter(rig.machine)
        machine = rig.machine
        if stubbed:
            machine.stub_symbol("meter_now_playing_animate", lambda machine: 0)
        timer = self.tick_timer(machine)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1500)
        self.assertEqual(96000, rig.audio.rate)
        since = machine.cycles()
        timer["durations"].clear()
        result = meter.measure(rig, rig.session.card, 3000)
        pixels = sum(window.pixels for window in machine.panel.windows
                     if window.cycles >= since and window.width < 300)
        self.assertEqual(0, result["underruns"], result)
        self.assertEqual(0, result["output_underruns"], result)
        self.assert_healthy(rig.session)
        return {"busy": result["core0_busy_percent"], "ticks": list(timer["durations"]),
                "pixels": pixels, "frames": len(timer["durations"])}

    def matched_cost(self, style, case):
        window = self.flac44_window if case == "flac44" else self.flac96_window
        animated = window(style, False)
        still = window(style, True)
        rise = animated["busy"] - still["busy"]
        self.report({"case": case, "style": "vu" if style == VU else "spectrum",
                     "animated": round(animated["busy"], 2), "still": round(still["busy"], 2),
                     "increase": round(rise, 2)}, animated["ticks"], animated["pixels"])
        self.assertGreaterEqual(animated["frames"], 29)
        self.assertLessEqual(animated["frames"], 31)
        self.assertGreater(animated["pixels"], 0)
        self.assertLessEqual(rise, CORE0_RISE_BUDGETS[(style, case)] + CORE0_TOLERANCE[case])
        self.assertLessEqual(animated["busy"],
                             CORE0_TOTAL_BUDGETS[(style, case)] + CORE0_TOLERANCE[case])

    def meters_light_and_move(self, style):
        rig = self.visual_rig(style, False)
        machine = rig.machine
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        rig.run_for(1500)
        frames = []
        for _ in range(METER_SAMPLES):
            rig.run_for(METER_SAMPLE_MS)
            frames.append(list(machine.panel.frame))
        moves = [sum(1 for a, b in zip(first, second) if a != b)
                 for first, second in zip(frames, frames[1:])]
        rig.press("play")
        rig.run_for(2500)
        rested = list(machine.panel.frame)
        lit = [sum(1 for a, b in zip(frame, rested) if a != b) for frame in frames]
        print("\n[%s meters] moving pixels %s, lit pixels against the rested meters %s" %
              ("VU" if style == VU else "Spectrum", moves, lit))
        self.assertGreaterEqual(sum(1 for count in moves if count > METER_MOVING_PIXELS), 2)
        self.assertTrue(all(count > METER_LIT_PIXELS for count in lit))
        self.assert_healthy(rig.session)

    def test_meters_follow_the_shorter_audio_ring_at_faster_speeds(self):
        from player_emulator.audio import PRODUCED_OFFSET, RING_BYTES, WORD_BYTES, WORDS_PER_FRAME
        from unicorn.arm_const import UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP
        rig = self.visual_rig(VU, False, speed_step=2)
        machine = rig.machine
        observed = []

        def observe():
            if machine.reg(UC_ARM_REG_R2) != rig.audio.ring:
                return
            frames = machine.reg(UC_ARM_REG_R3)
            first = struct.unpack("<I", machine.read_memory(machine.reg(UC_ARM_REG_SP), 4))[0]
            active = rig.audio.ring_words() // WORDS_PER_FRAME
            counters = machine.read_memory(rig.audio.engine + PRODUCED_OFFSET, 8)
            _, consumed = struct.unpack("<II", counters)
            observed.append((frames, first, active, consumed))

        machine.hook_symbol("audio_visual_measure", observe)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        rig.run_for(1600)
        self.assertTrue(any(consumed >= active for _, _, active, consumed in observed))
        for frames, first, active, consumed in observed:
            self.assertGreater(active, 0)
            self.assertLess(active, RING_BYTES // (WORD_BYTES * WORDS_PER_FRAME))
            self.assertEqual(active, frames)
            self.assertEqual(consumed % active, first)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_vu_meters_light_up_and_move_with_the_music(self):
        self.meters_light_and_move(VU)

    def test_spectrum_bars_light_up_and_move_with_the_music(self):
        self.meters_light_and_move(SPECTRUM)

    def test_vu_style_keeps_a_96_khz_24_bit_small_block_flac_fed_with_the_screen_on(self):
        self.matched_cost(VU, "flac96_512")

    def test_spectrum_style_keeps_a_96_khz_24_bit_small_block_flac_fed_with_the_screen_on(self):
        self.matched_cost(SPECTRUM, "flac96_512")

    def test_vu_style_leaves_core_0_room_with_44_khz_flac(self):
        self.matched_cost(VU, "flac44")

    def test_vu_style_leaves_core_0_room_with_converted_16_khz(self):
        self.measure_style(VU, True, budget=VU_CONVERTED_BUDGET_AFTER_USB_DAC_STATS)

    def test_spectrum_style_leaves_core_0_room_with_44_khz_flac(self):
        self.matched_cost(SPECTRUM, "flac44")

    def test_spectrum_style_leaves_core_0_room_with_converted_16_khz(self):
        self.measure_style(SPECTRUM, True)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
