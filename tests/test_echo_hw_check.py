import contextlib
import io
import json
import os
import re
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

if __package__:
    from . import test_echo_debug as fixtures
else:
    import test_echo_debug as fixtures

import echo_debug
import echo_hw_check


CLI = Path(__file__).resolve().parents[1] / "tools" / "echo_hw_check.py"
BUILD = "e12ab45"
HEALTHY = {
    "debug_report": 1,
    "report.sequence": 12,
    "report.reason": "usb_session",
    "report.cold_start": 0,
    "firmware.build": BUILD,
    "fault.cfsr": "0x00000000",
    "fault.hfsr": "0x00000000",
    "fault.pc": "0x00000000",
    "audio.output_underruns": 0,
    "usb.writes_after_eject": 0,
    "start.last_step_finished": 1,
    "battery.millivolts": 3960,
    "events.dropped": 0,
}


def run_cli(*arguments, host=None):
    output = io.StringIO()
    with contextlib.redirect_stdout(output):
        status = echo_hw_check.main(arguments, host=host)
    return status, output.getvalue()


def sealed_settings(*, style=0, gain=0, equalizer=0, dac_filter=0, crossfeed=0,
                    replay_gain=0, prevent_clipping=True, skip_silence=False,
                    speech_boost=False, speed_offset=0, orientation=0, text_size=1,
                    music_order=None, music_hidden=0):
    data = bytearray(78)
    data[:4] = b"DSST"
    data[4] = 1
    data[5] = (replay_gain & 3) | (4 if prevent_clipping else 0)
    data[8] = gain
    data[18] = equalizer
    data[24] = text_size
    data[26] = orientation
    data[38 + 3] = speed_offset & 0xFF
    data[38 + 13] = ((style & 1) << 5) | (0x40 if skip_silence else 0) | (0x80 if speech_boost else 0)
    data[38 + 14] = (dac_filter & 7) | ((crossfeed & 3) << 5) | ((style & 2) << 6)
    data[58] = (style & 4) << 4
    if music_order is not None:
        for place, item in enumerate(music_order):
            data[63 + place // 2] |= item << 4 * (place % 2)
        data[70:72] = (0x8000 | music_hidden).to_bytes(2, "little")
    data[54:58] = echo_debug.fnv1a(data[:54]).to_bytes(4, "little")
    data[74:78] = echo_debug.fnv1a(data[58:74]).to_bytes(4, "little")
    return bytes(data)


class ReportChecks(unittest.TestCase):
    def setUp(self):
        self.directory = fixtures.temporary_directory()
        self.addCleanup(self.directory.cleanup)
        self.volume = Path(self.directory.name) / "ECHO"
        self.debug = self.volume / echo_debug.DATA_DIRECTORY / echo_debug.DEBUG_DIRECTORY
        self.debug.mkdir(parents=True)

    def write_report(self, slot=0, truncated=0, *, omit=(), **values):
        lines = [f"{key}: {value}" for key, value in (HEALTHY | values).items() if key not in omit]
        path = self.debug / f"report{slot}.txt"
        path.write_text(fixtures.report_text(lines, truncated=truncated), encoding="ascii")
        return path

    def check(self, *arguments):
        status, output = run_cli("check", "--volume", str(self.volume), "--json", *arguments)
        return status, json.loads(output)

    def assert_failed_check(self, name, value, *arguments):
        status, result = self.check(*arguments)
        self.assertEqual(status, 1)
        self.assertFalse(result["ok"])
        failures = {check["name"]: check["value"] for check in result["checks"] if not check["ok"]}
        self.assertEqual(failures[name], value, failures)

    def test_healthy_report_passes_at_the_shell(self):
        path = self.write_report()
        result = subprocess.run([sys.executable, str(CLI), "check", "--volume", str(self.volume),
                                 "--build", BUILD], capture_output=True, text=True)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PASS", result.stdout)
        self.assertIn(path.name, result.stdout)
        self.assertIn("audio.output_underruns", result.stdout)

    def test_healthy_report_passes_as_json(self):
        path = self.write_report()
        status, result = self.check("--build", BUILD.upper())

        self.assertEqual(status, 0)
        self.assertTrue(result["ok"])
        self.assertEqual(result["path"], str(path))
        self.assertTrue(all(check["ok"] for check in result["checks"]))

    def test_nonzero_faults_underruns_late_writes_and_unfinished_start_fail(self):
        for name, raw, parsed in (
            ("fault.cfsr", "0x00000004", 4),
            ("fault.hfsr", "0x40000000", 0x40000000),
            ("fault.pc", "0x0305a1b2", 0x0305A1B2),
            ("audio.output_underruns", 1, 1),
            ("usb.writes_after_eject", 2, 2),
            ("start.last_step_finished", 0, 0),
        ):
            with self.subTest(name=name):
                self.write_report(**{name: raw})
                self.assert_failed_check(name, parsed)

    def test_text_failure_names_the_check_and_actual_value(self):
        self.write_report(**{"usb.writes_after_eject": 5})
        status, output = run_cli("check", "--volume", str(self.volume))

        self.assertEqual(status, 1)
        self.assertIn("FAIL usb.writes_after_eject = 5", output)

    def test_faults_must_be_known_and_underruns_must_be_a_nonnegative_integer(self):
        self.write_report(omit=("fault.hfsr",), **{"fault.cfsr": "unknown", "audio.output_underruns": -1})
        self.assert_failed_check("fault.cfsr", None)
        self.assert_failed_check("fault.hfsr", None)
        self.assert_failed_check("audio.output_underruns", -1)
        self.write_report(**{"audio.output_underruns": "bad"})
        self.assert_failed_check("audio.output_underruns", "bad")
        self.write_report(**{
            "start.warm": 0,
            "fault.cfsr": "unknown",
            "fault.hfsr": "unknown",
            "fault.pc": "unknown",
        })
        self.assertEqual(self.check()[0], 0)

    def test_the_underrun_limit_is_inclusive(self):
        self.write_report(**{"audio.output_underruns": 2})

        self.assertEqual(self.check("--max-underruns", "2")[0], 0)
        self.assert_failed_check("audio.output_underruns", 2, "--max-underruns", "1")

    def test_unknown_and_omitted_optional_fields_pass(self):
        self.write_report(omit=("start.last_step_finished", "events.dropped"),
                          **{"usb.writes_after_eject": "unknown", "battery.millivolts": "unknown"})

        self.assertEqual(self.check()[0], 0)

    def test_battery_range_and_dropped_events_are_gates(self):
        for millivolts in (3000, 4500):
            with self.subTest(millivolts=millivolts):
                self.write_report(**{"battery.millivolts": millivolts})
                self.assertEqual(self.check()[0], 0)
        for millivolts in (2999, 4501, "bad"):
            with self.subTest(millivolts=millivolts):
                self.write_report(**{"battery.millivolts": millivolts, "events.dropped": 1})
                self.assert_failed_check("battery.millivolts", millivolts)
                self.assert_failed_check("events.dropped", 1)

    def test_truncated_and_empty_cold_start_reports_fail(self):
        self.write_report(truncated=1)
        self.assert_failed_check("report.truncated", True)
        self.write_report(omit=("fault.cfsr", "fault.hfsr", "fault.pc"), **{"report.cold_start": 1})
        self.assert_failed_check("report.cold_start", 1)

    def test_mismatched_and_dirty_builds_fail(self):
        self.write_report(**{"firmware.build": "0000000"})
        self.assert_failed_check("firmware.build", "0000000", "--build", BUILD)
        self.write_report(**{"firmware.build": BUILD + "+"})
        self.assert_failed_check("firmware.build_clean", BUILD + "+", "--build", BUILD)
        self.assert_failed_check("firmware.build_clean", BUILD + "+")

    def test_recent_reports_are_ordered_by_sequence_and_cannot_mask_a_failure(self):
        self.write_report(slot=0, **{"report.sequence": 8})
        newest = self.write_report(slot=1, **{"report.sequence": 10, "fault.pc": 1})
        self.write_report(slot=2, **{"report.sequence": 9, "firmware.build": "0000000"})
        os.utime(newest, (0, 0))
        status, result = self.check("--build", BUILD)

        self.assertEqual(status, 1)
        self.assertEqual(result["path"], str(newest))
        self.assertEqual([item["sequence"] for item in result["reports"]], [10, 9, 8])
        self.assertEqual([check["name"] for check in result["checks"] if not check["ok"]], ["fault.pc"])

    def test_a_torn_slot_fails_even_when_another_slot_is_readable(self):
        self.write_report()
        (self.debug / "report1.txt").write_text("debug_report: 1\n", encoding="ascii")
        status, result = self.check()

        self.assertEqual(status, 1)
        failure = next(check for check in result["checks"] if not check["ok"])
        self.assertEqual(failure["name"], "report.readable")
        self.assertEqual(failure["value"][0]["file"], "report1.txt")
        self.assertEqual(failure["value"][0]["error"], "incomplete_report")

    def test_missing_reports_and_io_errors_fail_with_a_code(self):
        status, result = self.check()
        self.assertEqual(status, 1)
        self.assertEqual(result["checks"][0]["value"][0]["error"], "no_report")
        with patch.object(echo_debug.Tool, "read_reports", side_effect=PermissionError("denied")):
            status, result = self.check()
        self.assertEqual(status, 1)
        self.assertEqual(result["checks"][0]["value"][0]["error"], "io_error")

    def test_usb_discovery_reads_reports_without_writes_or_ejection(self):
        path = self.write_report()
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))
        original = path.read_bytes()

        status, output = run_cli("check", "--json", host=host)

        self.assertEqual(status, 0)
        self.assertEqual(json.loads(output)["path"], str(path))
        self.assertEqual(host.ejected, [])
        self.assertEqual(list(self.debug.iterdir()), [path])
        self.assertEqual(path.read_bytes(), original)

    def test_usb_dac_stats_pass_when_clean_and_fail_on_underruns_or_missing(self):
        self.write_report(**{
            "usb.dac.rate": 96000,
            "usb.dac.bits": 32,
            "usb.dac.high_speed": 1,
            "usb.dac.packets": 48000,
            "usb.dac.underruns": 0,
            "usb.dac.overflows": 0,
            "usb.dac.realigned": 0,
            "usb.dac.max_gap_us": 58,
        })
        status, result = self.check("--require-dac", "--max-dac-gap-us", "100")
        self.assertEqual(status, 0, result)
        self.assertTrue(result["ok"])

        self.write_report(**{
            "usb.dac.rate": 96000,
            "usb.dac.packets": 48000,
            "usb.dac.underruns": 3,
            "usb.dac.overflows": 0,
            "usb.dac.realigned": 0,
            "usb.dac.max_gap_us": 140,
        })
        self.assert_failed_check("usb.dac.underruns", 3, "--require-dac", "--max-dac-gap-us", "100")
        self.assert_failed_check("usb.dac.max_gap_us", 140, "--require-dac", "--max-dac-gap-us", "100")

        self.write_report()
        self.assert_failed_check("usb.dac.packets", None, "--require-dac")

    def test_playback_scores_local_output_but_keeps_last_dac_stats_for_inspection(self):
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))
        for underruns in (0, 1):
            with self.subTest(underruns=underruns):
                self.write_report(**{
                    "script.state": "finished", "audio.output_underruns": underruns,
                    "usb.dac.packets": 48000, "usb.dac.underruns": 11,
                    "usb.dac.overflows": 0, "usb.dac.realigned": 0,
                })
                with patch.object(echo_debug.Tool, "wait_for_return", return_value=None):
                    status, text = run_cli("playbook", "playback", "--build", BUILD, "--json", host=host)
                score = json.loads(text)["playbooks"]["playback"]["scorecard"]
                self.assertEqual(status, 1 if underruns else 0, score)
                self.assertEqual(score["values"]["usb.dac.underruns"], 11)
                self.assertFalse(any(item["name"].startswith("usb.dac.") for item in score["checks"]))
                self.assert_failed_check("usb.dac.underruns", 11)

    def test_dac_test_writes_reconnect_dac_streams_and_scores_report(self):
        self.write_report(**{
            "usb.dac.rate": 96000,
            "usb.dac.bits": 32,
            "usb.dac.high_speed": 1,
            "usb.dac.packets": 48000,
            "usb.dac.underruns": 0,
            "usb.dac.overflows": 0,
            "usb.dac.realigned": 0,
            "usb.dac.max_gap_us": 62,
        })
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))
        streamed = []

        def fake_streamer(rate, amplitude, connect_timeout, stream_timeout):
            streamed.append((rate, amplitude))
            return {"ok": True, "device": echo_debug.IDENTITY["usb_dac_name"], "rate": rate, "frames": 576000}

        output = io.StringIO()
        with patch.object(echo_debug.Tool, "wait_for_return", return_value=None):
            with contextlib.redirect_stdout(output):
                status = echo_hw_check.main(
                    ["dac-test", "--rate", "96000", "--silent", "--build", BUILD, "--json"],
                    host=host,
                    streamer=fake_streamer,
                )
        result = json.loads(output.getvalue())
        self.assertEqual(status, 0, result)
        self.assertTrue(result["ok"])
        self.assertEqual(streamed, [(96000, 0.0)])
        self.assertEqual(host.ejected, [str(self.volume)])
        script_file = self.debug / echo_debug.RUN_FILE
        self.assertIn("reconnect dac", script_file.read_text(encoding="ascii"))

    def test_dac_test_multi_rate_sweep_requests_bits_and_verifies_format(self):
        self.write_report(**{
            "usb.dac.rate": 192000,
            "usb.dac.bits": 32,
            "usb.dac.high_speed": 1,
            "usb.dac.packets": 50000,
            "usb.dac.underruns": 0,
            "usb.dac.overflows": 0,
            "usb.dac.realigned": 0,
            "usb.dac.max_gap_us": 120,
            "usb.dac.max_gap_pc": "0x03081234",
        })
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))
        calls = []

        def fake_streamer(rate, amplitude, connect_timeout, stream_timeout, bits=0):
            calls.append((rate, bits, amplitude))
            self.write_report(**{
                "usb.dac.rate": rate,
                "usb.dac.bits": bits,
                "usb.dac.high_speed": 1,
                "usb.dac.packets": 50000,
                "usb.dac.underruns": 0,
                "usb.dac.overflows": 0,
                "usb.dac.realigned": 0,
                "usb.dac.max_gap_us": 115,
                "usb.dac.max_gap_pc": "0x03081234",
            })
            return {"ok": True, "device": echo_debug.IDENTITY["usb_dac_name"], "rate": rate, "bits": bits, "frames": 576000}

        output = io.StringIO()
        with patch.object(echo_debug.Tool, "wait_for_return", return_value=None), \
             patch.object(echo_hw_check, "symbolize_pc", return_value="usb_screen_text at usb_screen.c:240"):
            with contextlib.redirect_stdout(output):
                status = echo_hw_check.main(
                    ["dac-test", "--rates", "48000,192000", "--bits", "32", "--silent", "--build", BUILD, "--json"],
                    host=host,
                    streamer=fake_streamer,
                )
        result = json.loads(output.getvalue())
        self.assertEqual(status, 0, result)
        self.assertTrue(result["ok"])
        self.assertEqual(calls, [(48000, 32, 0.0), (192000, 32, 0.0)])
        pc_checks = [c["value"] for c in result["runs"][1]["scorecard"]["checks"]
                     if c["name"] == "usb.dac.max_gap_pc"]
        self.assertEqual(pc_checks, ["0x03081234 (usb_screen_text at usb_screen.c:240)"])

    def test_suite_runs_storage_local_and_dac_checks_and_cleans_temp_file(self):
        self.write_report(**{"script.state": "finished"})
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))

        def fake_streamer(rate, amplitude, connect_timeout, stream_timeout, bits=0):
            self.write_report(**{
                "script.state": "finished",
                "usb.dac.rate": rate,
                "usb.dac.bits": bits,
                "usb.dac.high_speed": 1,
                "usb.dac.packets": 50000,
                "usb.dac.underruns": 0,
                "usb.dac.overflows": 0,
                "usb.dac.realigned": 0,
                "usb.dac.max_gap_us": 110,
            })
            return {"ok": True, "device": echo_debug.IDENTITY["usb_dac_name"], "rate": rate, "bits": bits, "frames": 576000}

        output = io.StringIO()
        with patch.object(echo_debug.Tool, "wait_for_return", return_value=None), \
             patch.object(echo_hw_check, "STORAGE_TEST_BYTES", 4096):
            with contextlib.redirect_stdout(output):
                status = echo_hw_check.main(
                    ["suite", "--rates", "96000", "--bits", "32", "--silent", "--build", BUILD, "--json"],
                    host=host,
                    streamer=fake_streamer,
                )
        result = json.loads(output.getvalue())
        self.assertEqual(status, 0, result)
        self.assertTrue(result["ok"])
        self.assertTrue(result["storage"]["ok"])
        self.assertTrue(result["local"]["ok"])
        self.assertEqual(len(result["dac_runs"]), 1)
        self.assertFalse((self.debug / echo_hw_check.STORAGE_TEST_FILE).exists())

    def test_wait_for_settled_luns_waits_when_card_medium_is_attached_unmounted(self):
        unmounted = {
            "connected": True, "source": "usb", "volume": str(self.volume),
            "usb": {"card_volumes": [], "has_card_medium": True},
        }
        mounted = {
            "connected": True, "source": "usb", "volume": str(self.volume),
            "usb": {"card_volumes": [{"mount_point": "/Volumes/GnarlySD"}], "has_card_medium": True},
        }
        calls = [unmounted, mounted]
        now = [0.0]

        class FakeTool:
            def locate(self):
                return calls.pop(0) if len(calls) > 1 else calls[0]

            def clock(self):
                return now[0]

            def sleep(self, seconds):
                now[0] += seconds

        found = echo_hw_check.wait_for_settled_luns(FakeTool(), expect_card=False)
        self.assertEqual(found["usb"]["card_volumes"], [{"mount_point": "/Volumes/GnarlySD"}])

    def test_only_players_with_a_clock_chip_read_it(self):
        clockless = f"{echo_debug.IDENTITY['name']} {echo_hw_check.CLOCKLESS_PLAYERS[0]}"
        for name, expected in ((clockless, False), (echo_debug.IDENTITY["name"], True), (None, True)):
            with patch.object(echo_hw_check, "wait_for_settled_luns", return_value={"usb": {"name": name}}):
                self.assertEqual(echo_hw_check.has_clock_chip(None), expected)

    def test_playbook_storage_and_ui_validate_lines_and_save_report(self):
        self.write_report(**{"script.state": "finished", "usb.timing": "writes=10 receive_ms=5 card_ms=8 ui_ms=20"})
        report_path = self.debug / "report0.txt"
        text = report_path.read_text(encoding="utf-8")
        extra = (
            "script.line: 1 ok open home\n"
            "script.measure: line=7 duration_ms=2000 frames=12 frame_avg_us=4200 frame_worst_us=8100 "
            "draw_avg_us=2100 send_avg_us=1800 core0_busy_percent=14 core1_busy_percent=0 "
            "audio_running=0 buffered_ms=0 read_max_us=0 underruns=0 output_underruns=0\n"
            "script.rtc: line=4 status=ok action=read time_ms=420 written_s=0 registers=00000000000000000000000000000000\n"
        )
        body, rest = text.split("truncated: 0\n", 1)
        new_body = body + extra
        report_path.write_text(f"{new_body}truncated: 0\nend: {len(new_body.encode('utf-8'))}\n", encoding="utf-8")
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))

        output = io.StringIO()
        with fixtures.temporary_directory() as out_dir:
            save_file = Path(out_dir) / "playbook.json"
            with patch.object(echo_debug.Tool, "wait_for_return", return_value=None), \
                 patch.object(echo_hw_check, "STORAGE_PLAYBOOK_BYTES", 4096), \
                 patch.object(echo_hw_check, "STORAGE_BURST_BYTES", 1024), \
                 patch.object(echo_hw_check, "STORAGE_BURST_COUNT", 2):
                with contextlib.redirect_stdout(output):
                    status = echo_hw_check.main(
                        ["playbook", "storage", "--build", BUILD, "--save", str(save_file), "--json"],
                        host=host,
                    )
            self.assertEqual(status, 0, output.getvalue())
            saved = json.loads(save_file.read_text(encoding="utf-8"))
            self.assertTrue(saved["ok"])
            self.assertTrue(saved["playbooks"]["storage"]["sequential"]["ok"])
            self.assertTrue(saved["playbooks"]["storage"]["burst"]["ok"])
            self.assertFalse((self.debug / echo_hw_check.STORAGE_TEST_FILE).exists())

            ui_out = io.StringIO()
            with patch.object(echo_debug.Tool, "wait_for_return", return_value=None):
                with contextlib.redirect_stdout(ui_out):
                    ui_status = echo_hw_check.main(
                        ["playbook", "ui", "--build", BUILD, "--json"],
                        host=host,
                    )
            self.assertEqual(ui_status, 0, ui_out.getvalue())
            ui_res = json.loads(ui_out.getvalue())["playbooks"]["ui"]
            self.assertTrue(ui_res["ok"])
            self.assertTrue(ui_res["rtc_ok"])
            self.assertEqual(ui_res["bad_lines"], [])

    def test_folder_rows_count_every_file_type_the_player_lists(self):
        table = (Path(__file__).resolve().parents[1] / "firmware/src/library/track_tags.c").read_text()
        listed = {f".{name}" for name in re.findall(r'\{"(\w+)", TAG_FORMAT_', table)}
        self.assertEqual(echo_hw_check.AUDIO_EXTENSIONS, listed)

    def test_folder_playbooks_follow_the_owners_music_menu(self):
        order = list(echo_hw_check.MUSIC_MENU_ORDER)
        cases = (
            ("no saved settings", b"", ["down"] * 9),
            ("default menu", sealed_settings(), ["down"] * 9),
            ("same menu, saved", sealed_settings(music_order=order), ["down"] * 9),
            ("Search and Genres hidden", sealed_settings(music_order=order, music_hidden=1 << 11 | 1 << 9), ["down"] * 7),
            ("Folders first", sealed_settings(music_order=[4, 0, *(item for item in order if item not in (0, 4))]),
             ["up"] * 2),
        )
        for name, settings, keys in cases:
            with self.subTest(name):
                self.assertEqual(echo_hw_check.folders_menu_keys(settings), keys)
                entry = echo_hw_check.folder_enter_lines(1, keys)
                self.assertIn(",".join(["back", *keys, "play"]), entry)
        for hidden in (4, 5):
            with self.subTest(hidden=hidden), self.assertRaisesRegex(ValueError, "hides Folders or Cover Flow"):
                echo_hw_check.folders_menu_keys(sealed_settings(music_order=order, music_hidden=1 << hidden))
        shelf_first = [5, 12, *(item for item in order if item not in (5, 12))]
        with self.assertRaisesRegex(ValueError, "Audiobooks or Podcasts"):
            echo_hw_check.folders_menu_keys(sealed_settings(music_order=shelf_first))

    def test_a_long_codec_batch_is_split_and_keeps_every_track(self):
        tracks = [f"{number:02d} test.flac" for number in range(1, 15)]
        items = [(index, tracks[index], 700, 2000, False, True) for index in range(8, 12)]
        batch = {"name": "codecs", "folder": "Codec Checks", "row": 5,
                 "windows": [{"label": tracks[index]} for index in range(8, 12)]}
        parts = echo_hw_check.codec_batches(batch, items, ["down"] * 9)
        self.assertEqual([part["name"] for part in parts], ["codecsa", "codecsb"])
        self.assertEqual([window["label"] for part in parts for window in part["windows"]], tracks[8:12])
        for part in parts:
            self.assertEqual(part["script"].count("measure "), len(part["windows"]))
            self.assertLessEqual(echo_hw_check.script_steps(part["script"]), echo_hw_check.SCRIPT_STEPS)
        self.assertEqual(echo_hw_check.script_steps("build any\nset DAC filter=Fast, low latency\ndown,down,play\n"), 5)

    def test_codec_and_settings_playbook_scripts_fit_firmware_limits(self):
        catalog = {
            "internal_has_music": True,
            "folders": {
                "Batch 4 Checks": {
                    "row": 1,
                    "tracks": [
                        "01 FLAC 96k 24-bit small blocks 3 min.flac",
                        "02 FLAC 44.1k 20 s (then 48k).flac",
                        "03 FLAC 48k 20 s.flac",
                        "04 MP3 60 min.mp3",
                        "05 FLAC 1 min (before damaged).flac",
                        "06 Damaged (cannot be read).flac",
                        "07 FLAC 20 s (after damaged).flac",
                        "08 Opus 48k 20 ms frames 1 min.opus",
                        "09 Vorbis 44.1k 1 min.ogg",
                    ],
                },
                "Beta Checks": {
                    "row": 3,
                    "tracks": [
                        "15 AIFF 44k 16-bit stereo.aiff",
                        "16 WMA v2 128k stereo.wma",
                        "17 APE 16-bit stereo (short).ape",
                        "19 DSD64 sine 5s.dsf",
                        "20 QOA 44.1k stereo.qoa",
                    ],
                },
                "Codec Checks": {
                    "row": 4,
                    "tracks": [
                        "01 WAV 44k 16-bit stereo.wav",
                        "02 WAV 96k 24-bit stereo.wav",
                        "03 WAV 8k 16-bit mono.wav",
                        "04 FLAC 44k 24-bit stereo.flac",
                        "05 FLAC 192k 24-bit stereo.flac",
                        "06 MP3 CBR 320k stereo.mp3",
                        "07 MP3 VBR stereo.mp3",
                        "08 AAC-LC 44k stereo.m4a",
                        "09 AAC-LC 16k mono.m4a",
                        "10 ALAC 44k 24-bit stereo.m4a",
                        "11 Vorbis 44k stereo.ogg",
                        "12 Vorbis 48k stereo.ogg",
                        "13 Opus 48k stereo.opus",
                        "14 Ogg Opus 48k stereo.ogg",
                    ],
                },
            },
        }

        def count_ops(script_text):
            ops = 0
            measures = 0
            for raw in script_text.splitlines():
                line = raw.strip()
                if not line or line.startswith("#") or line.startswith("build "):
                    continue
                if line.startswith("measure "):
                    measures += 1
                    ops += 1
                elif any(line.startswith(cmd) for cmd in ("open ", "wait ", "set ", "screen ", "reconnect", "profile ", "rtc ", "rescan ", "screenshot ")):
                    ops += 1
                else:
                    ops += len(line.split(","))
            return ops, measures

        codec_plan = echo_hw_check.build_codec_plan(catalog)
        self.assertEqual(sum(len(batch["windows"]) for batch in codec_plan), 27)
        self.assertEqual(codec_plan[-1]["name"], "qoa_codec")
        for batch in codec_plan:
            data = echo_debug.prepare_script(batch["script"], BUILD)
            self.assertLessEqual(len(data), echo_debug.SCRIPT_BYTES, batch["name"])
            ops, measures = count_ops(batch["script"])
            self.assertLessEqual(ops, 48, f"{batch['name']} ops={ops}")
            self.assertLessEqual(measures, 4, f"{batch['name']} measures={measures}")

        settings_plan = echo_hw_check.build_settings_plan(1, track_idx=0)
        self.assertEqual([len(batch["labels"]) for batch in settings_plan], [0, 4, 4, 4, 4])
        for batch in settings_plan:
            data = echo_debug.prepare_script(batch["script"], BUILD)
            self.assertLessEqual(len(data), echo_debug.SCRIPT_BYTES, batch["name"])
            ops, measures = count_ops(batch["script"])
            self.assertLessEqual(ops, 48, f"{batch['name']} ops={ops}")
            self.assertLessEqual(measures, 4, f"{batch['name']} measures={measures}")

        (self.volume / echo_debug.DATA_DIRECTORY / "settings.bin").write_bytes(sealed_settings())
        owner = echo_hw_check.decode_owner_settings(self.volume)
        restore = echo_hw_check.build_settings_restore_script(owner)
        restore_bytes = echo_debug.prepare_script(restore, BUILD)
        self.assertLessEqual(len(restore_bytes), echo_debug.SCRIPT_BYTES)
        self.assertEqual(echo_hw_check.parse_bits_list("16,24,32"), [16, 24, 32])

    def test_decode_owner_settings_validates_record_and_decodes_all_now_playing_styles(self):
        settings_path = self.volume / echo_debug.DATA_DIRECTORY / "settings.bin"
        with self.assertRaisesRegex(ValueError, "cannot read owner settings"):
            echo_hw_check.decode_owner_settings(self.volume)

        valid = sealed_settings(style=4, gain=2, orientation=1, text_size=0)
        settings_path.write_bytes(valid[:58])
        with self.assertRaisesRegex(ValueError, "78 bytes"):
            echo_hw_check.decode_owner_settings(self.volume)

        bad_magic = bytearray(valid)
        bad_magic[:4] = b"NOPE"
        settings_path.write_bytes(bytes(bad_magic))
        with self.assertRaisesRegex(ValueError, "magic or version"):
            echo_hw_check.decode_owner_settings(self.volume)

        for offset in (8, 54, 58, 74):
            with self.subTest(corrupt_offset=offset):
                corrupt = bytearray(valid)
                corrupt[offset] ^= 0x01
                settings_path.write_bytes(bytes(corrupt))
                with self.assertRaisesRegex(ValueError, "checksum"):
                    echo_hw_check.decode_owner_settings(self.volume)

        expected_styles = (
            (0, "Cover"),
            (1, "Cassette"),
            (2, "VU meters"),
            (3, "Spectrum"),
            (4, "Cover (Full)"),
            (5, "Audio Scope"),
            (6, "Stereo Wave"),
            (7, "Cover"),
        )
        for style_id, label in expected_styles:
            with self.subTest(style=label):
                settings_path.write_bytes(sealed_settings(style=style_id, gain=2))
                decoded = echo_hw_check.decode_owner_settings(self.volume)
                self.assertEqual(decoded["now_playing_style"], label)
                self.assertEqual(decoded["gain"], "Medium")
                restore = echo_hw_check.build_settings_restore_script(decoded)
                self.assertIn(f"set Player style={label}", restore)

    def test_settings_playbook_refuses_destructive_sweeps_when_owner_settings_invalid(self):
        settings_path = self.volume / echo_debug.DATA_DIRECTORY / "settings.bin"
        corrupt = bytearray(sealed_settings(style=5))
        corrupt[74] ^= 0xFF
        settings_path.write_bytes(bytes(corrupt))
        medium = fixtures.medium("Internal storage", "ECHO", self.volume)
        host = fixtures.FakeHost(fixtures.usb_tree(fixtures.player([medium])))
        waits = []
        tool = echo_debug.Tool(host=host, sleep=waits.append, clock=lambda: sum(waits))

        result = echo_hw_check.run_settings_playbook(tool, BUILD, 0, 10)
        self.assertFalse(result["ok"])
        self.assertEqual(result["error"], "invalid_owner_settings")
        self.assertFalse(result["restored"])
        self.assertEqual(host.ejected, [])
        self.assertFalse((self.debug / echo_debug.RUN_FILE).exists())

    def test_module_aware_elf_lookup_covers_all_device_regions(self):
        with fixtures.temporary_directory() as elf_root:
            elf_dir = Path(elf_root)
            names = (
                "echo_device.elf",
                "echo_usb_overlay.elf",
                "echo_rescan_overlay.elf",
                "echo_module_playing.elf",
                "echo_module_process.elf",
                "echo_module_effects.elf",
                "echo_module_dsp.elf",
                "echo_module_ogg.elf",
                "echo_module_extension.elf",
                "echo_module_extension2.elf",
                "echo_module_bluetooth.elf",
            )
            for name in names:
                (elf_dir / name).write_bytes(b"ELF")

            cases = (
                (0x03050100, None, "echo_device.elf"),
                (0x03076900, None, "echo_module_extension2.elf"),
                (0x0307A100, None, "echo_usb_overlay.elf"),
                (0x0307A100, "rescan", "echo_rescan_overlay.elf"),
                (0x03084500, "playing", "echo_module_playing.elf"),
                (0x0308F100, "process", "echo_module_process.elf"),
                (0x03092100, None, "echo_module_effects.elf"),
                (0x03048100, "dsp", "echo_module_dsp.elf"),
                (0x03048100, "ogg", "echo_module_ogg.elf"),
                (0x03048100, None, None),
                (0x0304A100, None, "echo_module_extension.elf"),
                (0x03046900, None, "echo_module_bluetooth.elf"),
                (0x02000000, None, None),
            )
            for address, module, expected in cases:
                with self.subTest(address=hex(address), module=module):
                    found = echo_hw_check.find_elf_for_address(address, elf_dir=elf_dir, module=module)
                    self.assertEqual(found.name if found else None, expected)

    def test_symbolize_pc_and_stream_to_dac_enforce_timeouts_and_board_dac_names(self):
        expected_names = (
            echo_debug.IDENTITY["usb_dac_name"],
            echo_debug.IDENTITY["mini"]["usb_dac_name"],
            echo_debug.IDENTITY["mini_8gb"]["usb_dac_name"],
            echo_debug.IDENTITY["fosi_neo"]["usb_dac_name"],
            echo_debug.IDENTITY["name"],
        )
        self.assertEqual(echo_hw_check.dac_device_names(), expected_names)

        with patch.object(echo_hw_check.subprocess, "run",
                          side_effect=subprocess.TimeoutExpired(["swift"], 55)) as run:
            result = echo_hw_check.stream_to_dac(96000, 0.0, 10, 15, bits=24)
        self.assertFalse(result["ok"])
        self.assertEqual(result["error"], "timeout")
        self.assertEqual(run.call_args.kwargs["timeout"], 55)
        self.assertEqual(run.call_args.args[0][2], "|".join(expected_names))

        with fixtures.temporary_directory() as elf_root:
            elf_dir = Path(elf_root)
            (elf_dir / "echo_device.elf").write_bytes(b"ELF")
            with patch.object(echo_hw_check.shutil, "which", return_value="/usr/bin/arm-none-eabi-addr2line"), \
                 patch.object(echo_hw_check.subprocess, "run",
                              side_effect=subprocess.TimeoutExpired(["addr2line"], 10)) as run:
                self.assertIsNone(echo_hw_check.symbolize_pc(0x03050101, elf_dir=elf_dir))
            self.assertEqual(run.call_args.kwargs["timeout"], echo_hw_check.ADDR2LINE_TIMEOUT)


