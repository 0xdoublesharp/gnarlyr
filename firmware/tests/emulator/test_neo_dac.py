import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "scenarios"))

from player_image_harness import main
from test_28_usb_audio import MAX_USB_POLL_GAP_US, PlayerImageTest as UsbAudioTest

VOLUME_UP = 25
VOLUME_DOWN = 150
CONSUMER_PLAY = [0xCD, 0]
HOLD_MS = 1200


class NeoDacTest(UsbAudioTest):
    def start(self):
        session, audio, host = self.dac_session(48000)
        self.machine, self.audio, self.host = session.machine, audio, host
        self.session_under_test = session
        self.bands = self.watch_overview(self.machine)
        self.opened = self.machine.trace("usb_dac_menu_open")
        self.levels = []
        self.machine.hook_symbol("hal_audio_set_volume", lambda: self.levels.append(
            self.machine.reg(self.r0())))

    @staticmethod
    def r0():
        from unicorn.arm_const import UC_ARM_REG_R0
        return UC_ARM_REG_R0

    def side(self, key):
        self.press(self.machine, key)

    def finish(self):
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(self.audio, self.host)
        self.assert_healthy(self.session_under_test)

    def test_the_side_keys_change_the_volume_at_once_and_the_wheel_never_does(self):
        self.start()
        self.side(VOLUME_UP)
        self.side(VOLUME_UP)
        self.side(VOLUME_DOWN)
        first, second, third = self.levels
        self.assertEqual((second, third), (first + 1, first))
        for detents in (1, 1, 1, 1, -1, -1, -1):
            self.turn(self.machine, detents)
        self.side(VOLUME_UP)
        self.assertEqual(self.levels, [first, second, third, second])
        self.finish()

    def test_center_plays_or_pauses_the_computer_from_every_page(self):
        self.start()
        self.press_center(self.machine)
        self.turn(self.machine, 2)
        self.press_center(self.machine)
        self.assertEqual(self.host.hid, CONSUMER_PLAY * 2)
        self.assertEqual(self.opened, [])
        self.finish()

    def test_the_wheel_walks_the_pages_into_settings_and_back_closes_them(self):
        self.start()
        self.turn(self.machine, 2)
        self.assertEqual(self.opened, [])
        for _ in range(4):
            if not self.opened:
                self.turn(self.machine, 2)
        self.assertEqual(len(self.opened), 1)
        self.turn(self.machine, -1)
        self.press_center(self.machine)
        self.assertEqual(self.host.hid, [])
        self.turn(self.machine, 2)
        self.assertEqual(len(self.opened), 2)
        self.finish()

    def test_holding_center_opens_and_closes_settings(self):
        self.start()
        self.press_center(self.machine, HOLD_MS)
        self.assertEqual(len(self.opened), 1)
        self.press_center(self.machine, HOLD_MS)
        self.press_center(self.machine)
        self.assertEqual(self.host.hid, CONSUMER_PLAY)
        self.finish()

    def test_back_leaves_the_dac_for_the_usb_choices(self):
        self.start()
        self.turn(self.machine, -1)
        self.assertTrue(self.audio.running)
        self.press_center(self.machine)
        self.assertFalse(self.audio.running)
        self.assertEqual(self.host.hid, [])
        self.assert_healthy(self.session_under_test)


for name in dir(UsbAudioTest):
    if name.startswith("test_") and name not in vars(NeoDacTest):
        setattr(NeoDacTest, name, None)

PlayerImageTest = NeoDacTest

if __name__ == "__main__":
    raise SystemExit(main(PlayerImageTest))
