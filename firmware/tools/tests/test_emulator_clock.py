import os
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_ARCH_ARM, UC_HOOK_BLOCK, UC_MODE_MCLASS, UC_MODE_THUMB, UC_PROT_ALL, Uc
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_CPU_ARM_CORTEX_M3

from player_emulator import direct, machine as machine_module, native_accel, native_mode

CODE = 0x03050000
PROBE = 0x40000000
LOAD, NOP, BACK_TO_LOAD = 0x6801, 0xBF00, 0xE7FB
LOOP = struct.pack("<4H", LOAD, NOP, NOP, BACK_TO_LOAD)
LOOP_INSTRUCTIONS = 4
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


class EmulatorCompatibility(unittest.TestCase):
    def test_explicit_player_setting_overrides_the_legacy_environment(self):
        with patch.dict(os.environ, {"ECHO_EMU_NATIVE": "0"}, clear=True):
            self.assertEqual(native_mode(), "0")
            os.environ["PLAYER_EMU_NATIVE"] = "1"
            self.assertEqual(native_mode(), "1")

    def test_existing_demo_imports_use_the_same_player_types(self):
        from echo_emulator.audio import AudioPath
        from echo_emulator.fat_volume import Fat32Volume
        from echo_emulator.machine import Machine
        from echo_emulator.session import Session
        from player_emulator import audio, fat_volume, session
        self.assertIs(AudioPath, audio.AudioPath)
        self.assertIs(Fat32Volume, fat_volume.Fat32Volume)
        self.assertIs(Machine, machine_module.Machine)
        self.assertIs(Session, session.Session)


@unittest.skipIf(native_mode() == "0", "the native core is switched off")
class NativeSliceClockTest(SliceClock, unittest.TestCase):
    native = True

    def setUp(self):
        if native_accel.load_native() is None:
            self.skipTest("the native core is not available")


if __name__ == "__main__":
    unittest.main()
