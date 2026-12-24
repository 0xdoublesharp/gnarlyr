import struct
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import (
    IDENTITY, SETTINGS_DISPLAY_GROUP, SETTINGS_PATH, TIME_PATH, PlayerImageHarness, english, main,
)
from player_emulator.devices import RtcBus
from player_emulator.playback import Rig
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

I2C0 = 0x40040000
CLOCK_ROW = 11
FIRST_UTC = int(datetime(2028, 3, 1, 0, 30, tzinfo=timezone.utc).timestamp())


def attach(machine, registers=None):
    clock = RtcBus(machine)
    if registers is not None:
        clock.registers[:] = registers
    machine.map_device(clock, I2C0, 0x1000)
    machine.clock_chip = clock
    return clock


def writes(clock):
    return [data for op, data, *_ in clock.frames if op == "write" and len(data) > 2]


class PlayerImageTest(PlayerImageHarness):
    def check_restart(self, session, utc, offset):
        second = session.reboot()
        machine = second.machine
        clock = attach(machine, session.machine.clock_chip.registers)
        restored = []
        machine.hook_symbol("board_wall_time_set", lambda: restored.append(
            (machine.reg(UC_ARM_REG_R0), machine.reg(UC_ARM_REG_R1))))
        self.assertEqual(second.run_to_home_screen(), "condition met")
        self.assertEqual(len(restored), 1)
        self.assertIn(restored[0][0], range(utc, utc + 3))
        self.assertEqual(restored[0][1], (2 << 16) | (offset & 0xffff))
        self.assertFalse(writes(clock))
        self.assertFalse(machine.rtc_bus.frames)
        self.assert_healthy(second)

    def sync(self, offset, corrupt=False):
        script = ("build %s\nrtc set\nrtc read\nreconnect\n" % self.build_tag()).encode("ascii")
        volume = self.debug_volume(run_txt=script)
        volume.add_file("time.bin", self.time_file(FIRST_UTC, offset), None, IDENTITY.data_directory)

        def prepare(machine):
            machine.stub_symbol("board_wall_time_forget_file", lambda machine: 0)
            clock = attach(machine)
            clock.registers[2] |= 0x80
            if corrupt:
                transmit = clock.transmit

                def alter(count):
                    transmit(count)
                    if count == 9:
                        clock.registers[3] ^= 1

                clock.transmit = alter

        session, machine = self.ejecting_session(volume, before_start=prepare)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        self.assertFalse(session.fat().exists(TIME_PATH))
        self.assertFalse(machine.rtc_bus.frames)
        self.assert_healthy(session)
        return session, self.read_report(session)["script"]["rtc"]

    def test_sync_stores_local_time_and_restores_utc_after_reboot(self):
        for offset, local in ((-480, "2028-02-29T16:30"), (345, "2028-03-01T06:15")):
            with self.subTest(offset=offset):
                session, (written, read) = self.sync(offset)
                clock = session.machine.clock_chip
                self.assertEqual([w[:2] for w in writes(clock)], [b"\xa2\x02"] * 2)
                self.assertTrue(all(len(w) == 9 for w in writes(clock)))
                self.assertEqual(written["status"], "ok")
                self.assertEqual(read["vl"], 0)
                self.assertTrue(read["time"].startswith(local), read)
                self.assertEqual(struct.unpack_from("<h", session.fat().read(SETTINGS_PATH), 49)[0], offset)
                self.check_restart(session, written["written_s"], offset)

    def test_corrupt_chip_readback_is_reported(self):
        session, (written, read) = self.sync(60, corrupt=True)
        self.assertEqual(written["status"], "mismatch")
        self.assertFalse(read["time"].startswith("2028-03-01T01:30"))
        self.assert_healthy(session)

    def set_local_time(self, rig):
        rig.press("previous")
        rig.press("play")
        rig.press_many("next", SETTINGS_DISPLAY_GROUP)
        rig.press("play")
        rig.press_many("next", CLOCK_ROW)
        rig.press_many("play", 5)
        rig.press("next")
        rig.press("play")
        rig.press("next")
        rig.press("play")

    def test_busy_dac_refuses_a_manual_write_without_interrupting_playback(self):
        song = self.tagged_wav("Counter", "Test", 44100, 300, 4000)
        rig = self.playback_rig(files=(("Counter.wav", song),))
        rig.open_songs()
        rig.play_song(1)
        rig.press_many("back", 3)
        self.assertTrue(rig.audio.running)
        toasts = self.collect_toasts(rig.machine)
        bus = rig.audio.dac_bus
        transmit = bus.transmit
        addresses = []

        def monitor(count):
            addresses.append(bus.sent_bytes(count)[0])
            transmit(count)

        bus.transmit = monitor
        self.set_local_time(rig)
        self.assertIn(english("STR_SET_CLOCK_FAILED"), toasts)
        self.assertNotIn(RtcBus.ADDRESS, addresses)
        self.assertTrue(rig.audio.running)
        self.assertEqual(rig.audio.output_underruns(), 0)
        self.assert_healthy(rig.session)

    def test_manual_set_clears_low_voltage_and_keeps_offset_on_reboot(self):
        def prepare(machine):
            attach(machine).registers[2] |= 0x80

        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=self.debug_volume(), module_elfs=self.module_elfs, prepare=prepare, real_dac=False)
        self.set_local_time(rig)
        clock = rig.machine.clock_chip
        self.assertEqual(len(writes(clock)), 1, clock.frames)
        self.assertEqual(list(clock.registers[2:9]), [0, 1, 0, 1, 4, 1, 0x26])
        self.assertEqual(struct.unpack_from("<h", rig.session.fat().read(SETTINGS_PATH), 49)[0], 15)
        self.assert_healthy(rig.session)
        self.power_cut(rig)
        self.assertEqual(len(writes(clock)), 1)
        self.assertFalse(rig.session.fat().exists(TIME_PATH))
        clock.registers[2] = 0x37
        self.check_restart(rig.session, 1767224760 + 37, 15)

    def power_cut(self, rig):
        machine = rig.machine
        self.assertFalse(machine.vbus)
        self.hold_power(machine)
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 8000),
                         "firmware reached hal_power_off")
        machine.continue_past_stop()
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 5000),
                         "firmware reached board_power_cut")
        self.assertEqual(machine.faults, [])
        self.assertEqual(machine.panics, ["hal_power_off", "board_power_cut"])
        self.assert_only_the_user_volume_changed(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
