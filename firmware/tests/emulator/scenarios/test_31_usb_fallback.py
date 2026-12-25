import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, CABLE_STEADY_MS
from usb_audio_host import UsbAudioHost

DCFG = 0x800
SPEED_MASK = 3
HIGH_SPEED = 0
FULL_SPEED = 1
RESET_COUNT = 6
RESET_GAP_MS = 100
SERVING_LIMIT_MS = 6000
SETTLE_MS = 1500
HANG_UP_MS = 50
FALLBACK_MS = 10000


class PlayerImageTest(PlayerImageHarness):
    def serving(self, machine, sessions):
        return machine.run(
            until=lambda: machine.reached.get("usb_activity_start", 0) >= sessions,
            until_ms=machine.milliseconds() + SERVING_LIMIT_MS)

    def recorded_session(self):
        session = self.session()
        machine = session.machine
        machine.host_stays = True
        machine.stub_symbol("msc_finished", lambda machine: 0)
        machine.note("usb_activity_start")
        speeds = []
        connected = machine.usb_connected

        def record_speed():
            speeds.append(machine.usb.regs.get(DCFG, 0) & SPEED_MASK)
            connected()

        machine.usb_connected = record_speed
        return session, speeds

    def test_the_player_connects_again_once_the_session_can_answer(self):
        session, _ = self.recorded_session()
        machine = session.machine
        machine.note("usb_wait_for_host")
        ready = []
        connected = machine.usb_connected

        def record_readiness():
            ready.append(machine.reached.get("usb_wait_for_host", 0))
            connected()

        machine.usb_connected = record_readiness
        self.usb_ready_home(session)
        host = UsbAudioHost(machine)
        machine.vbus = True
        self.assertEqual(self.serving(machine, 1), "condition met")
        self.assertEqual(ready, [0, 1])
        (reset_ms, seen), (hung_up_ms, hung_up) = machine.usb_log[1:3]
        self.assertEqual((seen, hung_up), ("pull-up on, host resets the bus", "soft disconnect"))
        self.assertLess(hung_up_ms - reset_ms, HANG_UP_MS)
        host.setup(0x80, 6, 0x0100, length=64)
        machine.run(until_ms=machine.milliseconds() + SETTLE_MS)
        self.assertEqual(len(host.responses), 1)
        self.assert_healthy(session)

    def test_a_host_waiting_for_its_user_to_allow_the_player_keeps_high_speed(self):
        session, speeds = self.recorded_session()
        machine = session.machine
        session.run_to_first_frame()
        host = UsbAudioHost(machine)
        host.setup(0x80, 6, 0x0100, length=64)
        host.setup(0, 5, 7)
        host.setup(0x80, 6, 0x0100, length=18)
        host.setup(0x80, 6, 0x0302, 0x0409, 255)
        machine.vbus = True
        self.assertEqual(self.serving(machine, 1), "condition met")
        machine.run(until_ms=machine.milliseconds() + FALLBACK_MS + SETTLE_MS)
        self.assertEqual(len(host.responses), 4)
        self.assertEqual(speeds[-1], HIGH_SPEED)
        self.assertNotIn(FULL_SPEED, speeds)
        host.setup(0, 9, 1)
        machine.run(until_ms=machine.milliseconds() + SETTLE_MS)
        self.assertEqual(len(host.responses), 5)
        self.assertNotIn(FULL_SPEED, speeds)
        self.assert_healthy(session)

    def test_a_silent_host_gets_high_speed_again_when_full_speed_does_not_help(self):
        session, speeds = self.recorded_session()
        machine = session.machine
        session.run_to_first_frame()
        UsbAudioHost(machine)
        machine.vbus = True
        self.assertEqual(self.serving(machine, 1), "condition met")
        machine.run(until_ms=machine.milliseconds() + 2 * FALLBACK_MS + 2 * SETTLE_MS)
        self.assertEqual(speeds[-3:], [HIGH_SPEED, FULL_SPEED, HIGH_SPEED])
        self.assert_healthy(session)

    def test_a_reset_only_host_falls_back_and_the_next_plug_retries_high_speed(self):
        session, speeds = self.recorded_session()
        machine = session.machine
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(8)
        session.run_to_first_frame()
        machine.vbus = True
        self.assertEqual(self.serving(machine, 1), "condition met")
        start = machine.milliseconds()
        for index in range(RESET_COUNT):
            machine.at_ms(start + (index + 1) * RESET_GAP_MS, machine.usb.raise_reset)
        machine.run(until_ms=start + (RESET_COUNT + 1) * RESET_GAP_MS + SETTLE_MS)
        self.assertEqual(speeds[-2:], [HIGH_SPEED, FULL_SPEED])
        machine.vbus = False
        self.assertEqual(machine.run(
            until=lambda: machine.reached.get("usb_session_storage_changed", 0) >= 1,
            until_ms=machine.milliseconds() + SERVING_LIMIT_MS), "condition met")
        machine.run(until_ms=machine.milliseconds() + CABLE_STEADY_MS + SETTLE_MS)
        machine.vbus = True
        self.assertEqual(self.serving(machine, 2), "condition met")
        self.assertEqual(speeds[-1], HIGH_SPEED)
        values = self.read_report(session)["values"]
        self.assertTrue(values["usb.speed_fallback"].startswith("resets commands=0"), values)
        self.assert_healthy(session)
        self.print_usb_log("reset-only fallback and next-plug high-speed retry", machine)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
