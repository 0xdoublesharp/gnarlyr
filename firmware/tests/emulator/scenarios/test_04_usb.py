import os
import struct
import sys
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    main,
    CABLE_NOTICED_LIMIT_MS,
    CABLE_STEADY_MS,
    STARTUP_WORK_MS,
    CHARGER_MS,
    CLOCK_SLACK_MS,
    CLOCK_TICK_MS,
    CODE_WINDOW_BYTES,
    HOME_USB_MODE_ROW,
    IDENTITY,
    KEY_HOLD_MS,
    KEY_SETTLE_MS,
    PROFILED_MS,
    PROFILE_BUCKET_BYTES,
    REPORT_START_LIMIT_MS,
    SETTINGS_PATH,
    USB_PHY_ON,
    USB_PHY_TUNING,
    USB_POWER_DOWN,
    USB_POWER_UP,
    echo_debug,
    make_image,
    LEAVE_FORCE_HOLD_MS,
    LEAVE_HOLD_MS,
    KEY_MENU,
    KEY_PLAY,
    TRAFFIC_MEASURE_MS,
    string_id,
    settings_file,
)
from player_emulator.devices import PWM_DUTY, PWM_PERIOD
from player_emulator.usb_storage_host import (
    EP_ENABLE,
    PACKET_OUT_DATA,
    PACKET_OUT_DONE,
    PACKET_SETUP_DATA,
    PACKET_SETUP_DONE,
    ScsiHost,
    StorageHost,
)

TRAFFIC_SAMPLE_MS = 500
COMMAND_GAPS_MS = (35, 180, 60, 250, 20, 140, 90, 210)
CAPTURE_GAP_MS = TRAFFIC_SAMPLE_MS
LIGHT_FRAMES_PER_S = 25
HOST_SECTORS_PER_MS = 40
BACK_TAP_MS = 150
NUDGE_MS = 1500
CARD_LUN = 1
CARD_LATE_MS = 1000
CARD_RETRY_MS = 1000
CARD_FOLLOW_SLACK_MS = 100
CARD_SETTLE_SLACK_MS = 150
CARD_LATER_MS = 2000
DETECT_GLITCH_MS = 20
LISTEN_TIMEOUT_MS = 15000
CARD_LEFT_MOUNTED_MS = 15000
HOST_POLL_MS = 1000
WARNING_MS = 60000
SCREEN_TIMEOUT_LIMIT_MS = 35000
EP_STALL = 1 << 21
EP_CLEAR_NAK = 1 << 26
PREVIEW_GET = (0xA1, 0x01, 0x0300, 1, 4)
PREVIEW_SET = (0x21, 0x09, 0x0300, 1, 4)
PREVIEW_BASELINE = 5
PREVIEW_TOKEN = 27
PREVIEW_TTL_MS = 5000


class ControlProbeHost(StorageHost):
    def __init__(self, machine):
        super().__init__(machine)
        self.control_replies = []
        self.stall_cleared_nak = False

    def control_write(self, is_in, number, endpoint, value):
        if is_in and number == 0 and value & EP_STALL:
            self.stall_cleared_nak = bool(value & EP_CLEAR_NAK)
        super().control_write(is_in, number, endpoint, value)
        endpoint.control &= ~EP_CLEAR_NAK

    def finish_in(self, number, endpoint):
        if number == 0:
            data = struct.pack("<%dI" % len(endpoint.words), *endpoint.words)
            self.control_replies.append(data[:endpoint.bytes])
        super().finish_in(number, endpoint)

    def probe(self, descriptor, length, language=0):
        self.request(0x80, 6, descriptor, language, length)

    def request(self, *fields, payload=None):
        request = struct.pack("<BBHHH", *fields)
        self.rx.extend(((0, PACKET_SETUP_DATA, request), (0, PACKET_SETUP_DONE, b"")))
        if payload is not None:
            self.rx.extend(((0, PACKET_OUT_DATA, payload), (0, PACKET_OUT_DONE, b"")))

    def control_stalled(self):
        return bool(self.inputs[0].control & self.outputs[0].control & EP_STALL)


