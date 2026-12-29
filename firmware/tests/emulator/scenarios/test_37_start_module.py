import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import player_image_harness as image_tests

from player_image_harness import (DAC_MENU_HEADPHONES_ROW, MUSIC_PLAYLISTS_ROW, PlayerImageHarness,
                                  main)
from test_16_extension import headphone_bank
from test_23_hide_delete import short_wav
from test_33_combined_library import host_rewrites_internal_entry

START_MODULE = 15
PROFILE_CEILING = 18
NOTE_NAME = "NOTE.TXT"
NOTE_ENTRY = b"NOTE    TXT"
HEADPHONES = "/" + image_tests.IDENTITY.data_directory + "/headphones.bin"
SAVED_VOLUME = 5
FAVORITES = "Favorite Tracks"
SET_AGAIN_BEFORE_USE = {"app_headphones"}
WORD = 4


def profile_file():
    broken = bytearray(headphone_bank(2, 6, 24))
    broken[28 + 40] ^= 1
    return headphone_bank(1, 12, PROFILE_CEILING) + bytes(broken)


def saved_settings():
    return image_tests.settings_file(0, 4096, b13=SAVED_VOLUME)


class PlayerImageTest(PlayerImageHarness):
    def settings_volume(self):
        volume = self.profile_volume()
        volume.add_file("settings.bin", saved_settings(), None,
                        image_tests.IDENTITY.data_directory)
        return volume

    def profile_volume(self):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_file(NOTE_NAME, b"note\n")
        volume.add_directory(image_tests.IDENTITY.data_directory)
        volume.add_file("headphones.bin", profile_file(), None, image_tests.IDENTITY.data_directory)
        return volume

    def watch(self, session):
        from player_emulator.modules import ModuleWatch
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
        machine = session.machine
        applied = []
        machine.hook_symbol("hal_audio_set_headphones", lambda: applied.append(
            (machine.reg(UC_ARM_REG_R0), machine.reg(UC_ARM_REG_R1),
             machine.reg(UC_ARM_REG_R2) & 255)))
        return applied, ModuleWatch(session)

    def before_splash(self, session):
        applied, watch = self.watch(session)
        session.machine.stop_at("app_show_splash")
        self.assertEqual("reached app_show_splash", session.run_until_reset())
        return applied, watch

    def started(self, session):
        applied, watch = self.watch(session)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        session.machine.run(until_ms=session.machine.milliseconds() + image_tests.STARTUP_WORK_MS)
        return applied, watch

    def start_loads(self, watch):
        return [call for call in watch.loads() if call["module"] == START_MODULE]

    def assert_profile_applied(self, applied):
        left, right, ceiling = applied[-1]
        self.assertTrue(0 < left < right < 65536, applied)
        self.assertEqual(PROFILE_CEILING, ceiling, applied)

    def variables_left_pointing_into_the_start_module(self, machine):
        """For every time another module replaces the start module: the always loaded variables
        that point into it at that moment, and so into the other module from then on."""
        from unicorn.arm_const import UC_ARM_REG_R0
        from player_emulator.modules import SLOT_FIRST
        loaded, left = [0], []
        first, last = (machine.symbols[name] for name in ("device_bss_start", "device_bss_end"))

        def loading():
            if loaded[-1] == START_MODULE != machine.reg(UC_ARM_REG_R0):
                size = int.from_bytes(machine.read_memory(SLOT_FIRST + WORD, WORD), "little")
                words = struct.iter_unpack("<I", machine.read_memory(first, last - first))
                left.append({machine.symbol_at(first + index * WORD).split("+")[0]
                             for index, (value,) in enumerate(words)
                             if SLOT_FIRST <= value < SLOT_FIRST + size})
            loaded.append(machine.reg(UC_ARM_REG_R0))

        machine.hook_symbol("hal_system_load_module", loading)
        return left

    def test_no_variable_points_into_the_start_module_when_another_module_replaces_it(self):
        left = []
        rig = self.playback_rig(prepare=lambda machine: left.append(
            self.variables_left_pointing_into_the_start_module(machine)))
        rig.open_songs()
        self.assertEqual(SET_AGAIN_BEFORE_USE, set().union(*left[0]))
        self.assert_healthy(rig.session)

    def test_the_favorites_playlist_keeps_its_name_when_other_modules_replace_the_start_module(self):
        from player_emulator.modules import ModuleWatch
        rig = self.playback_rig(files=(("A.wav", short_wav()), ("B.wav", short_wav()),
                                       (FAVORITES + ".m3u", b"#EXTM3U\nB.wav\n")))
        watch = ModuleWatch(rig.session)
        self.open_settings(rig.machine)
        rig.press("back")
        self.assertTrue(watch.loads())
        labels = rig.session.collect_labels()
        rig.press("next")
        rig.press("play")
        rig.press_many("next", MUSIC_PLAYLISTS_ROW)
        rig.press("play")
        self.assertIn(FAVORITES, labels)
        self.assert_healthy(rig.session)

    def test_a_cold_start_loads_the_headphone_profile_from_the_start_module_once_per_start(self):
        session = self.session(volume=self.profile_volume())
        starts = session.machine.trace("headphone_store_load")
        applied, watch = self.before_splash(session)
        self.assertEqual(1, len(starts))
        self.assert_profile_applied(applied)
        loads = self.start_loads(watch)
        self.assertEqual(len(starts), len(loads), [watch.describe(call) for call in watch.loads()])
        self.assertTrue(all(call["loaded"] for call in loads))
        print(json.dumps({"start_module_loads": [watch.describe(call) for call in loads],
                          "first_load_us": loads[0]["us"], "bytes": loads[0]["sectors"] * 512}))
        self.assertEqual(session.fat().read(HEADPHONES), profile_file())
        self.assert_healthy(session)

    def test_a_restart_by_the_firmware_loads_the_profile_again(self):
        from unicorn.arm_const import UC_ARM_REG_PC
        session = self.session(volume=self.profile_volume())
        machine = session.machine
        machine.hook_symbol("app_show_splash", lambda: machine.uc.reg_write(
            UC_ARM_REG_PC, machine.symbols["board_restart"] | 1))
        self.assertEqual(session.run_until_reset(), "system reset requested")
        warm = session.reboot()
        applied, watch = self.started(warm)
        self.assert_profile_applied(applied)
        self.assertEqual([], [call for call in self.start_loads(watch) if not call["loaded"]])
        self.assert_healthy(warm)

    def test_a_usb_session_that_changes_storage_loads_the_profile_again(self):
        session = self.session(volume=self.profile_volume())
        applied, watch = self.started(session)
        self.assert_profile_applied(applied)
        starts = session.machine.trace("app_start_after_storage")
        before, loads_before = len(applied), len(self.start_loads(watch))
        host_rewrites_internal_entry(self, session, NOTE_ENTRY, changed=True)
        session.machine.run(until_ms=session.machine.milliseconds() + image_tests.STARTUP_WORK_MS)
        self.assertTrue(starts)
        self.assertGreater(len(applied), before)
        self.assert_profile_applied(applied)
        self.assertGreater(len(self.start_loads(watch)), loads_before)
        self.assert_healthy(session)

    def test_a_damaged_first_copy_loads_the_profile_from_the_second(self):
        session = self.session(volume=self.profile_volume())
        session.change_module("slot_1", START_MODULE, 600, lambda byte: byte ^ 0xFF)
        applied, _ = self.started(session)
        self.assert_profile_applied(applied)
        self.assertTrue(session.module_reads("slot_2", START_MODULE))
        self.assertEqual(session.fat().read(HEADPHONES), profile_file())
        self.assert_healthy(session)

    def test_without_an_intact_start_module_the_saved_ceiling_cannot_be_bypassed(self):
        session = self.session(volume=self.profile_volume())
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, START_MODULE, 600, lambda byte: byte ^ 0xFF)
        machine = session.machine
        wrappers = [machine.trace(name) for name in
                    ("headphone_store_load", "settings_store_read", "player_restore",
                     "favorites_store_read", "spoken_store_read")]
        applied, watch = self.started(session)
        self.assertTrue(applied)
        self.assertEqual(0, applied[-1][2], applied)
        failed = [call for call in self.start_loads(watch) if not call["loaded"]]
        self.assertTrue(all(wrappers))
        self.assertEqual(1, len(failed), failed)
        for slot in ("slot_1", "slot_2"):
            self.assertTrue(session.module_reads(slot, START_MODULE))
        settled = len(watch.loads())
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(settled, len(watch.loads()))
        self.open_settings(machine)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        self.assertEqual(session.fat().read(HEADPHONES), profile_file())
        self.assert_healthy(session)

    def test_settings_are_read_through_the_start_module_that_loads_the_headphones(self):
        session = self.session(volume=self.settings_volume())
        reads = session.machine.trace("settings_store_read")
        starts = session.machine.trace("headphone_store_load")
        _, watch = self.before_splash(session)
        self.assertEqual(1, len(starts))
        self.assertEqual(len(starts), len(reads))
        self.assertEqual(len(starts), len(self.start_loads(watch)),
                         [watch.describe(call) for call in watch.loads()])
        self.assertEqual(SAVED_VOLUME, session.machine.read_memory(
            session.machine.symbols["volume_level"], 1)[0])
        self.assert_healthy(session)

    def test_the_session_favorites_and_positions_are_read_through_the_same_start_module_load(self):
        session = self.session(volume=self.settings_volume())
        machine = session.machine
        starts = machine.trace("headphone_store_load")
        reads = [machine.trace(name) for name in
                 ("player_restore", "favorites_store_read", "spoken_store_read")]
        _, watch = self.before_splash(session)
        self.assertEqual(1, len(starts))
        for calls in reads:
            self.assertEqual(len(starts), len(calls))
        self.assertEqual(len(starts), len(self.start_loads(watch)),
                         [watch.describe(call) for call in watch.loads()])
        self.assert_healthy(session)

    def test_without_an_intact_start_module_the_saved_settings_are_never_overwritten(self):
        session = self.session(volume=self.settings_volume())
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, START_MODULE, 600, lambda byte: byte ^ 0xFF)
        machine = session.machine
        self.started(session)
        self.open_settings(machine)
        self.hold_power(machine)
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 8000),
                         "firmware reached hal_power_off")
        self.assertEqual(saved_settings(), session.fat().read(image_tests.SETTINGS_PATH))

    def test_without_an_intact_start_module_playback_cannot_replace_the_saved_session(self):
        rig = self.playback_rig()
        # Acknowledge the guide on the healthy boot before testing a damaged restart.
        self.wait_for_welcome(rig.session)
        rig.settle()
        rig.press("back")
        rig.press("play")
        rig.press_many("next", image_tests.MUSIC_ARTISTS_ROW)
        rig.press("play")
        rig.press("play", hold=800)
        rig.press("play")
        rig.run_for(1500)
        rig.press("play")
        directory = "/" + image_tests.IDENTITY.data_directory
        paths = [directory + "/session.bin", directory + "/order.bin"]
        saved = [rig.session.fat().read(path) for path in paths]
        self.assertEqual(b"DSSJ", saved[0][:4])
        self.assertIn(b"DSTO", (saved[1][:4], saved[1][131584:131588]))

        session = rig.session.reboot()
        machine = session.machine

        def fail_restore_after_library_open():
            from player_emulator.modules import SLOT_FIRST
            loaded_module = machine.debug_probes().loaded_module
            self.assertEqual(machine.read_memory(loaded_module, 1),
                             bytes([START_MODULE]))
            for slot in ("slot_1", "slot_2"):
                session.change_module(slot, START_MODULE, 600, lambda byte: byte ^ 0xFF)
            machine.uc.mem_write(SLOT_FIRST, bytes(4))
            machine.uc.mem_write(loaded_module, bytes(1))

        machine.hook_symbol("player_restore", fail_restore_after_library_open)
        _, watch = self.started(session)
        played = machine.trace("hal_audio_play")
        rig.session, rig.machine = session, machine
        rig.open_songs()
        rig.play_song(2)
        rig.run_for(1500)
        rig.press("play")
        self.assertTrue(played)
        self.assert_healthy(session)
        self.hold_power(machine)
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 8000),
                         "firmware reached hal_power_off")
        loads = self.start_loads(watch)
        self.assertEqual([True, False], [call["loaded"] for call in loads], loads)
        self.assertEqual(saved, [session.fat().read(path) for path in paths])

    def test_without_an_intact_start_module_the_dac_menu_keeps_the_ceiling_after_settings(self):
        session = self.session(volume=self.profile_volume(), usb_answer=None)
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, START_MODULE, 600, lambda byte: byte ^ 0xFF)
        machine = session.machine
        applied, _ = self.started(session)
        self.assertEqual(0, applied[-1][2], applied)
        self.open_settings(machine)
        machine.host_stays = True
        machine.note("usb_dac_session")
        machine.answer_usb_prompt(image_tests.DAC_PROMPT_KEYS)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: "usb_dac_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 500)
        before = len(applied)
        keys = (image_tests.KEY_MENU,) + (image_tests.KEY_NEXT,) * DAC_MENU_HEADPHONES_ROW
        for key in keys + (image_tests.KEY_PLAY, image_tests.KEY_PLAY):
            self.press(machine, key)
        self.assertTrue(all(ceiling == 0 for _, _, ceiling in applied[before:]), applied[before:])
        self.assertEqual(0, machine.read_memory(machine.symbols["volume_level"], 1)[0])
        self.assertEqual(session.fat().read(HEADPHONES), profile_file())
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
