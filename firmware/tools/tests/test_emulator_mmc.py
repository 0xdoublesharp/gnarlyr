import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator.devices import (
    CMD_DATA, CMD_START, CMD_UPDATE_CLOCK_ONLY, CMD_WRITE, INT_DATA_OVER, INT_RESPONSE_TIMEOUT,
    MMC_BYTCNT, MMC_CMD, MMC_CTRL, MMC_FIFO, MMC_FIFOTH, MMC_RINTSTS, MMC_STATUS,
    STATUS_FIFO_COUNT_SHIFT)
from player_emulator.emmc import (
    CRU_MMC_DIVIDERS, CRYSTAL_SOURCE, CTYPE_4_BIT, CTYPE_8_BIT, CTRL_FIFO_RESET,
    CTRL_RESET_BITS, DwMmc, EmmcCard, FIFO_WORDS, INT_DATA_CRC, INT_DATA_TIMEOUT, INT_FIFO_ERROR,
    MMC_CLKENA, MMC_CTYPE, MMC_HCON, SECTOR, STATUS_DATA_BUSY, SdCard, SparseDisk)


class CardClock:
    core_hz = 200000000

    def __init__(self, field):
        self.at = 0
        self.cru = SimpleNamespace(regs={CRU_MMC_DIVIDERS: field})

    def cycles(self):
        return self.at

    def milliseconds(self):
        return self.at // 200000

    def pll_hz(self):
        return self.core_hz

    def stamp(self):
        return self.at

    def poll_jump(self, cycles):
        pass


def clocked_controller(field=3, width=CTYPE_4_BIT):
    machine = CardClock(field)
    kind = EmmcCard if width == CTYPE_8_BIT else SdCard
    card = kind(SparseDisk(1024), machine)
    card.high_speed_timing = True
    card.card_type = 2
    host = DwMmc(machine, card)
    host.paced = True
    host.write_word(MMC_CTYPE, width)
    host.write_word(MMC_CLKENA, 1)
    host.write_word(MMC_CMD, CMD_START | CMD_UPDATE_CLOCK_ONLY)
    host.write_word(MMC_BYTCNT, SECTOR)
    return host


def fifo_words(host):
    return host.read_word(MMC_STATUS) >> STATUS_FIFO_COUNT_SHIFT


