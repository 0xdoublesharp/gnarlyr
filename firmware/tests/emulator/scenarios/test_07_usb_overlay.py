import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    main,
    IDENTITY,
    PROJECT,
    english,
    make_image,
)


class PlayerImageTest(PlayerImageHarness):
    def damage_rescan_overlay(self, session, slot):
        lba = session.layout[slot] + make_image.OVERLAY_OFFSET // 512 + 1
        sector = bytearray(session.disk.read(lba, 1))
        sector[0] ^= 0xFF
        session.disk.write(lba, bytes(sector))
        session.before = session.disk.snapshot()

    def rescan_overlay_reads(self, session, slot):
        first = session.layout[slot] + make_image.OVERLAY_OFFSET // 512
        last = first + make_image.OVERLAY_CAPACITY // 512
        return [(lba, count) for _, lba, count in session.card.reads if first <= lba < last]
    def test_a_second_usb_session_reloads_the_usb_overlay_from_slot_1(self):
        session = self.session()
        machine = session.machine
        for name in ("usb_storage_session", "usb_session_storage_changed",
                     "hal_system_return_scratch"):
            machine.note(name)
        machine.answer_waits_for_key(4)
        executed = machine.count_window_code()
        machine.run(until=lambda: "hal_system_return_scratch" in machine.reached,
                    until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertGreater(executed[0], 0)
        self.assertEqual(session.usb_overlay_reads("slot_1"), [])
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        loads = session.usb_overlay_reads("slot_1")
        self.assertTrue(loads)
        machine.run(until_ms=machine.milliseconds() + 200)
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        self.assertEqual(machine.reached["usb_storage_session"], 2)
        self.assertEqual(session.usb_overlay_reads("slot_1"), loads + loads)
        self.assertEqual(session.usb_overlay_reads("slot_2"), [])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_the_usb_overlay_in_slot_2_can_repair_slot_1_from_the_update_file(self):
        session = self.session(files=[(IDENTITY.update_file, self.image, None)], vbus=True)
        session.damage_usb_overlay("slot_1")
        self.assertEqual(self.boot_until_waiting_for_key(session), "reached board_wait_for_power_hold")
        self.assertEqual(session.machine.reached["updater_check"], 1)
        self.assertEqual(session.machine.reached["trial_module_install"], 1)
        self.assertTrue(session.usb_overlay_reads("slot_1"))
        self.assertTrue(session.usb_overlay_reads("slot_2"))
        self.assertFalse(session.file_exists(IDENTITY.update_file))
        payload = self.image[:self.session_module.SLOT_BYTES]
        self.assertEqual(session.slot_image("slot_1"), payload)
        self.assertEqual(session.slot_image("slot_2"), payload)
        slot_1 = session.layout["slot_1"]
        slot_1_end = slot_1 + self.session_module.SLOT_BYTES // 512
        for _, lba, count in session.card.writes:
            if lba < session.layout["volume_start"]:
                self.assertTrue(slot_1 <= lba and lba + count <= slot_1_end, (lba, count))
        self.assert_healthy(session)

    def test_without_intact_usb_code_the_session_says_so_and_nothing_from_it_runs(self):
        session = self.session(files=[(IDENTITY.update_file, self.newer_image(), None)], vbus=True)
        session.damage_usb_overlay("slot_1")
        session.damage_usb_overlay("slot_2")
        machine = session.machine
        for name in ("updater_check", "trial_module_install", "usb_storage_session", "usb_power_down"):
            machine.note(name)
        notices = machine.collect_notices()
        session.run_to_first_frame()
        machine.run(until=lambda: session.usb_overlay_reads("slot_1"),
                    until_ms=self.session_module.FRAME_LIMIT_MS)
        executed = machine.count_window_code()
        self.assertEqual(session.run_until_waiting_for_key(), "reached board_wait_for_key")
        self.assertEqual(notices[-1], (english("STR_USB"), english("STR_USB_CODE_MISSING")))
        self.assertGreaterEqual(machine.reached["usb_power_down"], 1)
        for name in ("updater_check", "trial_module_install", "usb_storage_session"):
            self.assertNotIn(name, machine.reached)
        self.assertEqual(executed[0], 0)
        self.assertFalse(any(machine.read_memory(make_image.OVERLAY_BASE,
                                                 make_image.OVERLAY_CAPACITY)))
        self.assertTrue(session.file_exists(IDENTITY.update_file))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_a_damaged_rescan_overlay_in_slot_1_is_replaced_by_the_copy_in_slot_2(self):
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        session = self.session(files=[("TRACK01.MP3", track, None)])
        self.damage_rescan_overlay(session, "slot_1")
        session.machine.stop_at("hal_system_return_scratch")
        reason = session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")
        self.assertEqual(self.built_library_tracks(session), 1)
        self.assertTrue(self.rescan_overlay_reads(session, "slot_1"))
        self.assertTrue(self.rescan_overlay_reads(session, "slot_2"))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_without_intact_rescan_code_the_scan_refuses_and_nothing_from_it_runs(self):
        track = (PROJECT / "tests" / "fixtures" / "mp3" /
                 "cbr_128_44k_stereo_tagged.mp3").read_bytes()
        session = self.session(files=[("TRACK01.MP3", track, None)])
        self.damage_rescan_overlay(session, "slot_1")
        self.damage_rescan_overlay(session, "slot_2")
        from unicorn.arm_const import UC_ARM_REG_R1
        machine = session.machine
        machine.note("hal_system_return_scratch")
        toasts = []
        def on_toast():
            text = machine.read_cstring(machine.reg(UC_ARM_REG_R1)).decode("utf-8", "replace")
            toasts.append(text)
            if text == english("STR_SCAN_NO_CODE"):
                machine.stop("scan refused")
        machine.hook_symbol("toast_show", on_toast)
        self.assertEqual(machine.run(until=lambda: self.rescan_overlay_reads(session, "slot_1"),
                                     until_ms=self.session_module.FRAME_LIMIT_MS),
                         "condition met")
        executed = machine.count_window_code()
        self.assertEqual(machine.run(until_ms=self.session_module.FRAME_LIMIT_MS),
                         "scan refused")
        self.assertIn(english("STR_SCAN_NO_CODE"), toasts)
        self.assertTrue(self.rescan_overlay_reads(session, "slot_2"))
        self.assertNotIn("hal_system_return_scratch", machine.reached)
        self.assertEqual(executed[0], 0)
        self.assertFalse(any(machine.read_memory(make_image.OVERLAY_BASE,
                                                 make_image.OVERLAY_CAPACITY)))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
