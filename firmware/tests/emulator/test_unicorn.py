import os
from pathlib import Path
import struct
import unittest

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_INTR, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn import UC_MODE_MCLASS, UC_MODE_THUMB, UC_PROT_READ, UC_PROT_WRITE, Uc
from unicorn.arm_const import UC_ARM_REG_IPSR, UC_ARM_REG_LR, UC_ARM_REG_PC
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from unicorn.arm_const import UC_ARM_REG_R3, UC_CPU_ARM_CORTEX_M3
from unicorn.unicorn_py3 import unicorn as binding

CODE = 0x1000
DATA = 0x2000
LOOP = 0xE7FE
STORE_R2 = 0x600A
LOAD_R3 = 0x680B
ADD_ONE = 0x3301
BX_LR = 0x4770


def machine(*words):
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
    uc.mem_map(CODE, 0x2000)
    uc.mem_write(CODE, struct.pack(f"<{len(words)}H", *words))
    uc.reg_write(UC_ARM_REG_R1, DATA)
    uc.reg_write(UC_ARM_REG_R2, 42)
    return uc


def run(uc, count, address=CODE):
    uc.emu_start(address | 1, 0xFFFFFFFE, count=count)
    return uc.reg_read(UC_ARM_REG_PC)


class ThumbExecutionTests(unittest.TestCase):
    def test_the_requested_engine_was_loaded(self):
        expected = os.environ.get("ECHO_EXPECT_UNICORN")
        if expected:
            self.assertTrue(Path(expected).samefile(binding.uclib._name))
        self.assertTrue(binding.uclib.uc_arch_supported(UC_ARCH_ARM))

    def test_count_stops_inside_a_block_and_resumes_at_the_next_instruction(self):
        uc = machine(ADD_ONE, ADD_ONE, ADD_ONE, LOOP)
        for step in range(3):
            pc = run(uc, 1, CODE + step * 2)
            self.assertEqual(pc, CODE + (step + 1) * 2)
            self.assertEqual(uc.reg_read(UC_ARM_REG_R3), step + 1)

    def test_warm_blocks_reload_the_budget_and_count_hooked_instructions_once(self):
        uc = machine(ADD_ONE, ADD_ONE, ADD_ONE, ADD_ONE, LOOP)
        events = []
        uc.hook_add(UC_HOOK_CODE, lambda engine, pc, *args: events.append(pc),
                    begin=CODE + 2, end=CODE + 2)
        for budget in (4, 2, 1, 3, 4):
            with self.subTest(budget=budget):
                events.clear()
                uc.reg_write(UC_ARM_REG_R3, 0)
                self.assertEqual(run(uc, budget), CODE + 2 * budget)
                self.assertEqual(uc.reg_read(UC_ARM_REG_R3), budget)
                self.assertEqual(events, [CODE + 2] if budget >= 2 else [])

    def test_a_slice_never_splits_an_it_block_and_counts_only_taken_instructions(self):
        for flag, stored, increments in ((0, 42, 0), (1, 0, 1)):
            for count in (2, 3):
                with self.subTest(flag=flag, count=count):
                    uc = machine(0x2800, 0xBF08, STORE_R2, ADD_ONE, LOOP)
                    uc.reg_write(UC_ARM_REG_R0, flag)
                    added = increments if count == 3 else 0
                    self.assertEqual(run(uc, count), CODE + 6 + 2 * added)
                    self.assertEqual(uc.reg_read(UC_ARM_REG_R3), added)
                    self.assertEqual(int.from_bytes(uc.mem_read(DATA, 4), "little"), stored)

    def test_a_watched_it_store_runs_once_even_at_the_count_limit(self):
        uc = machine(0x2800, 0xBF08, STORE_R2, ADD_ONE, LOOP)
        events = []
        uc.hook_add(UC_HOOK_CODE, lambda engine, pc, *args: events.append(pc),
                    begin=CODE + 4, end=CODE + 4)
        for count in (2, 3, 4):
            with self.subTest(count=count):
                events.clear()
                uc.mem_write(DATA, bytes(4))
                self.assertEqual(run(uc, count), CODE + (8 if count == 4 else 6))
                self.assertEqual(events, [CODE + 4])
                self.assertEqual(int.from_bytes(uc.mem_read(DATA, 4), "little"), 42)

    def test_handler_returns_distinguish_cached_code_from_exception_return(self):
        uc = machine(BX_LR, LOOP, ADD_ONE, LOOP)
        uc.reg_write(UC_ARM_REG_IPSR, 15)
        traps = []

        def interrupt(engine, number, user):
            traps.append(number)
            engine.emu_stop()

        uc.hook_add(UC_HOOK_INTR, interrupt)
        uc.reg_write(UC_ARM_REG_LR, CODE + 5)
        for value in (1, 2):
            self.assertEqual(run(uc, 2), CODE + 6)
            self.assertEqual(uc.reg_read(UC_ARM_REG_R3), value)
            self.assertEqual(traps, [])
        uc.reg_write(UC_ARM_REG_LR, 0xFFFFFFF9)
        self.assertEqual(run(uc, 2), 0xFFFFFFF8)
        self.assertEqual(traps, [8])
        self.assertEqual(uc.reg_read(UC_ARM_REG_R3), 2)

    def test_a_code_hook_can_stop_before_the_slice_expires(self):
        uc = machine(ADD_ONE, ADD_ONE, LOOP)
        if os.environ.get("ECHO_EXPECT_UNICORN"):
            run(uc, 2)
            uc.reg_write(UC_ARM_REG_R3, 0)
        uc.hook_add(UC_HOOK_CODE, lambda engine, *args: engine.emu_stop(),
                    begin=CODE + 2, end=CODE + 2)
        self.assertEqual(run(uc, 100), CODE + 2)
        self.assertEqual(uc.reg_read(UC_ARM_REG_R3), 1)

    def test_a_memory_hook_can_stop_or_redirect_execution_in_the_middle_of_a_block(self):
        for hook, offset in ((UC_HOOK_MEM_WRITE, 0), (UC_HOOK_MEM_READ, 2)):
            for redirect in (False, True):
                with self.subTest(hook=hook, redirect=redirect):
                    uc = machine(STORE_R2, LOAD_R3, ADD_ONE, ADD_ONE, LOOP)

                    def change(engine, *args):
                        if redirect:
                            engine.reg_write(UC_ARM_REG_PC, CODE + 7)
                        else:
                            engine.emu_stop()

                    uc.hook_add(hook, change, begin=DATA, end=DATA + 3)
                    self.assertEqual(run(uc, 8), CODE + (8 if redirect else offset))
                    self.assertEqual(uc.reg_read(UC_ARM_REG_R3), int(redirect))

    def test_a_register_changed_by_a_memory_hook_is_visible_to_the_next_instruction(self):
        for count in (0, 3):
            with self.subTest(count=count):
                uc = machine(ADD_ONE, STORE_R2, ADD_ONE, LOOP)
                uc.hook_add(UC_HOOK_MEM_WRITE, lambda engine, *args: engine.reg_write(UC_ARM_REG_R3, 36),
                            begin=DATA, end=DATA + 3)
                uc.emu_start(CODE | 1, CODE + 6, count=count)
                self.assertEqual(uc.reg_read(UC_ARM_REG_R3), 37)

    def test_partial_page_watches_observe_every_matching_access(self):
        uc = machine(STORE_R2, LOAD_R3, LOOP)
        uc.mem_protect(DATA, 0x1000, UC_PROT_READ | UC_PROT_WRITE)
        events = []

        def observe(engine, access, address, size, value, user):
            events.append((address, size, engine.reg_read(UC_ARM_REG_PC)))

        address = DATA + 64
        handle = uc.hook_add(UC_HOOK_MEM_WRITE | UC_HOOK_MEM_READ, observe,
                             begin=address, end=address + 3)
        for offset in (0, 64, 128, 64):
            uc.reg_write(UC_ARM_REG_R1, DATA + offset)
            run(uc, 2)
        uc.hook_del(handle)
        run(uc, 2)
        self.assertEqual(events, [(address, 4, CODE), (address, 4, CODE + 2)] * 2)

    def test_a_watch_installed_after_a_store_sees_the_next_store(self):
        uc = machine(STORE_R2, LOAD_R3, LOOP)
        uc.mem_protect(DATA, 0x1000, UC_PROT_READ | UC_PROT_WRITE)
        run(uc, 2)
        events = []
        address = DATA + 64
        uc.reg_write(UC_ARM_REG_R1, address)
        watched = UC_HOOK_MEM_WRITE
        expected = [CODE]
        if os.environ.get("ECHO_EXPECT_UNICORN"):
            watched |= UC_HOOK_MEM_READ
            expected.append(CODE + 2)
        uc.hook_add(watched, lambda engine, *args: events.append(engine.reg_read(UC_ARM_REG_PC)),
                    begin=address, end=address + 3)
        run(uc, 2)
        self.assertEqual(events, expected)

    def test_a_guest_store_to_previously_executed_ram_replaces_the_instruction(self):
        uc = machine(STORE_R2, LOOP)
        for increment, expected in ((1, 1), (2, 3)):
            uc.reg_write(UC_ARM_REG_R2, (LOOP << 16) | (0x3300 + increment))
            run(uc, 1)
            run(uc, 1, DATA)
            self.assertEqual(uc.reg_read(UC_ARM_REG_R3), expected)


if __name__ == "__main__":
    unittest.main()
