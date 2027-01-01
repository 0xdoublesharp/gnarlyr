import argparse
import importlib.util
import struct
import sys
import unittest
import wave
from dataclasses import replace
from io import BytesIO
from pathlib import Path

from bluetooth_fixture import BUDS, BUDS_ADDRESS, bluetooth_store

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / "tools"))

from identity import IDENTITY
from image_artifacts import module_elfs
import make_image

SKIP_EXIT_CODE = 77
BOOT_SETTLE_MS = 1500
BUTTON_MS = 150
MENU_DRAW_LIMIT_MS = 1000
FIRST_HOME_LIMIT_MS = 20000
DEAD_STORAGE_FRAME_LIMIT_MS = 60000
STORAGE_START_LIMIT = 18
HOME_LABEL = "Music"
MISSING_TEXT = "?"
CMD_IDLE = 0
CMD_EMMC_CONDITIONS = 1
CMD_SELECT = 7
CMD_READ = (17, 18)
ACMD_SD_CONDITIONS = 41
SETTLE_MS = 500
TOAST_SETTLE_MS = 2000
VOLUME_FEEDBACK_MS = 3000
NEO_WIDTH = 320
NEO_HEIGHT = 240
FNV_OFFSET = 2166136261
FNV_PRIME = 16777619


def fnv32(data):
    value = FNV_OFFSET
    for byte in data:
        value = ((value ^ byte) * FNV_PRIME) & 0xFFFFFFFF
    return value


