import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    IDENTITY,
    english,
    follow_gain,
    main,
    settings_file,
    BACKLIGHT_PIN,
    CABLE_STEADY_MS,
    CHARGER_MS,
    GPIO_DATA,
    PROMPT_NOTICED_MS,
    USB_PROMPT_MS,
    DAC_MEASURE_MS,
    DAC_MENU_CHARGING_ROW,
    DAC_MENU_COMPUTER_ROW,
    DAC_MENU_GAIN_ROW,
    DAC_CHARGE_OFF,
    DAC_RATE,
    LEAVE_HOLD_MS,
    SETTINGS_PATH,
    TRIAL_RUNNING,
)
from player_emulator.fat_volume import Fat32Volume

GAIN_LOW, GAIN_HIGH, GAIN_MEDIUM = range(3)
GAIN_STEPS = {"echo": (2, 3), "mini-512": (3, 6), "mini-8gb": (3, 6), "fosi-neo": (3, 6)}
SETTINGS_GAIN_FIELD = 8
SETTINGS_VOLUME_FIELD = 13
SETTINGS_DAC_VOLUME_FIELD = 16
CABLE_HOLD_MS = 2000
SETTINGS_TIMEOUT_FIELD = 7
SHORTEST_SCREEN_TIMEOUT = 0
SCREEN_DARK_MS = 15000
SESSION_START_MS = 6000
TRIAL_STARTED = bytes((0x44, 0x53, 0x55, 0x54, TRIAL_RUNNING, 0, 0x5B, 1)).ljust(512, b"\0")


