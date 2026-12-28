import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "scenarios"))

from player_image_harness import DAC_MENU_BRIGHTNESS_ROW, main
from test_28_usb_audio import MAX_USB_POLL_GAP_US, PlayerImageTest as UsbAudioTest
from test_47_dac_looks import LONGEST_POLL_GAP_US, LOOKS, look_address

VOLUME_UP = 25
VOLUME_DOWN = 150
CONSUMER_PLAY = [0xCD, 0]
HOLD_MS = 1200
LOW_LIGHT = 3
BACK_REST_MS = 4300


class NeoDacTest(UsbAudioTest):
    def start(self, rate=48000):
        session, audio, host = self.dac_session(rate)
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

    def finish(self, longest_gap_us=MAX_USB_POLL_GAP_US):
        self.assertLessEqual(self.max_poll_gap_us, longest_gap_us)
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
        self.assertEqual(len(self.opened), 1)
        for _ in range(4):
            if len(self.opened) == 1:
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

    def double_center(self):
        machine = self.machine
        start = machine.milliseconds()
        machine.press_neo_select(delay_ms=20, hold_ms=60)
        machine.press_neo_select(delay_ms=160, hold_ms=60)
        machine.run(until_ms=start + 700)

    def test_double_clicking_center_closes_settings_then_leaves_the_dac(self):
        self.start()
        self.press_center(self.machine, HOLD_MS)
        self.assertEqual(len(self.opened), 1)
        self.double_center()
        self.assertTrue(self.audio.running)
        self.press_center(self.machine)
        self.assertEqual(self.host.hid, CONSUMER_PLAY)
        self.double_center()
        self.assertFalse(self.audio.running)
        self.assertEqual(self.host.hid, CONSUMER_PLAY)
        self.assert_healthy(self.session_under_test)

    def test_a_highlighted_back_lets_go_after_a_rest(self):
        self.start()
        self.turn(self.machine, -1)
        self.machine.run(until_ms=self.machine.milliseconds() + BACK_REST_MS)
        self.press_center(self.machine)
        self.assertTrue(self.audio.running)
        self.assertEqual(self.host.hid, CONSUMER_PLAY)
        self.finish()

    def test_a_side_key_lights_the_dark_screen_and_still_changes_the_volume(self):
        self.start()
        now = self.machine.milliseconds()
        self.machine.hold_power(now + 20, 80)
        self.machine.run(until_ms=now + 600)
        self.assertFalse(self.backlight_lit(self.machine))
        self.turn(self.machine, 2)
        self.assertFalse(self.backlight_lit(self.machine))
        self.side(VOLUME_UP)
        self.assertTrue(self.backlight_lit(self.machine))
        self.assertEqual(len(self.levels), 1)
        self.finish()

    def test_dac_charging_choices_drive_the_supply_and_survive_leaving(self):
        def leave(machine):
            self.machine = machine
            self.double_center()
            self.double_center()

        self.check_dac_charging_survives_leaving(leave)

    def test_lists_preview_keep_and_cancel_with_the_wheel(self):
        self.start()
        machine = self.machine
        levels = []
        machine.hook_symbol("hal_display_set_brightness",
                            lambda: levels.append(machine.reg(self.r0())))
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, DAC_MENU_BRIGHTNESS_ROW)
        self.dac_menu_choose(machine)
        player = levels[-1]
        self.dac_menu_step(machine, 1)
        self.assertEqual(levels[-1], LOW_LIGHT)
        self.double_center()
        self.assertEqual(levels[-1], player)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, 1)
        self.dac_menu_step(machine, -2)
        self.press_center(machine)
        self.assertEqual(levels[-1], player)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, 1)
        self.dac_menu_choose(machine)
        self.assertEqual(levels[-1], LOW_LIGHT)
        self.assertEqual(len(self.opened), 1)
        self.double_center()
        self.press_center(machine)
        self.assertEqual(self.host.hid, CONSUMER_PLAY)
        self.finish()

    def test_double_clicks_step_from_settings_to_the_overview_before_leaving(self):
        self.start()
        for _ in range(6):
            if not self.opened:
                self.turn(self.machine, 2)
        self.assertEqual(len(self.opened), 1)
        self.double_center()
        self.turn(self.machine, 2)
        self.assertEqual(len(self.opened), 1)
        self.double_center()
        self.assertTrue(self.audio.running)
        self.double_center()
        self.assertFalse(self.audio.running)
        self.assert_healthy(self.session_under_test)

    def test_a_look_kept_in_settings_shows_after_going_back(self):
        self.start()
        machine = self.machine
        self.open_dac_settings(machine)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, LOOKS.index("scope"))
        self.dac_menu_choose(machine)
        self.double_center()
        shown = machine.read_memory(look_address(machine, 48000), 1)[0]
        self.assertEqual(LOOKS[shown], "scope")
        self.finish(LONGEST_POLL_GAP_US)

    def leave_from_a_rested_header(self, name):
        rate = 192000
        self.start(rate)
        machine = self.machine
        machine.uc.mem_write(look_address(machine, rate), bytes([LOOKS.index(name)]))
        machine.run(until_ms=machine.milliseconds() + BACK_REST_MS)
        self.bands.clear()
        machine.run(until_ms=machine.milliseconds() + 300)
        self.assertFalse([band for band in self.bands if band[1] == 0])
        self.turn(machine, -1)
        self.assertTrue([band for band in self.bands if band[1] == 0])
        self.finish(LONGEST_POLL_GAP_US)
        self.press_center(machine)
        self.assertFalse(self.audio.running)
        self.assertEqual(self.host.hid, [])
        self.assert_healthy(self.session_under_test)

    def test_back_leaves_the_dac_from_the_vu_look(self):
        self.leave_from_a_rested_header("vu")

    def test_back_leaves_the_dac_from_the_spectrum_look(self):
        self.leave_from_a_rested_header("spectrum")

    def test_back_leaves_the_dac_from_the_scope_look(self):
        self.leave_from_a_rested_header("scope")

    def test_back_leaves_the_dac_from_the_quiet_look(self):
        self.leave_from_a_rested_header("quiet")

    def test_the_dark_dac_script_turns_the_light_off_then_on_while_sound_keeps_playing(self):
        from usb_audio_host import UsbAudioHost

        script = ("build %s\nreconnect dac dark\n" % self.build_tag()).encode("ascii")
        session = self.session(volume=self.debug_volume(run_txt=script), checkpoint=self.install_audio_path)
        machine = session.machine
        machine.note("usb_session_storage_changed")
        machine.host_ejects()
        machine.answer_waits_for_key(4)
        session.run_to_first_frame()
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        keys = machine.trace("follow_key")
        host = UsbAudioHost(machine, 192000)
        host.enumerate()
        self.assertEqual(machine.run(until=lambda: machine.audio.running,
                                     until_ms=machine.milliseconds() + 5000), "condition met")
        start = machine.audio.started_us
        self.assertTrue(self.backlight_lit(machine))
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 750), "time limit")
        self.assertFalse(self.backlight_lit(machine))
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 4000), "time limit")
        self.assertFalse(self.backlight_lit(machine))
        self.assertEqual(machine.run(until=lambda: self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + 2000), "condition met",
                         (start, keys, machine.milliseconds(), machine.audio.running, len(host.feedback)))
        self.assertTrue(machine.audio.running)
        self.assertEqual(machine.audio.started_us, start)
        self.assertEqual(machine.run(until=lambda: not machine.audio.running,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        machine.usb.read_word, machine.usb.write_word = host.original_read, host.original_write
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        values = self.read_report(session)["values"]
        self.assertEqual(values["usb.dac.dark_ticks"], 10)
        self.assertEqual(values["usb.dac.rate"], 192000)
        self.assertGreater(values["usb.dac.packets"], 40000)
        for counter in ("underruns", "overflows", "realigned"):
            self.assertEqual(values["usb.dac." + counter], 0)
        self.assert_healthy(session)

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
