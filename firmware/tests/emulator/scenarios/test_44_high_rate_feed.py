import json
import struct
import subprocess
import sys
import tempfile
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    IDENTITY,
    SOUND_EQUALIZER_ROW,
    fnv1a,
    main,
    settings_file,
)
from player_emulator.eq_pipe_bridge import EqPipeBridge
from player_emulator.fat_volume import Fat32Volume
from player_emulator.playback import Rig
from player_emulator.power import DecoderLoad, PowerMeter
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R1

SECONDS = 12
SETTLE_MS = 1000
MEASURE_MS = 6000
TAP_MS = 120
READY_EARLY_MS = 5
LEVEL_AFTER_A_WRITE_MS = 18
JOINED_SECONDS = 4
LEVEL_AFTER_AN_OPENING_MS = 24
PROCESSED_SHARE_PERCENT = 95
FULL_CLOCK_LIMIT_MS = 60
PASSES_PER_S_LIMIT = 51
CORE_0_CYCLES_PER_INSTRUCTION = 2.66
BLOCK_FIRST_OFFSET = 8
CORE_1_COMMAND = 0x0102000C
STREAM, ACCELERATOR_TEST = 2, 3
LARGEST_FRAME_OFFSET = 15
LARGE_BLOCK_INPUT_BYTES = 64 * 1024
PROGRAM_BUSY_US = 40000
SKIPS = 4
SKIP_PLAY_MS = 1500
JAZZ = 5
CUSTOM = 7
PARAMETRIC = 8
CROSSFEED_HIGH = 3
SPEED_1_5 = 2
CUSTOM_TEN_BAND = (26, 14, 24, 16, 26, 14, 24, 16, 26, 14)
AUTOEQ_EIGHT_BAND = (
    (105, 70, 45, 1, 1),
    (210, 110, -22, 0, 1),
    (650, 140, 14, 0, 1),
    (1800, 180, 28, 0, 1),
    (3200, 240, -35, 0, 1),
    (5800, 320, -42, 0, 1),
    (8500, 200, 20, 0, 1),
    (10000, 70, -15, 2, 1),
)
AUTOEQ_PREAMP_TENTHS = -48
FADED = "0.063*min(1,12.5*min(mod(t,2),2-mod(t,2)))*sin(2*PI*mod(t,2)*%s)"
SWEEP = FADED % "(440+450*mod(t,2))"
LEFT = FADED % "if(lt(mod(t,4),2),440,220+450*mod(t,2))"
RIGHT = "gte(mod(t,4),2)*" + SWEEP
NOISE = "0.0012*if(mod(floor(n/8192),2),4,1)*(%s2*random(0)-1)"
EASY_THEN_BUSY = (192000, LEFT + "|" + RIGHT)
STEADY = (192000, SWEEP + "|" + SWEEP)
STEADY_96_KHZ = (96000, STEADY[1])
STEADY_44_KHZ = (44100, STEADY[1])
UNDER_THEN_OVER_HALF_THE_INPUT = (96000, NOISE % "" + "|" + NOISE % "0*random(0)+")
LOUD_NOISE = "0.3*sin(2*PI*%d*t)+0.3*(%s2*random(0)-1)"
ALAC_NOISE = "if(mod(floor(n/4096),2),0.02,0.0001)*(%s2*random(0)-1)"
TWO_PACKETS_OVER_THE_INPUT = (48000, ALAC_NOISE % "" + "|" + ALAC_NOISE % "0*random(0)+")
OVER_THE_WHOLE_INPUT = (192000, LOUD_NOISE % (440, "") + "|" + LOUD_NOISE % (550, "0*random(0)+"))
WAV = ("05 High rate.wav", ("-c:a", "pcm_s24le"))
SHORT_WAV = (WAV[0], WAV[1] + ("-t", "8"))
ALAC = ("05 High rate.m4a", ("-c:a", "alac", "-sample_fmt", "s32p", "-bits_per_raw_sample", "24"))


def flac(block_frames):
    return ("05 High rate.flac", ("-c:a", "flac", "-sample_fmt", "s32", "-bits_per_raw_sample",
                                  "24", "-frame_size", str(block_frames)))


def encode(media, sound):
    return _encoded(media[0], tuple(media[1]), sound)


@lru_cache(maxsize=4)
def _encoded(name, codec, sound):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / name
        source = "aevalsrc='%s':s=%d:d=%d" % (sound[1], sound[0], SECONDS)
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", source, "-map_metadata",
                        "-1", "-fflags", "+bitexact", *codec, str(path)], check=True)
        return name, path.read_bytes()


