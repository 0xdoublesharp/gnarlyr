import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main
from player_emulator.bench import Calls
from player_emulator.emmc import CRYSTAL_HZ, INT_DATA_CRC, SECTOR, SdCard, SparseDisk
from player_emulator.usb_storage_host import ScsiHost, StorageHost

CARD_LUN = 1
CARD_SECTORS = 256 * 1024 ** 3 // SECTOR
CLUSTER_SHIFT = 8
FAT_LBA = 2048
FAT_SECTORS = 16384
BITMAP_LBA = FAT_LBA + FAT_SECTORS
CLUSTERS = (CARD_SECTORS - BITMAP_LBA) >> CLUSTER_SHIFT
BITMAP_BYTES = (CLUSTERS + 7) // 8
BITMAP_SECTORS = (BITMAP_BYTES + SECTOR - 1) // SECTOR
ROOT_CLUSTER = 4
FAILING_WORD = 1000
PARTITION_START = 454
SPACE_UNKNOWN = 0xFFFFFFFF


def exfat_disk():
    disk = SparseDisk(CARD_SECTORS)
    boot = bytearray(SECTOR)
    boot[:11] = b"\xeb\x76\x90EXFAT   "
    struct.pack_into("<QIIIII", boot, 72, CARD_SECTORS, FAT_LBA, FAT_SECTORS, BITMAP_LBA,
                     CLUSTERS, ROOT_CLUSTER)
    struct.pack_into("<H", boot, 104, 0x0100)
    boot[108:111] = bytes((9, CLUSTER_SHIFT, 1))
    boot[510:] = b"\x55\xaa"
    disk.write(0, boot)
    fat = bytearray(SECTOR)
    struct.pack_into("<5I", fat, 0, 0xFFFFFFF8, 0xFFFFFFFF, 3, 0xFFFFFFFF, 0xFFFFFFFF)
    disk.write(FAT_LBA, fat)
    root = bytearray(SECTOR)
    root[0] = 0x81
    struct.pack_into("<IQ", root, 20, 2, BITMAP_BYTES)
    disk.write(BITMAP_LBA + ((ROOT_CLUSTER - 2) << CLUSTER_SHIFT), root)
    bitmap = bytearray(BITMAP_SECTORS * SECTOR)
    bitmap[0] = 0x07
    bitmap[BITMAP_BYTES - 1] = 0x01
    disk.write(BITMAP_LBA, bitmap)
    return disk


def bitmap_sectors_read(reads):
    end = BITMAP_LBA + BITMAP_SECTORS
    return sum(max(0, min(end, first + count) - max(BITMAP_LBA, first))
               for _, first, count in reads)


def free_sectors(disk):
    bitmap = disk.read(BITMAP_LBA, BITMAP_SECTORS)[:BITMAP_BYTES]
    return (CLUSTERS - int.from_bytes(bitmap, "little").bit_count()) << CLUSTER_SHIFT


def unknown_sector():
    sector = bytearray(SECTOR)
    struct.pack_into("<I", sector, PARTITION_START, CARD_SECTORS)
    sector[510:] = b"\x55\xaa"
    return bytes(sector)


