import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from echo_image_harness import (
    EchoImageHarness,
    main,
    struct,
    GPIO_DATA,
    IDENTITY,
    KEY_NEXT,
    KEY_PLAY,
    fnv1a,
)

USB_CONNECT_BYTE = 5
USB_CONNECT_CHARGE = 0x20
USB_CONNECT_MASK = 0x30
CARE_BYTE = 52
CARE_80 = 24
ABOVE_CARE_LIMIT_MILLIVOLTS = 4060
FULL_ONCE_ROWS_BELOW_CHARGE = 1
PIN_SETTLE_MS = 3000
CONNECTIONS_GROUP = 5


class EchoImageTest(EchoImageHarness):
    def test_usb_only_keeps_usb_supply_on_and_restores_charging_for_low_voltage(self):
        from echo_emulator.fat_volume import Fat32Volume
        settings = bytearray(self.saved_settings(4, 5, shuffle=0))
        settings[52] = 16
        checksum = fnv1a(settings[:54])
        struct.pack_into("<I", settings, 54, checksum)
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", bytes(settings), directory=IDENTITY.data_directory)
        session = self.session(volume=volume)
        machine = session.machine
        session.run_to_home_screen()

        def pins():
            return (bool(machine.gpio[2].regs[GPIO_DATA] & 1),
                    bool(machine.gpio[0].regs[GPIO_DATA] & (1 << 14)))

        from unicorn.arm_const import UC_ARM_REG_R0
        millivolts = [3999]

        def battery_gauge(machine):
            reading = [millivolts[0]] * 8 + [0] * 56 + [8, 8]
            machine.uc.mem_write(machine.reg(UC_ARM_REG_R0), struct.pack("<66I", *reading))

        machine.stub_symbol("board_battery_gauge", battery_gauge)
        machine.vbus = True
        machine.run(until=lambda: pins() == (True, False),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (True, False))
        millivolts[0] = 3500
        machine.run(until=lambda: pins() == (True, True),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (True, True))
        millivolts[0] = 3999
        machine.run(until=lambda: pins() == (True, False),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (True, False))
        machine.vbus = False
        machine.run(until=lambda: pins() == (False, False),
                    until_ms=machine.milliseconds() + 3000)
        self.assertEqual(pins(), (False, False))
        self.assert_healthy(session)


    def battery_care_session(self):
        from echo_emulator.fat_volume import Fat32Volume
        settings = bytearray(self.saved_settings(4, 5, shuffle=0))
        answer = settings[USB_CONNECT_BYTE] & ~USB_CONNECT_MASK
        settings[USB_CONNECT_BYTE] = answer | USB_CONNECT_CHARGE
        settings[CARE_BYTE] = CARE_80
        struct.pack_into("<I", settings, 54, fnv1a(settings[:54]))
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", bytes(settings), directory=IDENTITY.data_directory)
        return self.session(volume=volume, usb_answer=None)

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
        machine.note("plug_modes_choices")
        machine.vbus = True
        pins_become((True, False))
        self.open_settings(machine)
        for key in (KEY_NEXT,) * CONNECTIONS_GROUP + (KEY_PLAY, KEY_NEXT, KEY_PLAY):
            self.press(machine, key)
        self.assertEqual(machine.reached.get("plug_modes_choices"), 1)
        for key in (KEY_NEXT,) * FULL_ONCE_ROWS_BELOW_CHARGE + (KEY_PLAY,):
            self.press(machine, key)
        pins_become((True, True))
        machine.vbus = False
        pins_become((False, False))
        machine.vbus = True
        pins_become((True, False))
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(EchoImageTest))
