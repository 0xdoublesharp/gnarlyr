import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    IDENTITY,
    PLAYBACK_MENU_HOLD,
    PlayerImageHarness,
    buttons_file,
    english,
    main,
    SETTINGS_PATH,
    SOUND_GAIN_ROW,
)

BUTTON_ACTION_CYCLE_GAIN = 12
SOUND_FILTER_ROW_WITH_REPLAY_GAIN_OFF = 11
MEDIUM_GAIN_STEPS = 2
HIGH_GAIN_STEPS = 3
DAC_RETRY_MS = 250
DAC_UNITS_PER_LEVEL = 2
VOLUME_LEVELS = 60
QUIET_LEVELS = 12
QUIET_SLOPE = 15
QUIET_SHIFT = 5
SETTINGS_VOLUME_FIELD = 13
SETTINGS_GAIN_FIELD = 8
SETTINGS_FILTER_FIELD = 38 + 14
NON_OVERSAMPLING = 4


def attenuation(level):
    below = max(QUIET_LEVELS - level, 0)
    extra = below * (below + 1) * QUIET_SLOPE >> QUIET_SHIFT
    return DAC_UNITS_PER_LEVEL * (VOLUME_LEVELS - level) + extra


def level_at(value):
    return next(level for level in range(1, VOLUME_LEVELS + 1) if attenuation(level) == value)


