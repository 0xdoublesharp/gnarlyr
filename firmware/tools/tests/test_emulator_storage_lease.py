import random
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator import native_accel
from player_emulator.devices import (
    CMD_DATA, CMD_START, CMD_UPDATE_CLOCK_ONLY, CMD_WRITE, MMC_BYTCNT, MMC_CMD, MMC_CMDARG,
    MMC_CTRL, MMC_FIFO, MMC_RINTSTS, MMC_STATUS)
from player_emulator.emmc import (
    CRU_MMC_DIVIDERS, CTRL_FIFO_RESET, CTRL_RESET_BITS, CTYPE_4_BIT, DwMmc, INT_DATA_CRC,
    MMC_CLKENA, MMC_CTYPE, SECTOR, SdCard, SparseDisk)
from player_emulator.machine import PAGE
from player_emulator.native_storage import LeasedDwMmc
from player_emulator.snapshot import _State
from test_emulator_clock import probe_machine

BASE = 0x60020000
DEVICES = 0x40000000
STEPS = 700
SEEDS = 16
ALL_STATUS = 0xFFFFFFFF


class StorageHost:
    """One controller behind its registers on a bare core, native or Python.

    Without pacing the native core keeps the read queue and any injected read error, so that
    comparison injects no error and leaves the card in place. Both cores differ there with or
    without lending, which `test_lending_changes_nothing_when_cards_and_transfers_fail` covers.
    """

    def __init__(self, native, paced):
        machine = self.machine = probe_machine(native, False)
        machine.cru = SimpleNamespace(regs={CRU_MMC_DIVIDERS: 3})
        machine.pll_hz = lambda: 200000000
        self.card = SdCard(SparseDisk(4096), machine)
        self.card.high_speed_timing = True
        for sector in range(64):
            self.card.disk.write(sector, bytes([sector + 1]) * SECTOR)
        kind = LeasedDwMmc if native else DwMmc
        controller = self.controller = kind(machine, self.card)
        machine.sd_controller = controller
        if native:
            machine._native_mmcs = []
            machine._map_native_mmc(controller, BASE)
            machine.uc._native_engine.mmio.update(
                (first, last + 1) for first, last, _ in machine.uc.mem_regions() if first >= DEVICES)
        else:
            machine.map_device(controller, BASE, PAGE)
        if paced:
            machine.pace_storage()
        for offset, value in ((MMC_CTYPE, CTYPE_4_BIT), (MMC_CLKENA, 1),
                              (MMC_CMD, CMD_START | CMD_UPDATE_CLOCK_ONLY)):
            self.write(offset, value)

    def read(self, offset, size=4):
        return self.machine.uc.mem_read(BASE + offset, size).hex()

    def write(self, offset, value):
        self.machine.uc.mem_write(BASE + offset, struct.pack("<I", value))

    def transfer(self, index, blocks):
        self.write(MMC_BYTCNT, blocks * SECTOR)
        self.write(MMC_CMDARG, blocks * 3)
        self.write(MMC_CMD, CMD_START | CMD_DATA | index | (CMD_WRITE if index == 25 else 0))

    def feed(self, seed, count):
        for word in range(count):
            self.write(MMC_FIFO, seed * 65537 + word)

    def drain(self, count):
        return [self.read(MMC_FIFO) for _ in range(count)]

    def swap_card(self, present):
        self.controller.card = self.card if present else None

    def state(self):
        controller, transfer = self.controller, self.controller.transfer
        moving = transfer and (transfer.writing, transfer.level, transfer.last, transfer.fraction)
        target = controller.write_target
        return (self.machine.cycles(), {MMC_RINTSTS: 0, **controller.regs}, list(controller.read_queue) if controller.paced else [],
                list(controller.write_words), target and target[1:], controller.busy_until,
                controller.read_error_after, moving, list(self.card.commands),
                {sector: bytes(data) for sector, data in self.card.disk.sectors.items()})