class PlayerImageTest(PlayerImageHarness):
    def test_the_core_clock_stays_undivided_while_the_usb_core_is_powered(self):
        session, machine, asked = self.asked_session()
        powered = []
        machine.hook_symbol("usb_power_up", lambda: powered.append(["up", machine.milliseconds()]))
        machine.hook_symbol("usb_power_down", lambda: powered.append(["down", machine.milliseconds()]))
        self.usb_ready_home(session)
        machine.run(until_ms=machine.milliseconds() + 2000)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.assertTrue(any(event == "up" for event, _ in powered))

        def divider_at(milliseconds):
            dividers = [divider for at, divider in machine.coast_log if at <= milliseconds]
            return dividers[-1] if dividers else 1

        self.assertEqual([divider_at(at) for event, at in powered if event == "up"],
                         [1] * len([event for event, _ in powered if event == "up"]))
        spans = []
        for event, at in powered:
            if event == "up":
                spans.append([at, None])
            elif spans and spans[-1][1] is None:
                spans[-1][1] = at
        for start, end in spans:
            self.assertEqual([divider for at, divider in machine.coast_log
                              if at > start and (end is None or at < end) and divider > 1], [])
        self.assert_healthy(session)

    def test_a_cable_plugged_in_while_the_player_runs_asks_before_it_connects(self):
        session, machine, asked = self.asked_session()
        self.usb_ready_home(session)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        self.assertEqual([event for _, event in machine.usb_log],
                         ["soft disconnect", "pull-up on, host resets the bus", "soft disconnect"])
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> BACKLIGHT_PIN & 1, 1)
        machine.run(until_ms=machine.milliseconds() + CHARGER_MS)
        self.assert_asked_without_enumerating(session, asked, 1)
        self.assertEqual(machine.usb_connect_count, 1)
        self.choose_connect(machine)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.usb_connect_count, 3)
        self.assertEqual(len(asked), 1)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        self.print_usb_log("asked, then connect to computer", machine)

    def test_a_cable_plugged_into_a_dark_player_on_trial_asks_and_connect_starts_the_session(self):
        megabytes = self.board.volume_mib(self.board.system_mib)
        volume = Fat32Volume() if megabytes is None else Fat32Volume(megabytes=megabytes)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b7=SHORTEST_SCREEN_TIMEOUT),
                        directory=IDENTITY.data_directory)
        volume.add_file("trial.bin", TRIAL_STARTED, directory=IDENTITY.data_directory)
        session, machine, asked = self.asked_session(volume=volume)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.assertEqual(self.trial_record(session)[0], TRIAL_RUNNING)
        self.assertEqual(machine.run(until=lambda: not self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + SCREEN_DARK_MS),
                         "condition met")
        frames = len(machine.panel.groups)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        self.assertTrue(self.backlight_lit(machine))
        self.assertGreater(len(machine.panel.groups), frames)
        self.assert_asked_without_enumerating(session, asked, 1)
        self.choose_connect(machine)
        self.assertEqual(machine.run(until=lambda: "usb_storage_session" in machine.reached,
                                     until_ms=machine.milliseconds() + SESSION_START_MS),
                         "condition met")
        self.assertEqual(len(asked), 1)
        self.assert_healthy(session)

    def test_scrolling_the_plug_in_chooser_keeps_the_backlight_clock_steady(self):
        volume = Fat32Volume.for_board(self.board, fsinfo=True)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b6=3), directory=IDENTITY.data_directory)
        session, machine, asked = self.asked_session(volume=volume)
        self.usb_ready_home(session)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        clock = machine.pclk_hz()
        coast = len(machine.coast_log)
        frames = len(machine.panel.groups)
        self.dac_menu_step(machine, 3)
        self.assertGreater(len(machine.panel.groups), frames)
        self.assertEqual(machine.coast_log[coast:], [])
        self.assertEqual(clock, 48_000_000)
        self.assertEqual(machine.pclk_hz(), clock)
        self.assert_healthy(session)

    def test_charging_source_forgets_a_host_before_a_later_wall_charger(self):
        session, machine, asked = self.asked_session()
        self.usb_ready_home(session)
        machine.stub_symbol("app_step", lambda machine: None)
        source = machine.symbols["charging_host"]
        host_seen = lambda: bool(machine.uc.mem_read(source, 1)[0])
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.assertTrue(host_seen())
        machine.vbus = False
        self.assertEqual(machine.run(until=lambda: not host_seen(),
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        machine.run(until_ms=machine.milliseconds() + CABLE_STEADY_MS + 50)
        machine.host_absent = True
        machine.vbus = True
        connections = machine.usb_connect_count
        machine.run(until_ms=machine.milliseconds() + CHARGER_MS)
        self.assertFalse(host_seen())
        self.assertEqual(machine.usb_connect_count, connections + 1)
        self.assert_healthy(session)

    def test_charging_without_the_views_module_uses_no_usb_overlay(self):
        session = self.session(vbus_at_start=True)
        machine = session.machine
        machine.power_key_released_at_ms = 0
        machine.host_absent = True
        number, _ = self.module(machine, "views")
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        frames = machine.trace("usb_screen_draw_fallback")
        self.assertEqual(machine.run(until=lambda: frames,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        self.assertEqual(session.usb_overlay_reads("slot_1"), [])
        self.assertEqual(session.usb_overlay_reads("slot_2"), [])
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        self.assert_healthy(session)

    def test_listening_for_a_host_while_playing_keeps_the_usb_overlay_unloaded(self):
        from player_emulator.playback import Rig
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=self.usb_music_volume(), module_elfs=self.module_elfs)
        machine = rig.machine
        rig.open_songs()
        rig.play_song(1)
        self.assertTrue(rig.audio.running)
        machine.host_absent = True
        machine.vbus = True
        rig.run_for(CABLE_STEADY_MS + 500)
        self.assertEqual(rig.session.usb_overlay_reads("slot_1"), [])
        self.assertEqual(rig.session.usb_overlay_reads("slot_2"), [])
        self.assertFalse(machine.overlays[0].loaded(machine))
        self.assertTrue(rig.audio.running)
        self.assert_healthy(rig.session)

    def test_on_the_charge_screen_only_a_host_wakes_the_prompt_and_silence_keeps_charging(self):
        session, machine, asked, charge_frames, dark = self.charging_on_a_charger()
        machine.host_arrives()
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + PROMPT_NOTICED_MS),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> BACKLIGHT_PIN & 1, 1)
        self.assert_asked_without_enumerating(session, asked, 1)
        darkened = len(dark)
        machine.run(until_ms=asked[0] + USB_PROMPT_MS + PROMPT_NOTICED_MS)
        self.assertEqual(len(dark), darkened + 1)
        self.assertGreaterEqual(dark[-1], asked[0] + USB_PROMPT_MS)
        drawn = len(charge_frames)
        machine.run(until_ms=machine.milliseconds() + CHARGER_MS)
        self.assertEqual(len(charge_frames), drawn)
        self.assertEqual(len(dark), darkened + 1)
        self.assert_asked_without_enumerating(session, asked, 1)
        self.assertEqual(machine.usb_connect_count, 1)
        self.assert_healthy(session)
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + CABLE_HOLD_MS + PROMPT_NOTICED_MS)
        self.assertEqual(machine.panics, ["hal_power_off"])
        self.print_usb_log("charge screen, host, quiet prompt", machine)

    def test_on_the_charge_screen_a_volume_press_pauses_auto_charge_until_a_choice(self):
        session, machine, asked, charge_frames, dark = self.charging_on_a_charger()
        machine.host_arrives()
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + PROMPT_NOTICED_MS),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        darkened = len(dark)
        self.dac_menu_step(machine, 1)
        machine.run(until_ms=asked[0] + USB_PROMPT_MS + PROMPT_NOTICED_MS)
        self.assertEqual(len(dark), darkened)
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> BACKLIGHT_PIN & 1, 1)
        self.dac_menu_choose(machine)
        self.assertEqual(machine.run(until=lambda: len(dark) > darkened,
                                     until_ms=machine.milliseconds() + CHARGER_MS),
                         "condition met")
        self.assert_asked_without_enumerating(session, asked, 1)
        self.assertEqual(machine.usb_connect_count, 1)
        self.assert_healthy(session)

    def test_on_the_charge_screen_connect_to_computer_in_the_prompt_starts_the_session(self):
        session, machine, asked, charge_frames, dark = self.charging_on_a_charger()
        machine.host_arrives()
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + PROMPT_NOTICED_MS),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + PROMPT_NOTICED_MS)
        self.assert_asked_without_enumerating(session, asked, 1)
        self.choose_connect(machine)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.usb_connect_count, 3)
        self.assertEqual(len(asked), 1)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        self.print_usb_log("charge screen, connect to computer", machine)


    def test_holding_back_in_dac_mode_still_returns_to_the_mode_selector(self):
        session, machine, _ = self.dac_session()
        self.hold_back(machine, LEAVE_HOLD_MS)
        machine.note("usb_dac_menu_open")
        machine.note("usb_modes")
        machine.run(until_ms=machine.milliseconds() + LEAVE_HOLD_MS + 1000)
        self.assertEqual(machine.usb_log[-1][1], "soft disconnect")
        self.assertNotIn("usb_storage_session", machine.reached)
        self.assertNotIn("usb_dac_menu_open", machine.reached)
        self.assertEqual(machine.reached.get("usb_modes"), 1)
        self.assert_healthy(session)

    def choose_dac_charging(self, machine, choice):
        steps = choice if self.board.has_usb_supply_control else (1 if choice == DAC_CHARGE_OFF else 0)
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, DAC_MENU_CHARGING_ROW)
        self.dac_menu_choose(machine)
        self.dac_menu_step(machine, steps)
        self.dac_menu_choose(machine)

    def test_dac_charging_off_keeps_streaming_and_low_battery_restores_charging(self):
        session, machine, path = self.dac_session()
        millivolts = self.dac_gauge(machine, 3999)
        stream = self.stream_into_dac(machine)
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        stream["late_us"] = 0
        self.choose_dac_charging(machine, DAC_CHARGE_OFF)
        self.assertEqual(self.run_until_supply(machine, (0, 0), 1500), "condition met")
        self.assertLess(stream["late_us"], 2000)
        millivolts[0] = 3500
        self.assertEqual(self.run_until_supply(machine, (1, 1), 2000), "condition met")
        millivolts[0] = 3999
        self.assertEqual(self.run_until_supply(machine, (0, 0), 2000), "condition met")
        self.assertTrue(path.running)
        self.assertEqual(machine.reached["board_audio_stream_open"], 1)
        self.assert_healthy(session)

    def test_dac_charging_off_ends_when_switching_to_storage(self):
        session, machine, _ = self.dac_session()
        millivolts = self.dac_gauge(machine, 0)
        self.choose_dac_charging(machine, DAC_CHARGE_OFF)
        self.assertEqual(self.run_until_supply(machine, (1, 1), 1500), "condition met")
        millivolts[0] = 3999
        self.assertEqual(self.run_until_supply(machine, (0, 0), 1500), "condition met")
        self.dac_menu_step(machine, self.dac_row(DAC_MENU_COMPUTER_ROW) - DAC_MENU_CHARGING_ROW)
        self.dac_menu_choose(machine)
        machine.answer_waits_for_key(4)
        self.assertEqual(machine.run(until=lambda: "usb_storage_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assert_healthy(session)

    def test_the_dac_menu_switches_to_connect_to_computer_without_unplugging(self):
        session, machine, _ = self.dac_session()
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, self.dac_row(DAC_MENU_COMPUTER_ROW))
        self.dac_menu_choose(machine)
        machine.answer_waits_for_key(4)
        self.assertEqual(machine.run(until=lambda: "usb_storage_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        self.assert_healthy(session)

    def gain_session(self, gain):
        self.medium, self.high = GAIN_STEPS[self.board.name]
        volume = Fat32Volume.for_board(self.board, fsinfo=True)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b8=gain), directory=IDENTITY.data_directory)
        session, machine, _ = self.dac_session(volume)
        return session, machine, *self.saved_levels(session)[1:]

    def saved_levels(self, session):
        saved = session.fat().read(SETTINGS_PATH)
        return (saved[SETTINGS_GAIN_FIELD], saved[SETTINGS_DAC_VOLUME_FIELD],
                saved[SETTINGS_VOLUME_FIELD])

    def level_calls(self, machine, refuse=False):
        from unicorn.arm_const import UC_ARM_REG_R0
        calls = []
        machine.hook_symbol("hal_audio_set_volume", lambda: calls.append(
            ("volume", machine.reg(UC_ARM_REG_R0))))
        if refuse:
            def refused(machine):
                calls.append(("refused", machine.reg(UC_ARM_REG_R0)))
                return 0
            machine.stub_symbol("hal_audio_set_gain", refused)
        else:
            machine.hook_symbol("hal_audio_set_gain", lambda: calls.append(
                ("gain", machine.reg(UC_ARM_REG_R0))))
        return calls

    def choose_next_gain(self, machine, times):
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, self.dac_row(DAC_MENU_GAIN_ROW))
        for _ in range(times):
            self.dac_menu_choose(machine)

    def leave_dac_session(self, session, machine):
        self.dac_menu_back(machine)
        machine.note("usb_modes")
        if self.board.has_wheel:
            self.turn(machine, -1)
            self.press_center(machine)
        else:
            self.hold_back(machine, LEAVE_HOLD_MS)
        self.assertEqual(machine.run(until=lambda: "usb_modes" in machine.reached,
                                     until_ms=machine.milliseconds() + LEAVE_HOLD_MS + 2000),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assert_healthy(session)
        return self.saved_levels(session)

    def raise_gain_calls(self, dac):
        first = [("volume", dac - self.medium)] if self.medium else []
        return first + [("gain", GAIN_MEDIUM), ("volume", dac - self.high), ("gain", GAIN_HIGH)]

    def test_high_gain_chosen_in_the_dac_menu_lowers_both_volumes_before_the_gain_rises(self):
        session, machine, dac, music = self.gain_session(GAIN_LOW)
        calls = self.level_calls(machine)
        self.choose_next_gain(machine, 2)
        self.assertEqual(self.raise_gain_calls(dac), calls)
        self.assertEqual((GAIN_HIGH, dac - self.high, follow_gain(music, self.high)),
                         self.leave_dac_session(session, machine))

    def test_low_gain_chosen_in_the_dac_menu_raises_both_volumes_after_the_gain_falls(self):
        session, machine, dac, music = self.gain_session(GAIN_HIGH)
        calls = self.level_calls(machine)
        self.choose_next_gain(machine, 1)
        self.assertEqual([("gain", GAIN_LOW), ("volume", dac + self.high)], calls)
        self.assertEqual((GAIN_LOW, dac + self.high, follow_gain(music, -self.high)),
                         self.leave_dac_session(session, machine))

    def test_every_gain_in_the_dac_menu_and_back_to_low_changes_neither_volume(self):
        session, machine, dac, music = self.gain_session(GAIN_LOW)
        calls = self.level_calls(machine)
        self.choose_next_gain(machine, 3)
        self.assertEqual(self.raise_gain_calls(dac) + [("gain", GAIN_LOW), ("volume", dac)], calls)
        self.assertEqual((GAIN_LOW, dac, music), self.leave_dac_session(session, machine))

    def refuse_next_gain(self, machine):
        from unicorn.arm_const import UC_ARM_REG_R1
        calls = self.level_calls(machine, refuse=True)
        details = []
        def shown():
            detail = machine.reg(UC_ARM_REG_R1)
            details.append(machine.read_cstring(detail).decode("utf-8", "replace") if detail else "")
        machine.hook_symbol("app_show_usb_status", shown)
        self.choose_next_gain(machine, 1)
        self.assertEqual(english("STR_GAIN_NOT_CHANGED"), details[-1])
        return calls

    def test_a_higher_gain_the_dac_menu_cannot_apply_puts_the_volume_back_and_is_not_saved(self):
        session, machine, dac, music = self.gain_session(GAIN_LOW)
        expected = ([("volume", dac - self.medium), ("refused", GAIN_MEDIUM), ("volume", dac)]
                    if self.medium else [("refused", GAIN_MEDIUM)])
        self.assertEqual(expected, self.refuse_next_gain(machine))
        self.assertEqual((GAIN_LOW, dac, music), self.leave_dac_session(session, machine))

    def test_a_lower_gain_the_dac_menu_cannot_apply_never_raises_the_volume_and_is_not_saved(self):
        session, machine, dac, music = self.gain_session(GAIN_HIGH)
        self.assertEqual([("refused", GAIN_LOW)], self.refuse_next_gain(machine))
        self.assertEqual((GAIN_HIGH, dac, music), self.leave_dac_session(session, machine))

    def test_the_dac_level_meter_keeps_the_usb_audio_loop_fed(self):
        session, machine, path = self.dac_session()
        polls = self.poll_stamps(machine)
        areas = machine.trace("app_show_usb_area") if "app_show_usb_area" in machine.symbols else []
        state = self.stream_into_dac(machine)
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assertIn("board_audio_stream_open", machine.reached)
        self.assertEqual(path.rate, DAC_RATE)
        start_areas, start_sent = len(areas), state["sent"]
        state["late_us"] = 0
        rate, gap = self.poll_rate(machine, DAC_MEASURE_MS, polls)
        sent = state["sent"] - start_sent
        frames = len(areas) - start_areas
        self.assertGreaterEqual(sent, DAC_MEASURE_MS - 5)
        self.assertLess(state["late_us"], 2000)
        self.assert_healthy(session)
        print("\n[dac stream] %d packets in %d ms, usb_poll %.0f/s, longest poll gap %.2f ms, "
              "latest packet %.2f ms behind, %d meter and info frames"
              % (sent, DAC_MEASURE_MS, rate, gap / 1000, state["late_us"] / 1000, frames))


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
