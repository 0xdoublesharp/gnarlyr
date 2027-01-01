import ctypes
import struct
import sys
import unittest
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from unicorn.unicorn_py3 import unicorn as binding

from player_emulator import direct, native_accel, native_mode
from test_emulator_clock import CODE, probe_machine
from test_emulator_it_state import IF_EQUAL, LOAD, STORE, program

DATA = 0x03010C00
LOADED_CODE = 0x03060000
STORE_HALF, NEXT_BLOCK, ADD_1_TO_R2, STAY_HERE = 0x8001, 0xE7FF, 0x3201, 0xE7FE
STORE_LOOP = struct.pack("<3H", STORE, ADD_1_TO_R2, 0xE7FC)


@unittest.skipIf(native_mode() == "0", "the native core is switched off")
class NativeMemoryTest(unittest.TestCase):
    def setUp(self):
        if native_accel.load_native() is None:
            self.skipTest("the native core is not available")

    def machine(self, code, target=DATA):
        machine = probe_machine(True, paced=False)
        machine.entries, machine.symbols, machine.overlays = {}, {}, []
        machine.optional_hooks = ("hal_system_set_usb_answer",)
        machine.install_hooks()
        machine.uc.mem_write(CODE, code)
        machine.uc.reg_write(UC_ARM_REG_R0, target)
        return machine

    def run_from(self, machine, address, value):
        machine.uc.reg_write(UC_ARM_REG_R1, value)
        machine.uc.reg_write(UC_ARM_REG_R2, 0)
        machine.uc.reg_write(UC_ARM_REG_PC, address)
        machine.step_slice()
        self.assertIsNone(machine.stop_reason)
        return machine.uc.reg_read(UC_ARM_REG_R2)

    def test_plain_stores_stay_in_translated_code(self):
        """Stock can only be probed indirectly. The patched engine invalidates the TLB on hook add."""
        machine, seen = self.machine(STORE_LOOP), []
        self.run_from(machine, CODE, 0)
        direct_store = getattr(binding.uclib, "uc_arm_direct_store", None)
        if direct_store is not None:
            direct_store.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
            direct_store.restype = ctypes.c_bool
            self.assertTrue(direct_store(machine.uc._uch, DATA))
        callback = binding.HOOK_MEM_ACCESS_CFUNC(lambda *access: seen.append(access[2]))
        handle = binding.uc_hook_h()
        self.assertEqual(binding.uclib.uc_hook_add(
            machine.uc._uch, ctypes.byref(handle), UC_HOOK_MEM_WRITE, callback, ctypes.c_void_p(0),
            ctypes.c_uint64(DATA), ctypes.c_uint64(DATA + 3)), 0)
        stores = self.run_from(machine, CODE, 0)
        self.assertGreater(stores, 1000)
        if direct_store is None:
            self.assertEqual(seen, [])
        else:
            self.assertFalse(direct_store(machine.uc._uch, DATA))
            self.assertEqual(seen, [DATA] * stores)

    def test_a_watch_added_late_sees_every_store(self):
        for name in ("direct", "binding"):
            with self.subTest(name):
                machine, seen = self.machine(STORE_LOOP), []
                self.run_from(machine, CODE, 0)
                add = machine.uc.hook_add if name == "binding" else partial(direct.hook_add, machine.uc)
                add(UC_HOOK_MEM_WRITE, lambda *access: seen.append(access[2]), None, DATA, DATA + 3)
                self.assertEqual(self.run_from(machine, CODE, 0), len(seen))
                machine.uc._native_engine.translate_again()
                before = len(seen)
                self.assertEqual(self.run_from(machine, CODE, 0), len(seen) - before)
                self.assertGreater(before, 1000)

    def test_a_first_access_in_an_if_then_leaves_the_next_block_whole(self):
        for access in (STORE, LOAD):
            with self.subTest(access=access):
                machine = self.machine(program(IF_EQUAL, access) + struct.pack("<H", STAY_HERE))
                self.assertEqual(self.run_from(machine, CODE, 0), 2)

    def test_a_store_into_the_next_block_takes_effect(self):
        machine = self.machine(struct.pack("<4H", STORE_HALF, NEXT_BLOCK, ADD_1_TO_R2, STAY_HERE), CODE + 0x200)
        self.assertEqual(self.run_from(machine, CODE, 0), 1)
        machine.uc.reg_write(UC_ARM_REG_R0, CODE + 4)
        self.assertEqual(self.run_from(machine, CODE, ADD_1_TO_R2 + 4), 5)

    def test_code_loaded_into_a_page_that_held_data_runs_and_can_change(self):
        machine = self.machine(struct.pack("<2H", STORE_HALF, STAY_HERE), LOADED_CODE)
        machine.uc.mem_write(LOADED_CODE + 2, struct.pack("<H", STAY_HERE))
        for number in (1, 7):
            self.run_from(machine, CODE, ADD_1_TO_R2 - 1 + number)
            self.assertEqual(self.run_from(machine, LOADED_CODE, 0), number)

    def test_a_changed_byte_is_reported_once_with_the_time_of_the_store(self):
        machine, seen = self.machine(struct.pack("<2H", 0x7001, STAY_HERE)), []
        machine.byte_callbacks = {}
        machine._byte_cb = native_accel.BYTE_CB(machine._byte_changed)
        machine._native_lib.emu_core0_on_byte(machine._native, machine._byte_cb)
        machine.on_byte_change(DATA, lambda value: seen.append((value, machine.cycles())))
        slices = []
        for value in (1, 1, 0):
            slices.append(machine.cycles())
            self.run_from(machine, CODE, value)
        self.assertEqual(seen, [(1, slices[0]), (0, slices[2])])


if __name__ == "__main__":
    unittest.main()