class ScriptAndChecklist(unittest.TestCase):
    @patch.object(echo_debug.MacHost, "usb_tree", side_effect=AssertionError("unexpected USB discovery"))
    def test_soak_script_is_validated_and_ends_by_reconnecting(self, _usb_tree):
        with patch.object(echo_debug, "prepare_script", wraps=echo_debug.prepare_script) as prepare:
            status, output = run_cli("soak-script")

        self.assertEqual(status, 0)
        prepare.assert_called_once()
        self.assertEqual(echo_debug.prepare_script(output, None), output.encode("ascii"))
        commands = echo_debug.script_lines(output)
        self.assertEqual(commands[0], "build any")
        self.assertEqual(commands[-1], "reconnect")
        self.assertIn("open nowplaying", commands)
        self.assertEqual(commands.count("play"), 2)
        self.assertIn("soak 1", commands)
        self.assertIn("set Gain=High", commands)
        self.assertIn("set DAC filter=Slow, low latency", commands)

    def test_soak_script_can_write_a_build_pinned_file(self):
        with fixtures.temporary_directory() as folder:
            path = Path(folder) / "soak.txt"
            status, output = run_cli("soak-script", "--output", str(path), "--build", BUILD)

            self.assertEqual((status, output), (0, ""))
            self.assertTrue(path.read_bytes().startswith(f"build {BUILD}\n".encode("ascii")))
            self.assertEqual(echo_debug.prepare_script(path.read_text(), None), path.read_bytes())

    def test_checklist_includes_the_manual_release_items(self):
        status, output = run_cli("checklist")

        self.assertEqual(status, 0)
        for item in ("power cycle", "3.5mm", "4.4mm", "state", "restart", "charging",
                     "usb file transfer", "usb dac", "menu", "gain", "sample rate"):
            self.assertIn(item, output.lower())

    def test_argument_validation_rejects_negative_limits_and_non_sha_builds(self):
        for arguments in (("check", "--max-underruns", "-1"), ("soak-script", "--build", BUILD + "+"),
                          ("check", "--build", "invalid")):
            with self.subTest(arguments=arguments):
                with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as raised:
                    run_cli(*arguments)
                self.assertEqual(raised.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