class PlayerImageTest(PlayerImageHarness):
    def test_usb_control_recovers_after_unsupported_descriptor_probes(self):
        session, machine, host = self.control_probe_host()
        for descriptor in (0x0F00, 0x0A00, 0x03EE, 0x0304, 0x0400, 0x0500):
            with self.subTest(descriptor=hex(descriptor)):
                host.control_replies.clear()
                host.probe(descriptor, 255)
                self.run_control_probe(machine, host.control_stalled)
                self.assertTrue(host.stall_cleared_nak)
                self.assertTrue(host.outputs[0].control & EP_ENABLE)
                self.assertEqual([], host.control_replies)
                host.probe(0x0300, 255)
                self.run_control_probe(machine, lambda: bool(host.control_replies))
                self.assertEqual([bytes((4, 3, 9, 4))], host.control_replies)
                self.assertFalse((host.inputs[0].control | host.outputs[0].control) & EP_STALL)
        self.assert_control_reply(machine, host, (0x80, 6, 0x0100, 0, 0), b"")
        self.assert_healthy(session)

    def test_usb_endpoint_status_tracks_setting_and_clearing_halt(self):
        session, machine, host = self.control_probe_host()
        get_status = (0x82, 0, 0, 0x81, 2)
        self.assert_control_reply(machine, host, get_status, b"\x00\x00")
        self.assert_control_reply(machine, host, (0x02, 3, 0, 0x81, 0), b"")
        self.assert_control_reply(machine, host, get_status, b"\x01\x00")
        self.assert_control_reply(machine, host, (0x02, 1, 0, 0x81, 0), b"")
        self.assert_control_reply(machine, host, get_status, b"\x00\x00")
        self.assert_control_reply(machine, host, (0x00, 9, 0, 0, 0), b"")
        self.assertFalse(host.outputs[1].control & EP_ENABLE)
        self.assert_control_reply(machine, host, (0x80, 8, 0, 0, 1), b"\x00")
        self.assert_healthy(session)

    def test_usb_control_terminates_a_short_full_packet_with_a_zlp(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, machine, host = self.control_probe_host()
        payload = bytes((64, 3)) + bytes(62)
        address = 0x21000000
        machine.uc.mem_map(address, 4096)
        machine.uc.mem_write(address, payload)

        def full_packet_reply(core):
            reply = struct.pack("<B3xIH6x", 1, address, len(payload))
            core.uc.mem_write(core.reg(UC_ARM_REG_R0), reply)

        machine.stub_symbol("usb_device_setup", full_packet_reply)
        self.assert_control_reply(machine, host, (0x80, 6, 0x0303, 0x0409, 64), payload)
        host.control_replies.clear()
        host.probe(0x0303, 65, 0x0409)
        self.run_control_probe(machine, lambda: len(host.control_replies) >= 2)
        self.assertEqual([payload, b""], host.control_replies)
        self.assert_healthy(session)

    def test_storage_usb_preview_applies_brightness_while_serving_mass_storage(self):
        session, host, saved = self.preview_session()
        machine = session.machine
        host.probe(0x0200, 255)
        self.run_control_probe(machine, lambda: bool(host.control_replies))
        config = b"".join(host.control_replies)
        self.assertEqual((len(config), 2), (int.from_bytes(config[2:4], "little"), config[4]))
        entries = list(self.descriptors(config))
        interfaces = [entry[2:8] for entry in entries if entry[1] == 4]
        self.assertEqual([(0, 0x08), (1, 0x03)], [(entry[0], entry[3]) for entry in interfaces])
        hid = next(entry for entry in entries if entry[1] == 0x21)

        host.control_replies.clear()
        host.request(0x81, 6, 0x2200, 1, 255)
        self.run_control_probe(machine, lambda: bool(host.control_replies))
        descriptor = b"".join(host.control_replies)
        self.assertEqual((0x22, len(descriptor)), (hid[6], int.from_bytes(hid[7:9], "little")))
        self.assertTrue(descriptor.startswith(b"\x06\x5a\xff\x09\x01\xa1\x01"))
        self.assertIn(b"\x75\x08\x95\x04", descriptor)
        self.assertNotIn(b"\x85", descriptor)
        self.assertTrue(descriptor.endswith(b"\xb1\x02\xc0"))

        self.assert_preview(machine, host, PREVIEW_BASELINE)
        self.assert_brightness(machine, 46)
        self.send_preview(machine, host, 1, PREVIEW_TOKEN)
        self.send_preview(machine, host, 2, PREVIEW_TOKEN, 1, 8)
        self.assert_preview(machine, host, 8, PREVIEW_TOKEN, 1)
        self.assert_brightness(machine, 76)
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(0))
        block, status = scsi.read(0, 0, 1)
        self.assertEqual((0, 0), status)
        self.assertEqual(session.disk.read(session.layout["user_area"], 1), block)
        if self.board.partition_sectors:
            block, status = scsi.read(0, self.board.partition_sectors, 1)
            self.assertEqual((0, 0), status)
            self.assertEqual(session.disk.read(session.layout["volume_start"], 1), block)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))

        rejected = ((1, PREVIEW_TOKEN, 0, 0), (1, PREVIEW_TOKEN + 1, 0, 0),
                    (2, PREVIEW_TOKEN, 1, 2), (2, PREVIEW_TOKEN + 1, 2, 2))
        for request in rejected:
            self.assert_rejected_preview(machine, host, request)
            self.assert_preview(machine, host, 8, PREVIEW_TOKEN, 1)
        self.assert_brightness(machine, 76)
        self.send_preview(machine, host, 3, PREVIEW_TOKEN)
        self.assert_preview(machine, host, PREVIEW_BASELINE)
        self.assert_brightness(machine, 46)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))
        polls = machine.trace("usb_poll")
        applications = machine.trace("usb_preview_apply")
        self.assertEqual("condition met", machine.run(
            until=lambda: len(polls) >= 32, until_ms=machine.milliseconds() + 500))
        self.assertEqual(0, len(applications), f"Preview applied during {len(polls)} idle polls")
        self.assert_healthy(session)

    def test_storage_usb_preview_expires_and_rolls_back_on_unplug(self):
        session, host, saved = self.preview_session()
        machine = session.machine
        self.send_preview(machine, host, 1, PREVIEW_TOKEN)
        self.send_preview(machine, host, 2, PREVIEW_TOKEN, 1, 1)
        self.assert_preview(machine, host, 1, PREVIEW_TOKEN, 1)
        self.assert_brightness(machine, 20)

        machine.run(until_ms=machine.milliseconds() + 3800)
        self.send_preview(machine, host, 4, PREVIEW_TOKEN)
        renewed = machine.milliseconds()
        machine.run(until_ms=renewed + 1600)
        self.assert_preview(machine, host, 1, PREVIEW_TOKEN, 1)
        machine.run(until_ms=renewed + PREVIEW_TTL_MS + 200)
        self.assert_preview(machine, host, PREVIEW_BASELINE)
        self.assert_brightness(machine, 46)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))

        self.send_preview(machine, host, 1, PREVIEW_TOKEN + 1)
        self.send_preview(machine, host, 2, PREVIEW_TOKEN + 1, 1, 8)
        self.assert_preview(machine, host, 8, PREVIEW_TOKEN + 1, 1)
        machine.answer_waits_for_key(1)
        machine.note("usb_session_storage_changed")
        machine.vbus = False
        self.assertEqual(machine.run(until=lambda: not machine.usb_pulled_up,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_session_storage_changed" in machine.reached,
                                     until_ms=machine.milliseconds() + 4000), "condition met")
        self.assert_brightness(machine, 46)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))
        machine.run(until_ms=machine.milliseconds() + CABLE_STEADY_MS)
        machine.usb_reset_ack = False
        machine.usb.host = host = ControlProbeHost(machine)
        machine.vbus = True
        self.enumerate_control_probe(machine, host, machine.milliseconds() + 8000)
        self.assert_preview(machine, host, PREVIEW_BASELINE)
        self.assert_brightness(machine, 46)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))
        self.assert_healthy(session)

    def test_storage_usb_preview_rolls_back_when_only_internal_storage_is_ejected(self):
        from player_emulator.emmc import SparseDisk
        from player_emulator.fat_volume import Fat32Volume

        card = SparseDisk(1024 * 1024)
        Fat32Volume(fsinfo=True).write_to(card, 0)
        session, host, saved = self.preview_session(card)
        machine = session.machine
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(0))
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.send_preview(machine, host, 1, PREVIEW_TOKEN)
        self.send_preview(machine, host, 2, PREVIEW_TOKEN, 1, 8)
        self.assert_preview(machine, host, 8, PREVIEW_TOKEN, 1)
        self.assert_brightness(machine, 76)

        self.assertEqual((0, 0), scsi.eject(0))
        self.assert_preview(machine, host, PREVIEW_BASELINE)
        self.assert_brightness(machine, 46)
        self.assert_rejected_preview(machine, host, (1, PREVIEW_TOKEN + 1, 0, 0))
        self.assert_preview(machine, host, PREVIEW_BASELINE)
        block, status = scsi.read(CARD_LUN, 0, 1)
        self.assertEqual((0, 0), status)
        self.assertEqual(card.read(0, 1), block)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))
        self.assert_healthy(session)

    def descriptors(self, data):
        at = 0
        while at < len(data):
            length = data[at]
            self.assertGreaterEqual(length, 2)
            self.assertLessEqual(at + length, len(data))
            yield data[at:at + length]
            at += length

    def preview_session(self, card=None):
        from player_emulator.emmc import SdCard
        from player_emulator.fat_volume import Fat32Volume

        saved = settings_file(0, b6=PREVIEW_BASELINE)
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", saved, directory=IDENTITY.data_directory)
        session = self.session(vbus=True, volume=volume)
        if card is not None:
            session.machine.card_present = True
            session.machine.sd_controller.card = SdCard(card, session.machine)
        _, _, host = self.configure_control_probe(session)
        self.assertEqual(saved, session.fat().read(SETTINGS_PATH))
        return session, host, saved

    def send_preview(self, machine, host, operation, token, sequence=0, brightness=0):
        self.assert_control_reply(machine, host, PREVIEW_SET, b"",
                                  payload=bytes((operation, token, sequence, brightness)))

    def assert_rejected_preview(self, machine, host, request):
        host.control_replies.clear()
        host.request(*PREVIEW_SET, payload=bytes(request))
        self.run_control_probe(machine, lambda: host.control_stalled() or bool(host.control_replies))
        self.assertTrue(host.control_stalled())
        self.assertEqual([], host.control_replies)

    def assert_preview(self, machine, host, level, token=0, sequence=0):
        expected = [bytes((1, 0x10 | level, token, sequence))]
        deadline = machine.milliseconds() + 1000
        reply = self.control_reply(machine, host, PREVIEW_GET)
        while reply != expected and machine.milliseconds() < deadline:
            machine.run(until_ms=min(machine.milliseconds() + 20, deadline))
            reply = self.control_reply(machine, host, PREVIEW_GET)
        self.assertEqual(expected, reply)

    def assert_brightness(self, machine, percent):
        self.assertTrue(self.backlight_lit(machine))
        registers = {offset: value for _, offset, value, _, _ in machine.pwm_log}
        period = registers[PWM_PERIOD]
        self.assertEqual(period - period * percent // 100, registers[PWM_DUTY])

    def control_probe_host(self):
        session = self.session(vbus=True)
        session.machine.stub_symbol("msc_finished", lambda machine: 0)
        return self.configure_control_probe(session)

    def configure_control_probe(self, session):
        machine = session.machine
        machine.host_stays = True
        host = ControlProbeHost(machine)
        machine.usb.host = host
        session.run_to_first_frame()
        self.enumerate_control_probe(machine, host, self.session_module.FRAME_LIMIT_MS)
        return session, machine, host

    def enumerate_control_probe(self, machine, host, limit):
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=limit), "condition met")
        host.enumerate()
        self.run_control_probe(machine, lambda: host.configured() and host.control_replies)
        self.assertEqual([b""], host.control_replies)
        host.control_replies.clear()

    def assert_control_reply(self, machine, host, fields, expected, *, payload=None):
        self.assertEqual([expected], self.control_reply(machine, host, fields, payload))

    def control_reply(self, machine, host, fields, payload=None):
        host.control_replies.clear()
        host.request(*fields, payload=payload)
        self.run_control_probe(machine, lambda: bool(host.control_replies))
        return host.control_replies

    def run_control_probe(self, machine, complete):
        self.assertEqual(machine.run(until=complete, until_ms=machine.milliseconds() + 250),
                         "condition met")

    def test_the_usb_session_and_the_update_check_run_from_the_usb_overlay(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        session = self.session(files=[(self.update_file, self.image, None)], vbus=True)
        machine = session.machine
        renderers = []
        machine.hook_symbol("app_set_usb_renderer",
                            lambda: renderers.append(machine.reg(UC_ARM_REG_R0)))
        self.assertIn("usb_screen_draw", machine.overlays[0].symbols)
        self.assertNotIn("usb_screen_draw", machine.symbols)
        machine.note("usb_screen_draw")
        machine.note("updater_check")
        machine.note("usb_storage_session")
        session.run_to_first_frame()
        self.assertFalse(machine.overlays[0].loaded(machine))
        self.assertFalse(any(renderers))
        self.assertEqual(session.run_through_update_check(),
                         "reached usb_session_storage_changed")
        self.assertTrue(machine.overlays[0].loaded(machine))
        window = range(make_image.OVERLAY_BASE, make_image.OVERLAY_BASE + make_image.OVERLAY_CAPACITY)
        self.assertIn(machine.current_pc(), window)
        self.assertEqual(machine.reached["usb_storage_session"], 1)
        self.assertEqual(machine.reached["updater_check"], 1)
        self.assertGreater(machine.reached.get("usb_screen_draw", 0), 0)
        self.assertTrue(session.usb_overlay_reads("slot_1"))
        self.assertEqual(session.usb_overlay_reads("slot_2"), [])
        self.assertEqual(renderers[-1] & ~1, machine.overlays[0].symbols["usb_screen_draw"])
        machine.continue_past_stop()
        self.assertEqual(machine.run(until=lambda: renderers[-1] == 0,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        self.assert_healthy(session)

    def test_a_usb_session_starts_by_writing_a_debug_report(self):
        session = self.session(vbus=True)
        machine = session.machine
        marks = {}
        for name in ("usb_storage_session", "debug_report_write", "usb_silence_audio"):
            self.mark(machine, marks, name)
        self.mark(machine, marks, "sd_start", after="debug_report_write")
        self.assertEqual(self.boot_until_waiting_for_key(session),
                         "reached usb_session_storage_changed")
        started, served = marks["usb_storage_session"], marks["usb_silence_audio"]
        report_ms = (marks["sd_start"][1] - marks["debug_report_write"][1]) / 1000
        report = self.read_report(session)
        values = report["values"]
        self.assertFalse(report["truncated"])
        self.assertEqual(report["unread_lines"], [])
        self.assertEqual((values["report.sequence"], values["report.reason"],
                          values["report.cold_start"]), (1, "usb_session", 1))
        self.assertEqual(values["firmware.name"], IDENTITY.name)
        self.assertEqual(values["firmware.version"], IDENTITY.version)
        self.assertEqual(values["firmware.build"],
                         self.image[0x30:0x38].rstrip(b"\0").decode("ascii"))
        self.assertTrue(started[1] // 1000 - CLOCK_SLACK_MS <= values["uptime_ms"]
                        <= served[1] // 1000 + CLOCK_SLACK_MS)
        self.assertIn(values["clock_mhz"], (96, 200))
        self.assertTrue(values["core0.idle_us"] <= values["core0.clock_us"])
        self.assertTrue(3900 <= values["battery.millivolts"] <= 4100)
        self.assertEqual(values["battery.usb_power"], 1)
        self.assertEqual((values["power.vbus"], values["power.usb_powered"],
                          values["power.charge_pin"]), (1, 1, 1))
        self.assertEqual((values["power.adc_raw"], values["power.adc_millivolts"]), (819, 3999))
        self.assertEqual(values["power.gauge_millivolts"], 3999)
        self.assertEqual(values["power.percent_shown"], values["battery.percent"])
        self.assertEqual((values["power.capped"], values["power.held"]), (0, 0))
        self.assertEqual((values["start.count"], values["start.warm"]), (1, 0))
        self.assertIsNone(values["start.previous_uptime_ms"])
        self.assertIsNone(values["fault.pc"])
        self.assertEqual(values["usb.last_end"], "none")
        self.assertIsNone(values["usb.internal_sectors_written"])
        self.assertEqual((values["audio.state"], values["audio.running"]), ("stopped", 0))
        self.assertIsNone(values["audio.underruns"])
        self.assertEqual(values["frame.count"] == 0, values["frame.total_avg_us"] is None)
        kinds = [event["kind"] for event in report["events"]]
        details = [event["kind"] + " " + event["detail"].split()[0] for event in report["events"]]
        self.assertEqual(details[:2], ["power 0", "scan emmc_ok"])
        self.assertEqual(kinds[2], "screen")
        self.assertEqual(details[3:5], ["power 1", "supply 7"])
        self.assertEqual(report["events"][3]["time_ms"], report["events"][4]["time_ms"])
        self.assertEqual(details.count("scan emmc_ok"), 1)
        self.assertEqual(kinds[-1], "usb_start")
        self.assertEqual(values["events.recorded"], len(kinds))
        self.assertEqual(values["profile.state"], "off")
        self.assertEqual(values["profile.samples"], 0)
        self.assertEqual(values["profile.code_base"], make_image.CODE_BASE)
        self.assertEqual(values["profile.bucket_bytes"], PROFILE_BUCKET_BYTES)
        self.assertEqual(values["profile.buckets"], -(-CODE_WINDOW_BYTES // PROFILE_BUCKET_BYTES))
        self.assertEqual(report["profile_buckets"], {})
        sectors = session.file_sectors(self.report_path(session))
        stamps = [stamp for stamp, lba, count in session.card.writes if lba in sectors]
        self.assertTrue(stamps)
        self.assertTrue(all(started[0] < stamp < served[0] for stamp in stamps))
        delay_ms = (served[1] - started[1]) / 1000
        self.assertLess(delay_ms, REPORT_START_LIMIT_MS)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        text_bytes = len(session.fat().read(self.report_path(session)).rstrip(b"\n"))
        print("\n[debug report] %d bytes of text, written in %.1f ms; %.1f ms from the session's "
              "start to serving the host" % (text_bytes, report_ms, delay_ms))

    def test_a_damaged_report_module_only_costs_the_report(self):
        for number in (22, 23):
            with self.subTest(module=number):
                session = self.session(vbus=True)
                for slot in ("slot_1", "slot_2"):
                    session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
                machine = session.machine
                machine.note("usb_session_storage_changed")
                machine.answer_waits_for_key(4)
                session.run_to_first_frame()
                self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
                self.assertTrue(session.module_reads("slot_1", number))
                self.assertTrue(session.module_reads("slot_2", number))
                reports = session.fat().list("/" + IDENTITY.data_directory + "/debug")
                self.assertEqual([], [name for name in reports if name.startswith("report")])
                self.assert_healthy(session)

    def test_a_second_session_reports_the_first_and_reuses_the_report_file(self):
        from player_emulator.fat_volume import Fat32Volume
        session = self.session(vbus=True, volume=Fat32Volume.for_board(self.board, fsinfo=True))
        machine = session.machine
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(4)
        session.run_to_first_frame()
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        first_sectors = session.file_sectors(self.report_path(session))
        steps = machine.trace("app_step")
        self.assertEqual(machine.run(until=lambda: len(steps) >= 2,
                                     until_ms=machine.milliseconds() + self.session_module.FRAME_LIMIT_MS),
                         "condition met")
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        report = self.read_report(session)
        values = report["values"]
        self.assertGreaterEqual(values["frame.count"], 1)
        self.assertGreater(values["frame.total_avg_us"], 0)
        self.assertEqual(values["usb.last_end"], "unplugged")
        self.assertEqual(values["usb.left_mounted"], 1)
        self.assertEqual(values["usb.internal_sectors_written"], 0)
        kinds = [event["kind"] for event in report["events"]]
        self.assertEqual(kinds.count("usb_start"), 2)
        self.assertEqual(kinds.count("usb_end"), 1)
        powers = [event["detail"] for event in report["events"] if event["kind"] == "power"]
        self.assertEqual(powers[-3:], ["1 1", "0 1", "1 1"])
        self.assertTrue(all(power.startswith("0 ") for power in powers[:-3]), powers)
        self.assertEqual(values["power.samples"], 1)
        sample = report["power_samples"][0]
        self.assertEqual((sample["vbus"], sample["charge_pin"], sample["playing"],
                          sample["usb_powered"]), (True, True, False, False))
        self.assertEqual((values["power.vbus"], values["power.usb_powered"]), (1, 1))
        self.assertEqual((sample["minute"], sample["millivolts"]), (0, 3999))
        self.assertEqual(sample["percent"], values["battery.percent"])
        self.assertEqual((values["report.sequence"], values["report.cold_start"]), (2, 1))
        self.assertEqual(session.file_sectors(self.report_path(session)), first_sectors)
        self.assertEqual(session.fat().list("/" + IDENTITY.data_directory + "/debug"),
                         ["report0.txt"])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_an_unplug_warning_nobody_answers_closes_after_a_minute_and_the_screen_turns_off(self):
        session = self.session()
        machine = session.machine
        warned = machine.trace("board_wait_for_key")
        closed = machine.trace("usb_session_storage_changed")
        clocks = []
        for name in ("usb_storage_session", "usb_session_stop_listening", "board_wait_for_key"):
            machine.hook_symbol(name, lambda: clocks.append(machine.core_hz))
        self.usb_ready_home(session)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: closed, until_ms=WARNING_MS + 30000),
                         "condition met")
        self.assertEqual(len(warned), 1)
        self.assertEqual(clocks, [96_000_000, 200_000_000, 96_000_000])
        self.assertGreaterEqual(closed[0] - warned[0], WARNING_MS - CLOCK_SLACK_MS)
        self.assertLess(closed[0] - warned[0], WARNING_MS + 1000)
        asleep = machine.symbols["panel_asleep"]
        self.assertEqual(machine.run(until=lambda: machine.read_memory(asleep, 1)[0] == 1,
                                     until_ms=machine.milliseconds() + SCREEN_TIMEOUT_LIMIT_MS),
                         "condition met")
        self.assert_healthy(session)

    def test_a_cable_must_hold_for_a_second_before_usb_is_powered_up(self):
        session = self.session()
        machine = session.machine
        listens = machine.trace("usb_session_listen")
        self.usb_ready_home(session)
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + 700)
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertEqual(listens, [])
        self.assertEqual(machine.usb_log, [])
        machine.vbus = True
        plugged_ms = machine.milliseconds()
        machine.run(until=lambda: listens, until_ms=plugged_ms + 3000)
        self.assertEqual(len(listens), 1)
        self.assertGreaterEqual(listens[0], plugged_ms + CABLE_STEADY_MS - CLOCK_TICK_MS)
        self.assertLess(listens[0], plugged_ms + CABLE_STEADY_MS + CABLE_NOTICED_LIMIT_MS)
        self.assert_healthy(session)

    def test_on_a_charger_usb_times_out_and_the_menu_reconnects_without_unplugging(self):
        session = self.session_after_guide()
        machine = session.machine
        for name in ("usb_session_storage_changed", "usb_power_down"):
            machine.note(name)
        machine.answer_waits_for_key(4)
        machine.host_absent = True
        session.run_to_home_screen()
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + CHARGER_MS)
        self.assertEqual([event for _, event in machine.usb_log], ["soft disconnect", "pull-up on"])
        self.assertNotIn("usb_power_down", machine.reached)
        self.assertEqual(machine.run(until=lambda: "usb_power_down" in machine.reached,
                                     until_ms=machine.milliseconds() + LISTEN_TIMEOUT_MS),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + 1000)
        self.assertEqual(machine.reached["usb_power_down"], 1)
        self.assertEqual(machine.usb_log[-1][1], "soft disconnect")
        self.assertEqual(machine.usb_connect_count, 1)
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        machine.host_arrives()
        self.dac_menu_step(machine, HOME_USB_MODE_ROW)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, -1)
        self.dac_menu_choose(machine)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.usb_connect_count, 3)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        self.print_usb_log("charger timeout, then menu connect", machine)

    def test_usb_power_up_writes_the_words_stock_writes(self):
        session = self.session(vbus=True)
        machine = session.machine
        self.assertEqual(self.boot_until_waiting_for_key(session),
                         "reached usb_session_storage_changed")
        log = [entry for entry in machine.register_log if entry[0] in ("grf", "cru")]
        up = self.index_of(log, USB_POWER_UP + USB_PHY_ON + USB_PHY_TUNING)
        self.assertIsNotNone(up)
        self.assertIsNotNone(self.index_of(log, USB_POWER_DOWN, up))
        self.assert_healthy(session)

    def test_usb_sense_debug_commands_restore_automatic_power(self):
        session, machine, report = self.run_probe_script(
            ["usb_sense kept_on", "wait 100", "usb_sense normal"])
        self.assertEqual(report["values"]["script.state"], "finished")
        self.assertEqual([line["status"] for line in report["script"]["lines"]], ["ok"] * 5)
        self.assertNotEqual(report["values"]["usb.sense_mode"], "kept_on")
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_the_profiler_row_fills_a_histogram_the_host_tool_symbolises(self):
        session = self.session()
        machine = session.machine
        self.assertEqual(make_image.EXTENSION2_MODULE_BASE,
                         machine.symbols["device_profile_overlay_base"])
        self.assertEqual(make_image.EFFECTS_MODULE_BASE + make_image.EFFECTS_MODULE_CAPACITY,
                         machine.symbols["device_profile_overlay_base"] +
                         machine.symbols["device_profile_overlay_bytes"])
        machine.note("hal_system_return_scratch")
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(4)
        machine.run(until=lambda: "hal_system_return_scratch" in machine.reached,
                    until_ms=self.session_module.FRAME_LIMIT_MS)
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.switch_profiler_on(machine)
        switched_ms = machine.milliseconds()
        machine.run(until_ms=switched_ms + PROFILED_MS)
        marks = {}
        self.mark(machine, marks, "usb_silence_audio")
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        report = self.read_report(session)
        values = report["values"]
        self.assertEqual(values["profile.state"], "on")
        served_ms = marks["usb_silence_audio"][1] // 1000
        self.assertTrue(PROFILED_MS <= values["profile.samples"]
                        <= served_ms - switched_ms + KEY_SETTLE_MS + KEY_HOLD_MS)
        self.assertTrue(abs(values["uptime_ms"] - served_ms) <= REPORT_START_LIMIT_MS)
        nm_text = echo_debug.run_nm(self.elf)
        profile = echo_debug.symbolise(report, nm_text, top=100000)
        self.assertTrue(profile["consistent"])
        shares = profile["shares_ms"]
        self.assertGreater(shares["code"], PROFILED_MS // 10)
        self.assertGreater(shares["idle"], PROFILED_MS // 10)
        self.assertEqual(shares["other"], 0)
        attributed = sum(row["ms"] for row in profile["functions"])
        self.assertTrue(abs(attributed - profile["shares_ms"]["code"]) <= 1)
        self.assertGreater(len(profile["functions"]), 5)
        self.assertNotIn(echo_debug.UNATTRIBUTED, [row["name"] for row in profile["functions"][:3]])
        self.assertTrue(any(row["name"].endswith(".c") for row in profile["files"]))
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        print("\n[profile] %d samples, %s; top functions: %s" % (
            profile["samples"], shares, ", ".join("%s %.0f ms" % (row["name"], row["ms"])
                                          for row in profile["functions"][:5])))


    def test_player_eject_times_out_and_retries_until_both_drives_are_ejected(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.usb_storage_host import ScsiHost

        session = self.session(vbus=True)
        machine = session.machine
        card = SparseDisk(1024 * 1024)
        Fat32Volume(fsinfo=True).write_to(card, 0)
        machine.card_present = True
        machine.sd_controller.card = SdCard(card, machine)
        machine.host_stays = True
        host = ControlProbeHost(machine)
        machine.usb.host = host
        machine.note("usb_session_storage_changed")
        machine.note("board_wait_for_key")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.run_control_probe(machine, host.configured)
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(0))
        self.assertTrue(scsi.until_ready(CARD_LUN))

        initial = self.control_reply(machine, host, PREVIEW_GET)
        self.assertEqual(1, len(initial))
        brightness = initial[0][1]
        self.assertIn(brightness, range(0x11, 0x1B))

        def status(kind, request=0):
            self.assert_control_reply(machine, host, PREVIEW_GET,
                                      bytes((kind, brightness, 0, request)))

        status(1)
        shown = set()
        machine.hook_symbol("i18n_text", lambda: shown.add(machine.reg(UC_ARM_REG_R0)))
        disconnecting = string_id("STR_USB_STATE_LEAVING")
        eject_on_computer = string_id("STR_USB_EJECT_FIRST")
        pressed = self.hold_back(machine, LEAVE_FORCE_HOLD_MS)
        machine.run(until_ms=pressed + LEAVE_FORCE_HOLD_MS + 300)
        status(2, 1)
        self.assertIn(disconnecting, shown)
        self.assertNotIn(eject_on_computer, shown)
        self.assertTrue(scsi.until_ready(CARD_LUN))
        machine.run(until_ms=pressed + LEAVE_HOLD_MS + CARD_LEFT_MOUNTED_MS + 300)
        status(1)
        self.assertIn(eject_on_computer, shown)
        self.assertTrue(scsi.until_ready(0))
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertNotIn("usb_session_storage_changed", machine.reached)

        shown.clear()
        tapped = self.hold_back(machine, BACK_TAP_MS)
        machine.run(until_ms=tapped + BACK_TAP_MS + 300)
        self.assertIn(string_id("STR_USB_STATE_CONNECTED"), shown)
        status(1)

        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=pressed + LEAVE_HOLD_MS + 300)
        status(2, 2)
        tapped = self.hold_back(machine, BACK_TAP_MS)
        machine.run(until_ms=tapped + BACK_TAP_MS + 300)
        status(1)

        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=pressed + LEAVE_HOLD_MS + 300)
        status(2, 3)
        self.assertEqual((0, 0), scsi.eject(CARD_LUN))
        self.assertTrue(scsi.until_ready(0))
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        self.assertEqual((0, 0), scsi.eject(0))
        self.assertEqual(self.session_ended(machine), "condition met")
        self.assertNotIn("board_wait_for_key", machine.reached)
        self.assert_healthy(session)

    def test_a_short_hold_keeps_mounted_storage_available_after_writes_stop(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, machine, state, applied, removed = self.staying_storage_session(quiet=False)
        shown = set()
        machine.hook_symbol("i18n_text", lambda: shown.add(machine.reg(UC_ARM_REG_R0)))
        disconnecting = string_id("STR_USB_STATE_LEAVING")
        connected = string_id("STR_USB_STATE_CONNECTED")
        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        released = pressed + LEAVE_HOLD_MS
        self.assertEqual(machine.run(until=lambda: disconnecting in shown, until_ms=released + 300),
                         "condition met", "Holding Back should show that it is disconnecting")
        shown.clear()
        self.assertEqual(machine.run(until=lambda: disconnecting in shown, until_ms=released + 600),
                         "condition met", "Releasing Back should leave the eject attempt on screen")
        machine.run(until_ms=released + 3000)
        hint = "STR_HINT_RETURN" if self.board.has_wheel else "STR_USB_WAITING_HINT"
        self.assertIn(string_id(hint), shown)
        self.assertNotIn(string_id("STR_USB_EJECT_FIRST"), shown)
        self.assertNotIn(connected, shown)
        self.assertEqual(removed, [])
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        tapped = self.hold_back(machine, BACK_TAP_MS)
        self.assertEqual(machine.run(until=lambda: connected in shown,
                                     until_ms=tapped + BACK_TAP_MS + 500),
                         "condition met", "Tapping Back should restore the USB screen")
        state["quiet"] = True
        machine.run(until_ms=machine.milliseconds() + 3000)
        self.assertEqual(removed, [])
        self.assertEqual(applied, [])
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        self.assertNotIn("board_wait_for_key", machine.reached)
        self.assert_healthy(session)

    def test_a_second_hold_while_the_computer_writes_ends_like_an_unplug(self):
        session, machine, _, applied, removed = self.staying_storage_session(quiet=False)
        machine.answer_waits_for_key(4)
        requested = self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=requested + LEAVE_HOLD_MS + 300)
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        pressed = self.hold_back(machine, LEAVE_FORCE_HOLD_MS)
        if self.board.has_wheel:
            machine.at_ms(pressed + LEAVE_FORCE_HOLD_MS + 500, machine.press_neo_select)
        self.assertEqual(self.session_ended(machine), "condition met")
        self.assertEqual(removed, [])
        self.assertEqual(applied, [0])
        self.assertIn("board_wait_for_key", machine.reached)
        self.assertGreaterEqual(machine.milliseconds() - pressed, 3000 - CLOCK_SLACK_MS)
        self.assert_healthy(session)

    def test_the_traffic_graph_redraws_twice_a_second_and_leaves_the_usb_loop_room(self):
        from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2
        session, machine, _, _, _ = self.staying_storage_session(quiet=True)
        if "msc_sectors_moved" not in machine.overlays[0].symbols:
            rate, gap = self.poll_rate(machine, TRAFFIC_MEASURE_MS)
            print("\n[storage before] usb_poll %.0f/s, longest gap %.2f ms" % (rate, gap / 1000))
            return
        host = {"from_ms": None}

        def moved(machine):
            if host["from_ms"] is None or not machine.reg(UC_ARM_REG_R1):
                return 0
            return (machine.milliseconds() - host["from_ms"]) * HOST_SECTORS_PER_MS

        def commands(machine):
            if host["from_ms"] is None or machine.reg(UC_ARM_REG_R1) != 0 or not machine.reg(UC_ARM_REG_R2):
                return 0
            elapsed, count = machine.milliseconds() - host["from_ms"], 0
            while elapsed >= COMMAND_GAPS_MS[count % len(COMMAND_GAPS_MS)]:
                elapsed -= COMMAND_GAPS_MS[count % len(COMMAND_GAPS_MS)]
                count += 1
            return count

        machine.stub_symbol("msc_sectors_moved", moved)
        if "msc_lun_commands" in machine.overlays[0].symbols:
            machine.stub_symbol("msc_lun_commands", commands)
        statuses = machine.trace("app_show_usb_status")
        areas = machine.trace("app_show_usb_area")
        polls = self.poll_stamps(machine)
        still_rate, still_gap = self.poll_rate(machine, TRAFFIC_MEASURE_MS, polls)
        self.assertEqual(areas, [])
        host["from_ms"] = machine.milliseconds()
        machine.run(until_ms=machine.milliseconds() + TRAFFIC_SAMPLE_MS + 100)
        areas.clear()
        moving_rate, moving_gap = self.poll_rate(machine, TRAFFIC_MEASURE_MS, polls)
        samples = TRAFFIC_MEASURE_MS // TRAFFIC_SAMPLE_MS
        lights = LIGHT_FRAMES_PER_S * TRAFFIC_MEASURE_MS // 1000
        self.assertGreaterEqual(len(areas), 2 * samples - 2)
        self.assertLessEqual(len(areas), 2 * samples + 2 + lights)
        self.assertEqual(statuses, [])
        self.capture_frames(machine)
        self.assertEqual(statuses, [])
        self.assert_healthy(session)
        print("\n[traffic graph] usb_poll %.0f/s still, %.0f/s while redrawing (%.1f %% fewer); "
              "longest gap %.2f ms still, %.2f ms while redrawing; %d area frames"
              % (still_rate, moving_rate, 100 * (1 - moving_rate / still_rate), still_gap / 1000,
                 moving_gap / 1000, len(areas)))

    def capture_frames(self, machine):
        directory = os.environ.get("ECHO_USB_CAPTURES")
        for frame in range(3):
            machine.run(until_ms=machine.milliseconds() + CAPTURE_GAP_MS)
            if directory:
                pixels = struct.pack("<%dH" % len(machine.panel.frame), *machine.panel.frame)
                count = len(machine.panel.frame)
                png = echo_debug.png_bytes(machine.panel.width, machine.panel.height,
                                           echo_debug.rgb888(pixels, count))
                Path(directory, "copy-frame-%d.png" % (frame + 1)).write_bytes(png)

    def test_menu_shows_the_details_and_a_back_tap_only_reminds_to_hold(self):
        session, machine, _, applied, removed = self.staying_storage_session(quiet=True)
        if "usb_meter_sample" not in machine.overlays[0].symbols:
            return
        statuses = machine.trace("app_show_usb_status")
        areas = machine.trace("app_show_usb_area")
        machine.run(until_ms=machine.milliseconds() + 2000)
        self.assertEqual(areas, [])
        self.hold_back(machine, BACK_TAP_MS)
        machine.run(until_ms=machine.milliseconds() + BACK_TAP_MS + 200)
        self.assertEqual(statuses, [])
        self.assertEqual(len(areas), 1)
        machine.run(until_ms=machine.milliseconds() + NUDGE_MS)
        self.assertEqual(len(areas), 2)
        self.assertEqual(statuses, [])
        if self.board.has_wheel:
            machine.rotate_wheel(1, delay_ms=20)
        else:
            machine.press_key(KEY_MENU, delay_ms=20, hold_ms=BACK_TAP_MS)
        machine.run(until_ms=machine.milliseconds() + BACK_TAP_MS + 200)
        self.assertEqual(len(statuses), 1)
        self.hold_back(machine, BACK_TAP_MS)
        machine.run(until_ms=machine.milliseconds() + BACK_TAP_MS + 200)
        self.assertEqual(len(statuses), 2)
        self.assertEqual(removed, [])
        self.assertEqual(applied, [])
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        self.assert_healthy(session)

    def test_usb_storage_samples_charging_between_header_updates(self):
        session, machine, _, _, _ = self.staying_storage_session()
        self.assert_usb_charge_sampling(machine)
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        self.assert_healthy(session)

    def test_usb_storage_header_catches_a_battery_change_made_as_the_session_starts(self):
        from unicorn.arm_const import UC_ARM_REG_LR
        session = self.session(vbus=True)
        machine = session.machine
        machine.host_stays = True
        machine.stub_symbol("msc_finished", lambda machine: 0)
        display = machine.symbols["board_power_display"]
        areas = machine.trace("app_show_usb_area")
        draws, poked = [], []

        def poke():
            if not poked:
                shown = machine.read_memory(display + 1, 1)[0]
                machine.uc.mem_write(display + 1, bytes([shown + 5]))
                poked.append(len(areas))

        def drawn():
            draws.append(machine.milliseconds())
            if len(draws) == 2:
                machine.add_address_hook(machine.reg(UC_ARM_REG_LR) & ~1, poke)

        machine.hook_symbol("app_show_usb_status", drawn)
        sessions = machine.trace("usb_storage_session")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: sessions,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        self.assertEqual(
            machine.run(until=lambda: poked, until_ms=machine.milliseconds() + 4000),
            "condition met")
        self.assertEqual(
            machine.run(until=lambda: len(areas) > poked[0],
                        until_ms=machine.milliseconds() + 2500),
            "condition met")
        self.assert_healthy(session)

    def test_a_card_not_ready_at_connect_appears_on_the_screen_and_to_the_host_once_it_answers(self):
        from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        session = self.session(vbus=True)
        machine = session.machine
        machine.card_present = True
        machine.host_stays = True
        machine.stub_symbol("msc_finished", lambda machine: 0)
        machine.stub_symbol("usb_activity_quiet", lambda machine: 1)
        media, notes = [], []
        machine.hook_symbol("msc_set_media", lambda: media.append(
            (machine.milliseconds(), machine.reg(UC_ARM_REG_R1), machine.reg(UC_ARM_REG_R2),
             machine.reg(UC_ARM_REG_R3))))
        machine.hook_symbol("i18n_format_text", lambda: notes.append(
            (machine.milliseconds(), machine.reg(UC_ARM_REG_R1))))
        no_card, total = string_id("STR_USB_NO_CARD"), string_id("STR_USB_TOTAL")
        machine.note("usb_activity_start")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        machine.run(until_ms=machine.milliseconds() + CARD_LATE_MS)
        self.assertEqual(media, [])
        self.assertIn(no_card, [text for _, text in notes])
        disk = SparseDisk(1024 * 1024)
        Fat32Volume().write_to(disk, 0)
        answered = machine.milliseconds()
        machine.sd_controller.card = SdCard(disk, machine)
        self.assertEqual(machine.run(until=lambda: bool(media),
                                     until_ms=answered + 2 * CARD_RETRY_MS), "condition met")
        changed_ms, lun, present, sectors = media[0]
        self.assertEqual((lun, present, sectors), (CARD_LUN, 1, disk.sector_count))
        self.assertLessEqual(changed_ms - answered, CARD_RETRY_MS + CARD_FOLLOW_SLACK_MS)
        machine.run(until_ms=machine.milliseconds() + 300)
        shown = [text for when, text in notes if when >= changed_ms]
        self.assertIn(total, shown)
        self.assertNotIn(no_card, shown)
        self.assertEqual(len(media), 1)
        self.assert_healthy(session)
        print("\n[late card] the card drive appeared %d ms after the card answered"
              % (changed_ms - answered))

    def card_session(self, answering):
        from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        session = self.session(vbus=True)
        machine = session.machine
        disk = SparseDisk(1024 * 1024)
        Fat32Volume(fsinfo=True).write_to(disk, 0)
        card = SdCard(disk, machine)
        machine.card_present = True
        machine.sd_controller.card = card if answering else None
        machine.host_stays = True
        machine.stub_symbol("msc_finished", lambda machine: 0)
        machine.stub_symbol("usb_activity_quiet", lambda machine: 1)
        media, notes = [], []
        machine.hook_symbol("msc_set_media", lambda: media.append(
            (machine.milliseconds(), machine.reg(UC_ARM_REG_R1), machine.reg(UC_ARM_REG_R2),
             machine.reg(UC_ARM_REG_R3))))
        machine.hook_symbol("i18n_format_text", lambda: notes.append(
            (machine.milliseconds(), machine.reg(UC_ARM_REG_R1))))
        machine.note("usb_activity_start")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        return session, machine, card, disk, media, notes

    def test_a_card_ready_two_seconds_into_the_session_shows_with_its_free_space(self):
        session, machine, card, disk, media, notes = self.card_session(answering=False)
        machine.run(until_ms=machine.milliseconds() + CARD_LATER_MS)
        self.assertEqual(media, [])
        self.assertIn(string_id("STR_USB_NO_CARD"), [text for _, text in notes])
        answered = machine.milliseconds()
        machine.sd_controller.card = card
        self.assertEqual(machine.run(until=lambda: bool(media),
                                     until_ms=answered + 2 * CARD_RETRY_MS), "condition met")
        changed_ms, lun, present, sectors = media[0]
        self.assertEqual((lun, present, sectors), (CARD_LUN, 1, disk.sector_count))
        self.assertLessEqual(changed_ms - answered, CARD_RETRY_MS + CARD_SETTLE_SLACK_MS)
        machine.run(until_ms=machine.milliseconds() + 300)
        shown = [text for when, text in notes if when >= changed_ms]
        self.assertIn(string_id("STR_USB_FREE"), shown)
        self.assertNotIn(string_id("STR_USB_NO_CARD"), shown)
        self.assertEqual(len(media), 1)
        self.assert_healthy(session)

    def test_a_card_detect_glitch_shorter_than_the_debounce_keeps_the_card_offered(self):
        session, machine, card, disk, media, notes = self.card_session(answering=True)
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assertEqual(media, [])
        start = machine.milliseconds() + 50

        def pull():
            machine.card_present = False

        def push():
            machine.card_present = True

        machine.at_ms(start, pull)
        machine.at_ms(start + DETECT_GLITCH_MS, push)
        machine.run(until_ms=start + 1000)
        self.assertEqual(media, [])
        self.assertNotIn(string_id("STR_USB_NO_CARD"), [text for _, text in notes])
        self.assert_healthy(session)

    def storage_session_with_a_card(self):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        session = self.session(vbus=True)
        machine = session.machine
        disk = SparseDisk(1024 * 1024)
        Fat32Volume(fsinfo=True).write_to(disk, 0)
        machine.card_present = True
        machine.sd_controller.card = SdCard(disk, machine)
        machine.host_stays = True
        host = StorageHost(machine)
        machine.usb.host = host
        machine.note("usb_activity_start")
        machine.note("usb_session_storage_changed")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(0))
        self.assertTrue(scsi.until_ready(CARD_LUN))
        return session, scsi

    def test_a_session_with_a_card_lasts_until_the_card_is_ejected_too(self):
        session, scsi = self.storage_session_with_a_card()
        machine = session.machine
        keys = machine.trace("usb_leave_key")
        removed = machine.trace("msc_remove_media")
        self.assertEqual(scsi.eject(0)[0], 0)
        ejected = machine.milliseconds()
        while machine.milliseconds() - ejected < CARD_LEFT_MOUNTED_MS:
            machine.run(until_ms=machine.milliseconds() + HOST_POLL_MS)
            self.assertNotIn("usb_session_storage_changed", machine.reached)
            self.assertEqual(scsi.test_unit_ready(CARD_LUN)[0], 0)
            self.assertNotEqual(scsi.test_unit_ready(0)[0], 0)
            scsi.request_sense(0)
        self.assertEqual((keys, removed), ([], []))
        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=pressed + LEAVE_HOLD_MS + 500)
        self.assertNotIn("usb_session_storage_changed", machine.reached)
        self.assertEqual(removed, [])
        self.assertEqual(scsi.test_unit_ready(CARD_LUN)[0], 0)
        self.assertEqual(scsi.eject(CARD_LUN)[0], 0)
        self.assertEqual(machine.run(until=lambda: "usb_session_storage_changed" in machine.reached,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        self.assert_healthy(session)

    def test_only_a_held_play_key_ejects_the_card_during_a_storage_session(self):
        session, scsi = self.storage_session_with_a_card()
        machine = session.machine
        cleared = machine.trace("usb_card_clear_fast")
        press = partial(machine.press_key, KEY_PLAY)
        if machine.board.has_wheel:
            press = machine.press_neo_select
        press(delay_ms=20, hold_ms=LEAVE_HOLD_MS // 2)
        machine.run(until_ms=machine.milliseconds() + 2 * LEAVE_HOLD_MS)
        self.assertEqual(cleared, [])
        self.assertEqual(scsi.test_unit_ready(CARD_LUN)[0], 0)
        press(delay_ms=20, hold_ms=LEAVE_HOLD_MS + 200)
        machine.run(until_ms=machine.milliseconds() + LEAVE_HOLD_MS + 500)
        self.assertNotEqual(cleared, [])
        self.assertNotEqual(scsi.test_unit_ready(CARD_LUN)[0], 0)
        self.assertEqual(scsi.test_unit_ready(0)[0], 0)
        self.assert_healthy(session)

    def test_a_charger_that_drops_vbus_at_phy_power_up_backs_off_and_recovers(self):
        session = self.session_after_guide()
        machine = session.machine
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(4)
        machine.host_absent = True
        listens = []
        hiccup = [True]

        def on_listen():
            now = machine.milliseconds()
            listens.append(now)
            if hiccup[0]:
                machine.at_ms(now + 50, lambda: setattr(machine, "vbus", False))
                machine.at_ms(now + 250, lambda: setattr(machine, "vbus", True))

        machine.hook_symbol("usb_session_listen", on_listen)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + 15000)
        self.assertEqual(len(listens), 3, listens)
        self.assertGreaterEqual(listens[1] - listens[0], 2 * CABLE_STEADY_MS)
        self.assertGreaterEqual(listens[2] - listens[1], 4 * CABLE_STEADY_MS)
        hiccup[0] = False
        machine.host_arrives()
        self.dac_menu_step(machine, HOME_USB_MODE_ROW)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, -1)
        self.dac_menu_choose(machine)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        machine.run(until_ms=machine.milliseconds() + 400)
        replug_ms = machine.milliseconds()
        before = len(listens)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: len(listens) > before,
                                     until_ms=replug_ms + 2 * CABLE_STEADY_MS), "condition met")
        self.assertLess(listens[-1], replug_ms + CABLE_STEADY_MS + CABLE_NOTICED_LIMIT_MS)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
