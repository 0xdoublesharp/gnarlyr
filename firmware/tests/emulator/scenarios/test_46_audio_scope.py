import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, IDENTITY, seal_settings
from test_44_high_rate_feed import EASY_THEN_BUSY, encode, flac, price_core_0
from test_28_usb_audio import PlayerImageTest as UsbAudioTest
from bluetooth_fixture import BUDS, BUDS_ADDRESS, bluetooth_store

SCOPE = 5
MUSIC_SECONDS = 16
SETTLE_MS = 300
WINDOW_MS = 3000
TAP_MS = 120
PRICED_MS = 6000
SCOPE_RISE_BUDGET = 5.0
SCOPE_TOTAL_BUDGET = 9.89
SCOPE_FRAMES_PER_WINDOW = (56, 62)
MOVING_PIXELS = 200
WAKE_READS = 15
LINK_MS = 10000
TRACE_MS = 2000
TRACE_READS = 30
USB_DAC_RATE = 48000
MUSIC = ("0.35*sin(2*PI*55*t)*(0.55+0.45*sin(2*PI*t/0.75))"
         "+0.18*sin(2*PI*110*t)*(0.5+0.5*sin(2*PI*t/1.2))"
         "+0.12*sin(2*PI*660*t)*(0.5+0.5*sin(2*PI*t/1.5))"
         "+0.06*sin(2*PI*2500*t)*(0.5+0.5*sin(2*PI*t/0.6))")
CASES = {"flac44": (44100, 16, 4096), "flac192": (192000, 24, 4096),
         "busy192": (192000, 24, 4096)}


def music_flac(rate, depth, frame):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / ("01 Music %dk.flac" % (rate // 1000))
        right = MUSIC.replace("55*t", "82.5*t").replace("660", "520")
        format_args = (["-sample_fmt", "s32", "-bits_per_raw_sample", "24"] if depth == 24
                       else ["-sample_fmt", "s16"])
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        "aevalsrc=exprs='%s|%s':s=%d:d=%d" % (MUSIC, right, rate, MUSIC_SECONDS),
                        "-c:a", "flac", *format_args, "-frame_size", str(frame),
                        "-map_metadata", "-1", "-fflags", "+bitexact", str(path)], check=True)
        return path.name, path.read_bytes()


def scope_flac(case):
    if case == "busy192":
        return encode(flac(CASES[case][2]), EASY_THEN_BUSY)
    return music_flac(*CASES[case])


