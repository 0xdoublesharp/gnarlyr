import sys
from pathlib import Path

from player_image_harness import PlayerImageHarness, main

SCRIPTS = Path(__file__).resolve().parents[3] / "tools" / "debug-scripts"


class PlayerImageTest(PlayerImageHarness):
    def test_the_meter_and_motion_scripts_restore_normal_refresh(self):
        for name, expected in (("abba", [17, 17, 26, 26, 17, 17]), ("motion", [17, 26, 17])):
            with self.subTest(script=name):
                data = (SCRIPTS / f"neo-lcd-{name}.txt").read_bytes()
                session, machine = self.ejecting_session(self.debug_volume(run_txt=data))
                self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
                before = len(machine.panel.groups)
                result = machine.run(until=lambda: machine.reached.get("hal_system_usb_reconnect", 0),
                                     until_ms=machine.milliseconds() + 220000)
                self.assertEqual(result, "condition met")
                rates = [args[0] for cmd, args in machine.panel.groups[before:] if cmd == 0xC6]
                self.assertEqual(rates[-len(expected):], expected)
                self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
                report = self.read_report(session)["script"]
                self.assertEqual([line for line in report["lines"] if line["status"] != "ok"], [])
                self.assertEqual([m["ms"] for m in report["measures"]], [30000] * 4 if name == "abba" else [])
                self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
