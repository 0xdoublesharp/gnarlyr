import struct
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1] / "tools")]

import echo_debug
import echo_companion
import echo_debug_mcp
import echo_language
from test_echo_debug import VolumeCase, SYSTEM_LINES, report_text
from test_echo_debug_loop import Clock, LateCardHost, PlayerHost, script_report

BUILD = subprocess.check_output(["git", "rev-parse", "--short=7", "HEAD"], cwd=echo_debug.ROOT, text=True).strip()
EXTENSION = bytes([0x02, 30, 40, 0, 0x01, 0x23, 0x45, 0x67, 0x08, 0x11, 0x01, 0, 0, 0, 0, 0])
F_BLOCK = bytes([0x07, 0x05, 50]) + bytes(13)
KEYS = ["text_size", "orientation", "brightness", "screen_timeout", "replay_gain", "prevent_clipping",
        "cover_flow_direction", "clock_24h", "status_clock", "status_volume", "status_repeat", "status_position",
        "battery_style", "battery_percent", "when_plugged_in"]


def working_tree_show(snapshot, path):
    return (echo_debug.ROOT / path).read_text()


def checked(data):
    data = bytearray(data)
    fnv = echo_language.pack_tools(echo_debug.ROOT).fnv
    struct.pack_into("<I", data, 54, fnv(data[:54]))
    struct.pack_into("<I", data, 74, fnv(data[58:74]))
    return bytes(data)


def saved_settings(flags=4, language="en"):
    data = bytearray(4096)
    data[:4] = b"DSST"
    data[4:19] = bytes([1, flags, 7, 2, 0, 0, 0, 0, 0, 13, 2, 0, 35, 0, 0])
    data[19:19 + len(language)] = language.encode("ascii")
    data[24:28] = bytes([1, 0, 0, 1])
    data[28:38] = bytes([20] * 10)
    data[38:54] = EXTENSION
    data[58:74] = F_BLOCK
    data[78:] = bytes(index % 251 for index in range(len(data) - 78))
    return checked(data)


