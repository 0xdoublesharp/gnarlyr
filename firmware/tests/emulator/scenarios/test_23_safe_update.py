import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import (
    PlayerImageHarness,
    main,
    BACKLIGHT_PIN,
    CHUNK_SECTORS,
    GPIO_DATA,
    IDENTITY,
    LEAVE_HOLD_MS,
    LOADER_FLAG_REGISTER,
    LOADER_FLAG_VALUE,
    MISSING_TEXT,
    PWM_CONTROL,
    SLOT_SECTORS,
    TRIAL_ROLLED_BACK,
    TRIAL_RUNNING,
    english,
    lang_pack,
    struct,
    summary,
)
from player_emulator.emmc import SLOT_2_AT_HALF_MIB
from player_emulator.machine import ADC_NO_KEY, VOLUME_UP_KEY_ADC
import make_image
import prove_upgrade

HANG = b"\xfe\xe7"
LUN_PRESENT_OFFSET = 17
DIAG_MAGIC = 0x47414944
DIAG_SNAPSHOT_WORDS = 18
TRIAL_BOOT_MODULE = 15
SETTLE_MS = 20000
RESET_HOLD_MS = 10000
SCAN_MS = 5
LIMIT_MS = 40000
USB_END_EJECTED = 1
TRIAL_LIMIT = 3
ESCAPE_HOLD_MS = 3000
ESCAPE_KEYS_MS = 5000
STOCK_INSTALL_NAME = "ECHOECHO.IMG"
CHARGE_ANSWER = 2
POWER_LONG_EVENT = 0x105
POWER_FIRST_MS = 300
SETTLE_ON_CABLE_MS = 1000
BRUSH_MS = 150
POWER_LONG_MS = 2000
PASS_MS = 1000
LIT_LIMIT_MS = 8000
DARK_RUN_MS = 6000
DARK_LONG_MS = 30000
CONTINUITY_PATH = "/" + IDENTITY.data_directory + "/continuity.bin"
CONTINUITY_LIT_MS = 1500
CONTINUITY_PASS_MS = 1500
LOW_BATTERY_ADC = 700
EMPTY_BATTERY_ADC = 600
LOW_MARGIN_ADC = 717
BLUETOOTH_ON_RECORD = (b"BT\x01\x01\x01" + bytes(range(1, 7)) + b"Radio" + bytes(27) +
                       bytes(38 * 5 + 1))


