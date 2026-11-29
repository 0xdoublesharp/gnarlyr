import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import te_watch

SCHEMA = "debug_report: 1"
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho/tmp")


def temporary_directory():
    base = SCRATCH if os.path.ismount("/Volumes/Scratch") and SCRATCH.is_dir() else None
    return tempfile.TemporaryDirectory(dir=base, prefix="te-watch-test-")


def report_text(probes):
    lines = [SCHEMA, "report.sequence: 4", "report.reason: usb_session"]
    for number, (command, before, after) in enumerate(probes, start=2):
        lines.append(f"script.line: {number} ok {command}")
        lines.append(f"script.probe: line={number} ms={number * 1000} before={before:#010x} "
                     f"after={after:#010x} cable=1 charge_pin=1")
    body = "\n".join(lines) + "\n"
    return body + f"truncated: 0\nend: {len(body)}\n"


def analysed(probes):
    return te_watch.analyse(te_watch.echo_debug.parse_report(report_text(probes)))


class TeWatchTest(unittest.TestCase):
    def test_a_lone_unknown_bit_near_the_refresh_is_the_candidate(self):
        row = analysed([("watch 0x40170050 0xFFFFFFFF", 1 << 9, 120)])[0]
        self.assertEqual("GPIO1 input", row["register"])
        self.assertEqual(60.0, row["hertz"])
        self.assertTrue(row["candidate"])
        self.assertEqual([{"bit": 9, "known": None}], row["bits"])

    def test_a_known_pin_is_named_and_never_the_candidate(self):
        row = analysed([("watch 0x40160050 0xFFFFFFFF", 1 << 13, 120)])[0]
        self.assertEqual("3.5 mm jack", row["bits"][0]["known"])
        self.assertFalse(row["candidate"])

    def test_a_rate_far_from_the_refresh_is_not_the_candidate(self):
        row = analysed([("watch 0x50030050 0xFFFFFFEF", 1 << 20, 4)])[0]
        self.assertEqual(2.0, row["hertz"])
        self.assertFalse(row["candidate"])

    def test_several_bits_ask_for_one_watch_each(self):
        row = analysed([("watch 0x60070024 0xFFFFFFFF", 0b101, 30)])[0]
        self.assertIsNone(row["hertz"])
        self.assertEqual(["watch 0x60070024 0x00000001", "watch 0x60070024 0x00000004"],
                         row["follow_up"])

    def test_lines_other_than_watch_are_left_out(self):
        rows = analysed([("peek 0x40160050", 0x2000, 0x2000), ("watch 0x40160050 0xFFFFFFFF", 0, 0)])
        self.assertEqual(1, len(rows))
        self.assertEqual([], rows[0]["bits"])

    def test_the_backlight_bit_alone_shows_the_sampling_reaches_25_khz(self):
        row = analysed([("watch 0x50030050 0x00000010", 1 << 4, 50000)])[0]
        self.assertEqual("backlight PWM, 25 kHz", row["bits"][0]["known"])
        self.assertEqual(25000.0, row["hertz"])
        self.assertFalse(row["candidate"])

    def test_the_script_file_is_the_script_the_tool_prints(self):
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            self.assertEqual(0, te_watch.main(["--script"]))
        script = (ROOT / "tools" / "debug-scripts" / "te-watch.txt").read_text()
        self.assertEqual(script, printed.getvalue())

    def test_a_report_file_is_described_line_by_line(self):
        with temporary_directory() as folder:
            path = Path(folder) / "report.txt"
            path.write_text(report_text([("watch 0x40170050 0xFFFFFFFF", 1 << 9, 120)]))
            printed = io.StringIO()
            with contextlib.redirect_stdout(printed):
                self.assertEqual(0, te_watch.main([str(path)]))
        self.assertIn("tearing-effect candidate", printed.getvalue())


if __name__ == "__main__":
    unittest.main()
