import os
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_emulator import machine as machine_module, native_mode


class EmulatorCompatibility(unittest.TestCase):
    def test_explicit_player_setting_overrides_the_legacy_environment(self):
        with patch.dict(os.environ, {"ECHO_EMU_NATIVE": "0"}, clear=True):
            self.assertEqual(native_mode(), "0")
            os.environ["PLAYER_EMU_NATIVE"] = "1"
            self.assertEqual(native_mode(), "1")

    def test_existing_demo_imports_use_the_same_player_types(self):
        from echo_emulator.audio import AudioPath
        from echo_emulator.fat_volume import Fat32Volume
        from echo_emulator.machine import Machine
        from echo_emulator.session import Session
        from player_emulator import audio, fat_volume, session
        self.assertIs(AudioPath, audio.AudioPath)
        self.assertIs(Fat32Volume, fat_volume.Fat32Volume)
        self.assertIs(Machine, machine_module.Machine)
        self.assertIs(Session, session.Session)


if __name__ == "__main__":
    unittest.main()
