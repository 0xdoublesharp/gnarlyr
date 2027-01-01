import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from unicorn.arm_const import UC_ARM_REG_R0

from player_image_harness import (
    PlayerImageHarness,
    IDENTITY,
    SOUND_EQUALIZER_ROW,
    fnv1a,
    main,
)

PARAMETRIC = 8
BANK_BYTES = 1536
TONE_HZ = 5512
CUT = -120
QUALITY = 100
HOLD_MS = 900
SETTLED_FRAMES = 512
AFTER_SWITCH_MS = 500
QUIETER = 0.4
DAC_EQUALIZER_OFF_MS = 450


def parametric_file(hz, quality, gain):
    record = bytearray(84)
    struct.pack_into("<BBh", record, 0, 1, 0, 0)
    struct.pack_into("<HHhBB", record, 4, hz, quality, gain, 0, 1)
    payload = bytes((1, 0, 0, 0)) + record + bytes(84 * 8) + bytes(81)
    header = struct.pack("<4sHHIIII", b"PEQF", 1, 0, 1, len(payload), fnv1a(payload), 0)
    header += struct.pack("<I", fnv1a(header))
    return header + bytes(512 - len(header)) + payload + bytes(3072 - 512 - len(payload))


class PlayerImageTest(PlayerImageHarness):
    def playing_editor(self):
        files = (("parametric.bin", parametric_file(TONE_HZ, QUALITY, CUT)),)
        rig, _ = self.replay_gain_rig(0, equalizer=PARAMETRIC, extra_files=files)
        self.starts = rig.machine.trace("dmac_start_loop")
        self.mutes = []
        machine = rig.machine
        machine.hook_symbol("dac_path_set_muted", lambda: self.mutes.append(
            (machine.milliseconds(), machine.reg(UC_ARM_REG_R0) & 1)))
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(1000)
        self.assertIsNotNone(rig.first_audio_after(mark))
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        rig.press("play")
        rig.press_many("next", SOUND_EQUALIZER_ROW)
        rig.press("play")
        rig.press("play")
        return rig, mark

    def loudest(self, rig):
        rig.run_for(AFTER_SWITCH_MS)
        audio = rig.audio
        self.assertTrue(audio.running)
        # The producer advances before EQ runs. Sample the frames about to reach the DAC.
        first = (audio.real_dmac.current_sar() - audio.dma_ring) // 8
        ring = audio.ring_words() // 2
        peak = 0
        for frame in range(first, first + SETTLED_FRAMES):
            address = audio.dma_ring + frame % ring * 8
            word = struct.unpack("<i", rig.machine.read_memory(address, 4))[0]
            peak = max(peak, abs(word))
        self.assertGreater(peak, 0)
        return peak

    def saved_filter(self, rig):
        raw = rig.session.fat().read("/" + IDENTITY.data_directory + "/parametric.bin")
        newest = max((raw[bank:bank + BANK_BYTES] for bank in (0, BANK_BYTES) if raw[bank:bank + 4] == b"PEQF"),
                     key=lambda bank: struct.unpack_from("<I", bank, 8)[0])
        return struct.unpack_from("<HHh", newest, 512 + 8)

    def leaving_the_dac_equalizer(self, since):
        switches = [entry for entry in self.mutes if entry[0] >= since]
        if not switches:
            return 0
        self.assertEqual([1, 0], [muted for _, muted in switches])
        return switches[1][0] - switches[0][0]

    def check_clean(self, rig, mark):
        self.assertEqual([], rig.audio.underruns(mark))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(1, len(self.starts))
        self.assert_healthy(rig.session)

    def test_a_b_switches_the_playing_curve_without_an_underrun(self):
        rig, mark = self.playing_editor()
        compared = rig.machine.milliseconds()
        rig.press("play", hold=HOLD_MS)
        off = self.loudest(rig)
        faded = self.leaving_the_dac_equalizer(compared)
        self.assertLessEqual(faded, DAC_EQUALIZER_OFF_MS)
        switched = len(self.mutes)
        rig.press("play", hold=HOLD_MS)
        edited = self.loudest(rig)
        self.assertLess(edited, off * QUIETER)
        for _ in range(6):
            rig.press("play", hold=HOLD_MS)
        self.assertLess(self.loudest(rig), off * QUIETER)
        rig.press("play", hold=HOLD_MS)
        self.assertEqual(off, self.loudest(rig))
        self.assertEqual(switched, len(self.mutes))
        rig.press("back")
        rig.run_for(AFTER_SWITCH_MS)
        self.assertEqual((TONE_HZ, QUALITY, CUT), self.saved_filter(rig))
        self.check_clean(rig, mark)
        print("\n[EQ A/B] peak %d off, %d edited, %d switches, one %d ms fade, zero underruns" % (
            off, edited, 9, faded))

    def test_an_exact_frequency_is_entered_and_saved_during_playback(self):
        rig, mark = self.playing_editor()
        rig.press("play")
        rig.press_many("next", 2)
        rig.press("play")
        wheel = self.board.has_wheel
        digit, kept = ("play", 4733) if wheel else ("menu", 4743)
        for steps in (-1, 2, 2, 1):
            rig.press(digit)
            rig.press_many("next" if steps > 0 else "previous", abs(steps))
        if not wheel:
            rig.press("menu", hold=HOLD_MS)
            rig.press("next")
        rig.press("play")
        rig.run_for(AFTER_SWITCH_MS)
        self.assertEqual((kept, QUALITY, CUT), self.saved_filter(rig))
        self.check_clean(rig, mark)
        rig.press("play")
        rig.press(digit)
        rig.press_many("next", 2)
        rig.press("back")
        rig.run_for(AFTER_SWITCH_MS)
        self.assertEqual((kept, QUALITY, CUT), self.saved_filter(rig))
        rig.press("play")
        rig.press(digit)
        rig.press("next")
        rig.press_many(digit, 4 if wheel else 3)
        if not wheel:
            rig.press("play")
        rig.run_for(AFTER_SWITCH_MS)
        self.assertEqual((kept + 1000, QUALITY, CUT), self.saved_filter(rig))
        self.check_clean(rig, mark)
        print("\n[EQ entry] 5512 Hz to %d Hz during playback, zero underruns" % (kept + 1000))


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
