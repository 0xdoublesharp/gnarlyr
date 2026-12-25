import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_ARCH_ARM, UC_HOOK_BLOCK, UC_MODE_MCLASS, UC_MODE_THUMB, UC_PROT_ALL, Uc
from unicorn.arm_const import (UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R4, UC_ARM_REG_XPSR,
                               UC_CPU_ARM_CORTEX_M3)

from player_emulator import direct, machine as machine_module, native_accel, native_mode

CODE = 0x03050000
PROBE = 0x40000000
LOAD, NOP, BACK_TO_LOAD = 0x6801, 0xBF00, 0xE7FB
LOOP = struct.pack("<4H", LOAD, NOP, NOP, BACK_TO_LOAD)
LOOP_INSTRUCTIONS = 4
SEVEN = struct.pack("<7H", LOAD, NOP, NOP, NOP, NOP, NOP, 0xE7F8)
COMPARE_EQUAL, IF_NOT_EQUAL_FOUR_TIMES, COUNT_R2, COUNT_R4 = 0x4289, 0xBF1F, 0x3201, 0x3401
NEXT_BLOCK = 0xE7FF
MHZ = 96


class Probe:
    """A device that records the machine's clock on every read."""

    def __init__(self, machine):
        self.machine = machine
        self.cycles = []
        self.microseconds = []

    def read(self, offset, size):
        self.cycles.append(self.machine.cycles())
        self.microseconds.append(self.machine.microseconds())
        return 0

    def write(self, offset, size, value):
        pass


def probe_machine(native, paced):
    """A Machine with no firmware: only the core, its clock and a probe the loop reads."""
    machine = machine_module.Machine.__new__(machine_module.Machine)
    uc = machine.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
    machine.read_register = direct.RegisterReader(uc)
    machine._native = machine._native_header = machine._native_lib = None
    if native:
        lib = machine._native_lib = native_accel.load_native()
        machine._callbacks = (native_accel.GPIO_WRITE_CB(lambda *_: None),
                              native_accel.GRF_WRITE_CB(lambda *_: None))
        machine._native = lib.emu_core0_create(uc._uch, *machine._callbacks)
        machine._engine = native_accel.NativeEngine(uc, lib, "core0", machine._native)
        machine._native_header = lib.emu_core0_header(machine._native).contents
    else:
        uc.mem_map(CODE, machine_module.PAGE, UC_PROT_ALL)
    machine._base_cycles = machine._jump_cycles = machine._slice_insns = 0
    machine._rate_mark_cycles = machine._rate_mark_us = 0
    machine._clock_hook = machine.parked = None
    machine.exception_depth = 0
    machine.core_hz = MHZ * 1000000
    machine.systick = SimpleNamespace(tick_interrupt=False, enabled=False)
    machine.sd_controller = SimpleNamespace(paced=False)
    machine.emmc_controller = SimpleNamespace(paced=False)
    machine.faults = []
    machine.stop_reason = None
    machine.started = True
    machine.probe = Probe(machine)
    direct.map_device(uc, PROBE, machine_module.PAGE, machine.probe)
    uc.mem_write(CODE, LOOP)
    uc.reg_write(UC_ARM_REG_R0, PROBE)
    uc.reg_write(UC_ARM_REG_PC, CODE)
    if paced:
        machine.pace_storage()
    return machine


