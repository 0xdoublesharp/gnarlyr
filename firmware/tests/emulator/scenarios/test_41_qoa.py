import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness, IDENTITY, KEY_PLAY, KEY_TAP_MS, SETTINGS_PATH, main, make_image,
)
from player_emulator.core1_bridge import CORE1_QOA, Core1Bridge
from player_emulator.fat_volume import Fat32Volume
from player_emulator.playback import Rig
from library_index import ALBUM_RECORD, HEADER_PREFIX, SECTION_ENTRY, TRACK_RECORD
from qoa_fixture import FRAME_SAMPLES, SLICE_SAMPLES, qoa_file, qoa_pcm_frame


SAMPLE_RATE = 44100
SPEECH_RATE = 16000
TELEPHONE_RATE = 8000
FULL_CLOCK_HZ = 200_000_000
COASTING_DIVIDER = 2
DEEPEST_DIVIDER = 8
GOVERNOR_DIVIDER_OFFSET = 4
PARTIAL_FRAME = 137
SEEK_MS = 1230
SEEK_PROOF_FRAMES = 128
EQ_CLIP_SECONDS = 12
QUICK_EQ_MOVES = 5
EQUALIZER_FIELD = 18
ALBUM = "Codec Album"
TITLE = "QOA sample"


def output_frame(sample, channels):
    values = qoa_pcm_frame(sample, channels)
    left, right = (values[0], values[-1])
    return (left << 16 & 0xffffffff, right << 16 & 0xffffffff)