def random_steps(seed, paced):
    """Yield calls that a driver, an unplug or a failing card could make in any order."""
    pick = random.Random(seed)
    calls = (
        (30, lambda: ("read", MMC_STATUS)),
        (14, lambda: ("read", MMC_RINTSTS)),
        (4, lambda: ("read", pick.choice((MMC_STATUS, MMC_RINTSTS)) + pick.randrange(4), 1)),
        (14, lambda: ("drain", pick.choice((1, 8, 31, 128)))),
        (16, lambda: ("feed", pick.randrange(1000), pick.choice((1, 8, 32, 40, 128)))),
        (5, lambda: ("write", MMC_RINTSTS, pick.choice((ALL_STATUS, 8, 1 << 11)))),
        (24, lambda: ("jump", pick.choice((1, 37, 239, 900, 7001, 60013)))),
        (6, lambda: ("transfer", pick.choice((18, 25, 25)), pick.choice((1, 1, 2, 5)))),
        (2, lambda: ("write", MMC_CMD, CMD_START | 13)),
        (1, lambda: ("write", MMC_CTRL, pick.choice((CTRL_FIFO_RESET, CTRL_RESET_BITS)))),
        (int(paced), lambda: ("fail", pick.randrange(1, 200))),
        (2 * paced, lambda: ("swap_card", pick.random() < 0.7)),
        (6, lambda: ("state",)),
    )
    weights = [weight for weight, _ in calls]
    for _ in range(STEPS):
        yield pick.choices(calls, weights)[0][1]()


def perform(host, step):
    name, *arguments = step
    if name == "jump":
        return host.machine.poll_jump(*arguments)
    if name == "fail":
        return host.controller.inject_fifo_read_error(*arguments, INT_DATA_CRC)
    return getattr(host, name)(*arguments)


@unittest.skipIf(native_accel.load_native() is None, "the native core is not available")
class StorageLeaseTest(unittest.TestCase):
    def assert_same(self, paced):
        leases = 0
        for seed in range(SEEDS):
            native, python = StorageHost(True, paced), StorageHost(False, paced)
            for number, step in enumerate(random_steps(seed, paced)):
                with self.subTest(seed=seed, number=number, step=step):
                    self.assertEqual(perform(native, step), perform(python, step))
                    leases += native.controller.stream.leased
                    self.assertEqual(native.machine.cycles(), python.machine.cycles())
            self.assertEqual(native.state(), python.state())
        self.assertGreater(leases, SEEDS * STEPS // 20)

    def test_paced_words_match_the_python_controller(self):
        self.assert_same(True)

    def test_unpaced_words_match_the_python_controller(self):
        self.assert_same(False)

    def test_lending_changes_nothing_when_cards_and_transfers_fail(self):
        for paced in (True, False):
            for seed in range(SEEDS):
                lent, kept = StorageHost(True, paced), StorageHost(True, paced)
                kept.controller.lendable = lambda: False
                for number, step in enumerate(random_steps(seed, True)):
                    with self.subTest(paced=paced, seed=seed, number=number, step=step):
                        self.assertEqual(perform(lent, step), perform(kept, step))
                        self.assertEqual(lent.machine.cycles(), kept.machine.cycles())
                self.assertEqual(lent.state(), kept.state())

    def test_a_snapshot_inside_a_lent_transfer_replays_the_same_words(self):
        for index, blocks in ((18, 2), (25, 2)):
            with self.subTest(index=index):
                host = StorageHost(True, True)
                host.transfer(index, blocks)
                host.machine.poll_jump(60013)
                steps = [step for step in random_steps(index, True) if step[0] != "swap_card"][:200]
                for step in (("read", MMC_STATUS), ("feed", 1, 20), ("drain", 5)):
                    perform(host, step)
                self.assertTrue(host.controller.stream.leased)
                snapshot = _State(host.machine)
                first = [perform(host, step) for step in steps] + [host.state()]
                snapshot.restore()
                self.assertEqual([perform(host, step) for step in steps] + [host.state()], first)

    def test_a_replaced_word_method_sees_every_word(self):
        for writing in (False, True):
            with self.subTest(writing=writing):
                host = StorageHost(True, True)
                seen = []
                if writing:
                    host.transfer(25, 1)
                self.assertTrue(host.controller.stream.leased)
                host.controller.accept_word = seen.append
                if not writing:
                    host.transfer(25, 1)
                host.feed(1, 8)
                self.assertEqual(len(seen), 8)
                self.assertFalse(host.controller.stream.leased)


if __name__ == "__main__":
    unittest.main()
