import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import echo_debug
import neo_lcd_power as lcd

NORMAL = "frame_rate 0 0x11"
SLOW = "frame_rate 0 0x1a"


def saved_run():
    script = lcd.SCRIPT.read_text(encoding="ascii")
    sent = echo_debug.prepare_script(script, None)
    body = ["debug_report: 1", "report.sequence: 1", "report.reason: usb_session",
            "script.state: finished"]
    time = 5000
    for line, command in enumerate(echo_debug.echoed_lines(sent), 1):
        body.append(f"script.line: {line} ok {command}")
        if command.startswith("frame_rate "):
            body.append(f"script.probe: line={line} ms={time} cable=1 charge_pin=1")
        if command.startswith("measure "):
            body.append(f"script.measure: line={line} ms=30000 audio=0 blocks=0")
        if command.startswith(("wait ", "measure ")):
            time += int(command.split()[1]) + 10
    text = "\n".join(body) + "\n"
    report = echo_debug.parse_report(text + f"truncated: 0\nend: {len(text)}\n")
    return {"ok": True, "script": echo_debug.Tool().check_run(sent, report)}


class NeoLcdPowerTest(unittest.TestCase):
    def test_warmup_equal_windows_and_normal_before_reconnect(self):
        lines = lcd.SCRIPT.read_text().splitlines()
        self.assertEqual(lines[:8], ["build any", "profile off", "screen off", "wait 3000",
                                     "screen on", NORMAL, "open home", "wait 30000"])
        for i, rate in enumerate([NORMAL, SLOW, SLOW, NORMAL]):
            self.assertEqual(lines[8 + i * 3:11 + i * 3], [rate, "wait 10000", "measure 30000"])
        self.assertEqual(lines[20:], [NORMAL, "reconnect"])

    def test_motion_repeats_same_wheel_input_and_restores_normal(self):
        text = lcd.SCRIPT.with_name("neo-lcd-motion.txt").read_text()
        lines = echo_debug.echoed_lines(echo_debug.prepare_script(text, None))
        self.assertEqual([c for c in lines if c.startswith("frame_rate")], [NORMAL, SLOW, NORMAL])
        self.assertEqual(lines[5:8], lines[9:12])
        self.assertEqual(lines[-3:], [NORMAL, "wait 2000", "reconnect"])

    def test_meter_offsets_follow_probe_times(self):
        self.assertEqual(lcd.windows(saved_run()), [45.01, 85.03, 125.05, 165.07])

    def test_incomplete_or_uncontrolled_run_is_rejected(self):
        for group, index, key, value in [
            ("lines", -2, "status", "refused"), ("lines", 11, "text", NORMAL),
            ("probes", -1, "cable", 0), ("probes", 2, "charge_pin", None),
            ("probes", 3, "ms", 999999), ("measures", 2, "audio", 1),
            ("measures", 1, "blocks", 2), ("measures", 0, "ms", 5000),
        ]:
            with self.subTest(group=group, key=key):
                run = saved_run()
                run["script"][group][index][key] = value
                with self.assertRaises(ValueError):
                    lcd.windows(run)

    def test_aborted_run_and_missing_reset_probe_are_rejected(self):
        run = saved_run()
        run["script"]["state"] = "aborted"
        with self.assertRaises(ValueError):
            lcd.windows(run)
        run = saved_run()
        run["script"]["probes"].pop()
        with self.assertRaises(ValueError):
            lcd.windows(run)

    def test_linear_drift_cancels_and_regressions_keep_their_sign(self):
        self.assertIn("+2.000 mA (+2.00%)", lcd.compare([97, 97, 99, 103]))
        self.assertIn("-1.000 mA (-1.00%)", lcd.compare([100, 101, 101, 100]))

    def test_bad_meter_values_are_rejected(self):
        for value in [0, -1, math.inf, math.nan]:
            with self.assertRaises(ValueError):
                lcd.compare([90, value, 88, 91])


if __name__ == "__main__":
    unittest.main()