def largest_frame(data):
    return int.from_bytes(data[LARGEST_FRAME_OFFSET:LARGEST_FRAME_OFFSET + 3], "big")


def price_core_0(machine):
    machine.price_instructions(CORE_0_CYCLES_PER_INSTRUCTION)


class ProcessedBlocks:
    """Each block of audio core 0 finished: when, how long before its turn at the output, and how
    long it plays, in milliseconds."""

    def __init__(self, rig):
        self.audio, self.machine = rig.audio, rig.machine
        self.returns = set()
        self.block = (0, 0)
        self.finished = []
        self.machine.hook_symbol("audio_effects_module_run", self.begin)

    def begin(self):
        address = self.machine.reg(UC_ARM_REG_R1) + BLOCK_FIRST_OFFSET
        self.block = struct.unpack("<2I", self.machine.read_memory(address, 8))
        back = self.machine.reg(UC_ARM_REG_LR) & ~1
        if back not in self.returns:
            self.returns.add(back)
            self.machine.add_address_hook(back, self.finish)

    def finish(self):
        first, frames = self.block
        if self.audio.running and frames:
            rate = self.audio.rate
            played = self.audio.elapsed_us(self.machine) * rate // 1000000
            self.finished.append((self.machine.milliseconds(), (first - played) * 1000 / rate,
                                  frames * 1000 / rate))

    def since(self, since_ms):
        return [block[1:] for block in self.finished if block[0] >= since_ms]


def note_core_1_starts(machine):
    starts = []
    machine.hook_symbol("core1_power_up", lambda: starts.append("power up"))
    machine.hook_symbol("core1_run", lambda: starts.append(
        struct.unpack("<I", machine.read_memory(CORE_1_COMMAND, 4))[0]))
    return starts