class NeoBoot(unittest.TestCase):
    def boot_session(self, storage, volume=None):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.session import Session

        return Session(self.image, self.build / "platform/device/echo_device.elf",
                       module_elfs=module_elfs(self.build), volume=volume or Fat32Volume(),
                       board=replace(self.board, storage=storage))

    def run_to_home_menu(self, session, labels):
        machine = session.machine
        self.assertEqual(machine.run(until=lambda: HOME_LABEL in labels,
                                     until_ms=FIRST_HOME_LIMIT_MS), "condition met", labels[-8:])
        self.assertNotIn(MISSING_TEXT, labels)
        self.assertTrue(session.language_pack_reads("slot_1"))
        self.assertEqual(session.card.rejected, [])

    def test_minimum_brightness_drives_the_backlight_at_four_percent(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_image_harness import backlight_drive, settings_file

        volume = Fat32Volume.for_board(self.board)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b6=1), directory=IDENTITY.data_directory)
        session = self.boot_session(self.board.storage, volume)
        self.run_to_home_menu(session, session.collect_labels())
        session.machine.run(until_ms=session.machine.milliseconds() + SETTLE_MS)
        period, on = backlight_drive(session.machine)
        pclk = session.machine.pclk_hz()
        self.assertEqual(period, min(pclk, 48_000_000) // 4_800)
        self.assertEqual(on, period * 4 // 100)
        self.assertGreaterEqual(on * 1_000_000, pclk * 8)

    def test_every_kind_of_internal_storage_boots_to_home_with_text(self):
        from player_emulator.profiles import STORAGE_EMMC, STORAGE_EMMC_BYTES, STORAGE_SD_NAND

        for storage, unit in ((STORAGE_SD_NAND, 512), (STORAGE_EMMC_BYTES, 512), (STORAGE_EMMC, 1)):
            with self.subTest(storage=storage):
                session = self.boot_session(storage)
                labels = session.collect_labels()
                self.run_to_home_menu(session, labels)
                commands = [(index, argument) for _, index, argument in session.card.commands]
                sent = [index for index, _ in commands]
                on_sd = storage == STORAGE_SD_NAND
                self.assertEqual(sent.count(CMD_IDLE), 1 if on_sd else 2)
                self.assertEqual(CMD_EMMC_CONDITIONS in sent, not on_sd)
                self.assertEqual(ACMD_SD_CONDITIONS in sent, on_sd)
                table = session.layout["user_area"] * unit
                self.assertTrue({(index, table) for index in CMD_READ} & set(commands))
                self.assertFalse(session.machine.faults)
                self.assertFalse(session.machine.panics)
                self.assertFalse(session.machine.emmc_controller.overspeed)

    def test_dead_storage_gets_few_start_attempts_and_the_controls_stay_quick(self):
        from player_emulator.profiles import STORAGE_SILENT

        session = self.boot_session(STORAGE_SILENT)
        machine = session.machine
        labels = session.collect_labels()

        def starts():
            return [index for _, index, _ in session.card.commands].count(CMD_IDLE)

        self.assertEqual(machine.run(until=lambda: session.panel.lit_sweeps(),
                                     until_ms=DEAD_STORAGE_FRAME_LIMIT_MS), "condition met")
        self.assertGreater(starts(), 0)
        for name, act in (("dismiss", machine.press_neo_select), ("wheel", machine.rotate_wheel),
                          ("center", machine.press_neo_select), ("wheel", machine.rotate_wheel),
                          ("center", machine.press_neo_select)):
            with self.subTest(control=name):
                frame = session.panel.frame.copy()
                start = machine.milliseconds()
                if act == machine.rotate_wheel:
                    act(1, delay_ms=20, step_ms=5)
                else:
                    act(delay_ms=20, hold_ms=BUTTON_MS)
                self.assertEqual(machine.run(until=lambda: session.panel.frame != frame,
                                             until_ms=start + MENU_DRAW_LIMIT_MS), "condition met")
                machine.run(until_ms=start + MENU_DRAW_LIMIT_MS)
        self.assertLessEqual(starts(), STORAGE_START_LIMIT)
        self.assertNotIn(CMD_SELECT, [index for _, index, _ in session.card.commands])
        self.assertIn(MISSING_TEXT, labels)
        self.assertNotIn(HOME_LABEL, labels)
        self.assertFalse(machine.faults)
        self.assertFalse(machine.panics)

    def test_fosi_watchdog_handoff_reaches_home_and_rearms_the_normal_timeout(self):
        from player_emulator.fat_volume import Fat32Volume

        volume = Fat32Volume(sectors=40 * 2048 - self.board.partition_sectors,
                             sectors_per_cluster=1, label=IDENTITY.fosi_neo["stock_volume_label"],
                             boot_label="", fsinfo=True)
        session = self.boot_session(self.board.storage, volume)
        machine = session.machine
        # Fosi 1.6.2 requests its post-update reset at the shortest watchdog
        # period. Exercise entry with that counter still running.
        machine.watchdog.top = 0
        machine.watchdog_running = True
        machine.watchdog.last_kick = machine.cycles()
        labels = session.collect_labels()
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.run_to_home_menu(session, labels)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assertTrue(machine.watchdog_running)
        self.assertGreater(machine.watchdog.top, 0)
        self.assertGreater(machine.watchdog_kicks, 1)

    def test_fosi_first_install_boots_from_the_copy_inside_the_old_stock_headers(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.session import Session

        # Fosi 1.6.2 writes the second payload at 15 MiB. Its old 13 MiB header
        # and matching mirror survive on either side of the new copy.
        board = replace(self.board, slot_2_sectors=15 * 2048)
        volume = Fat32Volume(sectors=40 * 2048 - board.partition_sectors,
                             sectors_per_cluster=1, label=IDENTITY.fosi_neo["stock_volume_label"],
                             boot_label="", fsinfo=True)
        session = Session(self.image, self.build / "platform/device/echo_device.elf",
                          module_elfs=module_elfs(self.build), volume=volume, board=board)
        old = session.layout["slot_1"] + 13 * 2048
        header = bytearray(512)
        header[16:24] = b"Rockchip"
        struct.pack_into("<I8s", header, 0x1F4, 0xCB8000, b"RKnanoFW")
        session.disk.write(old, bytes(header))
        session.disk.write(old + 0xCB8000 // 512, bytes(header))

        # Force a real boot-time fallback instead of just checking header selection.
        session.damage_language_pack("slot_1")
        labels = session.collect_labels()
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertTrue(session.language_pack_reads("slot_2"))
        self.run_to_home_menu(session, labels)
        self.assertEqual(session.panel.painted_pixels(), NEO_WIDTH * NEO_HEIGHT)
        self.assertFalse(session.machine.panics or session.machine.faults)
        self.assertFalse([lba for _, lba, _ in session.card.writes
                          if lba < session.layout["user_area"]])

    def test_cold_boot_wheel_navigation_and_player_caps(self):
        from player_emulator.fat_volume import BACKUP_BOOT_SECTOR, Fat32Volume
        from player_emulator.session import Session, repack

        tag = "ca912345"

        def set_tag(data, base):
            start = base + make_image.BUILD_TAG_OFFSET
            data[start:start + make_image.TEXT_FIELD_SIZE] = make_image.text_field(tag, "build tag")

        identity = IDENTITY.fosi_neo
        elf = self.build / "platform/device/echo_device.elf"
        volume = Fat32Volume.for_board(self.board, label=identity["stock_volume_label"],
                                       boot_label="", fsinfo=True)
        image = repack(self.image, set_tag)
        session = Session(image, elf, module_elfs=module_elfs(self.build),
                          volume=volume, board=self.board)
        machine = session.machine
        panel = session.panel
        labels = session.collect_labels()
        machine.note("app_start")
        machine.note("app_start_slide")
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(machine.reached.get("app_start"), 1)
        commands = panel.init_commands()
        self.assertEqual([params for command, params in panel.groups if command == 0x36][-1], [0x00])
        turned = max(index for index, (command, _) in enumerate(panel.groups) if command == 0x36)
        drawn = sum(command == 0x2C for command, _ in panel.groups[:turned])
        self.assertEqual(sum(window.nonzero for window in panel.windows[:drawn]), 0)
        self.assertIn((0xB2, (0x05, 0x05, 0x00, 0x33, 0x33)), commands)
        self.assertIn((0xD0, (0xA4, 0xA1)), commands)
        self.assertEqual(panel.painted_pixels(), NEO_WIDTH * NEO_HEIGHT)
        self.assertEqual(panel.out_of_range, 0)
        self.assertGreater(panel.colors(), 8)
        self.assertTrue(machine.watchdog_running)
        self.run_to_home_menu(session, labels)
        start = session.layout["volume_start"]
        root = start + volume.cluster_lba(volume.root.first)
        label = identity["volume_label"].encode("ascii").ljust(11)
        self.assertEqual(session.disk.read_sector(root)[:11], label)
        for boot in (start, start + BACKUP_BOOT_SECTOR):
            self.assertEqual(session.disk.read_sector(boot)[71:82], bytes(11))

        self.assertEqual(machine.run(until_ms=machine.milliseconds() + BOOT_SETTLE_MS), "time limit")
        caps_path = f"/{IDENTITY.data_directory}/player_caps.bin"
        caps = session.fat().read(caps_path)
        self.assertIsNotNone(caps, caps_path)
        self.assertEqual(len(caps), 40)
        self.assertEqual(caps[:4], b"DSPL")
        self.assertEqual(caps[4], 1)
        self.assertEqual(caps[5], 4)
        self.assertEqual(caps[6], 3)
        width, height, flags = struct.unpack_from("<HHI", caps, 24)
        self.assertEqual((width, height), (NEO_WIDTH, NEO_HEIGHT))
        expected = (1 << 0) | (1 << 1) | (1 << 3) | (1 << 4) | (1 << 5) | (1 << 6) | (1 << 8)
        self.assertEqual(flags, expected)
        self.assertEqual((caps[32], caps[33]), (1, 1))
        self.assertEqual(struct.unpack_from("<I", caps, 36)[0], fnv32(caps[:36]))

        frame = panel.frame.copy()
        end = machine.rotate_wheel(1, delay_ms=20, step_ms=5)
        self.assertEqual(machine.run(
            until=lambda: panel.frame != frame and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        frame_next = panel.frame.copy()
        self.assertNotEqual(frame_next, frame)

        end = machine.rotate_wheel(-1, delay_ms=20, step_ms=5)
        self.assertEqual(machine.run(
            until=lambda: panel.frame != frame_next and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        frame_back = panel.frame.copy()
        self.assertNotEqual(frame_back, frame_next)

        slides = machine.reached.get("app_start_slide", 0)
        end = machine.press_neo_select(delay_ms=20, hold_ms=BUTTON_MS)
        self.assertEqual(machine.run(
            until=lambda: machine.reached.get("app_start_slide", 0) > slides
            and panel.frame != frame_back and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        frame_music = panel.frame.copy()
        self.assertNotEqual(frame_music, frame_back)

        slides = machine.reached.get("app_start_slide", 0)
        machine.press_key(150, delay_ms=20, hold_ms=140)
        end = machine.milliseconds() + 160
        machine.rotate_wheel(-1, delay_ms=70, step_ms=5)
        self.assertEqual(machine.run(
            until=lambda: machine.reached.get("app_start_slide", 0) > slides
            and panel.frame != frame_music and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + TOAST_SETTLE_MS), "time limit")
        frame_home_again = panel.frame.copy()
        self.assertNotEqual(frame_home_again, frame_music)

        machine.press_key(25, delay_ms=20, hold_ms=BUTTON_MS)
        end = machine.milliseconds() + 20 + BUTTON_MS
        self.assertEqual(machine.run(
            until=lambda: panel.frame != frame_home_again and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + SETTLE_MS), "time limit")
        frame_vol_up = panel.frame.copy()
        self.assertNotEqual(frame_vol_up, frame_home_again)

        machine.press_key(150, delay_ms=20, hold_ms=BUTTON_MS)
        end = machine.milliseconds() + 20 + BUTTON_MS
        self.assertEqual(machine.run(
            until=lambda: panel.frame != frame_vol_up and machine.milliseconds() >= end + 50,
            until_ms=machine.milliseconds() + MENU_DRAW_LIMIT_MS), "condition met")
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + VOLUME_FEEDBACK_MS), "time limit")
        self.assertEqual(panel.frame, frame_home_again)
        self.assertFalse(machine.faults)
        self.assertFalse(machine.panics)
        self.assertFalse(machine.emmc_controller.overspeed)
        runner = "native" if machine._native is not None else "Python"
        print(f"{self.board.name} ({runner}): 240x320 Home, wheel navigation, player_caps.bin OK; "
              f"{len(panel.lit_sweeps())} lit sweeps", flush=True)

    def playback_rig(self, *, bluetooth=False, prepare=None, damaged=()):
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
        volume = Fat32Volume()
        volume.add_file("Tone.wav", payload.getvalue())
        if bluetooth:
            volume.add_directory(IDENTITY.data_directory)
            volume.add_file("bluetooth.bin", bluetooth_store(True), None, IDENTITY.data_directory)
        devices = self.build / "platform/device"
        rig = Rig(session, self.image, devices / "echo_device.elf", devices / "echo_usb_overlay.elf",
                  board=self.board, volume=volume, module_elfs=module_elfs(self.build), prepare=prepare, boot=False)
        for slot in damaged:
            rig.session.change_module(slot, make_image.BLUETOOTH_MODULE_NUMBER, 600, lambda b: b ^ 1)
        rig.boot()
        return rig

    def test_wav_playback_uses_single_cs43198_and_wheel_navigation(self):
        from player_emulator.dac_hardware import DAC_LEFT_ADDRESS, DAC_RIGHT_ADDRESS

        rig = self.playback_rig()
        for slot in ("slot_1", "slot_2"):
            self.assertFalse(rig.session.module_reads(slot, make_image.BLUETOOTH_MODULE_NUMBER))
        self.assertFalse(rig.machine.bluetooth.powered)
        rig.open_songs()
        started = rig.play_song(1)
        rig.run_for(800)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertTrue(rig.audio.running)
        self.assertEqual(rig.audio.rate, 48000)
        self.assertEqual(rig.audio.underruns(started), [])
        self.assertEqual(rig.machine.faults, [])
        self.assertEqual(rig.machine.panics, [])
        addresses = {address for _, address, _, _ in rig.audio.dac_bus.writes}
        self.assertEqual(addresses, {DAC_RIGHT_ADDRESS})
        self.assertNotIn(DAC_LEFT_ADDRESS, addresses)
        writes = {(reg, val) for _, addr, reg, val in rig.audio.dac_bus.writes if addr == DAC_RIGHT_ADDRESS}
        self.assertIn((0x05000A, 0x07), writes)
        self.assertIn((0x05000B, 0x0F), writes)

    def test_pair_and_disconnect_from_the_bluetooth_menu(self):
        from player_emulator.bluetooth import Headphones

        def prepare(machine):
            machine.single_ended_plugged = False
            machine.bluetooth.headphones = Headphones(BUDS_ADDRESS, BUDS, discoverable=True)

        rig = self.playback_rig(prepare=prepare)
        radio = rig.machine.bluetooth
        self.assertFalse(radio.powered)
        rig.press("play")
        rig.press("back")
        rig.press("previous")
        rig.press("play")
        rig.press_many("next", 5)
        rig.press("play")
        rig.press("play")
        rig.press("play")
        rig.run_for(600)
        self.assertTrue(radio.powered)
        rig.press("next")
        rig.press("play")
        rig.run_for(1300)
        rig.press("next")
        rig.press("play")
        rig.run_for(4500)
        self.assertTrue(radio.connected)
        stored = rig.session.fat().read(f"/{IDENTITY.data_directory}/bluetooth.bin")
        self.assertEqual(stored[4:11], b"\x01" + BUDS_ADDRESS)
        rig.press("previous")
        rig.press("play")
        rig.run_for(1700)
        self.assertFalse(radio.connected)
        self.assertTrue(radio.powered)
        rig.press("previous")
        rig.press("play")
        rig.run_for(500)
        self.assertFalse(radio.powered)
        self.assertFalse(radio.clock_running())
        rig.press("play")
        rig.run_for(4500)
        self.assertTrue(radio.powered)
        self.assertTrue(radio.clock_running())
        self.assertTrue(radio.connected)
        self.assertEqual([], radio.gated_accesses)
        self.assertFalse(rig.machine.faults)
        self.assertFalse(rig.machine.panics)

    def test_bluetooth_routes_audio_without_driving_any_wheel_input(self):
        from player_emulator.bluetooth import Headphones
        from player_emulator.devices import GPIO_DATA, GPIO_DIRECTION

        wheel_outputs = []

        def prepare(machine):
            machine.single_ended_plugged = False
            machine.bluetooth.headphones = Headphones(BUDS_ADDRESS, BUDS, status_prefix=b"CQo")
            gpio = machine.gpio[2]
            write = gpio.write_word

            def monitor(offset, value):
                if offset == GPIO_DIRECTION and value & (7 << 12):
                    wheel_outputs.append(value)
                write(offset, value)

            gpio.write_word = monitor

        rig = self.playback_rig(bluetooth=True, prepare=prepare)
        machine = rig.machine
        radio = machine.bluetooth
        pins = machine.gpio[2].regs
        route = 1 << 1
        self.assertTrue(machine.grf.regs.get(0x14, 0) & (1 << 5))
        self.assertFalse(machine.grf.regs.get(0x54, 0) & (1 << 0))
        self.assertTrue(radio.powered)
        self.assertFalse(pins[GPIO_DATA] & route)
        rig.open_songs()
        rig.play_song(1)
        machine.run(until=lambda: radio.streaming, until_ms=machine.milliseconds() + 8000)
        self.assertTrue(radio.connected and radio.streaming)
        rig.run_for(400)
        self.assertTrue(pins[GPIO_DIRECTION] & pins[GPIO_DATA] & route)
        self.assertTrue(pins[GPIO_DIRECTION] & (1 << 8))
        self.assertFalse(pins[GPIO_DATA] & (1 << 8))
        self.assertTrue(rig.audio.running)
        rig.press("play")
        self.assertFalse(radio.streaming)
        self.assertFalse(pins[GPIO_DATA] & route)
        rig.press("play")
        self.assertTrue(radio.streaming)
        radio.walk_away()
        rig.run_for(3500)
        self.assertFalse(pins[GPIO_DATA] & route)
        self.assertEqual(wheel_outputs, [])
        self.assertFalse(machine.faults)
        self.assertFalse(machine.panics)

    def test_damaged_radio_module_uses_the_other_slot_or_keeps_wired_playback(self):
        slots = ("slot_1", "slot_2")
        for damaged in (slots[:1], slots):
            with self.subTest(damaged=damaged):
                rig = self.playback_rig(bluetooth=True, damaged=damaged)
                for slot in slots:
                    self.assertTrue(rig.session.module_reads(slot, make_image.BLUETOOTH_MODULE_NUMBER))
                self.assertEqual(rig.machine.bluetooth.powered, len(damaged) == 1)
                if len(damaged) == 2:
                    rig.open_songs()
                    started = rig.play_song(1)
                    rig.run_for(800)
                    self.assertIsNotNone(rig.first_audio_after(started))
                    self.assertTrue(rig.audio.running)
                    self.assertFalse(rig.machine.bluetooth.power_ups)
                self.assertFalse(rig.machine.faults)
                self.assertFalse(rig.machine.panics)


def parse_args(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("cases", nargs="*", help="test names to run instead of all of them")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    if importlib.util.find_spec("unicorn") is None:
        print("unicorn is not installed", file=sys.stderr)
        return SKIP_EXIT_CODE
    from player_emulator.profiles import FOSI_NEO

    NeoBoot.board = FOSI_NEO
    NeoBoot.build = args.build.resolve()
    NeoBoot.image = (NeoBoot.build / IDENTITY.fosi_neo["update_file"]).read_bytes()
    loader = unittest.defaultTestLoader
    suite = (loader.loadTestsFromNames(args.cases, NeoBoot) if args.cases
             else loader.loadTestsFromTestCase(NeoBoot))
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
