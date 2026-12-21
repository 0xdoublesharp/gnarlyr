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
    CTRL_RESET_BITS, ByteEmmcCard, DwMmc, EmmcCard, FIFO_WORDS, INT_DATA_CRC, INT_DATA_TIMEOUT, INT_FIFO_ERROR,
    MMC_CLKENA, MMC_CTYPE, MMC_HCON, READY_TRANSFER_STATUS, SECTOR, STATUS_DATA_BUSY, SdCard,
    SdNandCard, SilentCard, SparseDisk, STATUS_ADDRESS_ERROR, STATUS_OUT_OF_RANGE,
    synthetic_storage)
from player_emulator.fat_volume import Fat32Volume
from player_emulator.profiles import BOARDS, ECHO, FOSI_NEO, MINI_512, MINI_8GB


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
    card.state = "transfer"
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


EMMC_HOST_OCR = 0x40FF8000
EMMC_HOST_RCA = 0x00020000
NEO_SECTORS = 491520


def quiet_machine():
    return SimpleNamespace(cycles=lambda: 0, stamp=lambda: 0, milliseconds=lambda: 0)


def started_card(kind, sectors=NEO_SECTORS):
    """An eMMC taken through the firmware's own start order, up to the transfer state."""
    card = kind(SparseDisk(sectors), quiet_machine())
    for index, argument in ((0, 0), (1, EMMC_HOST_OCR), (1, EMMC_HOST_OCR), (2, 0),
                            (3, EMMC_HOST_RCA), (7, EMMC_HOST_RCA)):
        assert card.command(index, argument) is not None, index
    return card


def csd_field(words, start, size):
    value = sum(word << 32 * index for index, word in enumerate(words))
    return value >> start & (1 << size) - 1


