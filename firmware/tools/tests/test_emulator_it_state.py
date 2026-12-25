import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import (UC_ARCH_ARM, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS,
                     UC_MODE_THUMB, Uc)
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R4, UC_ARM_REG_R5,
                               UC_CPU_ARM_CORTEX_M3)

from player_emulator import direct
from player_emulator.core1 import Core1, RAM_BASE

CODE = 0x03050000
DATA = 0x20000000
CLOCK_SELECT = 0x40180014
COMPARE_EQUAL, SET_FLAGS_NOT_EQUAL, NEXT_BLOCK = 0x4289, 0x2301, 0xE7FF
IF_EQUAL, IF_EQUAL_EQUAL_ELSE = 0xBF08, 0xBF06
STORE, LOAD = 0x6001, 0x6806
LOAD_CLOCK_ADDRESS, WAIT_HERE, NO_OPERATION = 0x4804, 0xE7FE, 0xBF00
COUNT_R2, COUNT_R4, COUNT_R5 = 0x3201, 0x3401, 0x3501


def program(*conditional):
    """An IF-THEN, flags that no longer meet its condition, and a block that counts to 2."""
    return struct.pack("<%dH" % (len(conditional) + 5), COMPARE_EQUAL, *conditional,
                       SET_FLAGS_NOT_EQUAL, NEXT_BLOCK, COUNT_R2, COUNT_R2)


class ItStateTest(unittest.TestCase):
    def core(self, code):
        uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        uc.mem_map(CODE, 0x1000)
        uc.mem_map(DATA, 0x1000)
        uc.mem_write(CODE, code)
        uc.reg_write(UC_ARM_REG_R0, DATA)
        return uc

    def test_a_hooked_access_in_an_if_then_leaves_the_next_block_whole(self):
        for kind, access in ((UC_HOOK_MEM_WRITE, STORE), (UC_HOOK_MEM_READ, LOAD)):
            with self.subTest(kind=kind):
                code = program(IF_EQUAL, access)
                uc = self.core(code)
                seen = []
                direct.hook_add(uc, kind, lambda *access: seen.append(access[2]), None, DATA, DATA + 3)
                uc.emu_start(CODE | 1, CODE + len(code))
                self.assertEqual(seen, [DATA])
                self.assertEqual(uc.reg_read(UC_ARM_REG_R2), 2)

    def test_the_rest_of_the_if_then_keeps_its_conditions(self):
        code = program(IF_EQUAL_EQUAL_ELSE, STORE, COUNT_R4, COUNT_R5)
        uc = self.core(code)
        direct.hook_add(uc, UC_HOOK_MEM_WRITE, lambda *access: None, None, DATA, DATA + 3)
        uc.emu_start(CODE | 1, CODE + len(code))
        self.assertEqual([uc.reg_read(register) for register in
                          (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R2)], [1, 0, 2])

    def test_a_clock_change_in_an_if_then_leaves_the_decoder_core_whole(self):
        code = struct.pack("<2H", LOAD_CLOCK_ADDRESS, COMPARE_EQUAL) + program(IF_EQUAL, STORE)[2:]
        code += struct.pack("<2HI", WAIT_HERE, NO_OPERATION, CLOCK_SELECT)
        core = Core1(struct.pack("<2I", RAM_BASE + 0x1000, 8 | 1) + code, 1024)
        core.run_budget(20)
        self.assertEqual(len(core.clock_writes), 1)
        self.assertEqual(core.uc.reg_read(UC_ARM_REG_R2), 2)


if __name__ == "__main__":
    unittest.main()