class SliceClock:
    native = False

    def sampled(self, slice_length, instructions):
        with patch.object(machine_module, "STORAGE_SLICE_INSTRUCTIONS", slice_length):
            machine = probe_machine(self.native, paced=True)
            for _ in range(instructions // slice_length):
                machine.step_slice()
        self.assertEqual(machine.cycles(), instructions)
        return machine.probe

    def test_a_priced_slice_takes_longer(self):
        machine = probe_machine(self.native, paced=False)
        machine.price_instructions(2.66)
        machine.step_slice()
        self.assertEqual(machine.cycles(), machine_module.SLICE_INSTRUCTIONS * 266 // 100)

    def test_a_paced_device_sees_time_pass_inside_a_slice(self):
        probe = self.sampled(128, 128)
        self.assertEqual(probe.cycles, list(range(1, 129, LOOP_INSTRUCTIONS)))
        self.assertEqual(probe.microseconds, [cycles // MHZ for cycles in probe.cycles])

    def test_paced_device_time_does_not_depend_on_the_slice_length(self):
        whole, half = self.sampled(128, 512), self.sampled(64, 512)
        self.assertEqual(whole.cycles, half.cycles)
        self.assertEqual(whole.microseconds, half.microseconds)

    def test_a_paced_slice_that_stops_early_charges_only_what_ran(self):
        machine = probe_machine(self.native, paced=True)
        passes = []

        def stop_on_third_pass(uc, where, size, user):
            passes.append(where)
            if len(passes) == 3:
                uc.emu_stop()

        direct.hook_add(machine.uc, UC_HOOK_BLOCK, stop_on_third_pass, None, CODE, CODE)
        machine.step_slice()
        self.assertEqual(machine.cycles(), 2 * LOOP_INSTRUCTIONS)
        self.assertEqual(machine.slice_insns, 2 * LOOP_INSTRUCTIONS)
        machine.step_slice()
        self.assertEqual(machine.probe.cycles[:5], [1, 5, 9, 13, 17])

    def test_pacing_after_the_loop_was_translated_starts_counting(self):
        machine = probe_machine(self.native, paced=False)
        machine.step_slice()
        charged = machine_module.SLICE_INSTRUCTIONS
        self.assertEqual(set(machine.probe.cycles), {0})
        self.assertEqual(machine.cycles(), charged)
        machine.probe.cycles.clear()
        machine.pace_storage()
        machine.step_slice()
        self.assertEqual(machine.probe.cycles[:3], [charged + 1, charged + 5, charged + 9])
        self.assertEqual(machine.cycles(), charged + machine_module.STORAGE_SLICE_INSTRUCTIONS)


class PythonSliceClockTest(SliceClock, unittest.TestCase):
    pass


@unittest.skipIf(native_mode() == "0", "the native core is switched off")
class NativeSliceClockTest(SliceClock, unittest.TestCase):
    native = True

    def setUp(self):
        if native_accel.load_native() is None:
            self.skipTest("the native core is not available")

    def test_an_unpaced_slice_charges_the_block_that_passes_its_end(self):
        machine = probe_machine(True, paced=False)
        machine.uc.mem_write(CODE, SEVEN)
        machine.step_slice()
        passes = -(-machine_module.SLICE_INSTRUCTIONS // 7)
        self.assertEqual((machine.cycles(), machine.slice_insns), (7 * passes, 7 * passes))
        self.assertEqual(len(machine.probe.cycles), passes)
        self.assertEqual(machine.current_pc(), CODE)

    def test_changed_code_of_the_same_length_is_counted_again(self):
        machine = probe_machine(True, paced=False)
        one = struct.pack("<2H", 0xF105, 0x0501)
        for body, instructions in ((struct.pack("<2H", NOP, NOP), 3), (one, 2)):
            machine.uc.mem_write(CODE, body + struct.pack("<H", 0xE7FC))
            before = machine.cycles()
            machine._native_lib.emu_core0_step_once(machine._native, 1)
            self.assertEqual(machine.cycles() - before, instructions)

    def test_a_slice_never_ends_inside_an_if_then(self):
        machine = probe_machine(True, paced=False)
        first = CODE + 0x3F8
        machine.uc.mem_write(first, struct.pack("<8H", COMPARE_EQUAL, IF_NOT_EQUAL_FOUR_TIMES, *[COUNT_R4] * 4,
                                                COUNT_R2, 0xE7F7))
        machine.uc.reg_write(UC_ARM_REG_PC, first)
        machine._native_lib.emu_core0_step_once(machine._native, 4)
        self.assertEqual((machine.current_pc(), machine.cycles()), (first, 8))
        self.assertEqual(machine.uc.reg_read(UC_ARM_REG_XPSR) & direct.IT_STATE, 0)
        self.assertEqual([machine.uc.reg_read(register) for register in (UC_ARM_REG_R4, UC_ARM_REG_R2)], [0, 1])

    def hooked_machine(self):
        machine = probe_machine(True, paced=False)
        machine.entries, machine.write_register = {}, direct.RegisterWriter(machine.uc)
        machine._address_cb = native_accel.ADDRESS_CB(machine._address_reached)
        machine._native_lib.emu_core0_on_address(machine._native, machine._address_cb)
        return machine

    def test_a_block_that_an_address_hook_skips_costs_nothing(self):
        machine = self.hooked_machine()
        machine.uc.mem_write(CODE, struct.pack("<4H", NEXT_BLOCK, COUNT_R2, NEXT_BLOCK, 0xE7FB))
        passes = []
        machine.add_address_hook(CODE + 2, lambda: passes.append(None))
        machine.skip_at(CODE + 2, 4)
        machine.step_slice()
        self.assertEqual(machine.uc.reg_read(UC_ARM_REG_R2), 0)
        self.assertEqual(len(passes), machine_module.SLICE_INSTRUCTIONS // 2)

    def test_an_address_hook_runs_at_the_block_that_starts_the_next_slice(self):
        machine = self.hooked_machine()
        passes = []
        machine.add_address_hook(CODE, lambda: passes.append(len(machine.probe.cycles)))
        for _ in range(3):
            machine.step_slice()
            self.assertEqual(machine.current_pc(), CODE)
        self.assertEqual(passes, list(range(3 * machine_module.SLICE_INSTRUCTIONS // LOOP_INSTRUCTIONS)))

    def test_an_address_hook_runs_once_for_each_pass_also_after_a_stop(self):
        machine, passes = self.hooked_machine(), []

        def reached():
            passes.append(len(machine.probe.cycles))
            if len(passes) == 3:
                machine.uc.emu_stop()

        machine.add_address_hook(CODE, reached)
        machine.step_slice()
        self.assertEqual((passes, len(machine.probe.cycles)), ([0, 1, 2], 2))
        machine.step_slice()
        self.assertEqual(passes, list(range(2 + machine_module.SLICE_INSTRUCTIONS // LOOP_INSTRUCTIONS)))


if __name__ == "__main__":
    unittest.main()