class CardProtocolTest(unittest.TestCase):
    def test_an_emmc_is_busy_first_and_then_reports_its_addressing(self):
        for kind, ready in ((EmmcCard, 0xC0FF8080), (ByteEmmcCard, 0x80FF8080)):
            with self.subTest(kind=kind.__name__):
                card = kind(SparseDisk(NEO_SECTORS), quiet_machine())
                self.assertEqual(card.command(0, 0), ())
                self.assertEqual(card.command(1, EMMC_HOST_OCR)[0] >> 30, 0)
                self.assertEqual(card.command(1, EMMC_HOST_OCR)[0], ready)

    def test_a_sector_addressed_emmc_drops_out_when_the_host_cannot_use_sectors(self):
        card = EmmcCard(SparseDisk(NEO_SECTORS), quiet_machine())
        card.command(0, 0)
        card.command(1, 0x00FF8000)
        self.assertIsNone(card.command(1, 0x00FF8000))
        self.assertIsNone(card.command(2, 0))

    def test_an_emmc_ignores_sd_commands_and_commands_out_of_order(self):
        for kind in (EmmcCard, ByteEmmcCard):
            with self.subTest(kind=kind.__name__):
                card = kind(SparseDisk(NEO_SECTORS), quiet_machine())
                card.command(0, 0)
                for index, argument in ((8, 0x1AA), (55, 0), (41, EMMC_HOST_OCR), (2, 0),
                                        (3, EMMC_HOST_RCA), (9, EMMC_HOST_RCA), (17, 0)):
                    self.assertIsNone(card.command(index, argument), index)
                card = started_card(kind)
                for index in (1, 2, 3, 5, 41, 55, 60):
                    self.assertIsNone(card.command(index, 0), index)
                self.assertIsNone(card.command(13, 0x00050000))
                self.assertEqual(card.command(13, EMMC_HOST_RCA)[0], READY_TRANSFER_STATUS)

    def test_the_csd_is_not_the_cid_and_holds_the_size_of_a_byte_addressed_emmc(self):
        for kind, version, size in ((EmmcCard, 3, 0xFFF), (ByteEmmcCard, 3, 1919)):
            with self.subTest(kind=kind.__name__):
                card = kind(SparseDisk(NEO_SECTORS), quiet_machine())
                for index, argument in ((0, 0), (1, EMMC_HOST_OCR), (1, EMMC_HOST_OCR)):
                    card.command(index, argument)
                cid = card.command(2, 0)
                card.command(3, EMMC_HOST_RCA)
                csd = card.command(9, EMMC_HOST_RCA)
                self.assertNotEqual(csd, cid)
                self.assertEqual(csd_field(csd, 126, 2), version)
                self.assertEqual(csd_field(csd, 62, 12), size)
        blocks = (csd_field(csd, 62, 12) + 1) << (csd_field(csd, 47, 3) + 2)
        self.assertEqual((blocks, csd_field(csd, 80, 4)), (NEO_SECTORS, 9))
        counts = [int.from_bytes(started_card(kind).read_blocks(8, 0, 1)[212:216], "little")
                  for kind in (EmmcCard, ByteEmmcCard)]
        self.assertEqual(counts, [NEO_SECTORS, 0])

    def test_transfers_outside_the_card_fail_and_are_noted(self):
        last = NEO_SECTORS - 1
        for kind, unit in ((EmmcCard, 1), (ByteEmmcCard, SECTOR)):
            with self.subTest(kind=kind.__name__):
                card = started_card(kind)
                self.assertEqual(card.command(17, last * unit)[0], READY_TRANSFER_STATUS)
                self.assertEqual(card.read_blocks(17, last * unit, 1), bytes(SECTOR))
                self.assertTrue(card.write_blocks(last * unit, bytes(SECTOR)))
                self.assertEqual(card.rejected, [])
                self.assertTrue(card.command(17, NEO_SECTORS * unit)[0] & STATUS_OUT_OF_RANGE)
                self.assertIsNone(card.read_blocks(18, last * unit, 2))
                self.assertIs(card.write_blocks(NEO_SECTORS * unit, bytes(SECTOR)), False)
                self.assertEqual(card.rejected, [(last * unit, 2), (NEO_SECTORS * unit, 1)])
        self.assertTrue(card.command(17, 1)[0] & STATUS_ADDRESS_ERROR)
        self.assertIsNone(card.read_blocks(17, 1, 1))

    def test_a_refused_transfer_ends_in_a_data_timeout(self):
        for write in (0, CMD_WRITE):
            with self.subTest(write=bool(write)):
                host = clocked_controller(width=CTYPE_8_BIT)
                host.paced = False
                host.start_data(24 if write else 17, 1024, write)
                for _ in range(SECTOR // 4 if write else 0):
                    host.write_word(MMC_FIFO, 1)
                self.assertTrue(host.read_word(MMC_RINTSTS) & INT_DATA_TIMEOUT)
                self.assertFalse(host.read_word(MMC_RINTSTS) & INT_DATA_OVER)

    def test_an_sd_nand_ignores_emmc_commands_and_bare_application_commands(self):
        card = SdNandCard(SparseDisk(NEO_SECTORS), quiet_machine())
        for index in (1, 5, 41, 42, 60):
            self.assertIsNone(card.command(index, 0), index)
        self.assertIsNotNone(card.command(55, 0))
        self.assertEqual(card.command(41, EMMC_HOST_OCR)[0] >> 30, 2)
        self.assertIsNone(card.command(41, EMMC_HOST_OCR))
        self.assertIsNone(card.read_blocks(17, NEO_SECTORS * SECTOR, 1))
        self.assertEqual(card.rejected, [(NEO_SECTORS * SECTOR, 1)])

    def test_silent_storage_answers_nothing(self):
        card = SilentCard(SparseDisk(1), quiet_machine())
        self.assertEqual([card.command(index, 0) for index in (0, 1, 8, 55, 17)], [()] + [None] * 4)


class StorageLayoutTest(unittest.TestCase):
    def storage(self, board, volume=None):
        volume = volume or Fat32Volume.for_board(board)
        return synthetic_storage(quiet_machine(), b"\1" * SECTOR, volume, board, board.system_mib)

    def test_the_neo_flash_matches_the_dump_of_a_stock_player(self):
        card, layout = self.storage(FOSI_NEO, Fat32Volume.for_board(
            FOSI_NEO, label="DAP Sys", boot_label="", fsinfo=True))
        loader = 0x2000
        self.assertIsInstance(card, SdNandCard)
        self.assertEqual(card.disk.sector_count, 491520)
        self.assertEqual(layout, {"slot_1": loader, "slot_2": loader + 26624,
                                  "user_area": loader + 196608, "volume_start": loader + 196672,
                                  "volume_sectors": 286656})
        table = card.disk.read(layout["user_area"], 1)
        self.assertEqual(table[446:462], bytes.fromhex("000101000bfeffff40000000c05f0400"))
        self.assertEqual(table[462:], bytes(48) + b"\x55\xaa")
        boot = card.disk.read(layout["volume_start"], 1)
        self.assertEqual(boot[3:18], b"MSDOS5.0" + bytes.fromhex("00020120000200"))
        self.assertEqual(int.from_bytes(boot[32:36], "little"), 286656)
        self.assertEqual(int.from_bytes(boot[36:40], "little"), 2208)
        self.assertEqual(boot[71:82], bytes(11))
        root = card.disk.read(layout["volume_start"] + 32 + 2 * 2208, 1)
        self.assertEqual(root[:12], b"DAP Sys    \x08")

    def test_the_echo_keeps_its_backup_40_mib_after_slot_1(self):
        card, layout = self.storage(ECHO)
        self.assertEqual(layout["slot_2"], 0x2000 + 81920)
        self.assertEqual(layout["user_area"], layout["volume_start"])

    def test_only_a_volume_without_a_size_shrinks_to_the_player(self):
        volume = Fat32Volume()
        _, layout = self.storage(FOSI_NEO, volume)
        self.assertEqual(layout["volume_sectors"], 286656)
        self.assertGreaterEqual(volume.cluster_count, 65525)
        with self.assertRaises(ValueError):
            self.storage(FOSI_NEO, Fat32Volume(megabytes=300))
        self.assertEqual(self.storage(MINI_512, Fat32Volume())[1]["volume_sectors"], 300 * 2048)

    def test_every_board_has_a_volume_its_storage_can_hold(self):
        self.assertEqual({name: board.volume_mib(board.system_mib) for name, board in BOARDS.items()},
                         {"echo": None, "mini-512": 440, "mini-8gb": 8119, "fosi-neo": 139})
        self.assertEqual([board.sd_nand for board in (ECHO, MINI_512, MINI_8GB, FOSI_NEO)],
                         [False, True, False, True])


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
