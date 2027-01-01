import sys
import struct
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import player_image_harness as image_tests

from player_image_harness import (
    PlayerImageHarness,
    fnv1a,
    main,
    make_image,
)


def headphone_bank(generation, trim, ceiling):
    profile = bytearray(148)
    profile[:8] = b"DSHP" + bytes((1, 0, 1, 0))
    profile[16:23] = b"Example"
    profile[40:43] = bytes((trim, ceiling, 25))
    struct.pack_into("<I", profile, 144, fnv1a(profile[:144]))
    block = bytearray(512)
    block[:4] = b"DSHF"
    struct.pack_into("<HHIIII", block, 4, 1, 0, generation, len(profile), fnv1a(profile), 0)
    struct.pack_into("<I", block, 24, fnv1a(block[:24]))
    block[28:28 + len(profile)] = profile
    return bytes(block)



class PlayerImageTest(PlayerImageHarness):
    damaged_effects_slots = ()
    damaged_extension_slots = ()

    def test_home_art_uses_the_active_ui_module_and_survives_a_settings_slide(self):
        from unicorn import UC_HOOK_CODE
        session = self.session()
        machine = session.machine
        draws = []
        for module in machine.modules:
            address = module.symbols.get("home_art_draw")
            if address is not None:
                def drew(uc, at, size, user, code=module):
                    if machine.read_memory(code.base, len(code.header)) == code.header:
                        draws.append(code.number)
                machine.uc.hook_add(UC_HOOK_CODE, drew, begin=address, end=address)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(machine.run(until=lambda: draws, until_ms=machine.milliseconds() + image_tests.STARTUP_WORK_MS + 1000), "condition met")
        now_playing, _ = self.module(machine, "tape")
        self.assertEqual({now_playing}, set(draws))
        self.open_settings(machine)
        self.assertIn(2, draws)
        self.press(machine, image_tests.KEY_BACK)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        self.assertEqual(2, draws[-1])
        self.assert_healthy(session)

    def test_missing_playing_art_keeps_home_usable_without_repeated_failed_reads(self):
        session = self.session_after_guide()
        number, _ = self.module(session.machine, "tape")
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertTrue(all(session.module_reads(slot, number) for slot in ("slot_1", "slot_2")))
        machine = session.machine
        machine.run(until_ms=image_tests.STARTUP_SETTLED_MS)
        reads = [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")]
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(reads, [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")])
        self.open_settings(machine)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        self.press(machine, image_tests.KEY_BACK)
        self.assertTrue(settings.loaded(machine))
        self.assertEqual(reads, [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")])
        self.assert_healthy(session)

    def test_usb_draws_its_backdrop_with_playing_art_unavailable(self):
        session = self.session(vbus=True)
        machine = session.machine
        for slot in ("slot_1", "slot_2"):
            for name in ("playing", "tape"):
                number, _ = self.module(machine, name)
                session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        machine.note("usb_session_storage_changed")
        overlay = next(code for code in machine.overlays if code.name == "echo_usb_overlay")
        self.assertNotIn("home_art_draw_backdrop", overlay.symbols)
        from unicorn import UC_HOOK_CODE
        address = overlay.symbols["usb_screen_draw"]
        draws = []
        def drew(uc, at, size, user):
            head = machine.read_memory(overlay.base, len(overlay.header))
            if head[:4] != b"EOVL":
                draws.append(head == overlay.header)
        machine.uc.hook_add(UC_HOOK_CODE, drew, begin=address, end=address)
        self.assertEqual(session.run_to_first_frame(), "condition met")
        self.assertEqual(session.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(draws)
        self.assertTrue(all(draws))
        self.assert_healthy(session)

    def usb_figure_session(self):
        from unicorn import UC_HOOK_CODE
        from unicorn.arm_const import UC_ARM_REG_LR
        from player_emulator.modules import module_layout, overlay_path
        session = self.session(vbus=True)
        machine = session.machine
        machine.note("usb_session_storage_changed")
        overlay = next(code for code in machine.overlays if code.name == "echo_usb_overlay")
        self.assertNotIn("WIRE_MODEL_CASSETTE", overlay.symbols)
        extension = next(code for code in machine.modules
                         if code.number == make_image.EXTENSION_MODULE_NUMBER)
        first = make_image.EXTENSION_MODULE_BASE
        functions, _ = module_layout(overlay_path(extension), first,
                                     first + make_image.EXTENSION_MODULE_CAPACITY - 1)
        figure = next(address for address, name in functions.items() if name == "wire_figure_draw")
        asked, drawn = [], []
        window = range(make_image.OVERLAY_BASE, make_image.OVERLAY_BASE + make_image.OVERLAY_CAPACITY)
        def asked_for_code():
            caller = machine.reg(UC_ARM_REG_LR)
            if caller in window:
                asked.append(caller)
        machine.hook_symbol("hal_system_extension_code", asked_for_code)
        def entered(uc, at, size, user):
            drawn.append(at)
        machine.uc.hook_add(UC_HOOK_CODE, entered, begin=figure, end=figure)
        self.assertEqual(session.run_to_first_frame(), "condition met")
        drawn.clear()
        asked.clear()
        self.assertEqual(session.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertGreater(max(map(asked.count, asked), default=0), 1)
        return session, drawn

    def test_usb_draws_its_cassette_with_the_extension_figure_code(self):
        session, drawn = self.usb_figure_session()
        self.assertTrue(drawn)
        self.assert_healthy(session)

    def test_usb_runs_without_its_cassette_when_both_extension_copies_are_damaged(self):
        self.damaged_extension_slots = ("slot_1", "slot_2")
        session, drawn = self.usb_figure_session()
        self.assertEqual([], drawn)
        self.assert_healthy(session)

    def test_a_damaged_extension_module_in_slot_1_is_replaced_by_the_copy_in_slot_2(self):
        session = self.session()
        number = make_image.EXTENSION_MODULE_NUMBER
        session.change_module("slot_1", number, 600, lambda byte: byte ^ 0xFF)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertTrue(self.extension_loaded(session))
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        reads = [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")]
        session.machine.run(until_ms=session.machine.milliseconds() + 1500)
        self.assertEqual(reads, [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_without_an_intact_extension_module_the_player_starts_and_none_of_it_runs(self):
        session = self.session()
        number = make_image.EXTENSION_MODULE_NUMBER
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        machine = session.machine
        executed = machine.count_window_code(make_image.EXTENSION_MODULE_BASE,
                                             make_image.EXTENSION_MODULE_CAPACITY)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(executed[0], 0)
        self.assertFalse(any(machine.read_memory(make_image.EXTENSION_MODULE_BASE,
                                                 make_image.EXTENSION_MODULE_CAPACITY)))
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_a_damaged_extension2_module_in_slot_1_is_replaced_by_the_copy_in_slot_2(self):
        session = self.session()
        number = make_image.EXTENSION2_MODULE_NUMBER
        session.change_module("slot_1", number, 600, lambda byte: byte ^ 0xFF)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertTrue(self.extension2_loaded(session))
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        reads = [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")]
        session.machine.run(until_ms=session.machine.milliseconds() + 1500)
        self.assertEqual(reads, [session.module_reads(slot, number) for slot in ("slot_1", "slot_2")])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_without_an_intact_extension2_module_the_player_starts_and_none_of_it_runs(self):
        session = self.session()
        number = make_image.EXTENSION2_MODULE_NUMBER
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        machine = session.machine
        executed = machine.count_window_code(make_image.EXTENSION2_MODULE_BASE,
                                             make_image.EXTENSION2_MODULE_CAPACITY)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(executed[0], 0)
        self.assertFalse(any(machine.read_memory(make_image.EXTENSION2_MODULE_BASE,
                                                 make_image.EXTENSION2_MODULE_CAPACITY)))
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def session(self, *args, **kwargs):
        session = super().session(*args, **kwargs)
        for slot in self.damaged_effects_slots:
            session.change_module(slot, 12, 600, lambda byte: byte ^ 0xFF)
        for slot in self.damaged_extension_slots:
            session.change_module(slot, 8, 600, lambda byte: byte ^ 0xFF)
        self.latest_session = session
        return session

    def test_debug_code_uses_the_second_processing_bank_after_a_bad_first_copy(self):
        self.damaged_effects_slots = ("slot_1",)
        script = ("build %s\nrtc read\nreconnect\n" % self.build_tag()).encode("ascii")
        session, machine = self.ejecting_session(self.debug_volume(run_txt=script))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        self.assertEqual(self.read_report(session)["script"]["rtc"][0]["status"], "ok")
        self.assert_healthy(session)
        self.assertTrue(self.latest_session.module_reads("slot_1", 12))
        self.assertTrue(self.latest_session.module_reads("slot_2", 12))

    def test_without_processing_banks_a_script_aborts_and_reconnects_without_running_them(self):
        self.damaged_effects_slots = ("slot_1", "slot_2")
        script = ("build %s\nrtc read\nreconnect\n" % self.build_tag()).encode("ascii")
        session, machine = self.ejecting_session(
            self.debug_volume(run_txt=script),
            before_start=lambda machine: machine.stub_symbol(
                "extension_hal_clock_restore_wall", lambda machine: 0))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        executed = machine.count_window_code(make_image.EFFECTS_MODULE_BASE,
                                             make_image.EFFECTS_MODULE_CAPACITY)
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(executed[0], 0)
        self.assertEqual(machine.rtc_bus.frames, [])
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        self.assertEqual(self.read_report(session)["values"]["script.state"], "aborted")
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_a_stale_time_file_waits_when_both_extension_copies_are_damaged(self):
        self.damaged_extension_slots = ("slot_1", "slot_2")
        volume = self.debug_volume()
        volume.add_file("time.bin", self.time_file(image_tests.NOVEMBER_2026, 0), None,
                        image_tests.IDENTITY.data_directory)
        session = self.session(volume=volume)
        session.machine.note("board_wall_time_set")
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(session.machine.reached.get("board_wall_time_set", 0), 0)
        self.assertTrue(session.fat().exists(image_tests.TIME_PATH))
        self.assert_healthy(session)

    def test_a_stale_time_file_is_removed_using_the_second_extension_copy(self):
        self.damaged_extension_slots = ("slot_1",)
        session, machine, sets = self.time_session(
            self.time_file(image_tests.NOVEMBER_2026, 0), written_before_power_on=True,
            rtc_valid=False)
        self.assertEqual(sets, [])
        self.assertFalse(session.fat().exists(image_tests.TIME_PATH))
        self.assert_healthy(session)
        self.assertTrue(self.latest_session.module_reads("slot_2", 8))

    def test_clock_sync_before_profile_restore_keeps_the_saved_volume(self):
        from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1
        volume = self.debug_volume()
        volume.add_file("settings.bin", image_tests.settings_file(0, 4096, b13=3),
                        directory=image_tests.IDENTITY.data_directory)
        session = self.session(volume=volume)
        machine = session.machine
        synced = []
        levels = []

        def sync():
            synced.append(1)
            machine.uc.reg_write(UC_ARM_REG_R0, 60)
            machine.uc.reg_write(UC_ARM_REG_R1, 0)
            machine.uc.reg_write(UC_ARM_REG_PC, machine.symbols["app_store_clock_offset"] | 1)

        machine.hook_symbol("board_wall_time_forget_file", sync)
        machine.hook_symbol("hal_audio_set_wired_level",
                            lambda: levels.append(machine.reg(UC_ARM_REG_R0)))
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until_ms=machine.milliseconds() + image_tests.STARTUP_WORK_MS)
        self.assertEqual(synced, [1])
        saved = session.fat().read("/" + image_tests.IDENTITY.data_directory + "/settings.bin")
        self.assertEqual(int.from_bytes(saved[49:51], "little", signed=True), 60)
        self.assertEqual(saved[13], 3)
        self.assertEqual(levels[-1], 3)
        self.assert_healthy(session)

    def test_deferred_headphone_load_preserves_safe_start_and_profile_limits(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        for comfort, ceiling, expected in ((2, 18, 13), (0, 18, 18), (2, 6, 6)):
            with self.subTest(comfort=comfort, ceiling=ceiling):
                volume = self.debug_volume()
                folder = image_tests.IDENTITY.data_directory
                volume.add_file("settings.bin",
                                image_tests.settings_file(0, 4096, b13=50, b38=comfort, b39=13),
                                directory=folder)
                volume.add_file("headphones.bin", headphone_bank(1, 0, ceiling) + bytes(512),
                                directory=folder)
                session = self.session(volume=volume)
                machine = session.machine
                levels = []
                machine.hook_symbol("hal_audio_set_wired_level",
                                    lambda: levels.append(machine.reg(UC_ARM_REG_R0)))
                self.assertEqual(session.run_to_home_screen(), "condition met")
                machine.run(until_ms=machine.milliseconds() + image_tests.STARTUP_WORK_MS)
                self.assertEqual(levels[-1], expected)
                self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