class PlayerImageTest(PlayerImageHarness):
    def slot_bytes(self, image):
        return image[:self.session_module.SLOT_BYTES]

    def firmware_writes(self, session, slot):
        start = session.layout[slot]
        return [(lba, count, word) for kind, lba, count, *rest in session.card.accesses
                if kind == "W" and start <= lba < start + SLOT_SECTORS for word in rest]

    def assert_written_header_last(self, session, slot, image):
        sequence = self.firmware_writes(session, slot)
        start = session.layout[slot]
        self.assertEqual(sequence[0], (start, CHUNK_SECTORS, 0xFFFFFFFF))
        self.assertEqual(sequence[-1], (start, CHUNK_SECTORS, struct.unpack_from("<I", image)[0]))
        self.assertNotIn(start, [lba for lba, _, _ in sequence[1:-1]])

    def install_on_trial(self, update, system_mib=None):
        session = self.session(files=[(IDENTITY.update_file, update, None)], vbus=True,
                               system_mib=system_mib, checkpoint=self.boot_trial_install)
        self.assertEqual(session.machine.stop_reason, "reached board_wait_for_power_hold")
        self.assertEqual(session.machine.reached["trial_module_install"], 1)
        self.assertNotIn("updater_install", session.machine.reached)
        self.assert_healthy(session)
        return session

    def boot_trial_install(self, session):
        session.machine.note("updater_install")
        self.boot_until_waiting_for_key(session)

    def start(self, previous, image, vbus=False):
        session = previous.reboot(image=image, vbus_after_first_frame=vbus)
        session.machine.note("trial_boot_module_start")
        return session

    def test_an_update_goes_into_slot_1_on_trial_and_slot_2_keeps_the_running_build(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        self.assertEqual(self.firmware_writes(session, "slot_2"), [])
        self.assert_written_header_last(session, "slot_1", newer)
        self.assert_every_write_read_back(
            [item for item in session.card.accesses
             if item[0] != "W" or item[1] < session.layout["volume_start"]])
        self.assertEqual(session.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(session.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))
        self.assertFalse(session.file_exists(IDENTITY.update_file))
        summary("trial install", session)

    def test_the_release_under_fiio_s_install_name_goes_on_trial_as_our_update(self):
        newer = self.newer_image()
        session = self.session(files=[(STOCK_INSTALL_NAME, newer, None)], vbus=True)
        session.machine.note("updater_install")
        self.assertEqual(self.boot_until_waiting_for_key(session), "reached board_wait_for_power_hold")
        self.assertEqual(session.machine.reached["trial_module_install"], 1)
        self.assertNotIn("updater_install", session.machine.reached)
        self.assertEqual(self.firmware_writes(session, "slot_2"), [])
        self.assertEqual(session.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(session.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))
        self.assertFalse(session.file_exists(STOCK_INSTALL_NAME))
        self.assert_healthy(session)

    def test_after_a_cut_install_was_cleared_the_next_update_installs_on_trial(self):
        newer = self.newer_image()
        session = self.session(files=[(IDENTITY.update_file, newer, None)], vbus=True,
                               system_mib=SLOT_2_AT_HALF_MIB)
        self.interrupt_slot_1_install(session, newer)
        session.machine.note("updater_install")
        self.assertEqual(self.boot_until_waiting_for_key(session), "reached board_wait_for_power_hold")
        self.assertEqual(session.machine.reached["trial_module_install"], 1)
        self.assertNotIn("updater_install", session.machine.reached)
        self.assert_healthy(session)
        self.assertEqual(self.firmware_writes(session, "slot_2"), [])
        self.assert_written_header_last(session, "slot_1", newer)
        self.assertEqual(session.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(session.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))

    def test_a_trial_build_confirms_with_an_ejected_session_and_becomes_the_backup(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        self.host_writes(machine)
        notices = machine.collect_notices()
        machine.note("usb_storage_session")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(trial))
        self.assert_healthy(trial)
        self.assertIn(english("STR_UPDATE_BACKUP"), [title for title, _ in notices])
        self.assertEqual(self.firmware_writes(trial, "slot_1"), [])
        self.assert_written_header_last(trial, "slot_2", newer)
        self.assertEqual(trial.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(newer))
        again = self.start(trial, newer)
        self.assertEqual(again.run_to_first_frame(), "condition met")
        self.assertNotIn("trial_boot_module_start", again.machine.reached)
        self.assertEqual(again.written_ranges(), [])
        summary("trial confirmed", trial)

    def test_a_trial_confirmed_with_the_cable_kept_in_reconnects_storage_without_the_chooser(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        self.host_writes(machine)
        machine.note("usb_session_storage_changed")
        modes = machine.trace("app_open_usb_modes")
        asked = machine.trace("app_ask_usb_mode")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(trial))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(newer))
        self.assertEqual(modes, [])
        self.assertIn(self.run_usb_sessions(trial, 2),
                      ("condition met", "reached usb_session_storage_changed"))
        self.assertEqual(machine.reached["usb_session_storage_changed"], 2)
        self.assertEqual((modes, asked), ([], []))
        self.assert_healthy(trial)

    def test_holding_back_to_confirm_a_trial_leaves_usb_disconnected(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        from player_emulator.usb_storage_host import StorageHost

        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        ejected = False
        machine.host_stays = True
        host = StorageHost(machine)
        machine.usb.host = host
        machine.stub_symbol("msc_finished", lambda machine: int(ejected))
        self.host_writes(machine)
        storage = machine.trace("usb_storage_session")
        started = machine.trace("usb_activity_start")
        modes = machine.trace("app_open_usb_modes")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.mount_drives(machine, host, lambda: started)
        machine.run(until_ms=machine.milliseconds() + BRUSH_MS * 2)
        catalogue = lang_pack.read_segments(lang_pack.read_catalogue())
        strings = [entry for _, entries in catalogue for entry in entries]
        disconnecting = strings.index("STR_USB_STATE_LEAVING")
        warning = strings.index("STR_USB_EJECT_FIRST")
        shown = set()
        machine.hook_symbol("i18n_text", lambda: shown.add(machine.reg(UC_ARM_REG_R0)))
        pressed = self.hold_back(machine, LEAVE_HOLD_MS + BRUSH_MS)
        self.assertEqual(machine.run(until=lambda: disconnecting in shown,
                                     until_ms=pressed + LEAVE_HOLD_MS + 500), "condition met")
        ejected = True
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(trial))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(newer))
        machine.run(until_ms=machine.milliseconds() + 3000)
        self.assertTrue(machine.vbus)
        self.assertEqual(len(storage), 1, "A completed Hold Back must leave storage disconnected")
        self.assertEqual(len(modes), 1)
        self.assertNotIn(warning, shown)
        self.assert_healthy(trial)

    def test_a_script_sent_with_the_eject_that_confirms_a_trial_runs_before_the_player_reconnects(self):
        newer = self.newer_image()
        script = "\n".join(["build " + self.build_tag(), "back:long", "wait 1500", "reconnect", ""])
        volume = self.debug_volume(root=[(IDENTITY.update_file, newer)], run_txt=script.encode("ascii"))
        installed = self.session(volume=volume, vbus=True)
        self.assertEqual(self.boot_until_waiting_for_key(installed), "reached board_wait_for_power_hold")
        trial = self.start(installed, newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        self.host_writes(machine)
        machine.note("usb_session_storage_changed")
        machine.note("debug_script_take")
        listens = machine.trace("usb_session_listen")
        reconnects = machine.trace("hal_system_usb_reconnect")
        hosts = machine.trace("usb_wait_for_host")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertEqual(machine.reached["debug_script_take"], 1)
        machine.continue_past_stop()
        self.assertEqual(machine.run(until=lambda: len(listens) >= 2,
                                     until_ms=machine.milliseconds() + LIMIT_MS), "condition met")
        self.assertEqual(len(reconnects), 1)
        self.assertLess(reconnects[0], listens[1])
        self.assertEqual(machine.run(until=lambda: hosts and hosts[-1] > listens[1],
                                     until_ms=machine.milliseconds() + LIMIT_MS), "condition met")
        self.assertIsNone(prove_upgrade.trial_record(trial))
        self.assertEqual(self.read_report(trial)["values"]["script.state"], "finished")
        self.assert_healthy(trial)

    def host_writes(self, machine):
        machine.stub_symbol("msc_write_proven", lambda machine: 1)

    def test_a_cut_trial_install_is_never_promoted_over_the_build_in_slot_2(self):
        newer = self.newer_image()
        installed = self.install_on_trial(newer, SLOT_2_AT_HALF_MIB)
        partial = self.interrupt_slot_1_install(installed, newer)
        previous = self.start(installed, self.image, vbus=True)
        machine = previous.machine
        machine.host_ejects()
        self.host_writes(machine)
        machine.note("trial_boot_module_session_end")
        self.assertEqual(previous.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(previous), (TRIAL_RUNNING, 1))
        self.assertEqual(previous.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(previous))
        self.assert_healthy(previous)
        self.assertEqual(machine.reached["trial_boot_module_session_end"], 1)
        self.assertEqual(self.firmware_writes(previous, "slot_2"), [])
        self.assertEqual(self.firmware_writes(previous, "slot_1"), [])
        self.assertEqual(previous.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(previous.slot_image("slot_1"), partial)
        again = self.start(previous, self.image)
        self.assertEqual(again.run_to_first_frame(), "condition met")
        self.assertNotIn("trial_boot_module_start", again.machine.reached)
        self.assertIsNone(self.trial_record(again))
        summary("cut install kept slot 2", again)

    def test_a_confirmed_promotion_waits_for_a_cable_when_the_cable_left_first(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        self.host_writes(machine)
        machine.note("trial_boot_module_session_end")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        machine.vbus = False
        machine.adc_battery_value = EMPTY_BATTERY_ADC
        machine.continue_past_stop()
        machine.run(until_ms=machine.milliseconds() + PASS_MS)
        self.assertEqual(machine.faults, [])
        self.assertEqual(machine.reached["trial_boot_module_session_end"], 1)
        self.assertEqual(self.firmware_writes(trial, "slot_2"), [])
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(trial)[0], TRIAL_RUNNING)
        again = self.start(trial, newer, vbus=True)
        again.machine.host_ejects()
        self.host_writes(again.machine)
        self.assertEqual(again.run_to_first_frame(), "condition met")
        self.assertEqual(again.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(again))
        self.assert_healthy(again)
        self.assertEqual(again.slot_image("slot_2"), self.slot_bytes(newer))

    def test_a_trial_confirms_only_at_an_ejected_session_in_which_the_host_wrote(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        notices = machine.collect_notices()
        machine.note("trial_boot_module_session_end")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        machine.continue_past_stop()
        machine.run(until_ms=machine.milliseconds() + 3000)
        self.assert_healthy(trial)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        self.assertNotIn("trial_boot_module_session_end", machine.reached)
        self.assertNotIn(english("STR_UPDATE_BACKUP"), [title for title, _ in notices])
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(self.image))
        listen, ended = self.diagnostics(trial.fat().read(self.trial_path()))
        self.assertEqual(listen[6] & 0x100, 0x100)
        self.assertEqual(ended[11], USB_END_EJECTED)
        self.assertEqual(ended[12], 0)
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + 500)
        self.host_writes(machine)
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(trial, 2), "reached usb_session_storage_changed")
        self.assertEqual(machine.reached["usb_session_storage_changed"], 2)
        self.assertTrue(prove_upgrade.run_until_promoted(trial))
        self.assert_healthy(trial)
        self.assertEqual(machine.reached["trial_boot_module_session_end"], 1)
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(newer))

    def run_past_session(self, session):
        machine = session.machine
        steps = machine.trace("app_step")
        count = len(steps)
        machine.continue_past_stop()
        self.assertEqual(machine.run(until=lambda: len(steps) > count,
                                     until_ms=machine.milliseconds() + LIMIT_MS), "condition met")

    def test_clean_ejected_sessions_without_a_write_never_roll_a_trial_back(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for _ in range(TRIAL_LIMIT):
            session = self.start(session, newer, vbus=True)
            machine = session.machine
            machine.host_ejects()
            self.assertEqual(session.run_to_first_frame(), "condition met")
            self.assertEqual(session.run_through_update_check(),
                             "reached usb_session_storage_changed")
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 2))
            machine.vbus = False
            self.run_past_session(session)
            machine.run(until_ms=SETTLE_MS + PASS_MS)
            self.assert_healthy(session)
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))
        again = self.start(session, newer)
        self.assertEqual(again.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(again), (TRIAL_RUNNING, 1))
        self.assertEqual(again.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(again.slot_image("slot_2"), self.slot_bytes(self.image))

    def test_sessions_unplugged_without_an_eject_count_and_roll_back(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            machine = session.machine
            self.assertEqual(session.run_to_first_frame(), "condition met")
            machine.run(until_ms=SETTLE_MS + PASS_MS)
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt - 1))
            machine.vbus = True
            self.assertEqual(session.run_through_update_check(machine.milliseconds() + LIMIT_MS),
                             "reached usb_session_storage_changed")
            self.run_past_session(session)
            self.assert_healthy(session)
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        self.assert_rolled_back_from(session, newer)

    def test_a_session_whose_usb_code_cannot_load_keeps_its_count(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        trial.damage_usb_overlay("slot_1")
        trial.damage_usb_overlay("slot_2")
        machine = trial.machine
        machine.host_ejects()
        machine.note("usb_storage_session")
        machine.answer_waits_for_key(2)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(machine.run(until=lambda: "board_wait_for_key" in machine.reached,
                                     until_ms=LIMIT_MS), "condition met")
        machine.run(until_ms=machine.milliseconds() + PASS_MS)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + PASS_MS)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: machine.reached["board_wait_for_key"] >= 2,
                                     until_ms=LIMIT_MS), "condition met")
        machine.run(until_ms=SETTLE_MS + PASS_MS)
        self.assertNotIn("usb_storage_session", machine.reached)
        self.assertEqual(machine.faults, [])
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))

    def test_a_failed_install_in_an_ejected_trial_session_leaves_its_new_record_alone(self):
        from player_emulator.fat_volume import Fat32Volume
        newer = self.newer_image()
        volume = Fat32Volume()
        volume.add_file(IDENTITY.update_file, newer)
        volume.add_directory(IDENTITY.data_directory)
        header = b"DSUT" + bytes((TRIAL_RUNNING, 1, TRIAL_RUNNING ^ 1 ^ 0x5A, 1))
        volume.add_file("trial.bin", header.ljust(512, b"\0"), directory=IDENTITY.data_directory)
        trial = self.session(volume=volume, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        notices = machine.collect_notices()

        def failed_copy(machine):
            trial.disk.write(trial.layout["slot_1"], b"\xff" * CHUNK_SECTORS * 512)
            return 0

        machine.stub_symbol("slot_copy_run", failed_copy)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertIn(english("STR_UPDATE_FAILED"), [title for title, _ in notices])
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 0))
        lba = next(iter(trial.file_sectors(self.trial_path())))
        writes = len(self.sector_writes(trial, lba))
        machine.vbus = False
        machine.continue_past_stop()
        machine.run(until_ms=max(SETTLE_MS, machine.milliseconds()) + PASS_MS)
        self.assertEqual(machine.faults, [])
        self.assertEqual(len(self.sector_writes(trial, lba)), writes)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 0))

    def sector_writes(self, session, lba):
        return [item for item in session.card.accesses
                if item[0] == "W" and item[1] <= lba < item[1] + item[2]]

    def test_a_trial_confirmed_before_it_settled_writes_no_record_afterwards(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        self.host_writes(machine)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        lba = next(iter(trial.file_sectors(self.trial_path())))
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertTrue(prove_upgrade.run_until_promoted(trial))
        reused = (b"DSUT" + bytes((TRIAL_RUNNING, 0, TRIAL_RUNNING ^ 0x5A, 1))).ljust(512, b"\0")
        trial.disk.write(lba, reused)
        writes = len(self.sector_writes(trial, lba))
        machine.vbus = False
        machine.run(until_ms=max(SETTLE_MS, machine.milliseconds()) + PASS_MS)
        self.assertEqual(len(self.sector_writes(trial, lba)), writes)
        self.assertEqual(trial.disk.read(lba, 1), reused)
        self.assertIsNone(self.trial_record(trial))
        self.assert_healthy(trial)

    def test_a_trial_session_offers_the_drives_without_loading_a_module_behind_the_app(self):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        newer = self.newer_image()
        code_end = make_image.OVERLAY_BASE + struct.unpack_from(
            "<I", newer, make_image.USB_OVERLAY_OFFSET + 4)[0]
        self.assertGreater(code_end, make_image.MODULE_BASE)
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        loads = []
        offered = []
        machine.hook_symbol("hal_system_load_module",
                            lambda: loads.append((machine.reg(UC_ARM_REG_R0),
                                                  "usb_storage_session" in machine.reached)))
        machine.hook_symbol("msc_init", lambda: offered.append(machine.read_memory(
            machine.reg(UC_ARM_REG_R1) + LUN_PRESENT_OFFSET, 1)[0]))
        machine.note("usb_storage_session")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assert_healthy(trial)
        self.assertEqual(offered, [1])
        self.assertNotIn(TRIAL_BOOT_MODULE, [module for module, session in loads if session])
        self.assertEqual(loads[0], (TRIAL_BOOT_MODULE, False))
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))

    def test_a_trial_session_that_ends_unplugged_does_not_confirm(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(self.image))
        listen = self.diagnostics(trial.fat().read(self.trial_path()))[0]
        self.assertGreater(listen[0], 0)
        self.assertGreaterEqual(listen[1] & 0xFFFF, 24)
        self.assertEqual(listen[2] & 0xFF, 1)
        self.assertEqual(listen[6] & 0x100, 0x100)

    def test_lost_usb_frames_after_a_write_do_not_confirm_a_trial(self):
        from player_emulator.usb_storage_host import StorageHost

        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        machine = trial.machine
        machine.host_stays = True
        host = StorageHost(machine)
        machine.usb.host = host
        self.host_writes(machine)
        started = machine.trace("usb_activity_start")
        machine.note("trial_boot_module_session_end")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.mount_drives(machine, host, lambda: started)
        host.silent = True
        machine.run(until_ms=machine.milliseconds() + 4000)
        self.hold_back(machine, LEAVE_HOLD_MS + BRUSH_MS)
        self.assertEqual(trial.run_through_update_check(machine.milliseconds() + LIMIT_MS),
                         "reached usb_session_storage_changed")
        self.run_past_session(trial)
        self.assertNotIn("trial_boot_module_session_end", machine.reached)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(self.image))

    def test_switching_off_after_an_unconfirmed_session_keeps_its_count(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer, vbus=True)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))
        machine = trial.machine
        machine.vbus = False
        machine.continue_past_stop()
        machine.run(until_ms=machine.milliseconds() + SETTLE_ON_CABLE_MS)
        self.switch_off_with_power(trial)
        self.assertEqual(machine.faults, [])
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 2))

    def test_a_trial_never_writes_diagnostics_into_a_replaced_record_sector(self):
        newer = self.newer_image()
        installed = self.install_on_trial(newer)
        for prefix in (b"data", b"DSUT\x01\x02\x00\x01"):
            with self.subTest(prefix=prefix):
                trial = self.start(installed, newer, vbus=True)
                machine = trial.machine
                machine.host_ejects()
                steps = machine.trace("app_step")
                self.assertEqual(trial.run_to_first_frame(), "condition met")
                self.assertEqual(trial.run_through_update_check(),
                                 "reached usb_session_storage_changed")
                lba = next(iter(trial.file_sectors(self.trial_path())))
                record = trial.disk.read(lba, 1)
                foreign = prefix.ljust(512, b"\xa5")
                trial.disk.write(lba, foreign)
                count = len(steps)
                machine.continue_past_stop()
                self.assertEqual(machine.run(until=lambda: len(steps) > count,
                                             until_ms=machine.milliseconds() + LIMIT_MS),
                                 "condition met")
                after = trial.disk.read(lba, 1)
                trial.disk.write(lba, record)
                self.assertEqual(after, foreign)
                self.assert_healthy(trial)

    def test_trial_diagnostics_follow_a_moved_record_even_if_usb_counted_no_writes(self):
        volume = self.debug_volume()
        folder = IDENTITY.data_directory
        header = b"DSUT" + bytes((TRIAL_RUNNING, 0, TRIAL_RUNNING ^ 0x5A, 1))
        volume.add_file("trial.bin", header.ljust(512, b"\0"), directory=folder)
        volume.add_file("moved.bin", bytes(512), directory=folder)
        trial = self.session(volume=volume, vbus=True)
        machine = trial.machine
        machine.host_ejects()
        steps = machine.trace("app_step")
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(trial.run_through_update_check(), "reached usb_session_storage_changed")
        old = next(iter(trial.file_sectors(self.trial_path())))
        new = next(iter(trial.file_sectors(f"/{folder}/moved.bin")))
        original = trial.disk.read(old, 1)
        trial.disk.write(new, original)
        self.swap_trial_locations(trial)
        self.assertEqual(new, next(iter(trial.file_sectors(self.trial_path()))))
        count = len(steps)
        machine.continue_past_stop()
        self.assertEqual(machine.run(until=lambda: len(steps) > count,
                                     until_ms=machine.milliseconds() + LIMIT_MS), "condition met")
        self.assertEqual(original, trial.disk.read(old, 1))
        _, ended = self.diagnostics(trial.disk.read(new, 1))
        self.assertEqual(USB_END_EJECTED, ended[11])
        self.assertEqual(0, ended[12])
        self.assert_healthy(trial)

    def swap_trial_locations(self, session):
        reader = session.fat()
        folder = IDENTITY.data_directory
        _, first, _ = reader.find(folder)
        _, old, _ = reader.find(f"/{folder}/trial.bin")
        _, new, _ = reader.find(f"/{folder}/moved.bin")
        lba = reader.data_start + (first - 2) * reader.sectors_per_cluster
        sector = bytearray(session.disk.read(lba, 1))
        targets = {old: new, new: old}
        for at in range(0, 512, 32):
            start = struct.unpack_from("<H", sector, at + 20)[0] << 16
            start |= struct.unpack_from("<H", sector, at + 26)[0]
            if sector[at + 11] == 0x20 and start in targets:
                struct.pack_into("<H", sector, at + 20, targets[start] >> 16)
                struct.pack_into("<H", sector, at + 26, targets[start] & 0xFFFF)
        session.disk.write(lba, bytes(sector))

    def diagnostics(self, record):
        words = struct.unpack_from("<%dI" % (2 + 1 + 2 * DIAG_SNAPSHOT_WORDS), record)
        self.assertEqual(words[2], DIAG_MAGIC)
        first = words[3:3 + DIAG_SNAPSHOT_WORDS]
        return first, words[3 + DIAG_SNAPSHOT_WORDS:]

    def trial_path(self):
        return "/" + IDENTITY.data_directory + "/trial.bin"

    def test_a_start_that_runs_twenty_seconds_is_not_counted(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer)
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))
        trial.machine.run(until_ms=SETTLE_MS + 1000)
        self.assert_healthy(trial)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 0))

    def switch_off_with_power(self, session):
        machine = session.machine
        self.hold_power(machine)
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 8000),
                         "firmware reached hal_power_off")
        machine.continue_past_stop()
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 5000),
                         "firmware reached board_power_cut")
        self.assertLess(machine.milliseconds(), SETTLE_MS)

    def test_short_trial_starts_switched_off_with_power_are_not_counted(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for _ in range(TRIAL_LIMIT + 1):
            session = self.start(session, newer)
            self.assertEqual(session.run_to_home_screen(), "condition met")
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 1))
            self.switch_off_with_power(session)
            self.assertEqual(session.machine.faults, [])
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))
        self.assertEqual(session.slot_image("slot_1"), self.slot_bytes(newer))

    def run_dark(self, session, until_ms=DARK_RUN_MS):
        machine = session.machine
        machine.stub_symbol("hal_display_set_power", lambda machine: 0)
        steps = machine.trace("app_step")
        self.assertEqual(machine.run(until_ms=until_ms), "time limit")
        self.assertGreater(len(steps), 0)
        self.assertFalse(self.backlight_lit(machine))
        self.assertGreater(len(session.panel.lit_sweeps()), 0)

    def test_trial_starts_that_never_light_the_screen_count_and_roll_back(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            self.run_dark(session)
            self.switch_off_with_power(session)
            self.assertEqual(session.machine.faults, [])
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        self.assert_rolled_back_from(session, newer)

    def test_trial_starts_left_dark_past_twenty_seconds_count_and_roll_back(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            self.run_dark(session, DARK_LONG_MS)
            self.assertEqual(session.machine.faults, [])
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        self.assert_rolled_back_from(session, newer)

    def test_trial_starts_whose_fade_in_never_finishes_count_past_twenty_seconds(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        session = self.start(session, newer)
        machine = session.machine
        machine.stub_symbol("board_display_service", lambda machine: 0)
        self.assertEqual(machine.run(until_ms=DARK_LONG_MS), "time limit")
        self.assertGreater(len(session.panel.lit_sweeps()), 0)
        self.assertEqual(machine.faults, [])
        self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 1))

    def test_a_trial_start_that_saves_another_builds_state_lights_a_frame_first(self):
        from player_emulator.fat_volume import Fat32Volume
        from test_30_settings_continuity import build_of, mark, with_tag
        newer = with_tag(self.newer_image(), "c0ffee01")
        volume = Fat32Volume()
        volume.add_file(IDENTITY.update_file, newer)
        volume.add_directory(IDENTITY.data_directory)
        previous = mark(build_of(self.image))
        volume.add_file("continuity.bin", previous, directory=IDENTITY.data_directory)
        installed = self.session(volume=volume, vbus=True, checkpoint=self.boot_trial_install)
        self.assertEqual(installed.machine.stop_reason, "reached board_wait_for_power_hold")
        self.assertEqual(installed.fat().read(CONTINUITY_PATH), previous)
        self.assertIsNone(installed.fat().read("/" + IDENTITY.data_directory + "/backup/list.bin"))
        trial = self.start(installed, newer)
        machine = trial.machine
        passes = machine.trace("hal_system_settle_user_state")
        splash = machine.trace("app_show_splash")
        notices = machine.collect_notices()
        self.assertEqual(machine.run(until=lambda: self.backlight_lit(machine), until_ms=LIT_LIMIT_MS),
                         "condition met")
        lit = machine.milliseconds()
        self.assertTrue(passes)
        self.assertLess(lit, CONTINUITY_LIT_MS)
        self.assertEqual(notices[0], (english("STR_UPDATE"), english("STR_UPDATE_SAVING_SETTINGS")))
        self.assertEqual(trial.run_to_home_screen(), "condition met")
        self.assertGreater(splash[0] - lit, CONTINUITY_PASS_MS)
        self.assertIsNotNone(trial.fat().read("/" + IDENTITY.data_directory + "/backup/list.bin"))
        self.assertEqual(trial.fat().read(CONTINUITY_PATH), mark(build_of(newer)))
        self.assert_healthy(trial)

    def test_a_trial_start_whose_screen_timed_out_still_settles(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_image_harness import settings_file
        newer = self.newer_image()
        volume = Fat32Volume()
        volume.add_file(IDENTITY.update_file, newer)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b7=0), directory=IDENTITY.data_directory)
        installed = self.session(volume=volume, vbus=True, checkpoint=self.boot_trial_install)
        self.assertEqual(installed.machine.stop_reason, "reached board_wait_for_power_hold")
        trial = self.start(installed, newer)
        machine = trial.machine
        self.assertEqual(trial.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))
        machine.run(until_ms=SETTLE_MS - PASS_MS)
        self.assertFalse(self.backlight_lit(machine))
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))
        machine.run(until_ms=SETTLE_MS + PASS_MS)
        self.assert_healthy(trial)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 0))

    def test_trial_starts_held_on_power_until_the_restart_count_and_roll_back(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            machine = session.machine
            self.assertEqual(session.run_to_home_screen(), "condition met")
            pressed = machine.milliseconds()
            machine.hold_power(pressed, RESET_HOLD_MS + 2000)
            self.assertEqual(machine.run(until_ms=LIMIT_MS), "firmware reached hal_power_off")
            machine.continue_past_stop()
            self.assertEqual(machine.run(until_ms=LIMIT_MS), "system reset requested")
            self.assertGreaterEqual(machine.milliseconds() - pressed, RESET_HOLD_MS - SCAN_MS)
            self.assertLess(machine.milliseconds(), SETTLE_MS)
            self.assertEqual(machine.faults, [])
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        self.assert_rolled_back_from(session, newer)

    def switch_off_at_power_cut(self, session, limit_ms):
        machine = session.machine
        self.assertEqual(machine.run(until_ms=limit_ms), "firmware reached hal_power_off")
        machine.continue_past_stop()
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 5000),
                         "firmware reached board_power_cut")
        self.assertLess(machine.milliseconds(), SETTLE_MS)
        self.assertEqual(machine.faults, [])

    def test_a_trial_start_switched_off_by_a_low_battery_keeps_its_count(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer)
        self.assertEqual(trial.run_to_home_screen(), "condition met")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))
        trial.machine.adc_battery_value = LOW_BATTERY_ADC
        self.switch_off_at_power_cut(trial, SETTLE_MS)
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 1))

    def test_a_trial_start_on_an_empty_battery_is_not_counted_and_writes_nothing(self):
        newer = self.newer_image()
        trial = self.start(self.install_on_trial(newer), newer)
        trial.machine.adc_battery_value = EMPTY_BATTERY_ADC
        self.switch_off_at_power_cut(trial, LIT_LIMIT_MS)
        self.assertEqual(trial.card.writes, [])
        self.assertEqual(trial.changed_sectors(), [])
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, 0))

    def empty_starts_to_the_limit(self, newer, adc=EMPTY_BATTERY_ADC):
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            self.assertEqual(session.run_to_first_frame(), "condition met")
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        waiting = self.start(session, newer)
        waiting.machine.adc_battery_value = adc
        self.switch_off_at_power_cut(waiting, LIT_LIMIT_MS)
        self.assertEqual(self.firmware_writes(waiting, "slot_1"), [])
        self.assertEqual(waiting.slot_image("slot_1"), self.slot_bytes(newer))
        self.assertEqual(self.trial_record(waiting), (TRIAL_RUNNING, TRIAL_LIMIT))
        self.assertEqual(waiting.changed_sectors(), [])
        return waiting

    def test_a_due_rollback_waits_on_an_empty_battery_and_runs_once_charged(self):
        newer = self.newer_image()
        self.assert_rolled_back_from(self.empty_starts_to_the_limit(newer), newer)

    def test_a_due_rollback_waits_below_a_fifth_of_the_charge_and_runs_once_charged(self):
        newer = self.newer_image()
        waiting = self.empty_starts_to_the_limit(newer, LOW_MARGIN_ADC)
        self.assertGreater(waiting.panel.painted_pixels(), 0)
        self.assert_rolled_back_from(waiting, newer)

    def test_a_due_rollback_waits_on_an_empty_battery_and_runs_on_a_cable(self):
        newer = self.newer_image()
        waiting = self.empty_starts_to_the_limit(newer)
        rolling = self.start(waiting, newer)
        rolling.machine.adc_battery_value = EMPTY_BATTERY_ADC
        rolling.machine.vbus = True
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assert_healthy(rolling)
        self.assertEqual(rolling.slot_image("slot_1"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(rolling), (TRIAL_ROLLED_BACK, 0))
        restored = self.start(rolling, rolling.slot_image("slot_1") + self.image[-4:])
        machine = restored.machine
        machine.adc_battery_value = EMPTY_BATTERY_ADC
        machine.vbus = True
        machine.power_key_released_at_ms = 0
        machine.answer_waits_for_key(1)
        charge_frames = machine.trace("charge_art_draw")
        self.assertEqual(machine.run(until=lambda: charge_frames and self.backlight_lit(machine),
                                     until_ms=LIMIT_MS), "condition met")
        self.assertEqual(machine.reached["board_wait_for_key"], 1)
        self.assertIsNone(self.trial_record(restored))
        self.assert_healthy(restored)

    def themed_trial_volume(self, update):
        import theme_pack
        from player_emulator.fat_volume import Fat32Volume
        from test_21_theme_packs import ROOT, selection
        data = theme_pack.build(ROOT / "examples/themes/pocket-scope")
        volume = Fat32Volume()
        volume.add_file(IDENTITY.update_file, update)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_directory("themes", IDENTITY.data_directory)
        volume.add_file("scope.gtheme", data, directory=IDENTITY.data_directory + "/themes")
        volume.add_file("theme.bin", selection(data[20:36]), directory=IDENTITY.data_directory)
        volume.add_file("bluetooth.bin", BLUETOOTH_ON_RECORD, directory=IDENTITY.data_directory)
        return volume

    def test_themed_trial_starts_with_bluetooth_on_light_the_screen_without_a_key(self):
        newer = self.newer_image()
        session = self.session(volume=self.themed_trial_volume(newer), vbus=True,
                               checkpoint=self.boot_trial_install)
        self.assertEqual(session.machine.stop_reason, "reached board_wait_for_power_hold")
        self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))
        for _ in range(TRIAL_LIMIT + 1):
            session = self.start(session, newer)
            machine = session.machine
            extension_starts = machine.trace("board_extension_start")
            self.assertEqual(machine.run(until=lambda: self.backlight_lit(machine),
                                         until_ms=LIT_LIMIT_MS), "condition met")
            self.assertGreaterEqual(len(extension_starts), 1)
            lit_ms = machine.milliseconds()
            self.assertEqual(session.run_to_home_screen(), "condition met")
            self.assertEqual(len(extension_starts), 2)
            machine.run(until_ms=machine.milliseconds() + PASS_MS)
            self.assertTrue(self.backlight_lit(machine))
            self.assertGreater(len(session.panel.lit_sweeps()), 1)
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 1))
            self.assertGreaterEqual(machine.bluetooth.power_ups, 1)
            print(f"\n[trial start] lit at {lit_ms} ms")
            self.switch_off_with_power(session)
            self.assertEqual(machine.faults, [])
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, 0))

    def test_a_trial_build_that_never_settles_is_rolled_back_at_the_fourth_start(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, 3):
            session = self.start(session, newer)
            self.assertEqual(session.run_to_first_frame(), "condition met")
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        rolling = self.start(session, newer)
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assert_healthy(rolling)
        self.assertEqual(rolling.machine.reached["trial_boot_module_start"], 1)
        self.assertEqual(self.firmware_writes(rolling, "slot_2"), [])
        self.assert_written_header_last(rolling, "slot_1", self.image)
        self.assertEqual(rolling.slot_image("slot_1"), self.slot_bytes(self.image))
        self.assertEqual(rolling.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(rolling), (TRIAL_ROLLED_BACK, 0))
        kept = rolling.fat().read("/" + IDENTITY.data_directory + "/trial_diag.bin")
        self.assertEqual(len(kept), 512)
        self.assertEqual(kept[:8], struct.pack("<II", 0x54555344, 0x01000001 | 3 << 8 | (0x5B ^ 3) << 16))
        self.assertEqual(rolling.panel.lit_sweeps(), [])
        self.assert_rollback_reported(rolling)

    def assert_rollback_reported(self, previous):
        restored = self.start(previous, previous.slot_image("slot_1") + self.image[-4:])
        machine = restored.machine
        notices = machine.collect_notices()
        settles = machine.trace("user_state_module_settle")
        machine.answer_waits_for_key(1)
        limit = self.session_module.FRAME_LIMIT_MS
        self.assertEqual(machine.run(until=lambda: settles, until_ms=limit), "condition met")
        machine.run(until_ms=machine.milliseconds() + PASS_MS)
        self.assertEqual(machine.reached["board_wait_for_key"], 1)
        self.assertIn((english("STR_UPDATE_ROLLED_BACK"), english("STR_UPDATE_ROLLED_BACK_HINT")),
                      notices)
        self.assertIsNone(self.trial_record(restored))
        self.assert_healthy(restored)
        restored_again = self.start(restored, self.image)
        self.assertEqual(restored_again.run_to_first_frame(), "condition met")
        self.assertNotIn("trial_boot_module_start", restored_again.machine.reached)

    def test_a_rollback_after_a_cut_trial_pass_sets_a_later_format_settings_file_aside(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_image_harness import SETTINGS_VERSION, settings_file
        folder = "/" + IDENTITY.data_directory
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        running = b"DSUT" + bytes((TRIAL_RUNNING, 0, TRIAL_RUNNING ^ 0x5A, 1))
        volume.add_file("trial.bin", running.ljust(512, b"\0"), directory=IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0), directory=IDENTITY.data_directory)
        marked = self.session(volume=volume)
        self.assertEqual(marked.run_to_home_screen(), "condition met")
        self.assertTrue(marked.fat().exists(folder + "/continuity.bin"))
        lba = next(iter(marked.file_sectors(folder + "/settings.bin")))
        later = bytearray(marked.disk.read(lba, 1))
        later[4] = SETTINGS_VERSION + 1
        marked.disk.write(lba, bytes(later))
        rolled = b"DSUT" + bytes((TRIAL_ROLLED_BACK, 0, TRIAL_ROLLED_BACK ^ 0x5A, 1))
        marked.disk.write(next(iter(marked.file_sectors(self.trial_path()))), rolled.ljust(512, b"\0"))
        restored = self.start(marked, self.image)
        machine = restored.machine
        settles = machine.trace("user_state_module_settle")
        machine.answer_waits_for_key(1)
        self.assertEqual(machine.run(until=lambda: settles, until_ms=self.session_module.FRAME_LIMIT_MS),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PASS_MS)
        self.assert_healthy(restored)
        reader = restored.fat()
        self.assertTrue(reader.exists(folder + "/newer/settings.bin"))
        self.assertEqual(reader.read(folder + "/newer/settings.bin")[4], SETTINGS_VERSION + 1)
        if reader.exists(folder + "/settings.bin"):
            self.assertNotEqual(reader.read(folder + "/settings.bin")[:5], bytes(later[:5]))
        self.assertIsNone(self.trial_record(restored))

    def test_the_build_restored_by_a_rollback_loads_the_headphone_profile(self):
        from test_16_extension import headphone_bank
        from unicorn.arm_const import UC_ARM_REG_R2
        newer = self.newer_image()
        volume = self.debug_volume(root=[(IDENTITY.update_file, newer)])
        volume.add_file("headphones.bin", headphone_bank(1, 12, 18) + bytes(512), None,
                        IDENTITY.data_directory)
        session = self.session(volume=volume, vbus=True)
        self.assertEqual(self.boot_until_waiting_for_key(session), "reached board_wait_for_power_hold")
        for attempt in (1, 2, 3):
            session = self.start(session, newer)
            self.assertEqual(session.run_to_first_frame(), "condition met")
        rolling = self.start(session, newer)
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assertEqual(self.trial_record(rolling), (TRIAL_ROLLED_BACK, 0))
        restored = self.start(rolling, rolling.slot_image("slot_1") + self.image[-4:])
        machine = restored.machine
        ceilings = []
        machine.hook_symbol("hal_audio_set_headphones",
                            lambda: ceilings.append(machine.reg(UC_ARM_REG_R2) & 255))
        self.assertEqual(restored.run_until_waiting_for_key(presses=0), "reached board_wait_for_key")
        self.assertEqual(18, ceilings[-1], ceilings)
        self.assert_healthy(restored)

    def test_a_cut_after_a_rollback_restart_still_runs_the_continuity_pass(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            self.assertEqual(session.run_to_first_frame(), "condition met")
        rolling = self.start(session, newer)
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assertEqual(self.trial_record(rolling), (TRIAL_ROLLED_BACK, 0))
        cut = self.start(rolling, rolling.slot_image("slot_1") + self.image[-4:])
        settles = cut.machine.trace("user_state_module_settle")
        cut.machine.stop_at("app_start")
        self.assertEqual(cut.run_until_reset(), "reached app_start")
        self.assertEqual(cut.machine.reached["trial_boot_module_start"], 1)
        self.assertEqual(settles, [])
        self.assertEqual(self.trial_record(cut), (TRIAL_ROLLED_BACK, 0))
        self.assert_rollback_reported(cut)

    def test_a_failed_rollback_continuity_pass_is_retried_on_the_next_boot(self):
        volume = self.debug_volume()
        record = b"DSUT" + bytes((TRIAL_ROLLED_BACK, 0, TRIAL_ROLLED_BACK ^ 0x5A, 1))
        volume.add_file("trial.bin", record.ljust(512, b"\0"), None, IDENTITY.data_directory)
        session = self.session(volume=volume)
        machine = session.machine
        machine.stub_symbol("user_state_module_settle", lambda machine: 0)
        self.assertEqual(session.run_until_waiting_for_key(presses=0), "reached board_wait_for_key")
        self.assertEqual(self.trial_record(session), (TRIAL_ROLLED_BACK, 0))
        self.assert_rollback_reported(session)

    def test_a_non_enumerating_build_is_reset_by_power_and_rolled_back(self):
        newer = self.newer_image()
        broken = self.session_module.with_overlay_code(newer, self.usb_overlay_elf,
                                                       "usb_wait_for_host", HANG)
        session = self.install_on_trial(broken)
        self.assertEqual(session.slot_image("slot_1"), self.slot_bytes(broken))
        hung = self.start(session, newer, vbus=True)
        machine = hung.machine
        self.assertEqual(hung.run_to_first_frame(), "condition met")
        machine.run(until=lambda: machine.usb_connect_count >= 1, until_ms=LIMIT_MS)
        machine.run(until_ms=machine.milliseconds() + 2000)
        self.assertEqual(self.trial_record(hung), (TRIAL_RUNNING, 2))
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        pressed = machine.milliseconds()
        machine.hold_power(pressed, RESET_HOLD_MS + 2000)
        self.assertEqual(machine.run(until_ms=LIMIT_MS), "system reset requested")
        self.assertGreaterEqual(machine.milliseconds() - pressed, RESET_HOLD_MS - SCAN_MS)
        self.assertEqual(hung.slot_image("slot_2"), self.slot_bytes(self.image))
        again = self.start(hung, newer)
        self.assertEqual(again.run_to_first_frame(), "condition met")
        self.assertEqual(self.trial_record(again), (TRIAL_RUNNING, 3))
        rolling = self.start(again, newer)
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assertEqual(rolling.slot_image("slot_1"), self.slot_bytes(self.image))
        kept = rolling.fat().read("/" + IDENTITY.data_directory + "/trial_diag.bin")
        listen = self.diagnostics(kept)[0]
        self.assertEqual(listen[2] & 0xFF, 1)
        self.assert_rollback_reported(rolling)
        summary("non-enumerating rollback", rolling)

    def textless_start(self, previous, image):
        trial = self.start(previous, image)
        trial.machine.stub_symbol("hal_language_read", lambda machine: 0)
        trial.machine.note("board_wait_for_key")
        return trial, trial.machine.collect_notices()

    def assert_rolled_back_from(self, previous, image):
        rolling = self.start(previous, image)
        self.assertEqual(rolling.run_until_reset(), "system reset requested")
        self.assert_healthy(rolling)
        self.assertEqual(rolling.slot_image("slot_1"), self.slot_bytes(self.image))
        self.assertEqual(rolling.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assertEqual(self.trial_record(rolling), (TRIAL_ROLLED_BACK, 0))
        self.assertEqual(rolling.panel.lit_sweeps(), [])
        self.assert_rollback_reported(rolling)

    def test_a_trial_build_without_text_rolls_back_without_a_key_press(self):
        newer = self.newer_image()
        trial, notices = self.textless_start(self.install_on_trial(newer), newer)
        self.assertEqual(trial.run_until_reset(), "system reset requested")
        self.assert_healthy(trial)
        self.assertNotIn("board_wait_for_key", trial.machine.reached)
        self.assertNotIn(MISSING_TEXT, [message for _, message in notices])
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, TRIAL_LIMIT))
        self.assertEqual(trial.slot_image("slot_2"), self.slot_bytes(self.image))
        self.assert_rolled_back_from(trial, newer)

    def test_a_trial_build_that_loses_the_emmc_after_its_start_is_rolled_back_at_the_fourth_start(self):
        newer = self.newer_image()
        session = self.install_on_trial(newer)
        for attempt in (1, 2, TRIAL_LIMIT):
            session = self.start(session, newer)
            machine = session.machine
            machine.hook_symbol("board_jack_poll",
                                lambda machine=machine: setattr(machine.emmc_controller, "card", None))
            machine.note("board_wait_for_key")
            self.assertEqual(session.run_until_reset(), "system reset requested", attempt)
            self.assertNotIn("board_wait_for_key", machine.reached)
            self.assertEqual(self.trial_record(session), (TRIAL_RUNNING, attempt))
        self.assert_rolled_back_from(session, newer)

    def test_a_trial_build_waiting_at_the_missing_text_notice_is_never_settled(self):
        newer = self.newer_image()
        kept, notices = self.textless_start(self.install_on_trial(newer), newer)
        kept.machine.stub_symbol("board_trial_fail", lambda machine: 0)
        kept.machine.answer_waits_for_key(10)
        self.assertEqual(kept.machine.run(until_ms=SETTLE_MS + 5000), "time limit")
        self.assertEqual(notices[0], (IDENTITY.short_name, MISSING_TEXT))
        self.assertGreaterEqual(kept.machine.reached["board_wait_for_key"], 1)
        self.assertEqual(self.trial_record(kept), (TRIAL_RUNNING, 1))
        trial, _ = self.textless_start(kept, newer)
        trial.machine.answer_waits_for_key(10)
        self.assertEqual(trial.machine.run(until_ms=SETTLE_MS + 5000), "system reset requested")
        self.assertEqual(self.trial_record(trial), (TRIAL_RUNNING, TRIAL_LIMIT))
        self.assert_rolled_back_from(trial, newer)

    def escape_session(self, vbus=True, power_ms=ESCAPE_KEYS_MS, key=VOLUME_UP_KEY_ADC):
        session = self.session(vbus_at_start=vbus)
        machine = session.machine
        machine.host_ejects()
        machine.adc_key_value = key
        machine.hold_power(0, power_ms)
        return session, machine

    def assert_loader_reboot(self, session, pressed_ms):
        self.reach_loader_reboot(session, pressed_ms)
        self.assert_dark(session.machine)

    def reach_loader_reboot(self, session, pressed_ms):
        machine = session.machine
        self.assertEqual(machine.run(until_ms=pressed_ms + ESCAPE_KEYS_MS), "system reset requested")
        self.assert_healthy(session)
        self.assertEqual(machine.pmu.regs[LOADER_FLAG_REGISTER], LOADER_FLAG_VALUE & 0xFFFF)
        self.assertGreaterEqual(machine.milliseconds() - pressed_ms, ESCAPE_HOLD_MS - SCAN_MS)

    def assert_dark(self, machine):
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> BACKLIGHT_PIN & 1, 0)
        controls = [value for _, offset, value, *_ in machine.pwm_log if offset == PWM_CONTROL]
        self.assertIn(controls[-1:], ([], [0]))

    def watch_power_long(self, machine):
        from unicorn.arm_const import UC_ARM_REG_R1
        longs = []
        machine.hook_symbol("power_policy_key", lambda: longs.append(machine.milliseconds())
                            if machine.reg(UC_ARM_REG_R1) & 0xFFFF == POWER_LONG_EVENT else None)
        return longs

    def watch_skips(self, machine):
        skips = []
        machine.hook_symbol("player_skip", lambda: skips.append(machine.milliseconds()))
        return skips

    def plug_in_charging(self, machine):
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + SETTLE_ON_CABLE_MS)

    def hold_escape_keys_power_first(self, machine):
        pressed = machine.milliseconds()
        machine.hold_power(pressed, ESCAPE_KEYS_MS)
        machine.at_ms(pressed + POWER_FIRST_MS,
                      lambda: setattr(machine, "adc_key_value", VOLUME_UP_KEY_ADC))
        return pressed + POWER_FIRST_MS

    def hold_escape_keys(self, machine):
        pressed = machine.milliseconds()
        machine.adc_key_value = VOLUME_UP_KEY_ADC
        machine.hold_power(pressed, ESCAPE_KEYS_MS)
        return pressed

    def test_volume_up_and_power_held_with_a_cable_restart_into_the_usb_loader(self):
        session, machine = self.escape_session()
        self.assert_loader_reboot(session, 0)
        plugged, machine = self.escape_session(vbus=False, power_ms=ESCAPE_KEYS_MS + 1000)
        machine.at_ms(1000, lambda: setattr(machine, "vbus", True))
        self.assert_loader_reboot(plugged, 1000)

    def test_volume_up_and_power_held_on_the_charge_screen_restart_into_the_usb_loader(self):
        session, machine, *_ = self.charging_on_a_charger()
        self.assertEqual(machine.pmu_flag_writes, [])
        self.assert_loader_reboot(session, self.hold_escape_keys(machine))

    def test_volume_up_and_power_held_at_the_missing_text_notice_restart_into_the_usb_loader(self):
        session = self.session(vbus_at_start=True)
        session.damage_language_pack("slot_1")
        session.damage_language_pack("slot_2")
        machine = session.machine
        machine.host_ejects()
        machine.note("board_wait_for_key")
        self.assertEqual(machine.run(until=lambda: "board_wait_for_key" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        self.assert_loader_reboot(session, self.hold_escape_keys(machine))

    def boot_home_before_charging(self, session):
        session.run_to_home_screen()
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + SETTLE_ON_CABLE_MS)

    def test_the_escape_keys_on_home_beat_the_power_long_press(self):
        session = self.session(usb_answer=CHARGE_ANSWER, checkpoint=self.boot_home_before_charging)
        machine = session.machine
        self.plug_in_charging(machine)
        longs = self.watch_power_long(machine)
        self.reach_loader_reboot(session, self.hold_escape_keys(machine))
        self.assertEqual(longs, [])
        self.assert_dark(machine)

    def test_a_brushed_volume_up_leaves_a_held_power_switching_off(self):
        session = self.session(usb_answer=CHARGE_ANSWER, checkpoint=self.boot_home_before_charging)
        machine = session.machine
        self.plug_in_charging(machine)
        longs = self.watch_power_long(machine)
        pressed = machine.milliseconds()
        brushed = pressed + POWER_FIRST_MS
        machine.hold_power(pressed, ESCAPE_KEYS_MS)
        machine.at_ms(brushed, lambda: setattr(machine, "adc_key_value", VOLUME_UP_KEY_ADC))
        machine.at_ms(brushed + BRUSH_MS, lambda: setattr(machine, "adc_key_value", ADC_NO_KEY))
        self.assertEqual(machine.run(until=lambda: longs, until_ms=pressed + ESCAPE_KEYS_MS),
                         "condition met")
        self.assertGreaterEqual(longs[0], brushed + BRUSH_MS + POWER_LONG_MS)
        self.assertIsNone(machine.reset_requested)
        self.assert_healthy(session)

    def test_the_escape_keys_on_now_playing_neither_switch_off_nor_skip(self):
        from player_emulator.playback import PlaybackSnapshot, Rig
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  module_elfs=self.module_elfs,
                  prepare=lambda machine: setattr(machine, "usb_answer", CHARGE_ANSWER))
        rig.open_songs()
        rig.play_song(1)
        snapshot = PlaybackSnapshot(rig)
        for hold in (self.hold_escape_keys, self.hold_escape_keys_power_first):
            rig = snapshot.restore()
            machine = rig.machine
            self.plug_in_charging(machine)
            longs = self.watch_power_long(machine)
            skips = self.watch_skips(machine)
            pressed = hold(machine)
            self.reach_loader_reboot(rig.session, pressed)
            self.assertEqual((longs, skips), ([], []), hold.__name__)
            self.assert_dark(machine)

    def test_the_escape_keys_on_the_usb_mode_chooser_beat_the_power_long_press(self):
        session, machine = self.ejecting_session(None)
        machine.note("usb_modes")
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_modes" in machine.reached,
                                     until_ms=machine.milliseconds() + 3000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 500)
        longs = self.watch_power_long(machine)
        self.reach_loader_reboot(session, self.hold_escape_keys(machine))
        self.assertEqual(longs, [])
        self.assert_dark(machine)

    def test_the_escape_keys_in_a_storage_session_darken_the_screen_before_the_reset(self):
        session = self.session(vbus=True)
        machine = session.machine
        machine.host_leaves = lambda: None
        machine.note("usb_storage_session")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: "usb_storage_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 5000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 1000)
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> BACKLIGHT_PIN & 1, 1)
        machine.note("usb_session_storage_changed")
        self.assert_loader_reboot(session, self.hold_escape_keys(machine))
        self.assertNotIn("usb_session_storage_changed", machine.reached)

    def test_after_a_loader_restart_that_came_back_the_keys_wait_for_power_to_be_let_go(self):
        session, machine = self.escape_session(power_ms=ESCAPE_KEYS_MS + 1000)
        machine.stub_symbol("board_start_after_loader", lambda machine: 1)
        self.assertEqual(machine.run(until_ms=ESCAPE_KEYS_MS + 1000), "time limit")
        self.assertEqual(machine.pmu_flag_writes, [])
        self.assert_healthy(session)
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assert_loader_reboot(session, self.hold_escape_keys(machine))

    def test_the_escape_keys_without_a_cable_or_let_go_early_start_normally(self):
        for vbus, power_ms, key in ((False, ESCAPE_KEYS_MS, VOLUME_UP_KEY_ADC),
                                    (True, ESCAPE_HOLD_MS - 500, VOLUME_UP_KEY_ADC),
                                    (True, ESCAPE_KEYS_MS, 1023)):
            session, machine = self.escape_session(vbus, power_ms, key)
            self.assertEqual(session.run_to_first_frame(), "condition met", (vbus, power_ms, key))
            self.assertEqual(machine.run(until_ms=ESCAPE_KEYS_MS + 1000), "time limit",
                             (vbus, power_ms, key))
            self.assertEqual(machine.pmu_flag_writes, [], (vbus, power_ms, key))
            self.assert_healthy(session)

if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