class MmcTimingTest(unittest.TestCase):
    def test_clock_and_bus_width_bound_read_progress(self):
        for field, width, words in ((3, CTYPE_4_BIT, 15), (3, 0, 3),
                                    (CRYSTAL_SOURCE, CTYPE_4_BIT, 7), (3, CTYPE_8_BIT, 30)):
            with self.subTest(field=field, width=width):
                host = clocked_controller(field, width)
                host.write_word(MMC_CMD, CMD_START | CMD_DATA | 17)
                self.assertTrue(host.read_word(MMC_STATUS) & STATUS_DATA_BUSY)
                self.assertEqual(fifo_words(host), 0)
                host.machine.at = host.busy_until + 512
                self.assertEqual(fifo_words(host), words)
                self.assertFalse(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)

    def test_write_media_time_is_independent_of_clock_and_bus_width(self):
        for field, width, cycles in ((CRYSTAL_SOURCE, CTYPE_4_BIT, 3500),
                                     (CRYSTAL_SOURCE, CTYPE_8_BIT, 2434),
                                     (7, CTYPE_4_BIT, 3414), (3, CTYPE_4_BIT, 2372),
                                     (3, 0, 5444), (3, CTYPE_8_BIT, 1860)):
            with self.subTest(field=field, width=width):
                host = clocked_controller(field, width)
                host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
                host.machine.at = host.busy_until
                for _ in range(SECTOR // 4 // FIFO_WORDS):
                    for _ in range(FIFO_WORDS):
                        host.write_word(MMC_FIFO, 0)
                    host.machine.at += cycles - 1
                    self.assertEqual(fifo_words(host), 1)
                    host.machine.at += 1
                    self.assertEqual(fifo_words(host), 0)
                self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)

    def test_unpaced_write_latency_keeps_the_scaled_block_profile(self):
        for field, microseconds in ((CRYSTAL_SOURCE, 970), (3, 933.6)):
            with self.subTest(field=field):
                host = clocked_controller(field)
                host.paced = False
                host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
                self.assertIsNone(host.transfer)
                self.assertAlmostEqual(host.busy_until, microseconds * 200, delta=1)

    @patch.multiple("player_emulator.emmc", READ_EXTRA_BLOCK_US=0, WRITE_BLOCK_US=0)
    def test_instant_card_skips_payload_pacing_but_keeps_command_delay(self):
        host = clocked_controller()
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | 17)
        self.assertEqual(fifo_words(host), 0)
        self.assertFalse(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
        host.machine.at = host.busy_until
        for _ in range(SECTOR // 4 // FIFO_WORDS):
            self.assertEqual(fifo_words(host), FIFO_WORDS)
            for _ in range(FIFO_WORDS):
                host.read_word(MMC_FIFO)
        self.assertEqual(fifo_words(host), 0)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
        host.write_word(MMC_RINTSTS, INT_DATA_OVER)
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
        host.machine.at = host.busy_until
        for _ in range(SECTOR // 4):
            host.write_word(MMC_FIFO, 0x11223344)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
        self.assertEqual(host.card.disk.read(0, 1), bytes.fromhex("44332211") * 128)

    def test_a_full_fifo_stalls_the_read_until_the_cpu_drains_it(self):
        host = clocked_controller()
        data = bytes(range(256)) * 2
        host.card.disk.write(0, data)
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | 17)
        host.machine.at = host.busy_until + 20000
        result = bytearray()
        for burst in range(4):
            self.assertEqual(fifo_words(host), 32)
            self.assertEqual(bool(host.read_word(MMC_RINTSTS) & INT_DATA_OVER), burst == 3)
            for _ in range(FIFO_WORDS):
                result.extend(host.read_word(MMC_FIFO).to_bytes(4, "little"))
            self.assertEqual(fifo_words(host), 0)
            host.machine.at += 1042
        self.assertEqual(result, data)
        self.assertFalse(host.read_word(MMC_STATUS) & STATUS_DATA_BUSY)
        host.read_word(MMC_FIFO)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_FIFO_ERROR)

    def test_cpu_writes_complete_only_when_the_last_word_has_left_the_fifo(self):
        host = clocked_controller()
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
        host.machine.at = host.busy_until
        for _ in range(4):
            for _ in range(FIFO_WORDS):
                host.write_word(MMC_FIFO, 0x44332211)
            self.assertEqual(fifo_words(host), FIFO_WORDS)
            host.machine.at += 2371
            self.assertFalse(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
            self.assertEqual(host.card.writes, [])
            self.assertEqual(fifo_words(host), 1)
            host.machine.at += 1
            self.assertEqual(fifo_words(host), 0)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
        self.assertEqual(host.card.disk.read(0, 1), bytes.fromhex("11223344") * 128)

    def test_crc_error_during_final_drain_discards_the_write_and_allows_a_retry(self):
        host = clocked_controller()
        original = bytes([0xAA]) * SECTOR
        host.card.disk.write(0, original)
        for fail in (True, False):
            host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
            host.machine.at = host.busy_until
            for _ in range(SECTOR // 4 // FIFO_WORDS):
                for _ in range(FIFO_WORDS):
                    host.write_word(MMC_FIFO, 0x11223344)
                host.machine.at += 2372
            if fail:
                host.raise_status(INT_DATA_CRC)
                self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_CRC)
                self.assertFalse(host.read_word(MMC_STATUS) & STATUS_DATA_BUSY)
                self.assertEqual(host.card.disk.read(0, 1), original)
                host.write_word(MMC_RINTSTS, INT_DATA_CRC)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)
        self.assertEqual(host.card.disk.read(0, 1), bytes.fromhex("44332211") * 128)

    def test_writing_past_fifo_depth_raises_an_error(self):
        host = clocked_controller()
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
        for _ in range(FIFO_WORDS + 1):
            host.write_word(MMC_FIFO, 0x11)
        self.assertEqual(fifo_words(host), FIFO_WORDS)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_FIFO_ERROR)
        self.assertEqual(host.card.writes, [])

    def test_abort_cancels_pending_data_and_restores_fifo_geometry(self):
        for paced in (True, False):
            for reg, value in ((MMC_CTRL, CTRL_FIFO_RESET), (MMC_CMD, CMD_START | 12)):
                with self.subTest(paced=paced, value=value):
                    host = clocked_controller()
                    host.paced = paced
                    host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
                    host.write_word(MMC_FIFO, 0x44)
                    host.write_word(reg, value)
                    self.assertIsNone(host.write_target)
                    self.assertEqual(host.write_words, [])
                    self.assertIsNone(host.transfer)
                    host.write_word(MMC_FIFOTH, 0x300F0010)
                    host.write_word(MMC_CTRL, CTRL_RESET_BITS)
                    self.assertEqual((host.read_word(MMC_FIFOTH) >> 16) + 1, 32)
                    self.assertEqual(host.read_word(MMC_HCON), 0x04E534C1)

    def test_overspeed_sd_card_refuses_data_commands(self):
        host = clocked_controller()
        host.card.high_speed_timing = False
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | 17)
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_RESPONSE_TIMEOUT)
        self.assertEqual(host.overspeed, [(17, 50000000)])
        self.assertIsNone(host.transfer)

    def test_swapping_cards_before_write_completion_discards_the_pending_write(self):
        host = clocked_controller()
        original = host.card
        host.write_word(MMC_CMD, CMD_START | CMD_DATA | CMD_WRITE | 24)
        host.write_word(MMC_FIFO, 0x11223344)
        host.card = SdCard(SparseDisk(1024), host.machine)
        host.machine.at = host.busy_until + 10000
        self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_TIMEOUT)
        self.assertIsNone(host.write_target)
        self.assertEqual(host.card.writes, [])
        self.assertEqual(original.writes, [])

    def test_zero_writes_override_generated_media(self):
        disk = SparseDisk(2)
        disk.add_source(1, SECTOR, SimpleNamespace(read=lambda offset, size: b"x" * size))
        self.assertEqual(disk.read_sector(1), b"x" * SECTOR)
        disk.write(0, bytes(2 * SECTOR))
        self.assertEqual(disk.read(0, 2), bytes(2 * SECTOR))
        self.assertNotIn(0, disk.sectors)


class MmcWriteTest(unittest.TestCase):
    def test_removing_a_card_during_a_write_discards_the_pending_data(self):
        for reinsert in (False, True):
            with self.subTest(reinsert=reinsert):
                machine = SimpleNamespace(cycles=lambda: 0, stamp=lambda: 0)
                original = EmmcCard(SparseDisk(1), machine)
                replacement = EmmcCard(SparseDisk(1), machine)
                controller = DwMmc(machine, original)
                controller.start_data(24, 0, CMD_WRITE)
                controller.write_word(MMC_FIFO, 1)
                controller.card = replacement if reinsert else None
                for _ in range(SECTOR // 4 - 1):
                    controller.write_word(MMC_FIFO, 2)
                self.assertIsNone(controller.write_target)
                self.assertEqual(controller.write_words, [])
                self.assertFalse(controller.read_word(MMC_RINTSTS) & INT_DATA_OVER)
                self.assertEqual(original.writes, [])
                self.assertEqual(replacement.writes, [])


if __name__ == "__main__":
    unittest.main()