class PlayerImageTest(PlayerImageHarness):
    """High-rate playback with core 0 charged about what its code costs on a player.

    The emulator runs one instruction per cycle, so it has time to spare that a player lacks. Here
    core 0 pays CORE_0_CYCLES_PER_INSTRUCTION, the price at which the equalizer and the screen take
    about as long as a player measured. Core 1 and the card keep the emulator's prices, and the
    cores never slow each other down. EASY_THEN_BUSY has the shape of a file that ran dry on a
    player: one channel plays alone until core 1 has lowered its clock, then both get busy.
    UNDER_THEN_OVER_HALF_THE_INPUT alternates FLAC frames just under and just over half of core 1's
    input ring. Each channel's expression keeps its own random state, so the right channel draws two
    numbers a sample to differ from the left. OVER_THE_WHOLE_INPUT is a 192 kHz 24-bit FLAC with
    16,384-frame blocks whose frames are all larger than the 64 KB input core 1 has for such blocks,
    except the shorter last one, so core 1 reads each frame while core 0 is still writing it.
    TWO_PACKETS_OVER_THE_INPUT is a 24-bit ALAC song whose packets take about 11 and 19 KB by turns,
    together more than the 28 KB input core 1 has for M4A.
    """

    def parametric_eight_band(self):
        record = bytearray(84)
        struct.pack_into("<BBh", record, 0, len(AUTOEQ_EIGHT_BAND), 0, AUTOEQ_PREAMP_TENTHS)
        for index, entry in enumerate(AUTOEQ_EIGHT_BAND):
            struct.pack_into("<HHhBB", record, 4 + 8 * index, *entry)
        payload = bytes((1, 0, 0, 0)) + record + record + bytes(7 * 84) + bytes(9 * 9)
        header = struct.pack("<4sHHIIII", b"PEQF", 1, 0, 1, len(payload), fnv1a(payload), 0)
        header += struct.pack("<I", fnv1a(header))
        return header + bytes(512 - len(header)) + payload + bytes(3072 - 512 - len(payload))

    def start(self, media, sound=EASY_THEN_BUSY, preset=0, crossfeed=0, gains=None,
              parametric=None, tracks=1, following=(), style=None):
        volume = Fat32Volume()
        self.encoded = encode(media, sound)
        volume.add_file(*self.encoded)
        for number in range(1, tracks):
            volume.add_file("%02d %s" % (5 + number, self.encoded[0][3:]), self.encoded[1])
        for number, other in enumerate(following, 1):
            volume.add_file("%02d %s" % (5 + number, other[0][3:]), encode(other, sound)[1])
        volume.add_directory(IDENTITY.data_directory)
        fields = {"b18": preset, **(style or {})}
        if gains is not None:
            for index, value in enumerate(gains):
                fields["b%d" % (28 + index)] = value
        volume.add_file("settings.bin", settings_file(0, 4096, **fields),
                        directory=IDENTITY.data_directory)
        if parametric is not None:
            volume.add_file("parametric.bin", parametric, directory=IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf, volume=volume,
                  module_elfs=self.module_elfs)
        if any(one[0] != WAV[0] for one in (media, *following)):
            DecoderLoad(rig.audio, self.elf.parent)
        self.pipe = EqPipeBridge(rig.audio, (self.elf.parent / "core1_dsd.bin").read_bytes(),
                                 CORE_0_CYCLES_PER_INSTRUCTION)
        rig.machine.stub_symbol("listening_effects_choose", lambda machine: crossfeed)
        price_core_0(rig.machine)
        self.meter, self.blocks = PowerMeter(rig.machine), ProcessedBlocks(rig)
        self.wait_for_initial_music_scan(rig)
        # The initial scan can power up core 1 to borrow its RAM before playback.
        self.core_1_starts = note_core_1_starts(rig.machine)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(SETTLE_MS)
        self.assertEqual(sound[0], rig.audio.rate)
        return rig

    def measure(self, rig, dark):
        machine = rig.machine
        if dark:
            machine.hold_power(machine.milliseconds() + 20, TAP_MS)
        rig.run_for(SETTLE_MS)
        first_ms = machine.milliseconds()
        result = self.meter.measure(rig, rig.session.card, MEASURE_MS)
        blocks = self.blocks.since(first_ms)
        early = [one for one, _ in blocks]
        result.update(processed_ms=round(sum(length for _, length in blocks)),
                      late_blocks=len([one for one in early if one < 0]),
                      least_early_ms=round(min(early, default=0), 1))
        print(json.dumps({key: result[key] for key in (
            "panel_asleep", "processed_ms", "late_blocks", "least_early_ms", "underruns",
            "output_underruns", "core0_busy_percent", "core0_passes_per_s", "core0_clock_ms",
            "core1_busy_percent", "core1_clock_ms")}))
        self.assertEqual(dark, result["panel_asleep"], result)
        self.assertGreaterEqual(result["processed_ms"], MEASURE_MS * PROCESSED_SHARE_PERCENT / 100,
                                result)
        self.assertEqual(0, result["underruns"], result)
        self.assertEqual(0, result["output_underruns"], result)
        self.assert_healthy(rig.session)
        return result

    def assert_ready_early(self, rig, dark):
        result = self.measure(rig, dark)
        self.assertEqual(0, result["late_blocks"], result)
        self.assertGreaterEqual(result["least_early_ms"], READY_EARLY_MS, result)

    def test_equalized_192_khz_flac_is_ready_in_time_with_the_screen_off(self):
        self.assert_ready_early(self.start(flac(16384), preset=JAZZ), dark=True)

    def test_equalized_192_khz_flac_is_ready_in_time_with_the_screen_on(self):
        self.assert_ready_early(self.start(flac(16384), preset=JAZZ), dark=False)

    def test_eight_band_parametric_192_khz_flac_is_ready_in_time_with_the_screen_on(self):
        rig = self.start(flac(16384), preset=PARAMETRIC, parametric=self.parametric_eight_band())
        self.assert_ready_early(rig, dark=False)

    def test_ten_band_custom_192_khz_flac_is_ready_in_time_with_the_screen_on(self):
        rig = self.start(flac(16384), preset=CUSTOM, gains=CUSTOM_TEN_BAND)
        self.assert_ready_early(rig, dark=False)

    @staticmethod
    def open_equalizer(rig):
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        rig.press("play")
        rig.press_many("next", SOUND_EQUALIZER_ROW)
        rig.press("play")

    def assert_retune_stays_underrun_free(self, media):
        rig = self.start(media, preset=PARAMETRIC, parametric=self.parametric_eight_band(), tracks=2)
        machine, session = rig.machine, rig.session
        first_ms = machine.milliseconds()
        self.open_equalizer(rig)
        rig.press("previous")
        rig.press("play")
        for slider in range(3):
            rig.press("play")
            rig.press("next")
            rig.press("play")
            if slider < 2:
                rig.press("next")
        rig.run_for(1500)
        blocks = self.blocks.since(first_ms)
        early = [one for one, _ in blocks]
        late_blocks = len([one for one in early if one < 0])
        self.assertGreater(len(blocks), 10)
        self.assertEqual(0, late_blocks, early)
        self.assertEqual([], rig.audio.underruns())
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(0, machine.watchdog_resets)
        self.assert_healthy(session)

    def test_parametric_retune_during_192_khz_flac_stays_underrun_free(self):
        self.assert_retune_stays_underrun_free(flac(16384))

    def test_parametric_retune_during_192_khz_wav_stays_underrun_free(self):
        self.assert_retune_stays_underrun_free(WAV)

    def test_switching_the_equalizer_on_during_192_khz_wav_stays_underrun_free(self):
        rig = self.start(WAV, tracks=2)
        self.assertEqual(0, self.pipe.starts)
        first_ms = rig.machine.milliseconds()
        self.open_equalizer(rig)
        rig.press_many("next", JAZZ)
        rig.press("play")
        rig.run_for(1500)
        self.assertEqual(1, self.pipe.starts)
        self.assertGreater(self.pipe.instructions, 0)
        self.assertEqual([], rig.audio.underruns(first_ms))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def assert_formats_join_without_an_underrun(self, pipe_starts=2, sound=STEADY, **curve):
        short = ("-t", str(JOINED_SECONDS))
        wav, joined_flac = (WAV[0], WAV[1] + short), flac(16384)
        rig = self.start(wav, sound, following=((joined_flac[0], joined_flac[1] + short), wav),
                         **curve)
        self.assertEqual(["power up", ACCELERATOR_TEST, STREAM], self.core_1_starts)
        first_ms = rig.machine.milliseconds()
        started_us = rig.audio.started_us
        rig.run_for(2.5 * JOINED_SECONDS * 1000)
        self.assertEqual(pipe_starts, self.pipe.starts)
        self.assertEqual([STREAM], self.core_1_starts[3:])
        self.assertEqual(started_us, rig.audio.started_us)
        self.assertEqual([], rig.audio.underruns(first_ms))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertGreaterEqual(self.lowest_level_ms(rig, first_ms), READY_EARLY_MS)
        self.assert_healthy(rig.session)

    def test_192_khz_flac_and_wav_join_without_an_underrun(self):
        self.assert_formats_join_without_an_underrun(pipe_starts=0)

    def test_96_khz_flac_and_wav_join_without_starting_core_1_again(self):
        self.assert_formats_join_without_an_underrun(pipe_starts=0, sound=STEADY_96_KHZ)

    def assert_formats_take_turns(self, dark):
        lengths = [1.9] + [1.3 + 0.0131 * number for number in range(6)]
        songs = [(kind[0], kind[1] + ("-t", "%.4f" % seconds))
                 for kind, seconds in zip((flac(4096), ALAC) * 4, lengths)]
        rig = self.start(songs[0], STEADY, following=songs[1:])
        self.assertEqual(["power up", ACCELERATOR_TEST, STREAM], self.core_1_starts)
        machine = rig.machine
        if dark:
            machine.hold_power(machine.milliseconds() + 20, TAP_MS)
        first_ms = machine.milliseconds()
        rig.run_for((sum(lengths) - lengths[-1] / 2) * 1000 - SETTLE_MS)
        self.assertEqual([STREAM] * len(songs[1:]), self.core_1_starts[3:])
        self.assertEqual([], rig.audio.underruns(first_ms))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertGreaterEqual(self.lowest_level_ms(rig, first_ms), LEVEL_AFTER_AN_OPENING_MS)
        self.assert_healthy(rig.session)

    def test_192_khz_flac_and_alac_take_turns_without_an_underrun_with_the_screen_off(self):
        self.assert_formats_take_turns(dark=True)

    def test_192_khz_flac_and_alac_take_turns_without_an_underrun_with_the_screen_on(self):
        self.assert_formats_take_turns(dark=False)

    def test_ten_band_192_khz_flac_and_wav_join_without_an_underrun(self):
        self.assert_formats_join_without_an_underrun(preset=CUSTOM, gains=CUSTOM_TEN_BAND)

    def test_parametric_192_khz_flac_and_wav_join_without_an_underrun(self):
        self.assert_formats_join_without_an_underrun(preset=PARAMETRIC,
                                                     parametric=self.parametric_eight_band())

    def test_ten_band_192_khz_wav_after_a_faster_44_khz_song_is_ready_in_time(self):
        first = (WAV[0], WAV[1] + ("-t", str(JOINED_SECONDS)))
        rig = self.start(first, STEADY_44_KHZ, following=((WAV[0], WAV[1] + ("-ar", "192000")),),
                         preset=CUSTOM, gains=CUSTOM_TEN_BAND, style={"b41": SPEED_1_5})
        rig.run_for(JOINED_SECONDS * 1000)
        self.assertEqual(192000, rig.audio.rate)
        self.assert_ready_early(rig, dark=False)
        self.assertEqual(1, self.pipe.starts)

    def assert_card_writes_after_skips_keep_it_fed(self, rig, least_ms=LEVEL_AFTER_A_WRITE_MS):
        machine, card = rig.machine, rig.session.card
        machine.emmc_controller.program_busy_us = PROGRAM_BUSY_US
        first_ms, writes = machine.milliseconds(), len(card.writes)
        for _ in range(SKIPS):
            rig.skip("next")
            rig.run_for(SKIP_PLAY_MS)
        self.assertGreaterEqual(len(card.writes) - writes, SKIPS)
        self.assertEqual([], rig.audio.underruns(first_ms))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertGreaterEqual(self.lowest_level_ms(rig, first_ms), least_ms)
        self.assert_healthy(rig.session)

    @staticmethod
    def lowest_level_ms(rig, since_ms):
        lowest = min(level for stamp, level in rig.audio.levels if stamp >= since_ms)
        print(json.dumps({"lowest_level_ms": round(lowest * 1000 / rig.audio.rate, 1)}))
        return lowest * 1000 / rig.audio.rate

    def test_card_writes_after_skips_keep_192_khz_flac_fed_through_a_slow_program_busy(self):
        self.assert_card_writes_after_skips_keep_it_fed(self.start(flac(16384), STEADY, tracks=3))

    def test_card_writes_after_skips_keep_equalized_192_khz_wav_fed_through_a_slow_program_busy(self):
        self.assert_card_writes_after_skips_keep_it_fed(self.start(SHORT_WAV, STEADY, preset=JAZZ, tracks=3))

    def test_card_writes_after_skips_keep_ten_band_192_khz_wav_fed_through_a_slow_program_busy(self):
        rig = self.start(SHORT_WAV, STEADY, preset=CUSTOM, gains=CUSTOM_TEN_BAND, tracks=3)
        self.assert_card_writes_after_skips_keep_it_fed(rig)

    def test_192_khz_flac_with_crossfeed_is_ready_in_time_with_the_screen_off(self):
        self.assert_ready_early(self.start(flac(16384), crossfeed=CROSSFEED_HIGH), dark=True)

    def test_equalized_192_khz_wav_is_ready_in_time_with_the_screen_on(self):
        self.assert_ready_early(self.start(WAV, preset=JAZZ), dark=False)

    def test_ten_band_custom_192_khz_wav_is_ready_in_time_with_the_screen_on(self):
        rig = self.start(WAV, preset=CUSTOM, gains=CUSTOM_TEN_BAND, crossfeed=CROSSFEED_HIGH)
        self.assert_ready_early(rig, dark=False)
        self.assertEqual(1, self.pipe.starts)

    def test_ten_band_custom_192_khz_wav_is_ready_in_time_with_the_screen_off(self):
        rig = self.start(WAV, preset=CUSTOM, gains=CUSTOM_TEN_BAND, crossfeed=CROSSFEED_HIGH)
        self.assert_ready_early(rig, dark=True)

    def test_unprocessed_192_khz_flac_keeps_its_rests_and_low_clocks_with_the_screen_off(self):
        result = self.measure(self.start(flac(4096), STEADY), dark=True)
        self.assertLessEqual(result["core0_passes_per_s"], PASSES_PER_S_LIMIT, result)
        full_clock_ms = result["core0_clock_ms"].get("200000000", 0)
        self.assertLessEqual(full_clock_ms, FULL_CLOCK_LIMIT_MS, result)

    def test_flac_frames_that_need_over_half_the_input_ring_keep_playing(self):
        self.measure(self.start(flac(8192), UNDER_THEN_OVER_HALF_THE_INPUT), dark=False)

    def test_alac_packets_that_need_over_half_the_input_ring_keep_playing(self):
        self.measure(self.start(ALAC, TWO_PACKETS_OVER_THE_INPUT), dark=False)

    def frames_over_the_whole_input(self):
        rig = self.start(flac(16384), OVER_THE_WHOLE_INPUT)
        self.assertGreater(largest_frame(self.encoded[1]), LARGE_BLOCK_INPUT_BYTES)
        return rig

    def test_192_khz_flac_frames_larger_than_core_1s_input_keep_playing_with_the_screen_off(self):
        self.measure(self.frames_over_the_whole_input(), dark=True)

    def test_192_khz_flac_frames_larger_than_core_1s_input_keep_playing_with_the_screen_on(self):
        self.measure(self.frames_over_the_whole_input(), dark=False)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
