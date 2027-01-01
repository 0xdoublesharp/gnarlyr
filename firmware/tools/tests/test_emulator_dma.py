import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator.dac_hardware import ITEM_BYTES, ITEM_NEXT, ITEM_WORDS, RealDmac
from player_emulator.machine import RAM_BASE


class DmaRingTest(unittest.TestCase):
    def test_live_descriptor_edits_change_the_total_even_when_the_head_stays_put(self):
        ram = bytearray(3 * ITEM_BYTES)

        def read(address, size):
            start = address - RAM_BASE
            return bytes(ram[start:start + size])

        def link(index, following):
            struct.pack_into("<I", ram, index * ITEM_BYTES + ITEM_NEXT, RAM_BASE + following * ITEM_BYTES)

        dma = RealDmac(SimpleNamespace(dmac=None, read_memory=read), lambda: 48000)
        dma.items = RAM_BASE
        for index, words in enumerate((7, 13, 20)):
            link(index, (index + 1) % 3)
            struct.pack_into("<I", ram, index * ITEM_BYTES + ITEM_WORDS, words)
        self.assertEqual(dma.ring_words(), 40)
        self.assertEqual(dma.ring_words(), 40)
        struct.pack_into("<I", ram, ITEM_BYTES + ITEM_WORDS, 23)
        self.assertEqual(dma.ring_words(), 50)
        link(0, 2)
        self.assertEqual(dma.ring_words(), 27)
        link(2, 2)
        self.assertEqual(dma.ring_words(), 7 + 63 * 20)
        link(0, 0)
        self.assertEqual(dma.ring_words(), 7)


if __name__ == "__main__":
    unittest.main()
