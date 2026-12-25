import random
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_CPU_ARM_CORTEX_M3

from player_emulator import devices, native_accel, native_mode, panel

RESULTS, CODE, ACCESSES = 0x03000000, 0x03050000, 0x03094000
# loop: ldmia r1!, {r3, r4}; lsrs r5, r3, #1; bcs read; str r4, [r3]; b next
# read: lsls r5, r5, #1; ldr r6, [r5]; stmia r2!, {r6}; next: subs r0, #1; bne loop
REPLAY = bytes.fromhex("18c95d0801d21c6002e06d002e6840c20138f5d1")
LONGEST_REPLAY = 50000
DATA, DIRECTION = 0x40160000, 0x40160004
READ_LEVELS = 0x40160050 | 1
OTHER_PIN = 1 << 14
OUTPUTS = panel.MINI_PANEL_PINS | OTHER_PIN


class PinMachine:
    """The core's GPIO pages and a MINI panel, without firmware."""

    def __init__(self, native_panel):
        self.board = SimpleNamespace(panel_bus="gpio8")
        self.gpio_log = []
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        self.lib = native_accel.load_native()
        self.panel = panel.MiniPanel(self, panel.MINI_PANEL_ID_B)
        self.gpio = [devices.Gpio(self, port) for port in range(3)]
        self.python_calls = 0
        self.callbacks = (native_accel.GPIO_WRITE_CB(self.pin_write), native_accel.GRF_WRITE_CB(lambda *_: None))
        self.native = self.lib.emu_core0_create(self.uc._uch, *self.callbacks)
        if native_panel:
            self.panel.attach_native(self.lib, self.lib.emu_core0_panel(self.native))
        self.uc.mem_write(CODE, REPLAY)

    def cycles(self):
        return 0

    def pin_write(self, port, offset, value):
        self.python_calls += 1
        self.gpio[port].write_word(offset, value)

    def set_gpio_input(self, port, levels):
        self.lib.emu_core0_set_gpio_input(self.native, port, levels)

    def replay(self, accesses):
        levels = []
        for start in range(0, len(accesses), LONGEST_REPLAY):
            part = accesses[start:start + LONGEST_REPLAY]
            reads = sum(address & 1 for address, _ in part)
            self.uc.mem_write(ACCESSES, b"".join(struct.pack("<II", *access) for access in part))
            for register, value in ((UC_ARM_REG_R0, len(part)), (UC_ARM_REG_R1, ACCESSES), (UC_ARM_REG_R2, RESULTS)):
                self.uc.reg_write(register, value)
            self.uc.emu_start(CODE | 1, CODE + len(REPLAY))
            levels += struct.unpack(f"<{reads}I", self.uc.mem_read(RESULTS, 4 * reads))
        return levels

    def seen(self):
        shown = self.panel
        return {"frame": list(shown.frame), "painted": bytes(shown.painted), "pixels": shown.pixel_total,
                "outside": shown.out_of_range, "commands": [tuple(map(str, group)) for group in shown.groups],
                "size": (shown.width, shown.height, shown.visible_column, shown.visible_row),
                "windows": [(w.columns, w.rows, w.pixels, w.nonzero) for w in shown.windows],
                "sweeps": [(s.windows, s.nonzero, s.groups) for s in shown.sweeps], "pins": self.gpio_log}


class Driver:
    """The pin writes of the MINI's display driver."""

    def __init__(self):
        self.idle = panel.MINI_RD | OTHER_PIN
        self.accesses = [(DIRECTION, OUTPUTS), (DATA, self.idle)]

    def send(self, byte, data):
        word = self.idle | (panel.MINI_DC if data else 0) | byte << panel.MINI_DATA_SHIFT
        self.accesses += [(DATA, word), (DATA, word), (DATA, word | panel.MINI_WR)]

    def command(self, command, *parameters):
        self.send(command, False)
        for byte in parameters:
            self.send(byte, True)

    def fill(self, columns, rows, colors):
        self.command(panel.CASET, *struct.pack(">HH", *columns))
        self.command(panel.RASET, *struct.pack(">HH", *rows))
        self.command(panel.RAMWR, *b"".join(struct.pack(">H", color) for color in colors))

    def read_id(self, count):
        self.command(panel.READ_ID)
        self.accesses.append((DIRECTION, OUTPUTS & ~panel.MINI_DATA))
        for _ in range(count):
            self.accesses += [(DATA, self.idle & ~panel.MINI_RD), (READ_LEVELS, 0), (DATA, self.idle), (READ_LEVELS, 0)]
        self.accesses.append((DIRECTION, OUTPUTS))

    def toggle_other_pin(self):
        self.idle ^= OTHER_PIN
        self.accesses.append((DATA, self.idle))


def screens(seed):
    draw = random.Random(seed)
    driver = Driver()
    driver.read_id(5)
    for access in (panel.LANDSCAPE_BIT, 0x00, panel.LANDSCAPE_BIT | 0xC0):
        driver.command(panel.MADCTL, access)
        for _ in range(25):
            left, top = draw.randrange(330), draw.randrange(330)
            right, bottom = left + draw.randrange(30), top + draw.randrange(4)
            pixels = (right - left + 1) * (bottom - top + 1)
            sent = draw.choice((pixels, pixels // 2, pixels + 3))
            driver.fill((left, right), (top, bottom), [draw.choice((0, draw.getrandbits(16))) for _ in range(sent)])
            driver.toggle_other_pin()
    for row in range(panel.MINI_HEIGHT):
        driver.fill((0, panel.MINI_WIDTH - 1), (panel.MINI_VISIBLE_OFFSET + row,) * 2, [row * 257] * panel.MINI_WIDTH)
    return driver.accesses


@unittest.skipIf(native_mode() == "0", "the native core is switched off")
class MiniPanelTests(unittest.TestCase):
    def test_the_native_engine_draws_what_the_python_model_draws(self):
        for seed in range(3):
            accesses = screens(seed)
            python, native = PinMachine(native_panel=False), PinMachine(native_panel=True)
            with self.subTest(seed=seed):
                self.assertEqual(native.replay(accesses), python.replay(accesses))
                expected = python.seen()
                self.assertEqual(len(expected["sweeps"]), 1)
                for part, value in native.seen().items():
                    self.assertEqual(value, expected[part], part)
                self.assertLess(native.python_calls * 100, python.python_calls)

    def test_the_panel_id_is_read_byte_by_byte(self):
        machine = PinMachine(native_panel=True)
        driver = Driver()
        driver.read_id(5)
        levels = machine.replay(driver.accesses)[::2]
        self.assertEqual(bytes((level & panel.MINI_DATA) >> panel.MINI_DATA_SHIFT for level in levels),
                         panel.MINI_PANEL_ID_B.to_bytes(4, "big") + b"\0")


if __name__ == "__main__":
    unittest.main()