class PlayerImageTest(PlayerImageHarness):
    def qoa_rig(self, channels, frames, following=()):
        volume = Fat32Volume()
        volume.add_directory(ALBUM)
        volume.add_file(TITLE + ".qoa", qoa_file(channels, SAMPLE_RATE, frames), directory=ALBUM)
        for name, song in following:
            volume.add_file(name, song, directory=ALBUM)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        offset = make_image.CORE1_FLAC_OFFSET
        size = struct.unpack_from("<I", self.image, offset + 4)[0]
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        bridge = Core1Bridge(rig.audio, {CORE1_QOA: self.image[start:start + size]})
        return rig, bridge

    def assert_scanned_track(self, rig, frames):
        database = rig.session.fat().read(f"/{IDENTITY.data_directory}/library.db")
        sections = [SECTION_ENTRY.unpack_from(database, HEADER_PREFIX.size + SECTION_ENTRY.size * i)
                    for i in range(10)]
        self.assertEqual(1, sections[0][1])
        track = TRACK_RECORD.unpack_from(database, sections[0][0])
        album = ALBUM_RECORD.unpack_from(database, sections[1][0] + track[2] * ALBUM_RECORD.size)

        def text(offset):
            start = sections[9][0] + offset
            return database[start:database.index(b"\x00", start)].decode("utf-8")

        self.assertEqual(TITLE, text(track[0]))
        self.assertEqual(ALBUM, text(album[0]))
        self.assertEqual(frames * 1000 // SAMPLE_RATE, track[6])

    def tap_play(self, machine, ready):
        start = machine.milliseconds()
        delay = 20
        released = start + delay + KEY_TAP_MS
        machine.press_key(KEY_PLAY, delay_ms=delay, hold_ms=KEY_TAP_MS)
        self.assertEqual("condition met", machine.run(
            until=lambda: machine.milliseconds() >= released and ready(),
            until_ms=start + 2000))

    def test_qoa_mono_scans_and_outputs_the_partial_last_frame(self):
        total = 2 * FRAME_SAMPLES + PARTIAL_FRAME
        rig, bridge = self.qoa_rig(1, total)
        machine = rig.machine
        with_tail = total + SLICE_SAMPLES
        samples = self.capture_output(rig, with_tail)
        rig.open_songs()
        self.assert_scanned_track(rig, total)
        started = rig.play_song(1)
        completion = machine.run(
            until=lambda: len(samples) == with_tail,
            until_ms=machine.milliseconds() + 2000)
        self.assertEqual("condition met", completion, f"captured {len(samples)} frames")
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_QOA], bridge.started)
        self.assertEqual(SAMPLE_RATE, rig.audio.rate)
        self.assertEqual([output_frame(sample, 1) for sample in range(total)], samples[:total])
        self.assertEqual([(0, 0)] * SLICE_SAMPLES, samples[total:])
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_qoa_stereo_seeks_to_exact_pcm_and_resumes_without_restarting(self):
        total = 20 * FRAME_SAMPLES + PARTIAL_FRAME
        rig, bridge = self.qoa_rig(2, total)
        machine = rig.machine
        transfers = []
        dma_starts = machine.trace("dmac_start_loop")

        def capture_start():
            samples = machine.read_memory(rig.audio.ring, SEEK_PROOF_FRAMES * 8)
            transfers.append(list(struct.iter_unpack("<II", samples)))

        machine.hook_symbol("dac_path_start_transfer", capture_start)
        rig.open_songs()
        self.assert_scanned_track(rig, total)
        started = machine.milliseconds()
        self.tap_play(machine, lambda: rig.audio.running)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual(SAMPLE_RATE, rig.audio.rate)
        self.assertEqual([CORE1_QOA], bridge.started)
        self.assertEqual([[output_frame(sample, 2) for sample in range(SEEK_PROOF_FRAMES)]],
                         transfers)
        steps = len(rig.steps)
        self.assertEqual("condition met", machine.run(
            until=lambda: len(rig.steps) > steps, until_ms=machine.milliseconds() + 1000))
        self.call_firmware(machine, "hal_audio_seek", SEEK_MS)
        seek_frame = SEEK_MS * SAMPLE_RATE // 1000
        self.assertEqual(2, len(transfers))
        self.assertEqual([output_frame(seek_frame + index, 2)
                          for index in range(SEEK_PROOF_FRAMES)], transfers[-1])

        programs = list(bridge.started)
        self.tap_play(machine, lambda: rig.audio.suspend_depth > 0)
        paused = rig.audio.elapsed_us(machine)
        rig.run_for(200)
        self.assertEqual(paused, rig.audio.elapsed_us(machine))
        self.tap_play(machine, lambda: not rig.audio.suspend_depth and
                      rig.audio.elapsed_us(machine) > paused)
        self.assertEqual(programs, bridge.started)
        self.assertEqual(2, len(dma_starts))
        self.assertEqual(3, len(transfers))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_a_rate_change_with_the_screen_off_runs_at_the_full_clock(self):
        speech = qoa_file(2, SPEECH_RATE, SPEECH_RATE * 2)
        rig, bridge = self.qoa_rig(1, SAMPLE_RATE * 5, ((TITLE + " speech.qoa", speech),))
        machine = rig.machine
        rig.open_songs()
        rig.play_song(1)
        dark_since = machine.milliseconds()
        machine.power_key_released_at_ms = dark_since + 150
        clocks = []
        for step in ("board_core1_start_stream", "dac_path_switch_rate", "dac_path_start_transfer"):
            machine.hook_symbol(step, lambda step=step: clocks.append((step, machine.core_hz)))
        self.assertEqual("condition met", machine.run(
            until=lambda: len(clocks) == 3, until_ms=dark_since + 8000), clocks)
        self.assertFalse(self.backlight_lit(machine))
        self.assertIn(2, [divider for at, divider in machine.coast_log if at >= dark_since])
        self.assertEqual([("board_core1_start_stream", FULL_CLOCK_HZ),
                          ("dac_path_switch_rate", FULL_CLOCK_HZ),
                          ("dac_path_start_transfer", FULL_CLOCK_HZ)], clocks)
        self.assertEqual([CORE1_QOA], bridge.started)
        self.assert_healthy(rig.session)

    def test_a_song_does_not_start_with_the_clock_of_a_lighter_one(self):
        speech = qoa_file(1, TELEPHONE_RATE, TELEPHONE_RATE * 2)
        rig, _ = self.qoa_rig(1, SAMPLE_RATE * 3, ((TITLE + " speech.qoa", speech),))
        machine = rig.machine
        rig.open_songs()
        rig.play_song(1)
        machine.power_key_released_at_ms = machine.milliseconds() + 150
        divider = machine.symbols["coast_governor"] + GOVERNOR_DIVIDER_OFFSET
        opened = []

        def open_song():
            opened.append(machine.milliseconds())
            machine.uc.mem_write(divider, struct.pack("<I", DEEPEST_DIVIDER))

        machine.hook_symbol("open_chosen", open_song)
        self.assertEqual("condition met", machine.run(
            until=lambda: opened and machine.milliseconds() >= opened[0] + 1000,
            until_ms=machine.milliseconds() + 8000))
        self.assertFalse(self.backlight_lit(machine))
        self.assertEqual({COASTING_DIVIDER}, {
            divider for at, divider in machine.coast_log if at >= opened[0] and divider != 1})
        self.assertEqual([], rig.audio.underruns(opened[0]))
        self.assert_healthy(rig.session)

    def test_qoa_changes_equalizer_without_interrupting_output(self):
        total = SAMPLE_RATE * EQ_CLIP_SECONDS + PARTIAL_FRAME
        rig, bridge = self.qoa_rig(2, total)
        machine = rig.machine
        starts = machine.trace("dmac_start_loop")
        designs = []
        for name in ("audio_process_equalizer_design", "audio_process_equalizer_retune"):
            machine.hook_symbol(name, lambda: designs.append(machine.milliseconds()))
        rig.open_songs()
        started = machine.milliseconds()
        self.tap_play(machine, lambda: rig.audio.running)
        self.assertIsNotNone(rig.first_audio_after(started))
        before = len(rig.audio.levels)

        rig.press("menu")
        rig.press_many("next", QUICK_EQ_MOVES)
        rig.press("play")
        designed = len(designs)
        rig.press("next")
        self.assertGreater(len(designs), designed)
        rig.press("play")
        self.assertEqual(1, rig.session.fat().read(SETTINGS_PATH)[EQUALIZER_FIELD])
        self.assertTrue(rig.audio.running)
        self.assertGreater(len(rig.audio.levels), before)
        self.assertEqual([CORE1_QOA], bridge.started)
        self.assertEqual(1, len(starts))
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
