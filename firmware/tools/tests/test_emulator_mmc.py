import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator.devices import CMD_WRITE, INT_DATA_OVER, MMC_FIFO, MMC_RINTSTS
from player_emulator.emmc import DwMmc, EmmcCard, SECTOR, SparseDisk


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
