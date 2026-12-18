import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from echo_image_harness import EchoImageHarness, USB_POWER_DOWN, main
from echo_emulator.devices import GPIO_DATA, GPIO_DIRECTION


GPIO2_BASE = 0x50030000
POWER_HOLD = 1 << 6
DEBUG_EVENT_POWER = 10
POWER_EVENT_CHARGE_PIN = 2


class EchoImageTest(EchoImageHarness):
    def latch_power(self, machine):
        for offset in (GPIO_DATA, GPIO_DIRECTION):
            machine.uc.mem_write(GPIO2_BASE + offset, POWER_HOLD.to_bytes(4, "little"))
            self.assertEqual(machine.gpio[2].regs[offset] & POWER_HOLD, POWER_HOLD)

    def charger(self, session=None):
        from unicorn.arm_const import UC_ARM_REG_R0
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
            readings.append((value >> 16 & 1, value >> 24 & 1, self.usb_supply_pins(machine)))

        machine.hook_symbol("charge_art_observe", observe)
        machine.note("charge_art_draw")
        return session, readings

    def assert_charging(self, session, readings):
        machine = session.machine
        self.assertEqual("condition met", machine.run(
            until=lambda: readings and machine.reached.get("charge_art_draw"),
            until_ms=machine.milliseconds() + 5000))
        self.assertEqual(set(readings), {(1, 1, (1, 1))})
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assert_healthy(session)

    def test_charger_idle_pin_on_a_nearly_full_battery_does_not_jump_to_full(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        session, readings = self.charger()
        machine = session.machine
        machine.adc_battery_value = 851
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
        self.assertEqual({95}, set(shown), shown)
        self.assertEqual({(1, 1, (1, 1))}, set(readings))
        self.assert_healthy(session)

    def test_charger_one_active_reading_does_not_start_a_rise_to_full(self):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        session, readings = self.charger()
        machine = session.machine
        machine.adc_battery_value = 849
        machine.charge_pin_low = False
        shown = []
        pulses = []
        pin_levels = []

        def pulse():
            if shown and not pulses:
                pulses.append(machine.milliseconds())
                machine.charge_pin_low = True
                machine.at_ms(pulses[0] + 10, lambda: setattr(machine, "charge_pin_low", False))

        def observe():
            value = machine.reg(UC_ARM_REG_R0)
            if value & 1:
                shown.append(value >> 8 & 0xFF)

        def power_event():
            if pulses and machine.reg(UC_ARM_REG_R0) == DEBUG_EVENT_POWER:
                pin_levels.append(bool(machine.reg(UC_ARM_REG_R1) & POWER_EVENT_CHARGE_PIN))

        machine.hook_symbol("hal_power_battery", pulse)
        machine.hook_symbol("charge_art_observe", observe)
        machine.hook_symbol("debug_loop_event", power_event)
        self.assert_charging(session, readings)
        machine.run(until_ms=machine.milliseconds() + 41000)
        self.assertEqual(len(pulses), 1)
        self.assertGreater(len(shown), 30)
        self.assertEqual(set(shown), {94})
        self.assertEqual(set(readings), {(1, 1, (1, 1))})
        self.assertEqual(pin_levels, [False, True])
        self.assert_healthy(session)

    def test_charger_first_read_survives_a_power_dip(self):
        session, readings = self.charger()
        machine = session.machine
        samples = []

        def dip():
            if not samples:
                samples.append(self.usb_supply_pins(machine))
                machine.vbus = False
                machine.at_ms(machine.milliseconds() + 100, lambda: setattr(machine, "vbus", True))

        machine.hook_symbol("hal_power_battery", dip)
        self.assert_charging(session, readings)
        self.assertEqual(samples, [(1, 1)])
        machine.run(until_ms=machine.milliseconds() + 3000)
        self.assert_charging(session, readings)

    def test_charger_dip_during_host_detection(self):
        session, readings = self.charger()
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
        self.assertEqual(self.usb_supply_pins(machine), (0, 0))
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
        machine.at_ms(machine.milliseconds() + 500, lambda: setattr(machine, "vbus", True))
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
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assertFalse(readings)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(EchoImageTest))
