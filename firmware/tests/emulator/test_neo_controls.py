import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import PlayerImageHarness, main
from unicorn.arm_const import UC_ARM_REG_R0

VOLUME_DOWN = 150
SCREEN_STACK_LIMIT = 16
SCREEN_OFF_MS = 31000
BUTTON_DOUBLE_CENTER = 12
BUTTON_ACTION_NONE = 1


class PlayerImageTest(PlayerImageHarness):
    def test_clock_probe_reads_only_the_dac_bus(self):
        from player_emulator.devices import RtcBus

        def attach(machine):
            machine.shared_clock = RtcBus(machine)
            machine.map_device(machine.shared_clock, 0x40040000, 0x1000)

        script = ("build %s\nrtc read\nreconnect\n" % self.build_tag()).encode("ascii")
        session, machine = self.ejecting_session(self.debug_volume(run_txt=script), before_start=attach)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        read = [("write", b"\xa2\x00"), ("read", 0xA3, 16)]
        self.assertEqual(machine.shared_clock.frames, read)
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        self.assertFalse(machine.rtc_bus.frames)
        self.assertEqual(machine.shared_clock.frames, read * 2)
        self.assertEqual(self.read_report(session)["script"]["rtc"][0]["status"], "ok")
        self.assert_healthy(session)

    def test_startup_reads_local_clock_once_and_rejects_untrusted_time(self):
        from datetime import datetime, timezone
        from player_image_harness import IDENTITY, settings_file
        from player_emulator.devices import RtcBus

        for condition in ("running", "stopped", "low", "missing", "invalid"):
            with self.subTest(condition=condition):
                volume = self.debug_volume()
                volume.add_file("settings.bin", settings_file(0, 4096, b49=0x20, b50=0xFE),
                                directory=IDENTITY.data_directory)
                session = self.session(volume=volume)
                machine = session.machine
                clock = RtcBus(machine)
                machine.map_device(clock, 0x40040000, 0x1000)
                clock.present = condition != "missing"
                if condition == "stopped":
                    clock.registers[0] |= 0x20
                if condition == "low":
                    clock.registers[2] |= 0x80
                if condition == "invalid":
                    clock.registers[5] = 0x32
                restored = []
                machine.hook_symbol("board_wall_time_set", lambda: restored.append(machine.reg(UC_ARM_REG_R0)))
                self.assertEqual(session.run_to_home_screen(), "condition met")
                expected = int(datetime(2026, 1, 3, 20, 0, 5, tzinfo=timezone.utc).timestamp())
                self.assertEqual(restored, [expected] if condition == "running" else [])
                self.assertEqual(clock.frames.count(("write", b"\xa2\x00")), 1)
                self.assertFalse(machine.rtc_bus.frames)
                self.assert_healthy(session)

    def test_refresh_probe_uses_the_neo_frame_rate_register(self):
        script = ("build %s\nframe_rate 1 0x12\nframe_rate 0 0x1a\nwait 500\nframe_rate 0 0x11\nreconnect\n"
                  % self.build_tag()).encode("ascii")
        session, machine = self.ejecting_session(self.debug_volume(run_txt=script))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        before = len(machine.panel.groups)
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        frames = [item for item in machine.panel.groups[before:] if item[0] in (0xB1, 0xC6)]
        self.assertEqual(frames, [[0xC6, [0x1A]], [0xC6, [0x11]]])
        self.assert_healthy(session)

    def test_holding_a_radio_playlist_joins_the_current_track(self):
        for station in ("playlist", "artist"):
            with self.subTest(station=station):
                self.check_station_tuning(station)

    def check_station_tuning(self, station):
        from player_emulator import music_menu
        from player_emulator.devices import RtcBus
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R1

        files = [("Station.radio.m3u", b"#EXTM3U\nFirst.wav\nSecond.wav\n"),
                 ("First.wav", self.tagged_wav("First", "Station", 44100, 300, 4000)),
                 ("Second.wav", self.tagged_wav("Second", "Station", 44100, 300, -4000))]
        volume = Fat32Volume()
        for name, data in files:
            volume.add_file(name, data)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs, boot=False)
        bus = rig.audio.dac_bus
        clock = RtcBus(rig.machine)
        clock.regs = bus.regs
        transmit, receive = bus.transmit, bus.receive
        bus.transmit = lambda n: (clock.transmit if bus.sent_bytes(n)[0] == clock.ADDRESS else transmit)(n)
        bus.receive = lambda n: (clock.receive if bus.regs[bus.MRXADDR] & 255 == clock.ADDRESS + 1 else receive)(n)
        rig.boot()
        self.assertEqual(clock.frames, [("write", b"\xa2\x00"), ("read", 0xA3, 16)])
        offsets = []
        rig.machine.hook_symbol("hal_audio_play", lambda: offsets.append(rig.machine.reg(UC_ARM_REG_R1)))
        rig.press("play")
        if station == "playlist":
            rig.press_many("next", music_menu.row("STR_PLAYLISTS"))
            rig.press("play")
            rig.press("play", hold=900)
            rig.press("play")
        else:
            rig.press_many("next", music_menu.row("STR_SMART_LISTS"))
            rig.press("play")
            radio_row = 5
            rig.press_many("next", radio_row)
            rig.press("play")
            rig.press("play")
        rig.run_for(500)
        self.assertTrue(rig.audio.running, offsets)
        self.assertTrue(bus.writes)
        self.assertEqual(len(offsets), 1)
        self.assertGreaterEqual(offsets[0], 5000)
        self.assertLess(offsets[0], 30000)
        self.assertEqual(rig.audio.output_underruns(), 0)
        self.assert_healthy(rig.session)

    def test_neo_control_to_output_latency(self):
        for double_click in (True, False):
            with self.subTest(double_click=double_click):
                self.control_latency(double_click)

    def latency_rig(self, double_click):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from player_image_harness import IDENTITY, buttons_file

        volume = Fat32Volume()
        for name, level in (("First", 4000), ("Second", -4000)):
            volume.add_file(name + ".wav", self.tagged_wav(name, "Latency", 44100, 180, level))
        if not double_click:
            buttons = buttons_file({BUTTON_DOUBLE_CENTER: BUTTON_ACTION_NONE})
            volume.add_directory(IDENTITY.data_directory)
            volume.add_file("buttons.bin", buttons, directory=IDENTITY.data_directory)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs)

    def control_latency(self, double_click):
        from player_emulator.dac_hardware import DAC_VOLUME_A_REGISTER, DAC_VOLUME_B_REGISTER
        from player_emulator.playback import NEO_TAP_MS, TAP_MS

        rig = self.latency_rig(double_click)
        mode = "default" if double_click else "double click off"
        audio, machine = rig.audio, rig.machine
        stages = {}
        for name in ("hal_audio_play", "dac_path_start", "dac_path_output_on", "player_skip", "hal_display_write"):
            stages[name] = []
            machine.hook_symbol(name, lambda name=name: stages[name].append(machine.microseconds()))
        events = []
        audio.real_dmac.observer = lambda stamp, event: events.append((stamp, event))

        def output():
            if not audio.running or audio.suspend_depth:
                return 0
            offset = audio.source(machine) - audio.dma_ring
            return struct.unpack("<i", machine.read_memory(audio.dma_ring + (offset & ~7), 4))[0]

        def record(name, start_ms, end_us, limit_ms):
            delay = end_us / 1000 - start_ms
            print(f"Neo {mode} {name} {delay:.1f} ms")
            self.assertGreaterEqual(delay, 0)
            self.assertLess(delay, limit_ms)

        rig.open_songs()
        release = machine.press_neo_select(delay_ms=20, hold_ms=NEO_TAP_MS)
        self.assertEqual(machine.run(until_ms=release + 700, until=lambda: output() > 100), "condition met")
        record("play release to first PCM", release, machine.microseconds(), 540 if double_click else 300)
        play = stages["hal_audio_play"][0]
        dac = stages["dac_path_start"][0]
        ready = stages["dac_path_output_on"][0]
        record("release to playback request", release, play, 300 if double_click else 100)
        record("request to DAC start", play / 1000, dac, 100)
        record("DAC start and prefill", dac / 1000, ready, 300)
        record("output enable to first PCM", ready / 1000, machine.microseconds(), 100)
        writes = stages["hal_display_write"]
        print(f"Neo {mode} display writes from playback request to first PCM {sum(t >= play for t in writes)}")
        rig.settle()
        record("playback request to first display write", play / 1000, next(t for t in writes if t >= play), 500)
        before = len(audio.dac_bus.writes)
        start = rig.press("vol_up")
        for reg in (DAC_VOLUME_A_REGISTER, DAC_VOLUME_B_REGISTER):
            stamp = next(t for t, _, register, _ in audio.dac_bus.writes[before:] if register == reg)
            record(f"volume press to DAC {reg:x}", start, stamp, 80)
        for event in ("suspend", "resume"):
            events.clear()
            start = rig.press("play")
            record(f"center release to DMA {event}", start + NEO_TAP_MS,
                   next(t for t, kind in events if kind == event), 380 if double_click else 150)
            self.assertEqual(event == "suspend", bool(audio.suspend_depth))
        self.assertGreater(output(), 0)
        start = machine.milliseconds() + 20
        machine.press_key(25, delay_ms=20, hold_ms=80)
        machine.press_key(25, delay_ms=180, hold_ms=400)
        release = start + 560
        reason = machine.run(until_ms=release + 600, until=lambda: output() < -100)
        self.assertEqual(reason, "condition met")
        skip = stages["player_skip"][0]
        record("tap+short-hold release to skip request", release, skip, 80)
        record("skip request to next track PCM", skip / 1000, machine.microseconds(), 180)
        record("tap+short-hold release to next track PCM", release, machine.microseconds(), 220)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(rig.session)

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

    def test_the_wheel_previews_seek_until_center_confirms_and_rests_while_held(self):
        self.start()
        level = self.rig.audio.volumes[-1][1]
        self.turn(-2)
        self.rig.press("play")
        self.turn(3)
        self.rig.run_for(800)
        self.assertEqual(self.seeks, [])
        self.rig.press("play")
        self.rig.run_for(700)
        self.assertEqual(len(self.seeks), 1)
        self.assertEqual(self.rig.audio.volumes[-1][1], level)
        self.assertTrue(self.rig.audio.running)
        self.turn(3, held=True)
        self.rig.run_for(1500)
        self.assertEqual(len(self.seeks), 1)
        self.assertEqual(self.title(), "Now Playing")

    def tap_short_hold(self, adc_value):
        self.machine.press_key(adc_value, delay_ms=20, hold_ms=80)
        self.machine.press_key(adc_value, delay_ms=180, hold_ms=400)
        self.rig.run_for(750)
        self.rig.settle()

    def test_holding_a_side_key_skips_once_and_a_tap_does_not(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        self.start()
        skips = self.machine.trace("player_skip")
        levels = []
        self.machine.hook_symbol("hal_audio_set_wired_level",
                                 lambda: levels.append(self.machine.reg(UC_ARM_REG_R0)))
        self.rig.press("vol_down")
        self.assertEqual(skips, [])
        self.assertEqual(len(levels), 1)
        level = levels[-1]
        self.rig.run_for(500)
        self.rig.press("vol_down", hold=1200)
        self.assertEqual(skips, [])
        lowered = levels[-1]
        self.assertLess(lowered, level - 2)
        self.rig.run_for(500)
        self.tap_short_hold(25)
        self.assertEqual(len(skips), 1)
        self.assertEqual(levels[-1], lowered)
        self.rig.run_for(500)
        self.tap_short_hold(150)
        self.assertEqual(len(skips), 2)
        self.assertEqual(levels[-1], lowered)
        self.assertEqual(self.title(), "Now Playing")
        self.assertTrue(self.rig.audio.running)

    def test_song_actions_skip_to_the_next_track(self):
        self.start()
        skips = self.machine.trace("player_skip")
        self.rig.press("play", hold=900)
        self.assertNotEqual(self.title(), "Now Playing")
        self.rig.press_many("next", 3)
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

    def test_center_tap_lights_the_dark_screen_without_pausing(self):
        self.start()
        self.rig.run_for(SCREEN_OFF_MS)
        self.assertFalse(self.backlight_lit(self.machine))
        self.assertEqual(self.rig.audio.suspend_depth, 0)
        self.rig.press("play")
        self.rig.run_for(500)
        self.assertTrue(self.backlight_lit(self.machine))
        self.assertEqual(self.rig.audio.suspend_depth, 0)
        self.rig.press("play")
        self.rig.run_for(500)
        self.assertEqual(self.rig.audio.suspend_depth, 1)
        self.rig.press("play")
        self.rig.run_for(500)
        self.assertEqual(self.rig.audio.suspend_depth, 0)


if __name__ == "__main__":
    raise SystemExit(main(PlayerImageTest))