class PlayerImageTest(PlayerImageHarness):
    def storage_card(self):
        session = self.session(vbus=True)
        machine = session.machine
        disk = exfat_disk()
        card = SdCard(disk, machine)
        card.high_speed = True
        machine.card_present = True
        machine.sd_controller.card = card
        machine.host_stays = True
        host = StorageHost(machine)
        machine.usb.host = host
        machine.pace_storage()
        return session, machine, card, disk, host

    def configure(self, session, host):
        machine = session.machine
        self.assertEqual(session.run_to_first_frame(), "condition met")
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured, until_ms=machine.milliseconds() + 2000),
                         "condition met")

    def space_calls(self, session):
        name = "volume_space_free_sectors"
        return Calls(session, name, session.machine.overlays[0].symbols[name])

    def watch_reads(self, machine, card, fail_bitmap=False):
        reads = []
        read_blocks = card.read_blocks
        armed = [fail_bitmap]

        def watched(index, argument, count):
            if index in (17, 18):
                reads.append((argument, count, machine.sd_controller.card_hz()))
                if armed[0] and bitmap_sectors_read([(0, argument, count)]):
                    armed[0] = False
                    machine.sd_controller.inject_fifo_read_error(FAILING_WORD, INT_DATA_CRC)
            return read_blocks(index, argument, count)

        card.read_blocks = watched
        return reads

    def assert_host_reads(self, session, host, scsi, disk, lba):
        sense, status = scsi.request_sense(CARD_LUN)
        self.assertEqual((sense[2], status), (0, (0, 0)))
        self.assertEqual(scsi.read(CARD_LUN, lba, 8), (disk.read(lba, 8), (0, 0)))
        self.assertEqual(host.faults, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(session.machine.sd_controller.overspeed, [])
        self.assert_healthy(session)

    def test_usb_serves_a_large_exfat_card_before_counting_free_space(self):
        session, machine, card, disk, host = self.storage_card()
        marks = {}
        self.mark(machine, marks, "usb_storage_session")
        self.mark(machine, marks, "usb_wait_for_host", after="usb_storage_session")
        starts = []
        machine.hook_symbol("usb_storage_session", lambda: starts.append(len(card.reads)))
        counts = self.space_calls(session)
        redraws = machine.trace("usb_screen_column")
        self.configure(session, host)
        configured = machine.microseconds()
        self.assertTrue(ScsiHost(machine, host).until_ready(CARD_LUN))
        ready = machine.microseconds()
        entered = marks["usb_storage_session"][1]
        waiting = marks["usb_wait_for_host"][1]
        early = bitmap_sectors_read(card.reads[starts[0]:])
        print(f"\n[USB exFAT] session to host wait {waiting - entered} us, "
              f"configured {configured - entered} us, SCSI ready {ready - entered} us, "
              f"bitmap sectors before ready {early}/{BITMAP_SECTORS}", flush=True)
        expected = free_sectors(disk)

        def refreshed():
            return any(call["result"] == expected and redraws and redraws[-1] >= call["end_us"] // 1000
                       for call in counts.since(entered))

        self.assertEqual(machine.run(until=refreshed, until_ms=machine.milliseconds() + 5000),
                         "condition met")
        self.assertEqual(bitmap_sectors_read(card.reads[starts[0]:]), BITMAP_SECTORS)
        self.assertEqual(host.faults, [])
        self.assert_healthy(session)
        self.assertEqual(early, 0)

    def test_a_bitmap_read_error_at_speed_is_retried_at_the_crystal(self):
        session, machine, card, disk, host = self.storage_card()
        counts = self.space_calls(session)
        self.configure(session, host)
        reads = self.watch_reads(machine, card, fail_bitmap=True)
        scsi = ScsiHost(machine, host)
        start = machine.microseconds()
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertEqual(machine.run(until=lambda: len(counts.since(start)) >= 2,
                                     until_ms=machine.milliseconds() + 5000), "condition met")
        self.assertEqual(counts.since(start)[1]["result"], free_sectors(disk))
        bitmap = [read for read in reads if bitmap_sectors_read([(0, *read[:2])])]
        self.assertGreater(bitmap[0][2], CRYSTAL_HZ)
        self.assertEqual(bitmap[1], (*bitmap[0][:2], CRYSTAL_HZ))
        self.assertEqual({hz for _, _, hz in bitmap[1:]}, {CRYSTAL_HZ})
        self.assertEqual(sum(count for _, count, _ in bitmap[1:]), BITMAP_SECTORS)
        self.assert_host_reads(session, host, scsi, disk, BITMAP_LBA)
        self.assertEqual(machine.sd_controller.card_hz(), CRYSTAL_HZ)

    def test_an_unknown_filesystem_keeps_the_fast_card_clock(self):
        session, machine, card, disk, host = self.storage_card()
        counts = self.space_calls(session)
        self.configure(session, host)
        disk.write(0, unknown_sector())
        reads = self.watch_reads(machine, card)
        scsi = ScsiHost(machine, host)
        start = machine.microseconds()
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertEqual(machine.run(until=lambda: len(counts.since(start)) >= 2,
                                     until_ms=machine.milliseconds() + 5000), "condition met")
        self.assertEqual(counts.since(start)[1]["result"], SPACE_UNKNOWN)
        self.assertEqual([read[:2] for read in reads], [(0, 1)])
        self.assertGreater(reads[0][2], CRYSTAL_HZ)
        self.assert_host_reads(session, host, scsi, disk, 0)
        self.assertGreater(machine.sd_controller.card_hz(), CRYSTAL_HZ)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
