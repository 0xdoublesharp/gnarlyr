import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import PlayerImageHarness, main
from unicorn.arm_const import UC_ARM_REG_R0

VOLUME_DOWN = 150
SCREEN_STACK_LIMIT = 16
SCREEN_OFF_MS = 31000


class PlayerImageTest(PlayerImageHarness):
    def start(self, playing=True):
        self.rig = self.standby_rig()
        self.machine = self.rig.machine
        self.stacks = []
        self.machine.hook_symbol("screen_stack_top", lambda: self.stacks.append(
            self.machine.reg(UC_ARM_REG_R0)))
        self.rig.open_songs()
        if playing:
            self.rig.play_song(1)
            self.rig.run_for(200)
        self.seeks = self.machine.trace("hal_audio_seek")

    def title(self):
        stack = self.stacks[-1]
        depth = struct.unpack("<I", self.machine.read_memory(stack + 4 * SCREEN_STACK_LIMIT, 4))[0]
        screen = struct.unpack("<I", self.machine.read_memory(stack + 4 * (depth - 1), 4))[0]
        title = struct.unpack("<I", self.machine.read_memory(screen, 4))[0]
        return self.machine.read_memory(title, 32).split(b"\0")[0].decode()

    def double_center(self):
        self.machine.press_neo_select(delay_ms=20, hold_ms=60)
        self.machine.press_neo_select(delay_ms=160, hold_ms=60)
        self.rig.run_for(400)
        self.rig.settle()

    def turn(self, detents, held=False):
        if held:
            self.machine.press_neo_select(delay_ms=20, hold_ms=320)
        self.machine.rotate_wheel(detents, delay_ms=150, step_ms=20)
        self.rig.run_for(400)

    def test_double_clicking_center_goes_back_one_level(self):
        self.start()
        self.assertEqual(self.title(), "Now Playing")
        self.double_center()
        self.assertEqual(self.title(), "All songs")
        self.double_center()
        self.assertEqual(self.title(), "Music")
        self.double_center()
        self.assertEqual(self.title(), "Home")
        self.assertTrue(self.rig.audio.running)

    def test_the_wheel_scrubs_now_playing_and_rests_while_center_is_held(self):
        self.start()
        level = self.rig.audio.volumes[-1][1]
        self.turn(3)
        self.rig.run_for(1500)
        self.assertEqual(len(self.seeks), 1)
        self.assertEqual(self.rig.audio.volumes[-1][1], level)
        self.assertTrue(self.rig.audio.running)
        self.turn(3, held=True)
        self.rig.run_for(1500)
        self.assertEqual(len(self.seeks), 1)
        self.assertEqual(self.title(), "Now Playing")

    def test_holding_a_side_key_skips_once_and_a_tap_does_not(self):
        self.start()
        skips = self.machine.trace("player_skip")
        self.rig.press("vol_up")
        self.assertEqual(skips, [])
        self.rig.press("vol_up", hold=1500)
        self.assertEqual(len(skips), 1)
        self.rig.press("vol_down", hold=1500)
        self.assertEqual(len(skips), 2)
        self.assertEqual(self.title(), "Now Playing")
        self.assertTrue(self.rig.audio.running)

    def test_song_actions_skip_to_the_next_track(self):
        self.start()
        skips = self.machine.trace("player_skip")
        self.rig.press("play", hold=900)
        self.assertNotEqual(self.title(), "Now Playing")
        self.rig.press("next")
        self.rig.press("play")
        self.assertEqual(len(skips), 1)
        self.assertEqual(self.title(), "Now Playing")

    def test_a_button_lights_the_dark_screen_and_the_wheel_does_not(self):
        self.start()
        self.rig.run_for(SCREEN_OFF_MS)
        self.assertFalse(self.backlight_lit(self.machine))
        self.turn(3)
        self.assertFalse(self.backlight_lit(self.machine))
        self.assertEqual(self.seeks, [])
        self.assertTrue(self.rig.audio.running)
        before = len(self.rig.audio.volumes)
        self.press(self.machine, VOLUME_DOWN)
        self.rig.run_for(500)
        self.assertTrue(self.backlight_lit(self.machine))
        self.assertTrue(self.rig.audio.running)
        self.assertGreater(len(self.rig.audio.volumes), before)


if __name__ == "__main__":
    raise SystemExit(main(PlayerImageTest))
