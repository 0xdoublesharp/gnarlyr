import sys
from pathlib import Path

from player_image_harness import IDENTITY, PlayerImageHarness, main, settings_file

SCRIPTS = Path(__file__).resolve().parents[3] / "tools" / "debug-scripts"
NORMAL, SLOW = 0x11, 0x1A
RATE, WRITE = 0xC6, 0x2C
DISPLAY_OFF, SLEEP_IN, SLEEP_OUT, DISPLAY_ON = 0x28, 0x10, 0x11, 0x29
NEVER = 6


class PlayerImageTest(PlayerImageHarness):
    def panel_script(self, data):
        volume = self.debug_volume(run_txt=data)
        volume.add_file("settings.bin", settings_file(0, 4096, b6=5, b7=NEVER), directory=IDENTITY.data_directory)
        session, machine = self.ejecting_session(volume)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        before = len(machine.panel.groups)
        result = machine.run(until=lambda: machine.reached.get("hal_system_usb_reconnect", 0),
                             until_ms=machine.milliseconds() + 220000)
        self.assertEqual(result, "condition met")
        groups = machine.panel.groups[before:]
        self.assertTrue(self.backlight_lit(machine))
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        report = self.read_report(session)
        self.assertEqual(report["values"]["script.state"], "finished")
        self.assertEqual([line for line in report["script"]["lines"] if line["status"] != "ok"], [])
        self.assert_healthy(session)
        return groups, report["script"]

    def rate_intervals(self, groups, expected):
        commands = [cmd for cmd, _ in groups]
        marks = [i for i, cmd in enumerate(commands) if cmd == RATE]
        self.assertEqual([groups[i][1] for i in marks], [[rate] for rate in expected])
        self.assertNotIn(0xB1, commands)
        self.assertNotIn(SLEEP_IN, commands[marks[0]:])
        return [commands[a:b].count(WRITE) for a, b in zip(marks, marks[1:])]

    def check_meter(self):
        groups, report = self.panel_script((SCRIPTS / "neo-lcd-abba.txt").read_bytes())
        commands = [cmd for cmd, _ in groups]
        off = commands.index(DISPLAY_OFF)
        self.assertEqual(commands[off:off + 4], [DISPLAY_OFF, SLEEP_IN, SLEEP_OUT, DISPLAY_ON])
        self.assertLess(off + 3, commands.index(RATE))
        writes = self.rate_intervals(groups, [NORMAL, NORMAL, SLOW, SLOW, NORMAL, NORMAL])
        self.assertEqual([(m["ms"], m["audio"], m["blocks"]) for m in report["measures"]],
                         [(30000, 0, 0)] * 4)
        self.assertEqual(writes[1:], [0] * 4)

    def check_refused_rates(self):
        unsupported = ["frame_rate 0 0x12", "frame_rate 0xd0 0x11"]
        supported = ["frame_rate 0 0x1a", "frame_rate 0 0x11"]
        session, machine, report = self.run_probe_script(unsupported + supported)
        lines = report["script"]["lines"]
        self.assertEqual([line["status"] for line in lines], ["ok", "refused", "refused", "ok", "ok", "ok"])
        self.assertEqual([p["command"] for p in report["script"]["probes"]], supported)
        writes = [args for cmd, args in machine.panel.groups if cmd in (RATE, 0xB1)]
        self.assertEqual(writes, [[NORMAL], [SLOW], [NORMAL]])
        self.assert_healthy(session)

    def test_the_meter_and_motion_scripts_restore_normal_refresh(self):
        self.check_refused_rates()
        self.check_meter()
        groups, report = self.panel_script((SCRIPTS / "neo-lcd-motion.txt").read_bytes())
        writes = self.rate_intervals(groups, [NORMAL, SLOW, NORMAL])
        self.assertEqual(report["measures"], [])
        self.assertGreaterEqual(writes[0], 6)
        self.assertEqual(writes[0], writes[1])


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
