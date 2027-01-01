import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, SETTINGS_PATH, main

PWM_DUTY = 0x08


class PlayerImageTest(PlayerImageHarness):
    def test_quick_settings_changes_shuffle_and_eq_without_interrupting_playback(self):
        rig = self.speech_rig()
        machine = rig.machine
        starts = machine.trace("dmac_start_loop")
        suspends = machine.trace("dmac_suspend")
        designs = []
        for name in ("audio_process_equalizer_design", "audio_process_equalizer_retune"):
            machine.hook_symbol(name, lambda: designs.append(machine.milliseconds()))
        rig.open_songs()
        started = rig.play_song(1)
        machine.run(until=lambda: rig.first_audio_after(started) is not None,
                    until_ms=machine.milliseconds() + 3000)
        self.assertIsNotNone(rig.first_audio_after(started))
        before = len(rig.audio.levels)
        suspended = len(suspends)
        rig.press("menu")
        _, equalizer = self.module(machine, "equalizer")
        self.assertTrue(equalizer.loaded(machine))
        rig.press_many("next", 2)
        rig.press("play")
        self.assertEqual(1, rig.session.fat().read(SETTINGS_PATH)[11])
        rig.press_many("next", 4)
        rig.press("play")
        self.assertTrue(equalizer.loaded(machine))
        saved = rig.session.fat().read(SETTINGS_PATH)
        for _ in range(3):
            heard = len(designs)
            rig.press("next")
            self.assertGreater(len(designs), heard)
            self.assertEqual(saved, rig.session.fat().read(SETTINGS_PATH))
        rig.press_many("previous", 2)
        self.assertEqual(saved, rig.session.fat().read(SETTINGS_PATH))
        rig.press("play")
        self.assertEqual(1, rig.session.fat().read(SETTINGS_PATH)[18])
        rig.press("play")
        heard = len(designs)
        rig.press("next")
        self.assertGreater(len(designs), heard)
        heard = len(designs)
        rig.press("back")
        self.assertGreater(len(designs), heard)
        self.assertEqual(1, rig.session.fat().read(SETTINGS_PATH)[18])
        rig.press("previous")
        rig.press("play")
        saved = rig.session.fat().read(SETTINGS_PATH)
        duties = len(machine.pwm_log)
        for key in ("next", "previous", "next"):
            rig.press(key)
            rig.run_for(200)
        self.assertEqual(saved, rig.session.fat().read(SETTINGS_PATH))
        rig.press("back")
        rig.run_for(200)
        written = [value for _, offset, value, *_ in machine.pwm_log[duties:] if offset == PWM_DUTY]
        self.assertEqual(4, len(written))
        self.assertNotEqual(written[0], written[1])
        self.assertEqual([written[0], written[1]] * 2, written)
        self.assertEqual(saved, rig.session.fat().read(SETTINGS_PATH))
        rig.press("back")
        machine.run(until=lambda: len(rig.audio.levels) > before,
                    until_ms=machine.milliseconds() + 1000)
        self.assertGreater(len(rig.audio.levels), before)
        self.assertTrue(rig.audio.running)
        self.assertEqual(suspended, len(suspends))
        self.assertEqual(1, len(starts))
        self.assertEqual(1, len(rig.audio.plays))
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, machine.watchdog_resets)
        self.assert_only_the_user_volume_changed(rig.session)
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