class CompanionSettings(VolumeCase):
    def setUp(self):
        super().setUp()
        patcher = mock.patch.object(echo_language.Snapshot, "show", working_tree_show)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.build = BUILD
        self.path = self.root / echo_debug.DATA_DIRECTORY / "settings.bin"
        self.install_fixture()

    def install_fixture(self, flags=4, language="en"):
        self.write_report(report_text([line.replace("1051212", self.build) for line in SYSTEM_LINES]))
        self.path.write_bytes(saved_settings(flags, language))

    def tool(self, mutate=None, player=PlayerHost):
        self.sent = []
        def act():
            text = (self.debug / "run.txt").read_text()
            self.sent.append(text)
            if mutate is not None:
                self.path.write_bytes(checked(mutate(bytearray(self.path.read_bytes()))))
            self.write_report(script_report(text, build=self.build, screenshots=()))
        host = player(self, act=act)
        clock = Clock()
        return echo_debug.Tool(host, sleep=clock.sleep, clock=clock.time), host

    def change(self, offset, value):
        def mutate(data):
            data[offset] = value
            return data
        return mutate

    def assert_no_write(self, host):
        self.assertEqual(host.ejected, [])
        self.assertFalse((self.debug / "run.txt").exists())

    def refused_before_writes(self, data, command=("settings_set", "text_size", "large")):
        self.path.write_bytes(data)
        tool, host = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            getattr(tool, command[0])(*command[1:])
        self.assertIn(refused.exception.code, ("settings_invalid", "language_settings_invalid"))
        self.assert_no_write(host)

    def test_cli_lists_the_version_1_settings_the_installed_screens_offer(self):
        status, result = self.run_cli("settings-list", host=self.host())
        self.assertEqual(status, 0)
        self.assertEqual(result["firmware_build"], BUILD)
        self.assertEqual(result["settings_version"], 1)
        self.assertEqual([entry["key"] for entry in result["settings"]], KEYS)
        self.assertEqual(result["settings"][0]["value"], "medium")
        self.assertEqual([option["value"] for option in result["settings"][0]["options"]],
                         ["small", "medium", "large"])
        gain = next(entry for entry in result["settings"] if entry["key"] == "replay_gain")
        self.assertEqual([option["value"] for option in gain["options"]], ["off", "track", "album", "auto"])

    def test_setting_is_verified_after_reconnect_and_every_other_byte_is_preserved(self):
        before = self.path.read_bytes()
        tool, host = self.tool(self.change(24, 2))
        result = tool.settings_set("text_size", "large")
        self.assertTrue(result["ok"] and result["changed"] and result["verified"])
        self.assertEqual((result["setting"], result["before"], result["value"]),
                         ("text_size", "medium", "large"))
        expected = bytearray(before)
        expected[24] = 2
        self.assertEqual(self.path.read_bytes(), checked(expected))
        self.assertEqual(host.ejected, [str(self.card), str(self.root)])
        self.assertIn("set Text size=Large\n", self.sent[0])
        self.assertEqual(len(self.sent), 1)

    def test_a_card_that_mounts_after_the_internal_drive_is_waited_for(self):
        tool, _ = self.tool(self.change(24, 2), LateCardHost)
        self.assertTrue(tool.settings_set("text_size", "large")["verified"])

    def test_a_localized_pack_supplies_the_actual_menu_and_option_text(self):
        snapshot = echo_language.Snapshot(echo_debug, self.build)
        data = snapshot.make_pack("fr",
                                         {"STR_LANGUAGE_NAME": "Français", "STR_TEXT_SIZE": "Taille du texte",
                                          "STR_SIZE_LARGE": "Grand"})
        folder = self.root / echo_debug.DATA_DIRECTORY / "lang"
        folder.mkdir()
        (folder / "fr.pack").write_bytes(data)
        self.install_fixture(language="fr")
        tool, _ = self.tool(self.change(24, 2))
        self.assertEqual(tool.settings_set("text_size", "large")["value"], "large")
        self.assertIn("set Taille du texte=Grand\n", self.sent[0])

    def test_failed_firmware_save_does_not_report_success_or_replay_a_mutation(self):
        before = self.path.read_bytes()
        tool, _ = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "settings_not_applied")
        self.assertEqual(self.path.read_bytes(), before)
        self.assertEqual(len(self.sent), 1)

    def test_an_unrelated_settings_change_is_reported_without_a_second_write(self):
        def mutate(data):
            data[24] = 2
            data[13] = 30
            return data
        tool, _ = self.tool(mutate)
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "settings_state_changed")
        self.assertIn("13", refused.exception.message)
        self.assertEqual(len(self.sent), 1)

    def test_an_already_selected_value_needs_no_write_or_usb_cycle(self):
        tool, host = self.tool()
        result = tool.settings_set("text_size", "medium")
        self.assertFalse(result["changed"])
        self.assertTrue(result["verified"])
        self.assert_no_write(host)

    def test_cli_and_mcp_share_results_and_reject_wrong_types(self):
        tool, _ = self.tool()
        expected = tool.settings_list()
        actual = echo_debug_mcp.call_tool(tool, "echo_settings_list", {})
        self.assertEqual(actual["structuredContent"], expected)
        for arguments in ({"setting": True, "value": "large"},
                          {"setting": "brightness", "value": 5},
                          {"setting": "text_size", "value": "large", "timeout": True}):
            with self.subTest(arguments=arguments):
                result = echo_debug_mcp.call_tool(tool, "echo_settings_set", arguments)
                self.assertTrue(result["isError"])
                self.assertEqual(result["structuredContent"]["error"]["code"], "usage")

    def test_cli_set_uses_canonical_values(self):
        tool, host = self.tool(self.change(6, 5))
        status, result = self.run_cli("settings-set", "brightness", "5", host=host)
        self.assertEqual(status, 0)
        self.assertEqual(result["value"], "5")
        self.assertIn("set Brightness=5\n", self.sent[0])

    def test_unknown_settings_options_and_injection_are_refused_before_writes(self):
        for setting, value in (("gain", "high"), ("usb_mode", "storage"),
                               ("text_size", "large\nreconnect"), ("brightness", "11"),
                               ("text_size", "Large"), ("replay_gain", "loud"),
                               ("battery_care", "run_from_usb")):
            with self.subTest(setting=setting, value=value):
                tool, host = self.tool()
                with self.assertRaises(echo_debug.DebugError):
                    tool.settings_set(setting, value)
                self.assert_no_write(host)

    def test_symlink_or_corrupt_settings_are_refused(self):
        original = self.path.read_bytes()
        self.path.unlink()
        outside = Path(self.directory.name) / "settings-outside.bin"
        outside.write_bytes(original)
        self.path.symlink_to(outside)
        tool, host = self.tool()
        with self.assertRaises(OSError):
            tool.settings_set("text_size", "large")
        self.assert_no_write(host)
        self.path.unlink()
        damaged = bytearray(original)
        damaged[24] = 2
        self.path.write_bytes(damaged)
        with self.assertRaises(echo_debug.DebugError):
            tool.settings_set("text_size", "large")
        self.assert_no_write(host)

    def test_unknown_existing_values_fall_back_per_field_and_preserve_untouched_bytes(self):
        data = bytearray(self.path.read_bytes())
        data[6] = 0
        data[27] = 5
        self.path.write_bytes(checked(data))
        tool, _ = self.tool(self.change(24, 2))
        listed = {item["key"]: item["value"] for item in tool.settings_list()["settings"]}
        self.assertEqual(listed["brightness"], "7")
        result = tool.settings_set("text_size", "large")
        self.assertTrue(result["ok"] and result["changed"] and result["verified"])
        saved = self.path.read_bytes()
        self.assertEqual(saved[6], 0)
        self.assertEqual(saved[27], 5)

    def test_unknown_or_dirty_build_is_refused_before_writes(self):
        for build in (self.build + "+", "f" * 40):
            self.write_report(report_text([line.replace("1051212", build) for line in SYSTEM_LINES]))
            tool, host = self.tool()
            with self.assertRaises(echo_debug.DebugError):
                tool.settings_set("text_size", "large")
            self.assert_no_write(host)

    def test_locale_aliases_cannot_route_an_allowlisted_command_to_analog_gain(self):
        snapshot = echo_language.Snapshot(echo_debug, self.build)
        translations = {"STR_LANGUAGE_NAME": "Français", "STR_TEXT_SIZE": "Gain"}
        folder = self.root / echo_debug.DATA_DIRECTORY / "lang"
        folder.mkdir()
        (folder / "fr.pack").write_bytes(snapshot.make_pack("fr", translations))
        self.install_fixture(language="fr")
        tool, host = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "settings_choices_ambiguous")
        self.assert_no_write(host)

    def test_duplicate_translated_option_labels_are_refused(self):
        snapshot = echo_language.Snapshot(echo_debug, self.build)
        translations = {"STR_LANGUAGE_NAME": "Français", "STR_SIZE_SMALL": "Même", "STR_SIZE_LARGE": "Même"}
        folder = self.root / echo_debug.DATA_DIRECTORY / "lang"
        folder.mkdir()
        (folder / "fr.pack").write_bytes(snapshot.make_pack("fr", translations))
        self.install_fixture(language="fr")
        tool, host = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "settings_choices_ambiguous")
        self.assert_no_write(host)

    def test_matching_volume_override_still_uses_the_real_usb_refresh(self):
        tool, host = self.tool(self.change(26, 1))
        tool.volume = self.root
        self.assertEqual(tool.settings_set("orientation", "portrait")["value"], "portrait")
        self.assertEqual(host.ejected, [str(self.card), str(self.root)])

    def test_the_existing_debug_write_guard_stays_narrow(self):
        tool, _ = self.tool()
        with self.assertRaises(echo_debug.DebugError):
            tool.guarded(self.root, self.path)

    def test_other_settings_changes_preserve_cassette_and_other_e13_bits(self):
        before = bytearray(self.path.read_bytes())
        before[51] = 0xB5
        self.path.write_bytes(checked(before))
        tool, _ = self.tool(self.change(24, 2))
        result = tool.settings_set("text_size", "large")
        self.assertTrue(result["verified"])
        self.assertEqual(self.path.read_bytes()[51], 0xB5)

    def test_a_companion_change_recomputes_only_the_base_checksum(self):
        before = self.path.read_bytes()
        layout = echo_companion.Layout(echo_language.Snapshot(echo_debug, self.build))
        spec = next(item for item in layout.specs if item[0] == "text_size")
        changed = layout.changed(spec, "large", before)
        self.assertEqual([index for index in range(len(before)) if changed[index] != before[index]][0], 24)
        self.assertEqual(changed[54:], checked(changed)[54:])
        self.assertEqual(changed[58:], before[58:])

    def test_battery_readout_keeps_version_one_text_enable_bit(self):
        tool, _ = self.tool(self.change(5, 0x0C))
        result = tool.settings_set("battery_percent", "on")
        self.assertTrue(result["verified"])
        self.assertIn("set Battery readout=Percent\n", self.sent[0])
        self.assertEqual(self.path.read_bytes()[4:6], bytes([1, 0x0C]))

    def test_when_plugged_in_reads_the_saved_answer_and_usb_power(self):
        for flags, care, expected in ((0x04, 0, "ask"), (0x14, 0, "computer"), (0x24, 0, "charge"),
                                      (0x24, 0x10, "run_from_usb"), (0x34, 0, "dac"),
                                      (0x24, 0x18, "charge_80")):
            with self.subTest(expected=expected):
                data = bytearray(self.path.read_bytes())
                data[5], data[52] = flags, care
                self.path.write_bytes(checked(data))
                tool, _ = self.tool()
                listed = {item["key"]: item for item in tool.settings_list()["settings"]}
                self.assertNotIn("battery_care", listed)
                self.assertEqual(listed["when_plugged_in"]["value"], expected)
                self.assertEqual([option["label"] for option in listed["when_plugged_in"]["options"]],
                                 ["Ask", "Connect to computer", "Charge & play", "Run from USB power",
                                  "USB audio (DAC)", "Battery care (80%)"])

    def test_when_plugged_in_set_to_computer_sends_the_settings_row_and_verifies_the_answer(self):
        tool, _ = self.tool(self.change(5, 0x14))
        result = tool.settings_set("when_plugged_in", "computer")
        self.assertTrue(result["verified"] and result["changed"])
        self.assertEqual((result["before"], result["value"]), ("ask", "computer"))
        self.assertIn("set When plugged in=Connect to computer\n", self.sent[0])

    def test_when_plugged_in_run_from_usb_expects_the_charge_answer_and_usb_power(self):
        def mutate(data):
            data[5], data[52] = 0x24, 0x10
            return data
        tool, _ = self.tool(mutate)
        result = tool.settings_set("when_plugged_in", "run_from_usb")
        self.assertTrue(result["verified"])
        self.assertIn("set When plugged in=Run from USB power\n", self.sent[0])
        self.assertEqual(self.path.read_bytes()[52], 0x10)

    def test_clock_offset_is_preserved_when_another_setting_changes(self):
        before = bytearray(self.path.read_bytes())
        struct.pack_into("<h", before, 49, -480)
        self.path.write_bytes(checked(before))
        tool, _ = self.tool(self.change(24, 2))
        self.assertTrue(tool.settings_set("text_size", "large")["verified"])
        self.assertEqual(struct.unpack_from("<h", self.path.read_bytes(), 49)[0], -480)

    def test_the_base_checksum_covers_the_extension_block_and_marker(self):
        data = bytearray(self.path.read_bytes())
        data[53] ^= 1
        self.path.write_bytes(data)
        tool, host = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_list()
        self.assertIn(refused.exception.code, ("settings_invalid", "language_settings_invalid"))
        self.assert_no_write(host)

    def test_a_changed_extension_layout_is_refused(self):
        original = echo_language.Snapshot.show
        def show(snapshot, path):
            text = original(snapshot, path)
            return text.replace("EXTENSION_CHECKSUM_FIELD = 54", "EXTENSION_CHECKSUM_FIELD = 55")
        tool, host = self.tool()
        with mock.patch.object(echo_language.Snapshot, "show", show):
            with self.assertRaises(echo_debug.DebugError):
                tool.settings_list()
        self.assert_no_write(host)

    def test_changed_option_metadata_is_refused_before_writes(self):
        for filename, old, new in (
                ("settings_screens.c", "{STR_SIZE_SMALL, STR_SIZE_MEDIUM,", "{STR_SIZE_LARGE, STR_SIZE_MEDIUM,"),
                ("settings_actions.c", '"1", "2", "3"', '"2", "1", "3"')):
            def show(snapshot, path):
                text = working_tree_show(snapshot, path)
                return text.replace(old, new) if path.endswith(filename) else text
            tool, host = self.tool()
            with self.subTest(filename=filename), mock.patch.object(echo_language.Snapshot, "show", show):
                with self.assertRaises(echo_debug.DebugError) as refused:
                    tool.settings_set("text_size", "large")
                self.assertEqual(refused.exception.code, "settings_layout_unknown")
                self.assert_no_write(host)

    def test_a_concurrent_preferences_change_is_detected_before_sending(self):
        original = echo_language.Manager.recheck
        def recheck(manager, context):
            newer = original(manager, context)
            data = bytearray(self.path.read_bytes())
            data[6] = 5
            self.path.write_bytes(checked(data))
            return newer
        tool, host = self.tool()
        with mock.patch.object(echo_language.Manager, "recheck", recheck):
            with self.assertRaises(echo_debug.DebugError) as refused:
                tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "settings_conflict")
        self.assertEqual(self.path.read_bytes()[6], 5)
        self.assert_no_write(host)

    def test_long_localized_titles_cannot_publish_an_oversized_script(self):
        snapshot = echo_language.Snapshot(echo_debug, self.build)
        translations = {"STR_LANGUAGE_NAME": "Français", "STR_TEXT_SIZE": "T" * 700}
        folder = self.root / echo_debug.DATA_DIRECTORY / "lang"
        folder.mkdir()
        (folder / "fr.pack").write_bytes(snapshot.make_pack("fr", translations))
        self.install_fixture(language="fr")
        tool, host = self.tool()
        with self.assertRaises(echo_debug.DebugError) as refused:
            tool.settings_set("text_size", "large")
        self.assertEqual(refused.exception.code, "script_too_long")
        self.assert_no_write(host)

    def test_changed_layout_is_refused_even_when_the_build_resolves(self):
        for old, new in (("TEXT_SIZE_FIELD = 24", "TEXT_SIZE_FIELD = 25"),
                         ("SECOND_CHECKSUM_FIELD = 74", "SECOND_CHECKSUM_FIELD = 75"),
                         ("BLUETOOTH_VOLUME_BYTE = 2", "BLUETOOTH_VOLUME_BYTE = 3"),
                         ("SETTINGS_FILE_SIZE = 78", "SETTINGS_FILE_SIZE = 80"),
                         ("(settings->battery_percent ? 8u : 0u)", "(settings->battery_percent ? 16u : 0u)")):
            def show(snapshot, path, old=old, new=new):
                return working_tree_show(snapshot, path).replace(old, new)
            with self.subTest(old=old), mock.patch.object(echo_language.Snapshot, "show", show):
                tool, host = self.tool()
                with self.assertRaises(echo_debug.DebugError) as refused:
                    tool.settings_set("text_size", "large")
                self.assertEqual(refused.exception.code, "language_build_unknown")
                self.assert_no_write(host)

    def test_a_settings_file_of_another_version_is_refused_before_writes(self):
        for version in (0, 2, 15, 16):
            with self.subTest(version=version):
                data = bytearray(saved_settings())
                data[4] = version
                self.refused_before_writes(checked(data))

    def test_replay_gain_and_auto_change_only_the_mode_bits(self):
        for value, flags in (("album", 6), ("auto", 7)):
            with self.subTest(value=value):
                self.install_fixture(flags=4)
                before = self.path.read_bytes()
                tool, host = self.tool(self.change(5, flags))
                self.assertEqual(tool.settings_set("replay_gain", value)["value"], value)
                data = self.path.read_bytes()
                self.assertEqual((data[5], data[38:54], data[58:]), (flags, EXTENSION, before[58:]))
                self.assertIn("set ReplayGain=" + value.capitalize() + "\n", self.sent[0])
                self.assertEqual(len(host.ejected), 2)
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_prevent_clipping_preserves_replay_gain_mode_bits(self):
        self.install_fixture(flags=6)
        tool, _ = self.tool(self.change(5, 2))
        self.assertEqual(tool.settings_set("prevent_clipping", "off")["value"], "off")
        self.assertEqual(self.path.read_bytes()[5], 2)

    def test_the_usb_answer_and_battery_percent_bits_survive_a_flags_change(self):
        for bits in (0x10, 0x20, 0x30, 0x38):
            with self.subTest(bits=bits):
                self.install_fixture(flags=4 | bits)
                tool, _ = self.tool(self.change(5, bits))
                self.assertEqual(tool.settings_set("prevent_clipping", "off")["value"], "off")
                self.assertEqual(self.path.read_bytes()[5], bits)
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_a_settings_change_preserves_the_extension_and_second_blocks(self):
        before = self.path.read_bytes()
        tool, _ = self.tool(self.change(24, 2))
        self.assertEqual(tool.settings_list()["settings_version"], 1)
        result = tool.settings_set("text_size", "large")
        self.assertTrue(result["ok"] and result["changed"] and result["verified"])
        after = self.path.read_bytes()
        expected = bytearray(before)
        expected[24] = 2
        self.assertEqual(after, checked(expected))
        self.assertEqual(after[38:54], EXTENSION)
        self.assertEqual(after[58:], before[58:])
        self.assertNotEqual(after[54:58], before[54:58])

    def test_second_block_values_the_firmware_allocates_are_accepted(self):
        for f0, f1, f2 in ((0, 0, 0), (0x01, 0, 60), (0x02, 7, 1), (0x0B, 3, 50), (0x04, 1, 30)):
            with self.subTest(f0=f0, f1=f1, f2=f2):
                data = bytearray(saved_settings())
                data[58:61] = bytes([f0, f1, f2])
                self.path.write_bytes(checked(data))
                tool, _ = self.tool()
                self.assertEqual(tool.settings_list()["settings_version"], 1)

    def test_a_bad_second_block_checksum_is_refused_before_writes(self):
        for offset in (58, 65, 73, 74, 77):
            with self.subTest(offset=offset):
                data = bytearray(saved_settings())
                data[offset] ^= 1
                self.refused_before_writes(bytes(data))

    def test_reserved_second_block_bits_and_future_values_are_accepted_and_preserved(self):
        for offset, value in ((58, 0x10), (58, 0x27), (58, 0x80), (58, 0x0C), (58, 0x0F), (59, 0x08),
                              (59, 0x80), (60, 61), (60, 255), (61, 3), (61, 0x83), (66, 0x40), (73, 0x80)):
            with self.subTest(offset=offset, value=value):
                data = bytearray(saved_settings())
                data[offset] = value
                self.path.write_bytes(checked(data))
                tool, _ = self.tool(self.change(24, 2))
                result = tool.settings_set("text_size", "large")
                self.assertTrue(result["ok"] and result["changed"] and result["verified"])
                self.assertEqual(self.path.read_bytes()[offset], value)
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_a_nonzero_last_extension_byte_is_accepted_and_preserved(self):
        for value in (1, 15, 16, 0x80):
            with self.subTest(value=value):
                data = bytearray(saved_settings())
                data[53] = value
                self.path.write_bytes(checked(data))
                tool, _ = self.tool(self.change(24, 2))
                result = tool.settings_set("text_size", "large")
                self.assertTrue(result["ok"] and result["changed"] and result["verified"])
                self.assertEqual(self.path.read_bytes()[53], value)
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_a_short_settings_file_is_refused_before_writes(self):
        for length in (42, 58, 74, 77):
            with self.subTest(length=length):
                self.refused_before_writes(saved_settings()[:length])

    def test_clock_format_uses_the_extension_bit_and_the_installed_choices(self):
        before = self.path.read_bytes()
        tool, _ = self.tool(self.change(38, before[38] | 4))
        listed = {item["key"]: item for item in tool.settings_list()["settings"]}
        self.assertEqual(listed["clock_24h"]["value"], "12h")
        self.assertEqual(tool.settings_set("clock_24h", "24h")["value"], "24h")
        expected = bytearray(before)
        expected[38] |= 4
        self.assertEqual(self.path.read_bytes(), checked(expected))
        self.assertIn("set Clock format=24-hour\n", self.sent[0])

    def test_status_clock_requires_the_installed_hide_bit_before_reporting_success(self):
        for old, new in (("PANEL_BYTE = 0", "PANEL_BYTE = 1"),
                         ("PANEL_HIDE_CLOCK = 0x80", "PANEL_HIDE_CLOCK = 0x40"),
                         ("PANEL_HIDE_CLOCK) == 0", "PANEL_HIDE_CLOCK) != 0"),
                         ("STR_CLOCK, status_clock", "STR_CLOCK, clock_24h"),
                         ("status_clock ? 0 : PANEL_HIDE_CLOCK", "status_clock ? PANEL_HIDE_CLOCK : 0")):
            def show(snapshot, path, old=old, new=new):
                return working_tree_show(snapshot, path).replace(old, new)
            with self.subTest(old=old), mock.patch.object(echo_language.Snapshot, "show", show):
                tool, host = self.tool()
                with self.assertRaises(echo_debug.DebugError) as refused:
                    tool.settings_set("status_clock", "on")
                self.assertEqual(refused.exception.code, "settings_layout_unknown")
                self.assert_no_write(host)

    def test_older_firmware_without_a_clock_switch_still_offers_clock_format(self):
        def show(snapshot, path):
            text = working_tree_show(snapshot, path)
            if path.endswith("settings_screens.c"):
                return "\n".join(line for line in text.splitlines() if "CHOICE_STATUS_CLOCK" not in line)
            return text.replace("PANEL_HIDE_CLOCK", "PANEL_RESERVED")
        with mock.patch.object(echo_language.Snapshot, "show", show):
            tool, host = self.tool()
            settings = {s["key"] for s in tool.settings_list()["settings"]}
            self.assertIn("clock_24h", settings)
            self.assertNotIn("status_clock", settings)
            self.assert_no_write(host)

    def test_status_clock_uses_the_inverse_of_the_hide_bit(self):
        before = self.path.read_bytes()
        for current, target, panel in (("on", "off", before[58] | 0x80), ("off", "on", before[58])):
            with self.subTest(target=target):
                tool, _ = self.tool(self.change(58, panel))
                listed = {item["key"]: item for item in tool.settings_list()["settings"]}
                self.assertEqual(listed["status_clock"]["value"], current)
                self.assertEqual(tool.settings_set("status_clock", target)["value"], target)
                self.assertIn(f"set Clock={target.title()}\n", self.sent[0])
                expected = bytearray(before)
                expected[58] = panel
                self.assertEqual(self.path.read_bytes(), checked(expected))
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_status_bar_settings_use_e13_and_preserve_the_clock_offset_bytes(self):
        choices = (("status_volume", "on", 1), ("status_repeat", "on", 2),
                   ("status_position", "on", 4),
                   ("battery_style", "segmented", 8), ("battery_percent", "on", 0))
        for key, value, bit in choices:
            with self.subTest(key=key):
                before = bytearray(saved_settings())
                before[51] = 0xA0
                self.path.write_bytes(checked(before))
                def change(data):
                    data[51] |= bit
                    if key == "battery_percent":
                        data[5] |= 8
                    return data
                tool, _ = self.tool(change)
                self.assertEqual(tool.settings_set(key, value)["value"], value)
                self.assertEqual(self.path.read_bytes()[51], 0xA0 | bit)
                self.assertEqual(self.path.read_bytes()[49:51], bytes(2))
                (self.debug / "run.txt").unlink(missing_ok=True)

    def test_future_extension_values_are_accepted_and_preserved(self):
        cases = ((38, 0x18), (38, 0x20), (39, 61), (40, 4), (40, 61), (41, 7), (41, 0xFD), (42, 0x00),
                 (46, 0x18), (47, 0x08), (48, 0x02), (50, 4), (52, 0x05), (53, 0x80))
        for offset, value in cases:
            with self.subTest(offset=offset, value=value):
                data = bytearray(saved_settings())
                data[offset] = value
                self.path.write_bytes(checked(data))
                tool, _ = self.tool(self.change(24, 2))
                result = tool.settings_set("text_size", "large")
                self.assertTrue(result["ok"] and result["changed"] and result["verified"])
                self.assertEqual(self.path.read_bytes()[offset], value)
                (self.debug / "run.txt").unlink(missing_ok=True)


if __name__ == "__main__":
    unittest.main()
