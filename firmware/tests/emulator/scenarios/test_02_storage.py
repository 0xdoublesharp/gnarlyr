import json
import sys
import struct
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import player_image_harness as image_tests

from player_image_harness import (
    SETTINGS_LIBRARY_ROWS_UP,
    LIBRARY_EJECT_ROWS_UP,
    PlayerImageHarness,
    main,
    PROJECT,
    SCAN_RECORD_POLL_MS,
)


class PlayerImageTest(PlayerImageHarness):
    def test_a_card_inserted_after_boot_is_initialized_and_removed_without_writes(self):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=Fat32Volume(), module_elfs=self.module_elfs)
        disk = SparseDisk(1024 * 1024)
        Fat32Volume().write_to(disk, 0)
        card = SdCard(disk, rig.machine)
        starts = rig.machine.trace("app_start_after_storage")
        rig.machine.sd_controller.card = card
        rig.machine.card_present = True
        rig.machine.run(until=lambda: bool(starts))
        rig.settle()
        self.assertTrue(any(index == 41 for _, index, _ in card.commands))
        self.assertTrue(card.reads)
        starts.clear()
        writes = len(card.writes)
        rig.machine.card_present = False
        rig.machine.sd_controller.card = None
        rig.machine.run(until=lambda: bool(starts))
        rig.settle()
        self.assertEqual(writes, len(card.writes))
        self.assert_healthy(rig.session)

    def test_a_card_left_stuck_by_a_warm_restart_starts_after_a_power_cycle(self):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        disk = SparseDisk(1024 * 1024)
        Fat32Volume().write_to(disk, 0)
        cards = []

        def prepare(machine):
            card = SdCard(disk, machine)
            card.stuck = True
            cards.append(card)
            machine.sd_controller.card = card
            machine.card_present = True

        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=Fat32Volume(), module_elfs=self.module_elfs, prepare=prepare)
        rig.settle()
        card = cards[0]
        self.assertFalse(card.stuck)
        self.assertGreaterEqual(card.power_cycles, 1)
        self.assertTrue(any(index == 41 for _, index, _ in card.commands))
        self.assertTrue(card.reads)
        self.assert_healthy(rig.session)

    def test_eject_keeps_the_card_idle_until_physical_reinsertion(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        slot = self.with_card()
        cards = slot.cards
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=Fat32Volume(), module_elfs=self.module_elfs, prepare=slot.insert)
        notices = rig.machine.collect_notices()
        starts = rig.machine.trace("app_start_after_storage")
        waits = rig.machine.trace("board_wait_for_key")
        limit = self.session_module.FRAME_LIMIT_MS
        rig.press("previous")
        rig.press("play")
        rig.press_many("previous", SETTINGS_LIBRARY_ROWS_UP)
        rig.press("play")
        rig.press_many("previous", LIBRARY_EJECT_ROWS_UP)
        rig.press("play")
        self.assertEqual(
            rig.machine.run(until=lambda: bool(waits),
                            until_ms=rig.machine.milliseconds() + limit),
            "condition met")
        rig.press("play")
        self.assertIn(("Eject card", "Safe to remove card"), notices)
        before = len(cards[0].commands)
        cycles_before = cards[0].power_cycles
        reads_before = len(cards[0].reads)
        rig.run_for(1000)
        self.assertEqual(before, len(cards[0].commands))
        starts.clear()
        rig.machine.card_present = False
        rig.run_for(10)
        rig.machine.card_present = True
        rig.run_for(100)
        self.assertEqual(starts, [])
        self.assertEqual(before, len(cards[0].commands))
        rig.machine.card_present = False
        self.assertEqual(
            rig.machine.run(until=lambda: bool(starts),
                            until_ms=rig.machine.milliseconds() + limit),
            "condition met")
        rig.settle()
        self.assertEqual(before, len(cards[0].commands))
        starts.clear()
        rig.machine.card_present = True
        self.assertEqual(
            rig.machine.run(until=lambda: bool(starts),
                            until_ms=rig.machine.milliseconds() + limit),
            "condition met")
        rig.settle()
        self.assertGreater(len(cards[0].commands), before)
        self.assertGreater(cards[0].power_cycles, cycles_before)
        self.assertTrue(any(index == 41 for _, index, _ in cards[0].commands[before:]))
        self.assertGreater(len(cards[0].reads), reads_before)
        self.assert_healthy(rig.session)

    def test_a_256_gb_card_with_fat32_in_the_last_mbr_slot_indexes_music(self):
        self.check_256_gb_fat32(3, 0x0C, 2048, 128)

    def test_a_256_gb_card_with_one_primary_fat32_partition_indexes_music(self):
        self.check_256_gb_fat32(0, 0x0B, 8192, 64)
        self.check_256_gb_fat32(0, 0x0C, 2048, 128)

    def check_256_gb_fat32(self, slot, partition_type, start, sectors_per_cluster):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_reader import FatReader
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume(megabytes=244139, sectors_per_cluster=sectors_per_cluster,
                             fsinfo=True)
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        volume.add_file("TRACK01.MP3", track)
        disk = SparseDisk(start + volume.sector_count)
        volume.write_to(disk, start)
        mbr = bytearray(512)
        struct.pack_into("<4xB3xII", mbr, 446 + slot * 16, partition_type, start,
                         volume.sector_count)
        struct.pack_into("<H", mbr, 510, 0xAA55)
        disk.write(0, mbr)
        session = self.session(volume=Fat32Volume())
        session.machine.sd_controller.card = SdCard(disk, session.machine)
        session.machine.card_present = True
        session.machine.stop_at("hal_system_return_scratch")
        reason = session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")
        reader = FatReader(disk, start)
        library = reader.read("/" + image_tests.IDENTITY.data_directory + "/library.db")
        self.assertIsNotNone(library)
        self.assertEqual(struct.unpack_from("<I", library, 12)[0], 1)
        self.assertEqual(reader.read("/TRACK01.MP3"), track)
        self.assertEqual(disk.read(0, 1), mbr)
        self.assert_healthy(session)

    def test_without_an_sd_card_music_on_the_internal_volume_is_scanned(self):
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        session = self.session(files=[("TRACK01.MP3", track, None)])
        session.machine.stop_at("hal_system_return_scratch")
        reason = session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")
        self.assertEqual(self.built_library_tracks(session), 1)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        self.assertEqual(session.read_file("TRACK01.MP3", len(track)), track)

    def test_the_scan_record_names_the_version_and_the_build_tag(self):
        from player_emulator.modules import ModuleWatch
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        session = self.session(files=[("TRACK01.MP3", track, None)])
        machine = session.machine
        watch = ModuleWatch(session)
        number, _ = self.module(machine, "trial")
        deadline = self.session_module.FRAME_LIMIT_MS
        while self.recorded_version(session) is None and machine.milliseconds() < deadline:
            machine.run(until_ms=machine.milliseconds() + SCAN_RECORD_POLL_MS)
        version = json.loads((PROJECT / "identity.json").read_text())["version"]
        build_tag = self.image[0x30:0x38].rstrip(b"\0").decode("ascii")
        self.assertEqual(self.recorded_version(session), f"{version}-{build_tag}")
        self.assertGreaterEqual(self.recorded_entries(session), 1)
        self.assertEqual({call["loaded"] for call in watch.loads() if call["module"] == number}, {True})
        self.assert_healthy(session)
        print("\n[music walk after the first scan] " + watch.describe(watch.loads()[0]))

    def test_arm_rescan_keeps_legacy_half_millisecond_durations(self):
        def wave(frames):
            pcm = bytes(frames * 2)
            return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                               16, 1, 1, 48000, 96000, 2, 16, b"data", len(pcm)) + pcm
        files = [("EVEN.WAV", wave(24024), None), ("ODD.WAV", wave(24072), None),
                 ("WHOLE.WAV", wave(48000), None)]
        session = self.session(files=files)
        session.machine.stop_at("hal_system_return_scratch")
        self.assertEqual(session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS),
                         "reached hal_system_return_scratch")
        self.assertEqual(session.machine.core_hz, 200_000_000)
        database = session.fat().read("/" + image_tests.IDENTITY.data_directory + "/library.db")
        offset, count = struct.unpack_from("<II", database, 8)
        self.assertEqual(count, 3)
        durations = [struct.unpack_from("<I", database, offset + index * 32 + 16)[0]
                     for index in range(count)]
        self.assertEqual(sorted(durations), [500, 501, 1000])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_a_full_root_directory_and_fragmented_space_boots_scans_and_opens_library(self):
        from player_emulator.fat_volume import END_OF_CHAIN, FAT_COUNT, RESERVED_SECTORS, Fat32Volume
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        volume = Fat32Volume(megabytes=300, sectors_per_cluster=8, fsinfo=True)
        for index in range(127):
            volume.add_file("R%03d.BIN" % index, b"")
        volume.add_file("TRACK01.MP3", track)
        volume.assign()
        self.assertEqual(volume.directory_span(volume.root), 1)
        self.assertEqual(volume.entry_count(volume.root), 128)

        def fragment(session):
            start = session.layout["volume_start"]
            first_free = 2 + volume.used_clusters
            step = 512
            markers = range(first_free + step, volume.cluster_count + 2, step)
            for cluster in markers:
                sector_index = cluster // 128
                within = (cluster % 128) * 4
                for copy in range(FAT_COUNT):
                    lba = start + RESERVED_SECTORS + copy * volume.fat_sectors + sector_index
                    raw = bytearray(session.disk.read(lba, 1))
                    struct.pack_into("<I", raw, within, END_OF_CHAIN)
                    session.disk.write(lba, bytes(raw))

        session = self.session(volume=volume, checkpoint=fragment)
        machine = session.machine
        machine.note("hal_system_return_scratch")
        reason = machine.run(until=lambda: "hal_system_return_scratch" in machine.reached,
                             until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "condition met")
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(self.built_library_tracks(session), 1)
        reader = session.fat()
        library_path = "/" + image_tests.IDENTITY.data_directory + "/library.db"
        found = reader.find(library_path)
        self.assertIsNotNone(found)
        lib_chain = reader.chain(found[1])
        self.assertTrue(any(second != first + 1 for first, second in zip(lib_chain, lib_chain[1:])))
        self.assertGreaterEqual(len(reader.chain(volume.root.first)), 2)
        self.press(machine, image_tests.KEY_PLAY)
        for _ in range(image_tests.MUSIC_ALBUMS_ROW):
            self.press(machine, image_tests.KEY_NEXT)
        self.press(machine, image_tests.KEY_PLAY)
        self.assertEqual(session.read_file("TRACK01.MP3", len(track)), track)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def start_card_playback(self, album_count, high_speed=False):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from player_emulator.real_volume import real_volume
        card_volume = real_volume(playable=True, album_count=album_count)
        disk = SparseDisk(card_volume.sector_count)
        card_volume.write_to(disk, 0)
        cards = []

        def prepare(machine):
            card = SdCard(disk, machine)
            card.high_speed = high_speed
            cards.append(card)
            machine.sd_controller.card = card
            machine.card_present = True
            machine.note("hal_system_return_scratch")

        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=Fat32Volume(), module_elfs=self.module_elfs, prepare=prepare)
        self.assertEqual(
            rig.machine.run(until=lambda: "hal_system_return_scratch" in rig.machine.reached,
                            until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        rig.settle()
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1500)
        self.assertTrue(rig.audio.audible)
        return rig, cards[0]

    def test_an_unresponsive_card_stops_playback_without_stalling(self):
        rig, card = self.start_card_playback(album_count=2)
        cycles_before = card.power_cycles
        original_read = card.read_blocks

        def drop_data(index, argument, count):
            if index in (17, 18):
                return b""
            return original_read(index, argument, count)

        card.read_blocks = drop_data
        rig.run_for(15000)
        self.assert_healthy(rig.session)
        self.assertGreaterEqual(card.power_cycles, cycles_before + 1)
        self.assertLessEqual(card.power_cycles, cycles_before + 4)

    def test_a_wedged_card_recovers_after_power_cycle_at_crystal_clock(self):
        from player_emulator.emmc import CRU_MMC_DIVIDERS, CRYSTAL_SOURCE
        rig, card = self.start_card_playback(album_count=2, high_speed=True)
        machine = rig.machine
        self.assertNotEqual(machine.cru.regs.get(CRU_MMC_DIVIDERS, 0) & 0xFF, CRYSTAL_SOURCE)
        cycles_before = card.power_cycles
        reads_before = len(card.reads)
        original_read = card.read_blocks

        def wedge_until_power_cycle(index, argument, count):
            if index in (17, 18) and card.power_cycles == cycles_before:
                return b""
            return original_read(index, argument, count)

        card.read_blocks = wedge_until_power_cycle
        rig.run_for(2500)
        self.assertEqual(card.power_cycles, cycles_before + 1)
        self.assertEqual(machine.cru.regs.get(CRU_MMC_DIVIDERS, 0) & 0xFF, CRYSTAL_SOURCE)
        self.assertGreater(len(card.reads), reads_before)
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