class PlayerImageTest(PlayerImageHarness):
    def scope_volume(self, volume):
        settings = bytearray(self.saved_settings(4, 15, shuffle=0))
        settings[7] = 6
        settings[51] = (SCOPE & 1) << 5
        settings[52] = (SCOPE >> 1 & 1) << 7
        settings[58] |= (SCOPE >> 2 & 1) << 6
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", seal_settings(settings), directory=IDENTITY.data_directory)
        return volume

    def music_volume(self, case):
        from player_emulator.fat_volume import Fat32Volume
        name, data = scope_flac(case)
        volume = Fat32Volume()
        volume.add_file(name, data)
        return self.scope_volume(volume)

    def scope_rig(self, case):
        from player_emulator.playback import Rig
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=self.music_volume(case), module_elfs=self.module_elfs)

    def playing(self, case):
        rig = self.scope_rig(case)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        _, stage = self.module(rig.machine, "stage")
        self.assertTrue(stage.loaded(rig.machine))
        return rig, started

    def tap_power(self, rig):
        start = rig.machine.milliseconds() + 20
        rig.machine.hold_power(start, TAP_MS)
        rig.machine.run(until_ms=start + TAP_MS + 50)

    def scope_window(self, case, stubbed):
        rig = self.scope_rig(case)
        machine = rig.machine
        idle = self.idle_counter(machine)
        if stubbed:
            machine.stub_symbol("meter_now_playing_animate", lambda machine: 0)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        rig.run_for(SETTLE_MS + 1200)
        reads = machine.trace("hal_audio_visual_buffer")
        since_ms, since = machine.milliseconds(), machine.cycles()
        busy = self.busy_percent(rig, idle, WINDOW_MS)
        pixels = sum(window.pixels for window in machine.panel.windows
                     if window.cycles >= since)
        frames = len([stamp for stamp in reads if stamp >= since_ms])
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(CASES[case][0], rig.audio.rate)
        self.assert_healthy(rig.session)
        return {"busy": busy, "pixels": pixels, "frames": frames}

    def report(self, result):
        print("\n" + json.dumps(result))
        destination = os.environ.get("ECHO_METER_REPORT")
        if destination:
            with open(destination, "a", encoding="utf-8") as handle:
                handle.write(json.dumps(result) + "\n")

    def priced_window(self, case, stubbed):
        from player_emulator.power import DecoderLoad, PowerMeter
        rig = self.scope_rig(case)
        DecoderLoad(rig.audio, self.elf.parent)
        price_core_0(rig.machine)
        meter = PowerMeter(rig.machine)
        if stubbed:
            rig.machine.stub_symbol("meter_now_playing_animate", lambda machine: 0)
        reads = rig.machine.trace("hal_audio_visual_buffer")
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(SETTLE_MS + 1200)
        self.assertEqual(CASES[case][0], rig.audio.rate)
        since_ms = rig.machine.milliseconds()
        result = meter.measure(rig, rig.session.card, PRICED_MS)
        result["frames"] = len([stamp for stamp in reads if stamp >= since_ms])
        self.assertEqual(0, result["underruns"], result)
        self.assertEqual(0, result["output_underruns"], result)
        self.assert_healthy(rig.session)
        return result

    def test_audio_scope_leaves_core_0_room_with_44_khz_flac(self):
        animated = self.scope_window("flac44", False)
        still = self.scope_window("flac44", True)
        rise = animated["busy"] - still["busy"]
        self.report({"case": "flac44", "style": "scope", "animated": round(animated["busy"], 2),
                     "still": round(still["busy"], 2), "increase": round(rise, 2),
                     "frames": animated["frames"],
                     "pixels_per_frame": animated["pixels"] // max(1, animated["frames"])})
        self.assertGreaterEqual(animated["frames"], SCOPE_FRAMES_PER_WINDOW[0])
        self.assertLessEqual(animated["frames"], SCOPE_FRAMES_PER_WINDOW[1])
        self.assertEqual(0, still["frames"])
        self.assertLessEqual(rise, SCOPE_RISE_BUDGET)
        self.assertLessEqual(animated["busy"], SCOPE_TOTAL_BUDGET)

    def priced(self, case):
        animated = self.priced_window(case, False)
        still = self.priced_window(case, True)
        self.report({"case": case + "_priced", "style": "scope",
                     "animated": animated["core0_busy_percent"],
                     "still": still["core0_busy_percent"],
                     "increase": round(animated["core0_busy_percent"] -
                                       still["core0_busy_percent"], 2),
                     "frames": animated["frames"]})
        self.assertGreaterEqual(animated["frames"], PRICED_MS * SCOPE_FRAMES_PER_WINDOW[0] // WINDOW_MS)

    def test_audio_scope_keeps_a_192_khz_24_bit_flac_fed_with_core_0_priced_like_a_player(self):
        self.priced("flac192")

    def test_audio_scope_keeps_a_192_khz_flac_that_turns_busy_fed_with_core_0_priced(self):
        self.priced("busy192")

    def changed(self, rig, steps, step_ms):
        frames = []
        for _ in range(steps):
            rig.run_for(step_ms)
            frames.append(list(rig.machine.panel.frame))
        return [sum(1 for a, b in zip(first, second) if a != b)
                for first, second in zip(frames, frames[1:])]

    def test_audio_scope_traces_the_music_and_rests_once_paused(self):
        rig, started = self.playing("flac44")
        rig.run_for(1000)
        moves = self.changed(rig, 5, 100)
        rig.press("play")
        rig.run_for(1000)
        reads = rig.machine.trace("hal_display_present")
        since_ms = rig.machine.milliseconds()
        rested = self.changed(rig, 4, 250)
        presents = len([stamp for stamp in reads if stamp >= since_ms])
        print("\n[audio scope] moving pixels %s, paused pixels %s, paused presents %d" %
              (moves, rested, presents))
        self.assertTrue(all(count > MOVING_PIXELS for count in moves), moves)
        self.assertEqual([0, 0, 0], rested)
        self.assertEqual(0, presents)
        self.assert_healthy(rig.session)

    def test_audio_scope_does_no_work_with_the_screen_off(self):
        rig, started = self.playing("flac44")
        rig.run_for(1000)
        self.tap_power(rig)
        rig.run_for(500)
        reads = rig.machine.trace("hal_audio_visual_buffer")
        since_ms = rig.machine.milliseconds()
        rig.run_for(2000)
        dark = len([stamp for stamp in reads if stamp >= since_ms])
        self.tap_power(rig)
        rig.run_for(1000)
        lit = len([stamp for stamp in reads if stamp >= since_ms])
        print("\n[audio scope] samples read dark %d, after waking %d" % (dark, lit - dark))
        self.assertEqual(0, dark)
        self.assertGreaterEqual(lit, WAKE_READS)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def bluetooth_rig(self):
        from player_emulator.bluetooth import Headphones
        from player_emulator.playback import Rig
        volume = self.music_volume("flac44")
        volume.add_file("bluetooth.bin", bluetooth_store(True), directory=IDENTITY.data_directory)

        def prepare(machine):
            machine.balanced_plugged = False
            machine.single_ended_plugged = False
            machine.bluetooth.headphones = Headphones(BUDS_ADDRESS, BUDS)

        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs, prepare=prepare)

    def test_audio_scope_traces_the_music_sent_to_bluetooth_headphones(self):
        rig = self.bluetooth_rig()
        module = rig.machine.bluetooth
        rig.open_songs()
        rig.play_song(1)
        rig.machine.run(until=lambda: module.streaming, until_ms=rig.machine.milliseconds() + LINK_MS)
        self.assertTrue(module.streaming)
        rig.run_for(1000)
        reads = rig.machine.trace("hal_audio_visual_buffer")
        since_ms = rig.machine.milliseconds()
        moves = self.changed(rig, 5, 100)
        rig.run_for(TRACE_MS - 500)
        traced = len([stamp for stamp in reads if stamp >= since_ms])
        print("\n[audio scope] bluetooth moving pixels %s, reads %d" % (moves, traced))
        self.assertTrue(module.streaming)
        self.assertGreaterEqual(traced, TRACE_READS)
        self.assertTrue(all(count > MOVING_PIXELS for count in moves), moves)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_audio_scope_stays_idle_while_the_player_is_a_usb_dac(self):
        volume = self.music_volume("flac44")
        session, audio, host = UsbAudioTest.dac_session(self, USB_DAC_RATE, volume=volume)
        machine = session.machine
        reads = machine.trace("hal_audio_visual_buffer")
        start = machine.milliseconds()
        machine.run(until_ms=start + TRACE_MS)
        print("\n[audio scope] usb dac reads %d" % len(reads))
        self.assertTrue(audio.running)
        self.assertEqual(USB_DAC_RATE, audio.rate)
        self.assertEqual([], reads)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
