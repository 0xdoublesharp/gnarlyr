import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    main,
    IDENTITY,
    SOUND_GAIN_ROW,
    english,
    settings_file,
)
from bluetooth_fixture import BUDS, BUDS_ADDRESS, DEVICE_BYTES, DEVICE_COUNT, bluetooth_store

LINK_POLL_MS = 3000
RETRY_MS = 5000
WAIT_MS = 10000
IDLE_OFF_MS = 30000
STANDBY_ENABLED = 6
STANDBY_SETTLE_MS = 3000
POWER_TAP_MS = 150
SLOW_TICK_HZ = 200
CORE0_RESTING_HZ = 24000000
DAC_CLOCK = 0x010006
DAC_RATE = 0x01000B
DAC_POWER = 0x020000
CRYSTAL_CLOCK = 0x04
ACODEC_MUX = 0x40090200
I2S_CKR = 0x08


def said(pattern, name=BUDS):
    return english(pattern).replace("{1}", english("STR_CHIP_PLAY")).replace("{0}", name)


class PlayerImageTest(PlayerImageHarness):
    def bluetooth_rig(self, on_bluetooth=False, in_range=True, pauses_new_streams=False,
                      volume=None, saved=True, prefer_bluetooth=False, standby=False):
        from player_emulator.bluetooth import Headphones
        from player_emulator.playback import Rig, ALBUM_COUNT
        from player_emulator.real_volume import real_volume
        volume = volume if volume is not None else real_volume(playable=True, album_count=ALBUM_COUNT)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("bluetooth.bin", bluetooth_store(on_bluetooth, saved, prefer_bluetooth), None,
                        IDENTITY.data_directory)
        if standby:
            volume.add_file("settings.bin", settings_file(0, 4096, b58=STANDBY_ENABLED), None,
                            IDENTITY.data_directory)
        toasts = []

        def prepare(machine):
            machine.balanced_plugged = False
            module = machine.bluetooth
            module.headphones = Headphones(BUDS_ADDRESS, BUDS)
            module.in_range = in_range
            module.pauses_new_streams = pauses_new_streams
            toasts.append(self.collect_toasts(machine))

        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf, volume=volume,
                  module_elfs=self.module_elfs, prepare=prepare)
        return rig, rig.machine.bluetooth, toasts[0]

    def run_until(self, rig, condition, limit_ms):
        machine = rig.machine
        machine.run(until=condition, until_ms=machine.milliseconds() + limit_ms)
        self.assertTrue(condition())

    @staticmethod
    def playing(rig):
        return rig.audio.running and rig.audio.suspend_depth == 0

    def stored_on_bluetooth(self, rig):
        raw = rig.session.fat().read("/" + IDENTITY.data_directory + "/bluetooth.bin")
        return raw[5 + DEVICE_BYTES * DEVICE_COUNT]

    def test_bluetooth_uart_burst_drains_across_service_passes(self):
        rig, module, _ = self.bluetooth_rig(in_range=False)
        self.wait_for_initial_music_scan(rig)
        rig.run_for(200)
        self.assertTrue(module.powered)
        machine = rig.machine
        head = machine.symbols["rx_head"]
        tail = machine.symbols["rx_tail"]
        self.assertEqual(machine.read_memory(head, 1), machine.read_memory(tail, 1))

        burst = bytes(96)
        machine.uc.mem_write(machine.symbols["rx_ring"], burst)
        machine.uc.mem_write(tail, b"\0")
        machine.uc.mem_write(head, bytes([len(burst)]))

        positions = []
        machine.hook_symbol("hal_bluetooth_service", lambda: positions.append(machine.read_memory(tail, 1)[0]))
        self.run_until(rig, lambda: len(positions) >= 3, 1000)
        self.assertEqual([0, 64, len(burst)], positions[:3])
        self.assert_healthy(rig.session)

    def stored_count(self, rig):
        raw = rig.session.fat().read("/" + IDENTITY.data_directory + "/bluetooth.bin")
        return raw[4]

    @staticmethod
    def disconnects(module, since_ms):
        return [command for command in module.sent(since_ms) if command[1] == ord("T")]

    def test_headphones_that_are_not_saved_are_turned_away_when_they_connect(self):
        rig, module, toasts = self.bluetooth_rig(saved=False)
        rig.run_for(1000)
        start = rig.machine.milliseconds()
        module.come_back(reconnect=True)
        self.run_until(rig, lambda: self.disconnects(module, start), LINK_POLL_MS + 1000)
        self.assertFalse(module.connected)
        rig.run_for(2 * LINK_POLL_MS)
        self.assertEqual(len(self.disconnects(module, start)), 1)
        self.assertNotIn(said("STR_BT_CONNECTED_TO"), toasts)
        self.assertFalse(module.streaming)
        module.come_back(reconnect=True)
        self.run_until(rig, lambda: len(self.disconnects(module, start)) == 2,
                       LINK_POLL_MS + 1000)
        rig.run_for(LINK_POLL_MS)
        self.assertEqual(len(self.disconnects(module, start)), 2)
        self.assertNotIn(said("STR_BT_CONNECTED_TO"), toasts)
        self.assertEqual(self.stored_count(rig), 0)
        self.assert_healthy(rig.session)

    def test_headphones_resume_a_pause_from_the_player(self):
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True)
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        rig.press("play")
        self.run_until(rig, lambda: not module.streaming, WAIT_MS)
        rig.run_for(3100)
        module.rx.extend(b"CC")
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        module.rx.extend(b"CP")
        rig.run_for(3100)
        module.rx.extend(b"CP")
        self.run_until(rig, lambda: not module.streaming, WAIT_MS)

    def assert_pcm_reclock(self, writes, chip_addresses, rate_byte):
        sequence = (
            (0x010010, 0x99), (0x080046, 0x21), (0x010010, 0),
            (0x090003, 0xEF), (0x0F0010, 0x86),
            (DAC_POWER, 0xB6), (DAC_POWER, 0xF6),
            (0x010010, 0x99), (0x080046, 0x20), (0x010010, 0),
            (DAC_CLOCK, CRYSTAL_CLOCK | 0x02), (DAC_RATE, rate_byte),
            (0x0F0010, 0x87), (0x090003, 0xEC), (DAC_CLOCK, CRYSTAL_CLOCK),
            (0x010010, 0x99), (0x080032, 0x20), (DAC_POWER, 0xB6), (DAC_POWER, 0xA6),
            (0x080032, 0), (0x010010, 0),
        )
        pcm = [entry for entry in writes if entry[2] != 0x090002]
        self.assertEqual([entry[1:] for entry in pcm],
                         [(chip, reg, value) for reg, value in sequence for chip in chip_addresses])
        clock_times = [us for us, _, reg, _ in pcm if reg == DAC_CLOCK]
        rco_us, direct_us = clock_times[len(chip_addresses) - 1], clock_times[-1]
        rate_us = next(us for us, _, reg, _ in pcm if reg == DAC_RATE)
        power_up_us = next(us for us, _, reg, value in pcm
                           if reg == 0x010010 and value == 0x99 and us > direct_us)
        return rco_us, rate_us, direct_us, power_up_us

    def test_pcm_rate_changes_keep_bluetooth_streaming_and_the_dac_powered(self):
        from player_emulator.devices import GPIO_DATA
        from player_emulator.fat_volume import Fat32Volume
        from unicorn import UC_HOOK_MEM_WRITE
        from unicorn.arm_const import UC_ARM_REG_R2

        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, 4096, b13=40, b18=1, b27=1),
                        directory=IDENTITY.data_directory)
        for index, rate in enumerate((44100, 48000, 96000, 88200, 44100, 48000)):
            title = f"{index} PCM"
            volume.add_file(f"{title}.wav", self.tagged_wav(title, "Album", rate, 50, 4000))
        rig, module, _ = self.bluetooth_rig(on_bluetooth=True, volume=volume)
        machine, audio = rig.machine, rig.audio
        i2s = audio.i2s
        bus = audio.dac_bus
        starts, stops = machine.trace("dac_path_start"), machine.trace("dac_path_stop")
        designs, clears, dividers, power_pins = [], [], [], []
        acodec_writes = []
        fail_clear = False
        write_i2s = i2s.write_word

        def watch_acodec(uc, access, address, size, value, user):
            acodec_writes.append((machine.microseconds(), address, value))

        def write_word(offset, value):
            nonlocal fail_clear
            if offset == i2s.CLR and value:
                clears.append((machine.microseconds(), audio.running,
                               i2s.read_word(0x1C), i2s.read_word(0x10)))
                if fail_clear:
                    fail_clear = False
                    i2s.regs[i2s.CLR] = value
                    return
            elif offset == I2S_CKR:
                dividers.append((machine.microseconds(), value))
            write_i2s(offset, value)

        def watch_power_pins(port, mask):
            gpio = machine.gpio[port]
            write_gpio = gpio.write_word

            def record(offset, value):
                old = gpio.read_word(GPIO_DATA)
                write_gpio(offset, value)
                if offset == GPIO_DATA and (old ^ gpio.read_word(GPIO_DATA)) & mask:
                    power_pins.append(port)

            gpio.write_word = record

        def check_clocks(rate_byte, acodec, divider):
            for chip in bus.chips.values():
                self.assertEqual(rate_byte, chip[DAC_RATE])
                self.assertEqual(CRYSTAL_CLOCK, chip[DAC_CLOCK])
            self.assertEqual(acodec, tuple(int.from_bytes(machine.read_memory(address, 4), "little")
                                           for address in (0x40090204, 0x40090208, 0x4009020C, 0x40090210)))
            self.assertEqual(divider, i2s.read_word(I2S_CKR))

        i2s.write_word = write_word
        machine.uc.hook_add(UC_HOOK_MEM_WRITE, watch_acodec, None, ACODEC_MUX, ACODEC_MUX + 0x17)
        watch_power_pins(1, 1 << 4)
        watch_power_pins(2, (1 << 2) | (1 << 14))
        machine.hook_symbol("audio_process_equalizer_design",
                            lambda: designs.append(machine.reg(UC_ARM_REG_R2)))
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming and audio.running, WAIT_MS)
        self.assertEqual(44100, audio.rate)
        before = len(module.commands)
        power_pins.clear()

        transitions = ((48000, 2, (0, 0x30, 0x19, 0xA0), 0x33F3F, True),
                       (96000, 4, (0, 0x30, 0x19, 0x90), 0x33F3F, True),
                       (88200, 3, (6, 0x24, 0x19, 0x30), 0x13F3F, True),
                       (44100, 1, (6, 0x24, 0x19, 0x30), 0x33F3F, False))
        for rate, rate_byte, acodec, divider, pll_changed in transitions:
            after = len(bus.writes)
            designs.clear()
            clears.clear()
            dividers.clear()
            acodec_writes.clear()
            rig.skip("next")
            self.run_until(rig, lambda: audio.rate == rate and audio.running, WAIT_MS)
            self.assertIn(rate, designs)
            check_clocks(rate_byte, acodec, divider)
            rco_us, rate_us, direct_us, power_up_us = self.assert_pcm_reclock(
                bus.writes[after:], tuple(bus.chips), rate_byte)
            self.assertEqual([state[1:] for state in clears], [(False, 0, 0)] * 2)
            self.assertLess(clears[0][0], rco_us)
            self.assertEqual([value for _, value in dividers], [divider])
            clear_us, divider_us = clears[1][0], dividers[0][0]
            self.assertGreaterEqual(clear_us - rco_us, bus.latency_us + 150)
            self.assertLess(clear_us, divider_us)
            self.assertLess(divider_us, rate_us)
            self.assertGreaterEqual(power_up_us - direct_us, bus.latency_us + 150)
            self.assertEqual(bool(acodec_writes), pll_changed)
            if pll_changed:
                self.assertGreater(acodec_writes[0][0], clear_us)
                self.assertLessEqual(acodec_writes[-1][0], divider_us)
        self.assertEqual((1, 0), (len(starts), len(stops)))
        self.assertEqual([], power_pins)
        self.assertTrue(module.streaming)
        self.assertFalse(any(command.startswith(b"CY") for _, command in module.commands[before:]))

        def fail_reclock_clear():
            nonlocal fail_clear
            fail_clear = True

        clears.clear()
        machine.hook_symbol("dac_path_switch_rate", fail_reclock_clear)
        rig.skip("next")
        self.run_until(rig, lambda: audio.rate == 48000 and audio.running, WAIT_MS)
        self.assertFalse(fail_clear)
        self.assertEqual((2, 1), (len(starts), len(stops)))
        self.assertEqual([state[1:] for state in clears], [(False, 0, 0)] * 3)
        self.assertTrue(power_pins)
        check_clocks(2, (0, 0x30, 0x19, 0xA0), 0x33F3F)
        self.assert_healthy(rig.session)

    def test_every_stream_start_prefills_a_silent_first_frame(self):
        import struct
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True)
        starts = []
        rig.machine.uc.mem_write(rig.machine.symbols["output_setting"], bytes([2]))
        original = module.follow_stream

        def observe(on):
            if on:
                first = rig.machine.read_memory(rig.audio.ring, 8)
                starts.append(struct.unpack("<II", first))
                level = rig.machine.read_memory(rig.machine.symbols["bluetooth_level"], 1)[0]
                target = rig.machine.read_memory(rig.machine.symbols["volume_value"], 1)[0]
                self.assertEqual(level, 56)
                self.assertEqual(target, 12)
                wired = rig.machine.read_memory(rig.machine.symbols["volume_level"], 1)[0]
                self.assertNotEqual(level, wired)
            original(on)

        module.follow_stream = observe
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: len(starts) == 1, WAIT_MS)
        rig.press("play")
        rig.press("play")
        self.run_until(rig, lambda: len(starts) == 2, WAIT_MS)
        self.assertEqual(starts, [(0, 0), (0, 0)])
        self.assertFalse(any(command[1:2] == b"S" for command in module.sent()))

    def test_a_live_bluetooth_gain_increase_fades_to_the_compensated_volume(self):
        from player_emulator.dac_hardware import DAC_GAIN_HIGH_VALUE, DAC_GAIN_REGISTER, DAC_VOLUME_A_REGISTER

        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True)
        dac_bus = rig.audio.dac_bus
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        rig.press_many("back", 3)
        rig.press("previous")
        rig.press("play")
        rig.press("play")
        rig.press_many("next", SOUND_GAIN_ROW)
        rig.press("play")
        rig.press_many("next", 2)
        self.assertTrue(module.streaming)
        dac_bus.writes.clear()
        rig.press("play")
        self.run_until(rig, lambda: all(registers[DAC_VOLUME_A_REGISTER] == 18
                                        for registers in dac_bus.chips.values()), 50)
        rig.run_for(100)
        self.assertTrue(module.streaming)
        for chip, registers in dac_bus.chips.items():
            writes = [(reg, value) for _, address, reg, value in dac_bus.writes if address == chip]
            high_gain = writes.index((DAC_GAIN_REGISTER, DAC_GAIN_HIGH_VALUE))
            volumes = [value for reg, value in writes[high_gain:] if reg == DAC_VOLUME_A_REGISTER]
            self.assertTrue(volumes)
            self.assertGreaterEqual(min(volumes), 18)
            self.assertEqual(registers[DAC_VOLUME_A_REGISTER], 18)

    def test_play_before_the_last_headphones_connect_waits_and_then_streams(self):
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True, in_range=False)
        self.assertEqual(module.power_ups, 1)
        self.assertFalse(module.connected)
        rig.open_songs()
        mark = rig.play_song(1)
        self.run_until(rig, lambda: said("STR_BT_RECONNECTING") in toasts, 1000)
        rig.run_for(500)
        self.assertNotIn("on", module.stream_frames(mark))
        self.assertFalse(self.playing(rig))
        module.come_back()
        self.run_until(rig, lambda: "on" in module.stream_frames(mark), RETRY_MS + 4000)
        self.assertTrue(module.streaming)
        self.assertIn(said("STR_BT_CONNECTED_TO"), toasts)
        self.assertNotIn(said("STR_BT_NOT_BACK"), toasts)
        self.assertLess(module.commands[-1][0] - mark, WAIT_MS)
        rig.run_for(1000)
        self.assertTrue(self.playing(rig))
        self.assertEqual(self.stored_on_bluetooth(rig), 1)
        self.assert_healthy(rig.session)

    def test_headphones_that_stay_away_leave_the_player_paused_and_wired_ones_play(self):
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True, in_range=False)
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(WAIT_MS + 500)
        self.assertIn(said("STR_BT_NOT_BACK"), toasts)
        self.assertEqual(module.stream_frames(mark), [])
        self.assertFalse(self.playing(rig))
        rig.machine.balanced_plugged = True
        rig.run_for(1000)
        rig.press("play")
        rig.run_for(500)
        self.assertTrue(self.playing(rig))
        self.assertEqual(module.stream_frames(mark), [])
        self.assertEqual(self.stored_on_bluetooth(rig), 0)
        self.assert_healthy(rig.session)

    def test_a_sink_that_pauses_a_new_stream_has_it_started_again(self):
        rig, module, toasts = self.bluetooth_rig(pauses_new_streams=True)
        self.run_until(rig, lambda: module.connected, RETRY_MS)
        rig.run_for(LINK_POLL_MS)
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(1500)
        self.assertEqual(module.stream_frames(mark), ["on", "play notice", "on"])
        self.assertTrue(module.streaming)
        self.assertNotIn(said("STR_BT_PAUSED_BY"), toasts)
        self.assert_healthy(rig.session)

    def test_headphones_back_in_range_reconnect_without_playing(self):
        rig, module, toasts = self.bluetooth_rig()
        self.run_until(rig, lambda: module.connected, RETRY_MS)
        rig.open_songs()
        mark = rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, 1000)
        module.walk_away()
        self.run_until(rig, lambda: said("STR_BT_DISCONNECTED_FROM") in toasts, LINK_POLL_MS + 500)
        module.come_back(reconnect=True)
        back = rig.machine.milliseconds()
        self.run_until(rig, lambda: toasts.count(said("STR_BT_CONNECTED_TO")) == 2,
                       LINK_POLL_MS + 500)
        rig.run_for(1000)
        self.assertNotIn("on", module.stream_frames(back))
        self.assertFalse(module.streaming)
        self.assertFalse(self.playing(rig))
        rig.press("play")
        self.run_until(rig, lambda: module.streaming, 1000)
        self.assertEqual(module.stream_frames(mark).count("on"), 2)
        self.assert_healthy(rig.session)

    def test_bluetooth_on_rests_the_idle_loop_and_more_once_the_module_dozes(self):
        import json
        from player_emulator.power import PowerMeter
        rig, module, toasts = self.bluetooth_rig(in_range=False)
        meter = PowerMeter(rig.machine)
        rig.open_songs()
        rig.machine.power_key_released_at_ms = rig.machine.milliseconds() + 150
        rig.run_for(1000)
        awake = meter.measure(rig, rig.session.card, 2000)
        powered_while_awake = module.powered
        self.run_until(rig, lambda: module.power_downs, IDLE_OFF_MS)
        rig.run_for(500)
        dozed = meter.measure(rig, rig.session.card, 2000)
        print(json.dumps({"awake": awake, "dozed": dozed}, indent=2))
        self.assertTrue(powered_while_awake)
        self.assertEqual([str(CORE0_RESTING_HZ)], list(awake["core0_clock_ms"]), awake)
        self.assertEqual([str(CORE0_RESTING_HZ)], list(dozed["core0_clock_ms"]), dozed)
        self.assertLessEqual(dozed["core0_wfi_wakes_per_s"], SLOW_TICK_HZ + 10, dozed)
        self.assertLess(dozed["core0_busy_percent"], awake["core0_busy_percent"], (awake, dozed))
        self.assert_healthy(rig.session)

    def test_bluetooth_uart_clocks_stay_stopped_when_bluetooth_was_never_turned_on(self):
        from player_image_harness import STARTUP_WORK_MS
        session = self.session()
        session.run_to_home_screen()
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        self.assertFalse(machine.bluetooth.powered)
        self.assertFalse(machine.bluetooth.clock_running())
        self.assertEqual([], machine.bluetooth.gated_accesses)
        self.assert_healthy(session)

    def test_a_dozing_radio_stops_its_uart_clocks_and_play_links_and_streams_again(self):
        rig, module, _ = self.bluetooth_rig(on_bluetooth=True, in_range=False)
        rig.open_songs()
        rig.run_for(1000)
        self.assertTrue(module.powered)
        self.assertTrue(module.clock_running())
        self.run_until(rig, lambda: module.power_downs, IDLE_OFF_MS)
        rig.run_for(500)
        self.assertFalse(module.clock_running())
        module.come_back()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, RETRY_MS + WAIT_MS)
        self.assertEqual(2, module.power_ups)
        self.assertTrue(module.clock_running())
        self.assertEqual([], module.gated_accesses)
        self.assert_healthy(rig.session)

    def test_standby_stops_the_bluetooth_uart_clocks_and_waking_links_and_streams_again(self):
        from unicorn.arm_const import UC_ARM_REG_R0
        rig, module, _ = self.bluetooth_rig(standby=True)
        machine = rig.machine
        states = []
        machine.hook_symbol("extension_standby_follow", lambda: states.append(
            machine.read_memory(machine.reg(UC_ARM_REG_R0), 1)[0]))
        rig.open_songs()
        self.run_until(rig, lambda: module.connected, RETRY_MS)
        self.assertTrue(module.clock_running())
        machine.hold_power(machine.milliseconds() + 20, POWER_TAP_MS)
        self.run_until(rig, lambda: states and states[-1] == 1 and module.power_downs, WAIT_MS)
        rig.run_for(STANDBY_SETTLE_MS)
        self.assertFalse(module.clock_running())
        machine.hold_power(machine.milliseconds() + 20, POWER_TAP_MS)
        self.run_until(rig, lambda: states[-1] == 0 and module.connected, RETRY_MS + WAIT_MS)
        self.assertEqual(2, module.power_ups)
        self.assertTrue(module.clock_running())
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        self.assertEqual([], module.gated_accesses)
        self.assert_healthy(rig.session)

    def test_unplugging_wired_headphones_does_not_silence_bluetooth_and_unroute_keeps_wired_muted(self):
        from player_emulator.devices import GPIO_DATA
        from player_image_harness import DAC_MUTED
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True, in_range=False)
        self.wait_for_initial_music_scan(rig)
        machine = rig.machine
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        machine.balanced_plugged = True
        rig.run_for(150)
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        rig.run_for(250)
        self.assertEqual(0, machine.read_memory(machine.symbols["guarded"], 1)[0])
        machine.balanced_plugged = False
        rig.run_for(200)
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        rig.open_songs()
        rig.play_song(1)
        before = len(rig.audio.volumes)
        rig.press("next")
        self.assertEqual(before, len(rig.audio.volumes))
        module.come_back()
        self.run_until(rig, lambda: module.streaming, RETRY_MS + 4000)
        self.run_until(rig, lambda: rig.audio.volumes and rig.audio.volumes[-1][1] < DAC_MUTED, 500)
        self.assertEqual(0, machine.read_memory(machine.symbols["guarded"], 1)[0])
        self.assertLess(rig.audio.volumes[-1][1], DAC_MUTED)
        rig.press("play")
        self.run_until(rig, lambda: not module.streaming, WAIT_MS)
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        self.assert_healthy(rig.session)

    def test_preferred_bluetooth_uses_wired_fallback_after_link_loss(self):
        from player_emulator.devices import GPIO_DATA

        rig, module, _ = self.bluetooth_rig(prefer_bluetooth=True)
        machine = rig.machine
        machine.balanced_plugged = True
        self.wait_for_initial_music_scan(rig)
        self.run_until(rig, lambda: module.connected, RETRY_MS + 4000)
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        self.assertEqual(0, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 14 & 1)
        module.walk_away()
        self.run_until(rig, lambda: machine.gpio[2].regs.get(GPIO_DATA, 0) >> 14 & 1, WAIT_MS)
        self.run_until(rig, lambda: not machine.read_memory(machine.symbols["guarded"], 1)[0], 2000)
        self.assertTrue(self.playing(rig))
        self.assert_healthy(rig.session)

    def test_bluetooth_stream_and_pause_resume_through_real_cs43198_and_dmac(self):
        rig, module, toasts = self.bluetooth_rig(on_bluetooth=True)
        dac_bus = rig.audio.dac_bus
        real_dmac = rig.audio.real_dmac
        rig.open_songs()
        rig.play_song(1)
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        rig.run_for(500)
        self.assertTrue(real_dmac.running)
        self.assertGreaterEqual(real_dmac.suspends, 1)
        self.assertGreaterEqual(real_dmac.resumes, 1)
        self.assertEqual(real_dmac.bad_disables, 0)
        self.assertGreater(dac_bus.transactions, 50)
        self.assertEqual(rig.audio.output_underruns(), 0)
        rig.press("play")
        self.run_until(rig, lambda: not module.streaming, WAIT_MS)
        rig.press("play")
        self.run_until(rig, lambda: module.streaming, WAIT_MS)
        rig.run_for(300)
        self.assertTrue(real_dmac.running)
        self.assertEqual(real_dmac.bad_disables, 0)
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
