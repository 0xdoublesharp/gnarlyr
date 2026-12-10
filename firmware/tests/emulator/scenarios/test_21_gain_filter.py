import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from echo_image_harness import (
    IDENTITY,
    PLAYBACK_MENU_HOLD,
    EchoImageHarness,
    buttons_file,
    english,
    main,
    SETTINGS_PATH,
)

BUTTON_ACTION_CYCLE_GAIN = 12
SOUND_GAIN_ROW = 2
SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF = 7
MEDIUM_GAIN_STEPS = 2
HIGH_GAIN_STEPS = 3
DAC_UNITS_PER_LEVEL = 2
VOLUME_LEVELS = 60
SETTINGS_VOLUME_FIELD = 13
SETTINGS_GAIN_FIELD = 8
SETTINGS_FILTER_FIELD = 38 + 14
NON_OVERSAMPLING = 4


class EchoImageTest(EchoImageHarness):
    def test_gain_and_dac_filter_change_during_playback_without_a_rise_or_underrun(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        rig = self.playback_rig()
        machine, session = rig.machine, rig.session
        gains = []
        filters = []
        starts = machine.trace("dmac_start_loop")
        def target_volume():
            return machine.read_memory(machine.symbols["volume_value"], 1)[0]
        machine.hook_symbol("hal_audio_set_gain", lambda: gains.append(
            (machine.reg(UC_ARM_REG_R0), target_volume())))
        machine.hook_symbol("hal_audio_set_filter", lambda: filters.append(
            machine.reg(UC_ARM_REG_R0)))
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(500)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        before = target_volume()
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        gains.clear()
        filters.clear()
        rig.press("play")
        rig.press_many("next", SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", 2)
        rig.press("play")
        lowered = before + HIGH_GAIN_STEPS * DAC_UNITS_PER_LEVEL
        self.assertEqual([(1, lowered)], gains, before)
        rig.press_many("next", SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF - SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", NON_OVERSAMPLING)
        rig.press("play")
        rig.run_for(500)
        self.assertEqual([NON_OVERSAMPLING], filters[-1:])
        saved = session.fat().read(SETTINGS_PATH)
        self.assertEqual(1, saved[SETTINGS_GAIN_FIELD])
        self.assertEqual(NON_OVERSAMPLING, saved[SETTINGS_FILTER_FIELD])
        level_before = VOLUME_LEVELS - before // DAC_UNITS_PER_LEVEL
        self.assertEqual(level_before - HIGH_GAIN_STEPS, saved[SETTINGS_VOLUME_FIELD])
        rig.press_many("previous", SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF - SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("previous", 2)
        rig.press("play")
        rig.run_for(500)
        self.assertEqual([(1, lowered), (0, lowered)], gains)
        self.assertEqual(before, target_volume())
        saved = session.fat().read(SETTINGS_PATH)
        self.assertEqual(0, saved[SETTINGS_GAIN_FIELD])
        self.assertEqual(level_before, saved[SETTINGS_VOLUME_FIELD])
        self.assertEqual(rig.audio.underruns(audible), [])
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(len(starts), 1)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_mapped_gain_cycle_reloads_now_playing_without_restarting_dma(self):
        from echo_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R0

        wav = self.tagged_wav("Gain", "Playback", 48000, 100, 1000)
        volume = self.transition_volume([("Gain.wav", wav)], 0)
        volume.add_file("buttons.bin",
                        buttons_file({PLAYBACK_MENU_HOLD: BUTTON_ACTION_CYCLE_GAIN}),
                        directory=IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        toasts = self.collect_toasts(machine)
        starts = machine.trace("dmac_start_loop")
        gains = []

        def target_volume():
            return machine.read_memory(machine.symbols["volume_value"], 1)[0]

        machine.hook_symbol("hal_audio_set_gain", lambda: gains.append(
            (machine.reg(UC_ARM_REG_R0), target_volume())))
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(400)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        before = target_volume()
        gains.clear()
        rig.press("menu", hold=900)
        rig.run_for(400)

        self.assertEqual([(2, before + MEDIUM_GAIN_STEPS * DAC_UNITS_PER_LEVEL)], gains)
        self.assertEqual(english("STR_GAIN_CHANGED").replace("{0}", english("STR_GAIN_MEDIUM")),
                         toasts[-1])
        saved = rig.session.fat().read(SETTINGS_PATH)
        self.assertEqual(2, saved[SETTINGS_GAIN_FIELD])
        self.assertEqual(VOLUME_LEVELS - before // DAC_UNITS_PER_LEVEL - MEDIUM_GAIN_STEPS,
                         saved[SETTINGS_VOLUME_FIELD])
        self.assertEqual(1, len(starts))
        self.assertEqual([], rig.audio.underruns(audible))
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        self.assert_healthy(rig.session)

    def test_a_failed_gain_change_stays_muted_unsaved_and_rechecks_before_unmuting(self):
        from echo_emulator.dac_hardware import DAC_GAIN_REGISTER

        rig = self.playback_rig()
        machine, session = rig.machine, rig.session
        toasts = self.collect_toasts(machine)
        events = rig.audio.dac_events
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(500)
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        rig.audio.dac_bus.fail_register = DAC_GAIN_REGISTER
        events.clear()
        rig.press("play")
        rig.press_many("next", SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", 2)
        rig.press("play")
        self.assertEqual(1, events.count("apply"), events)
        self.assertNotIn("unmute", events[events.index("apply"):])
        self.assertEqual(english("STR_GAIN_NOT_CHANGED"), toasts[-1])
        rig.press("play")
        rig.press("next")
        rig.press("play")
        self.assertEqual(2, events.count("apply"), events)
        self.assertNotIn("unmute", events)
        saved = session.fat().read(SETTINGS_PATH)
        if saved:
            self.assertEqual(0, saved[SETTINGS_GAIN_FIELD])
        rig.audio.dac_bus.fail_register = None
        events.clear()
        rig.press("menu")
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertIn("unmute", events)
        self.assertLess(events.index("apply"), events.index("unmute"), events)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_gain_filter_and_i2c_fault_through_real_cs43198_and_dmac(self):
        from echo_emulator.dac_hardware import (
            DAC_FILTER_REGISTER,
            DAC_GAIN_HIGH_VALUE,
            DAC_GAIN_LOW_VALUE,
            DAC_GAIN_REGISTER,
            DAC_LEFT_ADDRESS,
            DAC_RIGHT_ADDRESS,
        )
        rig = self.playback_rig()
        machine, session = rig.machine, rig.session
        dac_bus = rig.audio.dac_bus
        real_dmac = rig.audio.real_dmac
        self.assertIsNotNone(dac_bus)
        self.assertIsNotNone(real_dmac)
        toasts = self.collect_toasts(machine)
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(500)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        self.assertTrue(real_dmac.running)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        rig.press("play")
        rig.press_many("next", SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", 2)
        rig.press("play")
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        rig.press_many("next", SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF - SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", NON_OVERSAMPLING)
        rig.press("play")
        rig.run_for(300)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_FILTER_REGISTER), 0x22)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_FILTER_REGISTER), 0x22)
        self.assertEqual(rig.audio.underruns(audible), [])
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(0, real_dmac.bad_disables)
        level = session.fat().read(SETTINGS_PATH)[SETTINGS_VOLUME_FIELD]
        rig.press_many("previous", SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF - SOUND_GAIN_ROW)
        dac_bus.fail_register = DAC_GAIN_REGISTER
        rig.audio.dac_events.clear()
        rig.press("play")
        rig.press("previous")
        rig.press("play")
        self.assertEqual(english("STR_GAIN_NOT_CHANGED"), toasts[-1])
        self.assertNotIn("unmute", rig.audio.dac_events[rig.audio.dac_events.index("apply"):])
        saved = session.fat().read(SETTINGS_PATH)
        self.assertEqual(1, saved[SETTINGS_GAIN_FIELD])
        self.assertEqual(level, saved[SETTINGS_VOLUME_FIELD])
        dac_bus.fail_register = None
        rig.audio.dac_events.clear()
        rig.press("menu")
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertIn("unmute", rig.audio.dac_events)
        self.assertLess(rig.audio.dac_events.index("apply"), rig.audio.dac_events.index("unmute"))
        self.assertEqual(0, real_dmac.bad_disables)
        self.assertGreater(dac_bus.transactions, 80)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_track_restart_and_stop_keep_mute_and_i2s_clock_ordered(self):
        from echo_image_harness import DAC_MUTED, GPIO_DATA
        from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2
        rig = self.playback_rig(files=(
            ("01 Alpha.wav", self.tagged_wav("Alpha", "Rates", 44100, 20, 4000)),
            ("02 Beta.wav", self.tagged_wav("Beta", "Rates", 48000, 20, 4000)),
        ))
        machine, session = rig.machine, rig.session
        mute_at_start = []
        mute_at_stop = []
        xfer_at_off = []
        unmute_volumes = []
        in_power_down = [False]
        def check_start_transfer():
            mute_at_start.append(machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        def check_stop_transfer():
            mute_at_stop.append(machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        def enter_power_down():
            in_power_down[0] = True
        def leave_power_down():
            in_power_down[0] = False
        def check_power_down_read():
            if in_power_down[0]:
                xfer_at_off.append(rig.audio.i2s.regs.get(0x1C, 0))
        def check_set_muted():
            if machine.reg(UC_ARM_REG_R1) == 0:
                regs = [chips.get(0x090002) for chips in rig.audio.dac_bus.chips.values()]
                unmute_volumes.append((regs, machine.reg(UC_ARM_REG_R2)))
        machine.hook_symbol("dac_path_start_transfer", check_start_transfer)
        machine.hook_symbol("dac_path_stop_transfer", check_stop_transfer)
        machine.hook_symbol("power_down_pcm", enter_power_down)
        machine.hook_symbol("dac_sequence_power_up", leave_power_down)
        machine.hook_symbol("dac_read", check_power_down_read)
        machine.hook_symbol("dac_set_muted", check_set_muted)
        rig.open_songs()
        mark = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(mark))
        self.assertEqual(44100, rig.audio.rate)
        self.assertTrue(unmute_volumes)
        self.assertTrue(all(regs == [DAC_MUTED, DAC_MUTED] and start >= 80
                            for regs, start in unmute_volumes), unmute_volumes)
        rig.press("back")
        rig.press("next")
        rig.press("play")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.running and rig.audio.rate == 48000 and len(unmute_volumes) >= 2,
            until_ms=machine.milliseconds() + 2000))
        self.assertEqual(48000, rig.audio.rate)
        self.assertEqual([1, 1], mute_at_start)
        self.assertTrue(mute_at_stop)
        self.assertTrue(all(value == 1 for value in mute_at_stop), mute_at_stop)
        self.assertTrue(xfer_at_off)
        self.assertTrue(all(value == 1 for value in xfer_at_off), xfer_at_off)
        self.assertGreaterEqual(len(unmute_volumes), 2, unmute_volumes)
        self.assertTrue(all(regs == [DAC_MUTED, DAC_MUTED] and start >= 80
                            for regs, start in unmute_volumes), unmute_volumes)
        self.assertEqual(0, rig.audio.real_dmac.bad_disables)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_automatic_rate_change_keeps_hardware_eq_muted_and_has_zero_underruns(self):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        from echo_emulator.fat_volume import Fat32Volume
        from echo_emulator.playback import Rig
        from echo_image_harness import GPIO_DATA, IDENTITY, settings_file
        volume = Fat32Volume()
        volume.add_file("01 Alpha.wav", self.tagged_wav("Alpha", "Rates", 44100, 10, 4000))
        volume.add_file("02 Beta.wav", self.tagged_wav("Beta", "Rates", 48000, 10, 4000))
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, 4096, b18=7, b35=28),
                        directory=IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf, volume=volume,
                  module_elfs=self.module_elfs)
        machine, session = rig.machine, rig.session
        eq_mutes = []
        path_stops = machine.trace("dac_path_stop")
        warm_reclocks = []
        machine.hook_symbol(
            "dac_path_set_equalizer",
            lambda: eq_mutes.append((rig.audio.rate, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)),
        )
        def on_reclock():
            warm_reclocks.append((machine.reg(UC_ARM_REG_R0),
                                  machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1,
                                  bool(machine.reg(UC_ARM_REG_R1))))
        machine.hook_symbol("dac_path_switch_rate", on_reclock)
        rig.open_songs()
        mark = rig.play_song(1)
        self.assertEqual(
            "condition met",
            machine.run(until=lambda: rig.first_audio_after(mark) is not None,
                        until_ms=machine.milliseconds() + 2000),
        )
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        self.assertEqual(44100, rig.audio.rate)
        path_stops.clear()
        self.assertEqual(
            "condition met",
            machine.run(until=lambda: rig.audio.running and rig.audio.rate == 48000,
                        until_ms=machine.milliseconds() + 4000),
        )
        rig.run_for(200)
        self.assertIn((44100, 1), eq_mutes)
        self.assertTrue(all(mute == 1 for _, mute in eq_mutes), eq_mutes)
        self.assertIn((48000, 1, True), warm_reclocks)
        self.assertEqual([], path_stops)
        self.assertEqual([], rig.audio.underruns(audible))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(0, rig.audio.real_dmac.bad_disables)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(EchoImageTest))
