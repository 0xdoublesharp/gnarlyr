import itertools
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, USB_POWER_DOWN, main, pin_high_index
from player_emulator.devices import GPIO_DATA, GPIO_DIRECTION


GPIO2_BASE = 0x50030000
POWER_HOLD = 1 << 6
DEBUG_EVENT_POWER = 10
DEBUG_EVENT_SUPPLY = 16
POWER_EVENT_CHARGE_PIN = 2



class PlayerImageTest(PlayerImageHarness):
    def latch_power(self, machine):
        for offset in (GPIO_DATA, GPIO_DIRECTION):
            machine.uc.mem_write(GPIO2_BASE + offset, POWER_HOLD.to_bytes(4, "little"))
            self.assertEqual(machine.gpio[2].regs[offset] & POWER_HOLD, POWER_HOLD)

    def charge_pins(self, machine):
        if self.board.has_power_pair:
            return self.usb_supply_pins(machine)
        self.assertIsNone(pin_high_index(machine, 0, 14))
        return None

    def expected_pins(self, on):
        return (int(on), int(on)) if self.board.has_power_pair else None

    def charger(self, session=None):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        session = session or self.session(vbus_at_start=True, usb_answer=None)
        machine = session.machine
        machine.vbus = True
        machine.host_absent = True
        machine.power_key_released_at_ms = 0
        machine.adc_battery_value = 768
        machine.charge_pin_low = True
        readings = []

        def observe():
            value = machine.reg(UC_ARM_REG_R0)
            idle = machine.reg(UC_ARM_REG_R1) >> 8 & 1
            readings.append((value >> 16 & 1, value >> 24 & 1, idle, self.charge_pins(machine)))

        machine.hook_symbol("charge_art_observe", observe)
        machine.note("charge_art_draw")
        return session, readings

    def quick_charger(self):
        """A charger start whose first-boot file work is short on every board. The Neo's own
        512-byte clusters add about three seconds to it, which these tests do not measure."""
        from player_emulator.fat_volume import Fat32Volume
        return self.charger(self.session(vbus_at_start=True, usb_answer=None, volume=Fat32Volume()))

    def percent(self, percent, on_neo):
        """The Neo's scale ends lower, where its battery settles after a full charge."""
        return on_neo if self.board.name == "fosi-neo" else percent

    def assert_charging(self, session, readings):
        machine = session.machine
        self.assertEqual("condition met", machine.run(
            until=lambda: readings and machine.reached.get("charge_art_draw"),
            until_ms=machine.milliseconds() + 5000))
        self.assertEqual(set(readings), {(1, 1, 0, self.expected_pins(True))})
        self.assertEqual(self.charge_pins(machine), self.expected_pins(True))
        self.assert_healthy(session)

    def assert_settled_idle(self, readings):
        self.assertEqual({(1, 1, 0, self.expected_pins(True)), (0, 1, 1, self.expected_pins(True))}, set(readings))
        first = readings.index((0, 1, 1, self.expected_pins(True)))
        self.assertEqual({(1, 1, 0, self.expected_pins(True))}, set(readings[:first]))
        self.assertEqual({(0, 1, 1, self.expected_pins(True))}, set(readings[first:]))

    def test_charger_idle_pin_on_a_nearly_full_battery_does_not_jump_to_full(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        session, readings = self.charger()
        machine = session.machine
        machine.adc_battery_value = self.percent(851, on_neo=844)
        machine.charge_pin_low = False
        shown = []

        def observe_percent():
            value = machine.reg(UC_ARM_REG_R0)
            if value & 1:
                shown.append(value >> 8 & 0xFF)

        machine.hook_symbol("charge_art_observe", observe_percent)
        self.assert_charging(session, readings)
        machine.run(until_ms=machine.milliseconds() + 34000)
        self.assertGreater(len(shown), 30)
        self.assertEqual({self.percent(93, on_neo=93)}, set(shown), shown)
        self.assert_settled_idle(readings)
        self.assert_healthy(session)

    def test_charger_one_active_reading_does_not_start_a_rise_to_full(self):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        session, readings = self.quick_charger()
        machine = session.machine
        machine.adc_battery_value = self.percent(849, on_neo=843)
        machine.charge_pin_low = False
        shown = []
        pin_levels = []

        def observe():
            value = machine.reg(UC_ARM_REG_R0)
            if value & 1:
                shown.append(value >> 8 & 0xFF)

        def power_event():
            if machine.reg(UC_ARM_REG_R0) == DEBUG_EVENT_POWER:
                pin_levels.append(bool(machine.reg(UC_ARM_REG_R1) & POWER_EVENT_CHARGE_PIN))

        machine.hook_symbol("charge_art_observe", observe)
        self.assert_charging(session, readings)
        self.assertEqual("condition met", machine.run(
            until=lambda: shown, until_ms=machine.milliseconds() + 2000))
        expected = self.percent(92, on_neo=92)
        self.assertEqual(expected, shown[-1])
        charging, idle = (1, 1, 0, self.expected_pins(True)), (0, 1, 1, self.expected_pins(True))
        self.assertEqual("condition met", machine.run(
            until=lambda: readings[-1] == idle, until_ms=machine.milliseconds() + 5000))
        machine.hook_symbol("debug_loop_event", power_event)
        machine.charge_pin_low = True
        self.assertEqual("condition met", machine.run(
            until=lambda: pin_levels, until_ms=machine.milliseconds() + 500))
        machine.charge_pin_low = False
        machine.run(until_ms=machine.milliseconds() + 41000)
        self.assertGreater(len(shown), 30)
        self.assertEqual(set(shown), {expected})
        self.assertEqual([charging, idle, charging, idle],
                         [state for state, _ in itertools.groupby(readings)])
        self.assertEqual(pin_levels, [False, True])
        self.assert_healthy(session)

    def test_charger_pausing_at_89_percent_does_not_report_full(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        session, readings = self.charger()
        machine = session.machine
        machine.adc_battery_value = 845
        shown = []

        def observe():
            value = machine.reg(UC_ARM_REG_R0)
            if value & 1:
                shown.append(value >> 8 & 0xFF)

        machine.hook_symbol("charge_art_observe", observe)
        self.assert_charging(session, readings)
        self.assertEqual("condition met", machine.run(
            until=lambda: shown and shown[-1] == 87, until_ms=machine.milliseconds() + 10000))
        machine.run(until_ms=machine.milliseconds() + 150000)
        self.assertEqual(87, shown[-1])
        machine.charge_pin_low = False
        machine.adc_battery_value = 843
        before = len(shown)
        machine.run(until_ms=machine.milliseconds() + 48000)
        self.assertGreater(len(shown) - before, 30)
        self.assertLessEqual(max(shown), self.percent(89, on_neo=93))
        self.assertTrue(machine.vbus)
        self.assert_settled_idle(readings)
        idle_shown = shown[-1]
        machine.charge_pin_low = True
        self.assertEqual("condition met", machine.run(
            until=lambda: readings[-1] == (1, 1, 0, self.expected_pins(True)), until_ms=machine.milliseconds() + 750))
        self.assertEqual(idle_shown, shown[-1])
        self.assert_healthy(session)

    def test_charger_first_read_survives_a_power_dip(self):
        session, readings = self.charger()
        machine = session.machine
        samples = []

        def dip():
            if not samples:
                samples.append(self.charge_pins(machine))
                machine.vbus = False
                machine.at_ms(machine.milliseconds() + 100, lambda: setattr(machine, "vbus", True))

        machine.hook_symbol("app_start", dip)
        self.assert_charging(session, readings)
        self.assertEqual(samples, [self.expected_pins(True)])
        machine.run(until_ms=machine.milliseconds() + 3000)
        self.assert_charging(session, readings)

    def test_playback_keeps_both_outputs_enabled_through_a_dark_screen_and_idle_pin(self):
        if not self.board.has_power_pair:
            self.skipTest("This board has no USB supply pair")
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        rig = self.speech_rig()
        machine = rig.machine
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        machine.adc_battery_value = 845
        machine.host_absent = True
        machine.charge_pin_low = True
        machine.vbus = True
        supplies = []

        def observe():
            if machine.reg(UC_ARM_REG_R0) == DEBUG_EVENT_SUPPLY:
                supplies.append(machine.reg(UC_ARM_REG_R1))

        machine.hook_symbol("debug_loop_event", observe)
        rig.run_for(1000)
        self.assertEqual((1, 1), self.usb_supply_pins(machine))
        self.assertEqual(7, supplies[-1])
        start = len(machine.gpio_log)
        machine.hold_power(machine.milliseconds() + 20, 150)
        rig.run_for(1000)
        self.assertEqual(3, supplies[-1])
        previous = supplies.copy()
        machine.charge_pin_low = False
        rig.run_for(3000)
        self.assertEqual(previous, supplies)
        self.assertEqual((1, 1), self.usb_supply_pins(machine))
        machine.hold_power(machine.milliseconds() + 20, 150)
        rig.run_for(1000)
        self.assertEqual(7, supplies[-1])
        self.assert_usb_supply_held(machine, start)
        machine.vbus = False
        rig.run_for(2500)
        self.assertEqual((0, 0), self.usb_supply_pins(machine))
        self.assertEqual(0, supplies[-1] & 3)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_charger_dip_during_host_detection(self):
        session, readings = self.quick_charger()
        machine = session.machine
        machine.cable_bit_dies_with_usb = True
        self.assert_charging(session, readings)
        self.assertEqual(machine.run(until=lambda: machine.usb_pulled_up,
                                     until_ms=machine.milliseconds() + 3000), "condition met")
        machine.vbus = False
        machine.at_ms(machine.milliseconds() + 350, lambda: setattr(machine, "vbus", True))
        before = len(readings)
        machine.run(until_ms=machine.milliseconds() + 4500)
        self.assertTrue(machine.vbus)
        self.assertFalse(machine.cable_bit_dead)
        self.assertGreater(len(readings), before)
        self.assert_charging(session, readings)
        self.assertLessEqual(machine.usb_connect_count, 2)

    def check_timeout(self, delayed):
        session, readings = self.charger()
        machine = session.machine
        machine.cable_bit_dies_with_usb = True
        if delayed:
            machine.cable_bit_dead = True
            machine.hook_symbol("app_start", lambda: setattr(machine, "cable_bit_dead", False))
        machine.note("usb_power_down")
        self.assert_charging(session, readings)
        self.assertEqual(machine.run(until=lambda: "usb_power_down" in machine.reached,
                                     until_ms=machine.milliseconds() + 22000), "condition met")
        before = len(readings)
        machine.run(until_ms=machine.milliseconds() + 4500)
        self.assertTrue(machine.vbus)
        self.assertGreater(len(readings), before)
        self.assert_charging(session, readings)
        self.assertEqual(machine.usb_connect_count, 1)
        self.assertFalse(machine.usb_pulled_up)
        self.assertFalse(machine.cable_bit_dead)
        self.assertIsNotNone(self.index_of(machine.register_log, USB_POWER_DOWN[-5:]))
        machine.vbus = False
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 5000),
                         "firmware reached hal_power_off")
        machine.continue_past_stop()
        self.assertEqual(self.charge_pins(machine), self.expected_pins(False))
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 3000),
                         "firmware reached board_power_cut")
        self.assertFalse(machine.faults)

    def test_charger_keeps_sensing_until_real_unplug_after_timeout(self):
        self.check_timeout(False)

    def test_charger_late_detection_and_phy_timeout(self):
        self.check_timeout(True)

    def test_charger_return_during_discharge_restarts_in_charge_mode(self):
        session, readings = self.charger()
        machine = session.machine
        self.assert_charging(session, readings)
        machine.vbus = False
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 5000),
                         "firmware reached hal_power_off")
        machine.continue_past_stop()
        machine.vbus = True
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 3000),
                         "system reset requested")
        self.assertFalse(machine.faults)
        restarted, readings = self.charger(session.reboot(usb_answer=None))
        start = machine.symbols["device_bss_end"]
        size = machine.symbols["device_noinit_end"] - start
        restarted.machine.uc.mem_write(start, machine.read_memory(start, size))
        self.latch_power(restarted.machine)
        self.assert_charging(restarted, readings)

    def test_charger_does_not_override_a_start_with_power_already_latched(self):
        session, readings = self.charger()
        machine = session.machine
        self.latch_power(machine)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertFalse(readings)
        self.assert_healthy(session)

    def test_charger_does_not_override_an_intentional_power_start(self):
        session, readings = self.charger()
        machine = session.machine
        machine.power_key_released_at_ms = 300
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(self.charge_pins(machine), self.expected_pins(True))
        self.assertFalse(readings)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
