import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

from unicorn import UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import UC_CPU_ARM_CORTEX_M3

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator.direct import InstructionCounter
from player_emulator.native_accel import load_native


class InstructionCounterTests(unittest.TestCase):
    def test_a_counter_can_be_paused_resumed_and_removed_on_warm_code(self):
        native = load_native()
        for lib in ([None, native] if native else [None]):
            with self.subTest(native=lib is not None):
                uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
                uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
                if lib:
                    uc._native_engine = SimpleNamespace(lib=lib)
                uc.mem_map(0x1000, 0x1000)
                uc.mem_write(0x1000, struct.pack("<4H", 0x3301, 0x3301, 0x3301, 0xE7FE))
                uc.emu_start(0x1001, 0x1006)
                counter = InstructionCounter()
                handle = counter.watch(uc, 0x1002, 0x1005)
                for active, expected in ((True, 2), (False, 2), (True, 4)):
                    counter.active = active
                    uc.emu_start(0x1001, 0x1006)
                    self.assertEqual(counter.count, expected)
                uc.hook_del(handle)
                uc.emu_start(0x1001, 0x1006)
                self.assertEqual(counter.count, 4)


if __name__ == "__main__":
    unittest.main()
