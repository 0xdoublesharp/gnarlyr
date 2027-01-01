"""Run random programs on plain Unicorn and on the native core, which must call every address hook in the same order."""
import random
import struct
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_PROT_ALL
from unicorn.arm_const import (UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5,
                               UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_XPSR)

from player_emulator import direct, machine as machine_module, native_accel, native_mode
from test_emulator_clock import CODE, NOP, probe_machine

PROGRAMS = 200
SLICES = 60
SLICE_LENGTHS = (1, 2, 3, 5, 8, 13, 40, 200)
REGISTERS = (UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7)
CONDITION_FLAGS = 0xF0000000
COUNTERS = (2, 3, 4)
ADD, COMPARE, SET_R6, IF_THEN, BRANCH_IF, BRANCH = 0x3000, 0x2800, 0x2600, 0xBF00, 0xD000, 0xE000
XOR_INTO_R5, STORE_AT_R1, LOAD_R6_AT_R1, STORE_R6_AT_R7 = 0x4045, 0x6008, 0x680E, 0x703E


def add(rng):
    return ADD | rng.choice(COUNTERS) << 8 | rng.randint(1, 9)


def compare(rng):
    return COMPARE | rng.choice(COUNTERS) << 8 | rng.randint(0, 255)


def random_block(rng):
    code = []
    for _ in range(rng.randint(0, 5)):
        kind = rng.choice(("add", "add", "add", "nop", "xor", "store", "load", "if"))
        if kind == "if":
            mask = rng.choice((0x8, 0x4, 0xC, 0x2, 0xA, 0x1, 0x5))
            length = 5 - (mask & -mask).bit_length()
            code += [compare(rng), IF_THEN | rng.randrange(14) << 4 | mask, *(add(rng) for _ in range(length))]
        else:
            code.append({"add": add(rng), "nop": NOP, "xor": XOR_INTO_R5 | rng.choice(COUNTERS) << 3,
                         "store": STORE_AT_R1 | rng.randrange(8) << 6 | rng.choice(COUNTERS),
                         "load": LOAD_R6_AT_R1 | rng.randrange(8) << 6}[kind])
    return code


def random_program(rng):
    """Blocks that each end in two branches. Some blocks change an addition in another one while the program runs.

    Returns the code, the addresses right after a branch, and the address of that addition.
    """
    blocks = [random_block(rng) for _ in range(rng.randint(3, 8))]
    changed = rng.randrange(1, len(blocks))
    blocks[changed].insert(0, add(rng))
    for number, block in enumerate(blocks):
        if number != changed and rng.random() < 0.3:
            block += [SET_R6 | rng.randint(1, 9), STORE_R6_AT_R7]
    starts = [2 * sum(len(block) + 3 for block in blocks[:number]) for number in range(len(blocks))]
    code, after_branches = [], []

    def branch(opcode, reach, target):
        code.append(opcode | (target - 2 * len(code) - 4) >> 1 & reach)

    for number, block in enumerate(blocks):
        code += [*block, compare(rng)]
        near = [start for start in starts if abs(start - 2 * len(code)) < 250]
        branch(BRANCH_IF | rng.randrange(14) << 8, 0xFF, rng.choice(near))
        after_branches.append(2 * len(code))
        following = starts[(number + 1) % len(starts)]
        branch(BRANCH, 0x7FF, rng.choice((following, following, rng.choice(starts))))
        after_branches.append(2 * len(code))
    # A hook may skip the last branch, so another one follows it, which never has a hook.
    branch(BRANCH, 0x7FF, 0)
    return code, after_branches[:-1], starts[changed]


def hook_calls(native, paced, code, changed, data, hooks, lengths):
    """The registers at every call of an address hook."""
    machine = probe_machine(native, paced)
    uc, calls = machine.uc, []
    machine.entries, machine.write_register = {}, direct.RegisterWriter(uc)
    if native:
        machine._address_cb = native_accel.ADDRESS_CB(machine._address_reached)
        machine._native_lib.emu_core0_on_address(machine._native, machine._address_cb)
    else:
        uc.mem_map(CODE + machine_module.PAGE, machine_module.PAGE, UC_PROT_ALL)
    uc.mem_write(CODE, struct.pack(f"<{len(code)}H", *code))
    uc.reg_write(UC_ARM_REG_R1, data)
    uc.reg_write(UC_ARM_REG_R7, CODE + changed)

    def hook(address, kind, number):
        def called():
            calls.append((hex(address), *map(uc.reg_read, REGISTERS), uc.reg_read(UC_ARM_REG_XPSR) & CONDITION_FLAGS))
            if kind == "change":
                uc.reg_write(UC_ARM_REG_R4, uc.reg_read(UC_ARM_REG_R4) + number)
            elif kind == "stop" and len(calls) % number == 0:
                uc.emu_stop()
        machine.add_address_hook(address, called)
        if kind == "skip":
            machine.skip_at(address)

    for offset, kind, number in hooks:
        hook(CODE + offset, kind, number)
    for length in lengths:
        with patch.multiple(machine_module, SLICE_INSTRUCTIONS=length, STORAGE_SLICE_INSTRUCTIONS=length):
            machine.step_slice()
    return calls


@unittest.skipIf(native_mode() == "0", "the native core is switched off")
class NativeHooksTest(unittest.TestCase):
    def setUp(self):
        if native_accel.load_native() is None:
            self.skipTest("the native core is not available")

    def test_every_address_hook_runs_when_plain_unicorn_runs_it(self):
        compared = 0
        for seed in range(PROGRAMS):
            rng = random.Random(seed)
            code, after_branches, changed = random_program(rng)
            hooks = [(offset, rng.choice(("watch", "watch", "change", "stop", "skip")), rng.randint(1, 5))
                     for offset in rng.sample(after_branches, rng.randint(1, 4))]
            lengths = [rng.choice(SLICE_LENGTHS) for _ in range(SLICES)]
            same = (code, changed, CODE + rng.choice((0x800, machine_module.PAGE)), hooks)
            native = hook_calls(True, rng.random() < 0.25, *same, lengths)
            # A native slice runs on to the end of a block, so it needs fewer slices for the same work.
            plain = hook_calls(False, False, *same, lengths * 2)
            shared = min(len(native), len(plain))
            self.assertEqual(native[:shared], plain[:shared], f"program {seed}")
            compared += shared
        self.assertGreater(compared, 50 * PROGRAMS)


if __name__ == "__main__":
    unittest.main()
