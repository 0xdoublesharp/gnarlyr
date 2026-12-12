import json
from pathlib import Path
import sys
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

from site_guide import CONFIG, firmware_settings, guide_errors


class GuideCoverageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.site = ROOT / "site"
        cls.source = (cls.site / "docs.html").read_text()
        cls.config = json.loads(CONFIG.read_text())
        cls.settings = firmware_settings(ROOT)

    def issues(self, old, new):
        self.assertIn(old, self.source)
        return guide_errors(self.site, self.source.replace(old, new, 1), self.config, self.settings)

    def test_a_shared_topic_stays_linked_and_visible_in_each_guide(self):
        errors = self.issues('<section class="doc-section" id="sound"',
                             '<section class="doc-section" id="sound" data-guide-model="echo"')
        self.assertIn("echo-mini guide topics missing sound", errors)
        self.assertTrue(any(error.startswith("echo-mini links to hidden or missing guide content:") for error in errors))

    def test_a_new_firmware_setting_requires_a_reference_for_each_player(self):
        menu = ROOT / "firmware/src/app/settings_screens.c"
        read_text = Path.read_text

        def read_with_new_setting(path, *args, **kwargs):
            text = read_text(path, *args, **kwargs)
            if path == menu:
                start = "CHOICES[SETTINGS_CHOICE_COUNT] = {"
                return text.replace(start, start + "\n    {STR_NEW_SETTING, OFF_ON_OPTIONS, 2},", 1)
            return text

        with mock.patch.object(Path, "read_text", read_with_new_setting):
            settings = firmware_settings(ROOT)
        self.assertIn("STR_NEW_SETTING", settings)
        errors = guide_errors(self.site, self.source, self.config, settings)
        self.assertIn("echo undocumented settings: STR_NEW_SETTING", errors)
        self.assertIn("echo-mini undocumented settings: STR_NEW_SETTING", errors)
        self.assertIn("fosi-neo undocumented settings: STR_NEW_SETTING", errors)

    def test_playback_rows_require_labels_from_both_layouts_without_the_action_values(self):
        self.assertTrue({"STR_BUTTON_VOL_UP_HOLD", "STR_BUTTON_PLAY_TAP", "STR_CHIP_CENTER_CW",
                         "STR_CHIP_HOLD_CENTER"} <= self.settings)
        self.assertNotIn("STR_BUTTON_KEEP_RAISING", self.settings)
        self.assertNotIn("STR_BUTTON_TRACK_ACTIONS", self.settings)
        errors = self.issues('data-guide-model="fosi-neo" hidden data-guide-setting="STR_WHEEL_ACCELERATION"',
                             'data-guide-setting="STR_WHEEL_ACCELERATION"')
        self.assertIn("echo documents a setting for another player: STR_WHEEL_ACCELERATION", errors)
        self.assertIn("echo-mini documents a setting for another player: STR_WHEEL_ACCELERATION", errors)

    def test_charging_in_dac_mode_is_scoped_to_echo(self):
        errors = self.issues('data-guide-model="echo" data-guide-setting="STR_CHARGING"',
                             'data-guide-setting="STR_CHARGING"')
        self.assertIn("echo-mini documents a setting for another player: STR_CHARGING", errors)
        self.assertIn("fosi-neo documents a setting for another player: STR_CHARGING", errors)

    def test_hardware_specific_controls_cannot_leak_into_another_guide(self):
        errors = self.issues('data-guide-model="echo fosi-neo" data-guide-setting="STR_PLUG_RUN_USB"',
                             'data-guide-setting="STR_PLUG_RUN_USB"')
        self.assertIn("echo-mini documents a setting for another player: STR_PLUG_RUN_USB", errors)

    def test_each_illustrated_topic_needs_a_native_capture(self):
        errors = self.issues('<figure data-guide-model="echo-mini" hidden>\n  <a class="screen-image" '
                             'href="assets/screens/echo-mini/date-time.png"',
                             '<figure>\n  <a class="screen-image" href="assets/screens/echo-mini/date-time.png"')
        self.assertIn("echo-mini guide topic date-time needs a screenshot for this player", errors)
        self.assertIn("echo screenshot needs a capture recipe for this player: assets/screens/echo-mini/date-time.png",
                      errors)
