import argparse
import importlib.util
import re
import struct
import sys
import unittest
import wave
from io import BytesIO
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / "tools"))

from identity import IDENTITY
from image_artifacts import module_elfs

SKIP_EXIT_CODE = 77
BOOT_SETTLE_MS = 1500
BUTTON_MS = 150
MENU_DRAW_LIMIT_MS = 1000


class MiniBoot(unittest.TestCase):
    def test_both_panel_variants_boot_with_internal_storage(self):
        from player_emulator.panel import MINI_PANEL_ID_A, MINI_PANEL_ID_B

        identity = IDENTITY.mini if self.board.sd_nand else IDENTITY.mini_8gb
        for panel_id, system_mib, signature, old_label, expected_label in (
            (MINI_PANEL_ID_A, self.board.system_mib, (0xDF, (0x5A, 0x69, 2, 1)),
             identity["stock_volume_label"], identity["volume_label"]),
            (MINI_PANEL_ID_B, 60 if not self.board.sd_nand else self.board.system_mib,
             (0xA4, (0x44, 0x44)), "MY PLAYER", "MY PLAYER"),
        ):
            with self.subTest(panel=hex(panel_id), firmware_mib=system_mib):
                self.check_boot(panel_id, system_mib, signature, old_label, expected_label)

    def check_boot(self, panel_id, system_mib, signature, old_label, expected_label):
        from player_emulator.fat_volume import BACKUP_BOOT_SECTOR, Fat32Volume
        from player_emulator.machine import PLAY_KEY_ADC
        from player_emulator.panel import MINI_HEIGHT, MINI_WIDTH
        from player_emulator.session import Session

        elf = self.build / "platform/device/echo_device.elf"
        volume = Fat32Volume(megabytes=self.board.volume_mib(system_mib), label=old_label)
        session = Session(self.image, elf, module_elfs=module_elfs(self.build),
                          volume=volume, board=self.board, panel_id=panel_id, system_mib=system_mib)
        machine = session.machine
        panel = session.panel
        notices = machine.collect_notices()
        labels = session.collect_labels()
        machine.note("app_start")
        machine.note("app_start_slide")
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(machine.reached.get("app_start"), 1)
        progress = [text for title, text in notices if title == "Preparing storage"]
        self.assertTrue(progress and all(re.fullmatch(r"File \d+ of \d+", text) for text in progress),
                        progress)
        self.assertIn(signature, panel.init_commands())
        self.assertEqual(panel.painted_pixels(), MINI_WIDTH * MINI_HEIGHT)
        self.assertEqual(panel.out_of_range, 0)
        self.assertGreater(panel.colors(), 8)
        self.assertTrue(machine.watchdog_running)
        self.check_storage(session)
        self.check_descriptors(session)
        start = session.layout["volume_start"]
        root = start + volume.cluster_lba(volume.root.first)
        label = expected_label.encode("ascii").ljust(11)
        self.assertEqual(session.disk.read_sector(root)[:11], label)
        for boot in (start, start + BACKUP_BOOT_SECTOR):
            self.assertEqual(session.disk.read_sector(boot)[71:82], label)

        self.assertEqual(machine.run(until_ms=machine.milliseconds() + BOOT_SETTLE_MS), "time limit")
        frame = panel.frame.copy()
        slides = machine.reached.get("app_start_slide", 0)
        machine.press_key(PLAY_KEY_ADC, hold_ms=BUTTON_MS)
        self.assertEqual(machine.run(
            until=lambda: machine.reached.get("app_start_slide", 0) > slides
            and panel.frame != frame,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        self.assertIn("Music", labels)
        self.assertNotIn("?", labels)
        self.assertEqual(session.card.rejected, [])
        self.assertFalse(machine.faults)
        self.assertFalse(machine.panics)
        self.assertFalse(machine.emmc_controller.overspeed)
        runner = "native" if machine._native is not None else "Python"
        print(f"{self.board.name} panel {panel_id:#010x} ({runner}): rendered Home and opened a menu; "
              f"{len(session.card.reads)} internal reads, {len(panel.lit_sweeps())} lit sweeps",
              flush=True)

    def check_descriptors(self, session):
        fat = session.fat()
        folder = f"/{IDENTITY.data_directory}"
        build = fat.read(f"{folder}/languages.bin")[16:32]
        for name in ("player_caps.bin", "button_caps.bin", "disc_caps.bin"):
            record = fat.read(f"{folder}/{name}")
            self.assertIsNotNone(record, name)
            self.assertEqual(record[8:24], build, name)

    def check_storage(self, session):
        from player_emulator.emmc import IDB_FIRST, SECTOR, SECTORS_PER_MIB

        self.assertEqual(session.disk.sector_count, self.board.capacity_mib * SECTORS_PER_MIB)
        first = session.layout["volume_start"]
        root = first + session.volume.cluster_lba(2)
        reads = [(lba, lba + count) for _, lba, count in session.card.reads]
        for sector in (IDB_FIRST, session.layout["slot_1"], first, root):
            self.assertTrue(any(start <= sector < end for start, end in reads), hex(sector))
        commands = {(index, argument) for _, index, argument in session.card.commands}
        protocol = {index for index, _ in commands}
        if self.board.sd_nand:
            self.assertIn(41, protocol)
            self.assertIn((16, SECTOR), commands)
            self.assertNotIn(1, protocol)
        else:
            self.assertIn(1, protocol)
            self.assertIn(8, protocol)
            self.assertNotIn(41, protocol)
        address = first * SECTOR if self.board.sd_nand else first
        self.assertTrue({(17, address), (18, address)} & commands)

    def test_buttons_keep_the_backlight_clock_steady_at_dim_levels(self):
        for level, percent in ((1, 4), (2, 10)):
            with self.subTest(level=level):
                self.check_dim_backlight(level, percent)

    def check_dim_backlight(self, level, percent):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.session import Session
        from player_image_harness import KEY_NEXT, STARTUP_WORK_MS, backlight_drive, settings_file

        volume = Fat32Volume(megabytes=self.board.volume_mib(self.board.system_mib))
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b6=level), directory=IDENTITY.data_directory)
        session = Session(self.image, self.build / "platform/device/echo_device.elf",
                          module_elfs=module_elfs(self.build), volume=volume, board=self.board)
        machine = session.machine
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        frames = len(machine.panel.groups)
        coast = len(machine.coast_log)
        pwm = len(machine.pwm_log)
        period, on = backlight_drive(machine)
        self.assertGreaterEqual(on * 1_000_000, machine.pclk_hz() * 20)
        self.assertEqual(period, min(machine.pclk_hz(), 48_000_000) // 1_920)
        self.assertEqual(on, period * percent // 100)
        for _ in range(3):
            machine.press_key(KEY_NEXT, hold_ms=BUTTON_MS)
            machine.run(until_ms=machine.milliseconds() + BOOT_SETTLE_MS)
        self.assertGreater(len(machine.panel.groups), frames)
        self.assertEqual(machine.coast_log[coast:], [])
        self.assertEqual(machine.pwm_log[pwm:], [])
        self.assertEqual(machine.pclk_hz(), 48_000_000)
        self.assertFalse(machine.faults)
        self.assertFalse(machine.panics)

    def test_wav_playback_from_internal_storage(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from player_emulator import session

        rate = 48000
        tone = struct.pack("<hh", 4000, -4000) * 24 + struct.pack("<hh", -4000, 4000) * 24
        payload = BytesIO()
        with wave.open(payload, "wb") as output:
            output.setnchannels(2)
            output.setsampwidth(2)
            output.setframerate(rate)
            output.writeframes(tone * (rate * 12 // 48))
        volume = Fat32Volume(megabytes=205, sectors_per_cluster=4)
        volume.add_file("Tone.wav", payload.getvalue())
        devices = self.build / "platform/device"
        rig = Rig(session, self.image, devices / "echo_device.elf", devices / "echo_usb_overlay.elf",
                  board=self.board, volume=volume, module_elfs=module_elfs(self.build))
        rig.open_songs()
        started = rig.play_song(1)
        rig.run_for(800)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertTrue(rig.audio.running)
        self.assertEqual(rig.audio.rate, rate)
        self.assertEqual(rig.audio.underruns(started), [])
        self.assertEqual(rig.machine.faults, [])
        self.assertEqual(rig.machine.panics, [])


def main():
    parser = argparse.ArgumentParser(description="Boot a compiled Echo Mini image in Unicorn.")
    parser.add_argument("--board", choices=("mini-512", "mini-8gb"), required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    if importlib.util.find_spec("unicorn") is None:
        print("SKIP: unicorn is not installed")
        return SKIP_EXIT_CODE
    from player_emulator.profiles import BOARDS

    identity = IDENTITY.mini if args.board == "mini-512" else IDENTITY.mini_8gb
    MiniBoot.build = args.build.resolve()
    MiniBoot.board = BOARDS[args.board]
    MiniBoot.image = (MiniBoot.build / identity["update_file"]).read_bytes()
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(MiniBoot)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