class PlayerImageTest(PlayerImageHarness):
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
        level_before = level_at(before)
        lowered = attenuation(level_before - HIGH_GAIN_STEPS)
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
        from player_emulator.playback import Rig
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

        level = level_at(before) - MEDIUM_GAIN_STEPS
        self.assertEqual([(2, attenuation(level))], gains)
        self.assertEqual(english("STR_GAIN_CHANGED").replace("{0}", english("STR_GAIN_MEDIUM")),
                         toasts[-1])
        saved = rig.session.fat().read(SETTINGS_PATH)
        self.assertEqual(2, saved[SETTINGS_GAIN_FIELD])
        self.assertEqual(level, saved[SETTINGS_VOLUME_FIELD])
        self.assertEqual(1, len(starts))
        self.assertEqual([], rig.audio.underruns(audible))
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        self.assert_healthy(rig.session)

    def recover_dac_gain(self, rig, gain_value):
        """Let the DAC answer again: the saved gain returns to both chips, then the sound, with no key press."""
        from player_emulator.dac_hardware import DAC_GAIN_REGISTER, DAC_LEFT_ADDRESS, DAC_RIGHT_ADDRESS

        bus = rig.audio.dac_bus
        first_write = len(bus.writes)
        rig.audio.dac_events.clear()
        bus.fail_register = None
        rig.run_for(DAC_RETRY_MS * 3)
        self.assertEqual({(DAC_LEFT_ADDRESS, gain_value), (DAC_RIGHT_ADDRESS, gain_value)},
                         {(address, value) for _, address, register, value in bus.writes[first_write:]
                          if register == DAC_GAIN_REGISTER})
        self.assertEqual(1, rig.audio.dac_events.count("unmute"), rig.audio.dac_events)

    def test_a_failed_gain_change_stays_muted_unsaved_and_rechecks_before_unmuting(self):
        from player_emulator.dac_hardware import DAC_GAIN_LOW_VALUE, DAC_GAIN_REGISTER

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
        rig.run_for(DAC_RETRY_MS)
        self.assertIn("apply", events)
        self.assertNotIn("unmute", events[events.index("apply"):])
        self.assertEqual(english("STR_GAIN_NOT_CHANGED"), toasts[-1])
        attempts = events.count("apply")
        rig.press("play")
        rig.press("next")
        rig.press("play")
        rig.run_for(DAC_RETRY_MS * 3)
        self.assertGreaterEqual(events.count("apply"), attempts + 3, events)
        self.assertNotIn("unmute", events)
        saved = session.fat().read(SETTINGS_PATH)
        if saved:
            self.assertEqual(0, saved[SETTINGS_GAIN_FIELD])
        self.recover_dac_gain(rig, DAC_GAIN_LOW_VALUE)
        rig.press("menu")
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        events.clear()
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertIn("unmute", events)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_gain_filter_and_i2c_fault_through_real_cs43198_and_dmac(self):
        from player_emulator.dac_hardware import (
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
        self.recover_dac_gain(rig, DAC_GAIN_HIGH_VALUE)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_FILTER_REGISTER), 0x22)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_FILTER_REGISTER), 0x22)
        rig.press("menu")
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.audio.dac_events.clear()
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertIn("unmute", rig.audio.dac_events)
        self.assertEqual(0, real_dmac.bad_disables)
        self.assertGreater(dac_bus.transactions, 80)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_track_restart_and_stop_keep_mute_and_i2s_clock_ordered(self):
        from player_image_harness import DAC_MUTED, GPIO_DATA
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
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from player_image_harness import GPIO_DATA, IDENTITY, settings_file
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

    def test_same_rate_skip_and_seek_stop_dma_and_clear_i2s_fifo_before_restart(self):
        import struct
        from player_emulator.dac_hardware import RealI2sRegs
        from unicorn.arm_const import UC_ARM_REG_R1
        rig = self.playback_rig(files=(
            ("01 Alpha.wav", self.tagged_wav("Alpha", "SameRate", 44100, 30, 4000)),
            ("02 Beta.wav", self.tagged_wav("Beta", "SameRate", 44100, 30, 6000)),
        ))
        machine, session = rig.machine, rig.session
        path_starts = machine.trace("dac_path_start")
        path_stops = machine.trace("dac_path_stop")
        events = []
        ring_starts = []
        def on_i2s(stamp, offset, value):
            if offset in (RealI2sRegs.DMACR, RealI2sRegs.XFER, RealI2sRegs.CLR, RealI2sRegs.TXDR):
                events.append((stamp, "i2s", offset, value))
        def on_dmac(stamp, kind):
            events.append((stamp, "dmac", kind, 0))
            if kind == "start":
                ring_starts.append(struct.unpack("<ii", machine.read_memory(rig.audio.ring, 8)))
        def on_mute():
            events.append((machine.microseconds(), "mute", machine.reg(UC_ARM_REG_R1), 0))
        rig.audio.i2s.observer = on_i2s
        rig.audio.real_dmac.observer = on_dmac
        machine.hook_symbol("dac_set_muted", on_mute)
        rig.open_songs()
        mark = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(mark))
        rig.run_for(200)
        def assert_clean_restart(action, expected_level):
            events.clear()
            before_starts = len(ring_starts)
            action()
            self.assertEqual(len(ring_starts), before_starts + 1)
            self.assertEqual((expected_level << 16, -(expected_level << 16)), ring_starts[-1])
            tags = [(kind, a, b) for _, kind, a, b in events]
            stop_idx = tags.index(("dmac", "stop", 0))
            dmacr_off = tags.index(("i2s", RealI2sRegs.DMACR, 0), stop_idx + 1)
            xfer_off = tags.index(("i2s", RealI2sRegs.XFER, 0), dmacr_off + 1)
            clr_idx = tags.index(("i2s", RealI2sRegs.CLR, 1), xfer_off + 1)
            start_idx = tags.index(("dmac", "start", 0), clr_idx + 1)
            dmacr_on = tags.index(("i2s", RealI2sRegs.DMACR, 0x110), start_idx + 1)
            xfer_on = tags.index(("i2s", RealI2sRegs.XFER, 1), dmacr_on + 1)
            self.assertIn(("mute", 1, 0), tags[:stop_idx])
            self.assertIn(("mute", 0, 0), tags[xfer_on + 1:])
            self.assertGreaterEqual(events[clr_idx][0] - events[xfer_off][0], 150)
            self.assertFalse(any(kind == "i2s" and a == RealI2sRegs.TXDR for _, kind, a, _ in events))
            self.assertEqual(0, rig.audio.i2s.regs.get(RealI2sRegs.CLR, 0))
        assert_clean_restart(lambda: (rig.press("back"), rig.press("next"), rig.press("play"),
                                      rig.run_for(200)), 6000)
        assert_clean_restart(lambda: (rig.press("back"), rig.press("previous"), rig.press("play"),
                                      rig.run_for(200)), 4000)
        self.stop_between_passes(machine)
        assert_clean_restart(lambda: (self.call_firmware(machine, "hal_audio_seek", 1000),
                                      rig.run_for(100)), 4000)
        self.assertEqual(1, len(path_starts))
        self.assertEqual([], path_stops)
        self.assertEqual(0, rig.audio.real_dmac.bad_disables)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_pause_resume_clears_i2s_fifo_and_pads_odd_dma_source_word(self):
        from player_emulator.dac_hardware import RealI2sRegs
        rig = self.playback_rig(files=(
            ("01 Alpha.wav", self.tagged_wav("Alpha", "PauseAlign", 44100, 30, 4000)),
        ))
        machine, session = rig.machine, rig.session
        events = []
        def on_i2s(stamp, offset, value):
            if offset in (RealI2sRegs.DMACR, RealI2sRegs.XFER, RealI2sRegs.CLR, RealI2sRegs.TXDR):
                events.append((stamp, "i2s", offset, value))
        def on_dmac(stamp, kind):
            events.append((stamp, "dmac", kind, 0))
        rig.audio.i2s.observer = on_i2s
        rig.audio.real_dmac.observer = on_dmac
        rig.open_songs()
        mark = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(mark))
        rig.run_for(200)
        for elapsed_us, expect_pad in ((1000, False), (1012, True)):
            rig.press("play")
            self.assertGreater(rig.audio.suspend_depth, 0)
            self.assertEqual(1, rig.audio.i2s.regs.get(RealI2sRegs.XFER, 0))
            rig.audio.real_dmac.paused_us = rig.audio.real_dmac.started_us + elapsed_us
            words = (rig.audio.real_dmac.current_sar() - rig.audio.dma_ring) // 4
            self.assertEqual(int(expect_pad), words & 1)
            events.clear()
            rig.press("play")
            self.assertEqual(0, rig.audio.suspend_depth)
            tags = [(kind, a, b) for _, kind, a, b in events]
            dmacr_off = tags.index(("i2s", RealI2sRegs.DMACR, 0))
            xfer_off = tags.index(("i2s", RealI2sRegs.XFER, 0), dmacr_off + 1)
            clr_idx = tags.index(("i2s", RealI2sRegs.CLR, 1), xfer_off + 1)
            resume_idx = tags.index(("dmac", "resume", 0), clr_idx + 1)
            dmacr_on = tags.index(("i2s", RealI2sRegs.DMACR, 0x110), resume_idx + 1)
            xfer_on = tags.index(("i2s", RealI2sRegs.XFER, 1), dmacr_on + 1)
            self.assertGreaterEqual(events[clr_idx][0] - events[xfer_off][0], 150)
            pads = [item for item in tags[resume_idx + 1:dmacr_on] if item == ("i2s", RealI2sRegs.TXDR, 0)]
            self.assertEqual(1 if expect_pad else 0, len(pads), tags)
            self.assertEqual(1, rig.audio.i2s.regs.get(RealI2sRegs.XFER, 0))
            rig.run_for(100)
        events.clear()
        self.assertEqual(1, self.call_firmware(machine, "hal_system_set_clock_mhz", 96))
        tags = [(kind, a, b) for _, kind, a, b in events]
        suspend_idx = tags.index(("dmac", "suspend", 0))
        dmacr_off = tags.index(("i2s", RealI2sRegs.DMACR, 0), suspend_idx + 1)
        xfer_off = tags.index(("i2s", RealI2sRegs.XFER, 0), dmacr_off + 1)
        clr_idx = tags.index(("i2s", RealI2sRegs.CLR, 1), xfer_off + 1)
        resume_idx = tags.index(("dmac", "resume", 0), clr_idx + 1)
        dmacr_on = tags.index(("i2s", RealI2sRegs.DMACR, 0x110), resume_idx + 1)
        tags.index(("i2s", RealI2sRegs.XFER, 1), dmacr_on + 1)
        self.assertEqual(1, self.call_firmware(machine, "hal_system_set_clock_mhz", 200))
        rig.run_for(100)
        self.assertEqual(0, rig.audio.real_dmac.bad_disables)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
