import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    main,
    struct,
    GPIO_DATA,
    IDENTITY,
    KEY_NEXT,
    KEY_PLAY,
    SETTINGS_DISPLAY_GROUP,
    STARTUP_WORK_MS,
    fnv1a,
)

USB_CONNECT_BYTE = 5
USB_CONNECT_CHARGE = 0x20
USB_CONNECT_MASK = 0x30
CARE_BYTE = 52
CARE_80 = 24
ABOVE_CARE_LIMIT_MILLIVOLTS = 4060
HYSTERESIS_BAND_MILLIVOLTS = 3980
FULL_ONCE_ROWS_BELOW_CHARGE = 1
PIN_SETTLE_MS = 3000
VBUS_DIP_MS = 300
UNPLUG_HOLD_MS = 2200
CONNECTIONS_GROUP = 5


class PlayerImageTest(PlayerImageHarness):
    def watch_battery_reads(self, machine):
        from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0
        readings = []
        pending = [None]
        returns = set()

        def on_return():
            if pending[0] is not None:
                raw = machine.read_memory(pending[0], 8)
                known, percent, charging, usb_power, disabled, millivolts = struct.unpack(
                    "<5BxH", raw)
                readings.append((bool(known), percent, bool(charging), bool(usb_power),
                                 bool(disabled), millivolts))
                pending[0] = None

        def on_enter():
            pending[0] = machine.reg(UC_ARM_REG_R0)
            target = machine.reg(UC_ARM_REG_LR) & ~1
            if target not in returns:
                returns.add(target)
                machine.add_address_hook(target, on_return)

        machine.hook_symbol("hal_power_battery", on_enter)
        return readings

    def test_usb_only_keeps_usb_supply_on_and_restores_charging_for_low_voltage(self):
        from player_emulator.fat_volume import Fat32Volume
        settings = bytearray(self.saved_settings(4, 5, shuffle=0))
        answer = settings[USB_CONNECT_BYTE] & ~USB_CONNECT_MASK
        settings[USB_CONNECT_BYTE] = answer | USB_CONNECT_CHARGE
        settings[52] = 16
        checksum = fnv1a(settings[:54])
        struct.pack_into("<I", settings, 54, checksum)
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", bytes(settings), directory=IDENTITY.data_directory)
        session = self.session(volume=volume, usb_answer=None)
        machine = session.machine
        session.run_to_home_screen()
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)

        def pins():
            return (bool(machine.gpio[2].regs[GPIO_DATA] & 1),
                    bool(machine.gpio[0].regs[GPIO_DATA] & (1 << 14)))

        from unicorn.arm_const import UC_ARM_REG_R0
        millivolts = [3999]

        def battery_gauge(machine):
            reading = [millivolts[0]] * 8 + [0] * 56 + [8, 8]
            machine.uc.mem_write(machine.reg(UC_ARM_REG_R0), struct.pack("<66I", *reading))

        machine.stub_symbol("board_battery_gauge", battery_gauge)
        readings = self.watch_battery_reads(machine)
        machine.vbus = True
        machine.run(until=lambda: pins() == (False, False) and readings and readings[-1][4],
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings[-1][3] and readings[-1][4] and not readings[-1][2], readings[-1])
        millivolts[0] = 3900
        machine.run(until=lambda: pins() == (True, False),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (True, False))
        self.assertTrue(readings[-1][3] and readings[-1][4] and not readings[-1][2], readings[-1])
        millivolts[0] = 3500
        machine.run(until=lambda: pins() == (True, True),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (True, True))
        millivolts[0] = 3999
        machine.run(until=lambda: pins() == (False, False),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (False, False))
        millivolts[0] = HYSTERESIS_BAND_MILLIVOLTS
        readings.clear()
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + VBUS_DIP_MS)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings)
        self.assertTrue(all(usb and disabled and not charging
                            for _, _, charging, usb, disabled, _ in readings), readings)
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + 300)
        self.assertEqual(pins(), (False, False))
        readings.clear()
        machine.run(until_ms=machine.milliseconds() + 300)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings)
        self.assertTrue(all(usb and disabled and not charging
                            for _, _, charging, usb, disabled, _ in readings), readings)
        readings.clear()
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + UNPLUG_HOLD_MS)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings)
        self.assertTrue(all(not charging for _, _, charging, _, _, _ in readings), readings)
        self.assertFalse(readings[-1][3])
        self.assert_healthy(session)


    def battery_care_session(self, care=CARE_80):
        from player_emulator.fat_volume import Fat32Volume
        settings = bytearray(self.saved_settings(4, 5, shuffle=0))
        answer = settings[USB_CONNECT_BYTE] & ~USB_CONNECT_MASK
        settings[USB_CONNECT_BYTE] = answer | USB_CONNECT_CHARGE
        settings[CARE_BYTE] = care
        struct.pack_into("<I", settings, 54, fnv1a(settings[:54]))
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", bytes(settings), directory=IDENTITY.data_directory)
        return self.session(volume=volume, usb_answer=None)

    def test_saving_brightness_keeps_the_temporary_usb_power_choice(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session = self.battery_care_session(care=0)
        machine = session.machine
        session.run_to_home_screen()
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)

        def battery_gauge(machine):
            reading = [ABOVE_CARE_LIMIT_MILLIVOLTS] * 8 + [0] * 56 + [8, 8]
            machine.uc.mem_write(machine.reg(UC_ARM_REG_R0), struct.pack("<66I", *reading))

        machine.stub_symbol("board_battery_gauge", battery_gauge)
        machine.vbus = True
        self.assertEqual("condition met", machine.run(
            until=lambda: self.usb_supply_pins(machine) == (1, 1),
            until_ms=machine.milliseconds() + PIN_SETTLE_MS))
        self.call_firmware(machine, "hal_power_use_battery_care", 2)
        self.assertEqual("condition met", machine.run(
            until=lambda: self.usb_supply_pins(machine) == (0, 0),
            until_ms=machine.milliseconds() + PIN_SETTLE_MS))

        machine.note("settings_store_apply_hardware")
        self.open_settings(machine)
        for key in (KEY_NEXT,) * SETTINGS_DISPLAY_GROUP + (KEY_PLAY, KEY_PLAY, KEY_NEXT, KEY_PLAY):
            self.press(machine, key)
        self.assertEqual(1, machine.reached.get("settings_store_apply_hardware"))
        self.assertEqual((0, 0), self.usb_supply_pins(machine))
        self.assert_healthy(session)

    def test_charge_to_100_this_time_lifts_battery_care_until_the_cable_comes_out(self):
        session = self.battery_care_session()
        machine = session.machine
        session.run_to_home_screen()

        def pins():
            return (bool(machine.gpio[2].regs[GPIO_DATA] & 1),
                    bool(machine.gpio[0].regs[GPIO_DATA] & (1 << 14)))

        def pins_become(expected):
            machine.run(until=lambda: pins() == expected,
                        until_ms=machine.milliseconds() + PIN_SETTLE_MS)
            self.assertEqual(pins(), expected)

        from unicorn.arm_const import UC_ARM_REG_R0

        def battery_gauge(machine):
            reading = [ABOVE_CARE_LIMIT_MILLIVOLTS] * 8 + [0] * 56 + [8, 8]
            machine.uc.mem_write(machine.reg(UC_ARM_REG_R0), struct.pack("<66I", *reading))

        machine.stub_symbol("board_battery_gauge", battery_gauge)
        readings = self.watch_battery_reads(machine)
        machine.note("plug_modes_choices")
        machine.vbus = True
        machine.run(until=lambda: pins() == (False, False) and readings and readings[-1][4],
                    until_ms=machine.milliseconds() + PIN_SETTLE_MS)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings[-1][3] and readings[-1][4], readings[-1])
        self.open_settings(machine)
        for key in (KEY_NEXT,) * CONNECTIONS_GROUP + (KEY_PLAY, KEY_NEXT, KEY_PLAY):
            self.press(machine, key)
        self.assertEqual(machine.reached.get("plug_modes_choices"), 1)
        for key in (KEY_NEXT,) * FULL_ONCE_ROWS_BELOW_CHARGE + (KEY_PLAY,):
            self.press(machine, key)
        pins_become((True, True))
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + VBUS_DIP_MS)
        self.assertEqual(pins(), (True, True))
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + VBUS_DIP_MS)
        self.assertEqual(pins(), (True, True))
        machine.vbus = False
        pins_become((False, False))
        machine.run(until_ms=machine.milliseconds() + UNPLUG_HOLD_MS)
        readings.clear()
        machine.vbus = True
        machine.run(until=lambda: pins() == (False, False) and readings and readings[-1][4],
                    until_ms=machine.milliseconds() + PIN_SETTLE_MS)
        self.assertEqual(pins(), (False, False))
        self.assertTrue(readings[-1][3] and readings[-1][4], readings[-1])
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
