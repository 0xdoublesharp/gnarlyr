import argparse
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from dsd_fixture import signal, dsf, dff
from player_emulator.core1 import CLOCK_100_MHZ, CLOCK_200_MHZ, Core1, decode_stream

ARGUMENTS = {}
FRAMES = 4 * 4096 + 1000


class DsdProgramTest(unittest.TestCase):
    def test_dop64_packs_bit_exact_frames_within_the_100_mhz_budget(self):
        program = Path(ARGUMENTS["program"]).read_bytes()
        data, _ = signal(2822400, frames=FRAMES, channels=2)
        reversed_byte = bytes(int(f"{value:08b}"[::-1], 2) for value in range(256))
        for container, extension in ((dsf, "dsf"), (dff, "dff")):
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                source = root / f"music.{extension}"
                transport, pcm = root / "transport.bin", root / "pcm.bin"
                source.write_bytes(container(data, 2822400))
                subprocess.run([ARGUMENTS["tool"], source, transport, pcm], check=True)
                stream = bytearray(transport.read_bytes())
            stream[31] |= 0x80
            ready = []
            for result, first, count, channels, instructions in decode_stream(
                    program, bytes(stream), 2, 24, 0, ring_bytes=32768):
                if result != 0:
                    self.assertEqual(2, result)
                    continue
                self.assertEqual(ready[-1][0] if ready else 0, first)
                for raw, decoded in zip(data, channels):
                    ordered = raw[2 * first:2 * (first + count)].translate(reversed_byte)
                    expected = [((0x05 if frame % 2 == 0 else 0xFA) << 16)
                                | (ordered[2 * at] << 8) | ordered[2 * at + 1]
                                for at, frame in enumerate(range(first, first + count))]
                    self.assertEqual(expected, [value & 0xFFFFFF for value in decoded])
                ready.append((first + count, instructions))
            self.assertEqual(2 * FRAMES, ready[-1][0])
            worst = max(round((after[1] - before[1]) * 3528 / (after[0] - before[0]))
                        for before, after in zip(ready[:-2], ready[1:-1]))
            print(f"DoP64 stereo {extension}: {worst:,} peak instructions per 20 ms", flush=True)
            self.assertLess(worst, 300_000)

    def test_dsf_and_dff_match_native_pcm_and_report_steady_instruction_cost(self):
        program = Path(ARGUMENTS["program"]).read_bytes()
        report = []
        for ratio in (1, 2, 4):
            for channels in (1, 2):
                data, _ = signal(2822400 * ratio, frames=FRAMES, channels=channels)
                for container, extension in ((dsf, "dsf"), (dff, "dff")):
                    with tempfile.TemporaryDirectory() as temporary:
                        root = Path(temporary)
                        source = root / f"music.{extension}"
                        transport, pcm = root / "transport.bin", root / "pcm.bin"
                        source.write_bytes(container(data, 2822400 * ratio))
                        subprocess.run([ARGUMENTS["tool"], source, transport, pcm], check=True)
                        blocks = decode_stream(program, transport.read_bytes(), channels, 24, 0,
                                               ring_bytes=32768)
                        actual, ready = [], []
                        for result, first, count, values, instructions in blocks:
                            if result == 0:
                                self.assertEqual(len(actual) // channels, first)
                                actual.extend(value for frame in zip(*values) for value in frame)
                                ready.append((first + count, instructions))
                            else:
                                self.assertEqual(2, result)
                        expected = struct.unpack(f"<{len(actual)}i", pcm.read_bytes())
                        self.assertEqual(expected, tuple(actual))
                        self.assertEqual(FRAMES * channels, len(actual))
                        frames = ready[-1][0] - ready[1][0]
                        instructions = ready[-1][1] - ready[1][1]
                        cost = round(instructions * 1764 / frames)
                        accepted = ratio < 4 or channels == 1
                        budget = 2_000_000 if ratio == 1 and channels == 1 else 4_000_000
                        peak = max(round((later[1] - before[1]) * 1764 / (later[0] - before[0]))
                                   for before, later in zip(ready[1:-2], ready[2:-1]))
                        if accepted:
                            self.assertLess(max(cost, peak), budget * 0.8)
                        line = (f"DSD{64 * ratio} {channels}ch {extension}: {cost:,} mean, "
                                f"{peak:,} peak instructions per 20 ms")
                        report.append(line)
                        print(line, flush=True)
        Path(ARGUMENTS["program"]).with_name("dsd-instructions.txt").write_text("\n".join(report) + "\n")

    def test_clock_requests_follow_rate_channels_idle_and_stream_changes(self):
        program = Path(ARGUMENTS["program"]).read_bytes()
        machine = Core1(program, 32768)
        self.assertTrue(machine.boot())
        for generation, ratio, channels in ((1, 1, 1), (2, 1, 2), (3, 2, 2), (4, 4, 1), (5, 1, 1)):
            data, _ = signal(2822400 * ratio, frames=3000, channels=channels)
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                source, transport, pcm = root / "a.dsf", root / "transport", root / "pcm"
                source.write_bytes(dsf(data, 2822400 * ratio))
                subprocess.run([ARGUMENTS["tool"], source, transport, pcm], check=True)
                stream = transport.read_bytes()
            machine.start_stream(channels, 24, 0)
            machine.set_control("generation", generation)
            machine.clock_writes.clear()
            for _ in range(100):
                machine.run_slice()
                if machine.control("acked") == generation:
                    break
            self.assertEqual(generation, machine.control("acked"))
            fed = 0
            for _ in range(100000):
                fed = machine.feed(stream + bytes(32768), fed)
                machine.run_slice()
                if all(machine.word(0x01020134 + slot * 20) == 1 for slot in (0, 1)):
                    break
            else:
                self.fail("DSD did not fill both output slots")
            demanding = ratio > 1 or channels > 1
            expected = {CLOCK_100_MHZ, CLOCK_200_MHZ} if demanding else set()
            self.assertEqual(demanding, CLOCK_200_MHZ in machine.clock_writes)
            self.assertLessEqual(set(machine.clock_writes), expected)
            machine.clock_writes.clear()
            for _ in range(10):
                machine.run_slice()
            self.assertEqual(expected, set(machine.clock_writes))
            machine.set_control("generation", 0)
            for _ in range(10):
                machine.run_slice()
            self.assertEqual(CLOCK_100_MHZ, machine.clock)
            for slot in (0, 1):
                machine.put(0x01020134 + slot * 20, 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--program", required=True)
    parser.add_argument("--tool", required=True)
    args, remaining = parser.parse_known_args()
    ARGUMENTS.update(vars(args))
    unittest.main(argv=[sys.argv[0], *remaining])
