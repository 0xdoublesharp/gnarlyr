import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from echo_image_harness import (
    CABLE_STEADY_MS, DAC_MENU_GAIN_ROW, DAC_MENU_VOLUME_ROW, EchoImageHarness, IDENTITY, KEY_NEXT,
    KEY_PLAY, lang_pack, main, settings_file,
)
import font_build
import font_recipe
import glyph_pack
from usb_audio_host import UsbAudioHost
from echo_emulator.fat_volume import Fat32Volume
from echo_emulator.dac_hardware import (
    DAC_GAIN_HIGH_VALUE,
    DAC_GAIN_LOW_VALUE,
    DAC_GAIN_REGISTER,
    DAC_LEFT_ADDRESS,
    DAC_RIGHT_ADDRESS,
    DAC_VOLUME_A_REGISTER,
)


SCENE_BYTES = 96
SCENE_SEARCH_BYTES = 64
DAC_BITS = (16, 24, 32)
KEY_VOLUME_UP = 120
KEY_VOLUME_DOWN = 35
KEY_MENU = 350
KEY_BACK = 500
OVERVIEW_COLUMN_X = 192
OVERVIEW_ROWS_MIN_Y = 65
MAX_OVERVIEW_ROW_BANDS = 240
MAX_METER_BAND_WIDTH = 120
MAX_USB_POLL_GAP_US = 100
HIGH_GAIN_STEPS = 3
BATTERY_CHANGED_RAW = 860
BATTERY_POKE_POINTS = 5
HOST_SILENT_US = 1 << 62


def dac_fields(data, rate):
    for offset in range(0, SCENE_SEARCH_BYTES, 4):
        if struct.unpack_from("<I", data, offset)[0] != rate or data[offset + 20] not in DAC_BITS:
            continue
        seconds, underruns, ppm = struct.unpack_from("<IIi", data, offset + 4)
        buffered = struct.unpack_from("<H", data, offset + 18)[0]
        return (rate, data[offset + 20], buffered, ppm, underruns,
                tuple(data[offset + 25:offset + 27]), seconds)
    return None


class EchoImageTest(EchoImageHarness):
    def dac_session(self, rate, width=4, high=True, volume=None, *, feedback_phase_us=0,
                    charging=False):
        session, machine, asked = self.asked_session(volume=volume, checkpoint=self.install_audio_path)
        machine.host_stays = True
        machine.charge_pin_low = charging
        audio = machine.audio
        host = UsbAudioHost(machine, rate, width, high)
        host.feedback_phase_us = feedback_phase_us
        host.vary_levels = True
        host.enumerate()
        self.serviced = machine.trace("usb_audio_hid_tick")
        self.meter_draws = machine.trace("app_show_usb_area")
        from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R3
        self.scene_updates = []
        def scene_updated():
            pointer = machine.reg(UC_ARM_REG_R3)
            if machine.reg(UC_ARM_REG_R0) == 2 and pointer:
                fields = dac_fields(machine.read_memory(pointer, SCENE_BYTES), rate)
                if fields is not None:
                    self.scene_updates.append(fields)
        machine.hook_symbol("app_show_usb_area", scene_updated)
        completed = set()
        self.write_complete = True
        self.sink_instructions = 0
        def leave_packet():
            self.write_complete = True
        def enter_packet():
            self.write_complete = False
            address = machine.reg(UC_ARM_REG_LR) & ~1
            if address not in completed:
                completed.add(address)
                machine.add_address_hook(address, leave_packet)
        machine.hook_symbol("usb_audio_sink_write", enter_packet)
        session.run_to_home_screen()
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_PLAY)
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 3000), "condition met")
        self.assertEqual(machine.run(until=lambda: self.serviced and self.serviced[-1] >= audio.started_us / 1000,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        return session, audio, host

    def meter_copy(self, machine):
        from unicorn import UC_HOOK_CODE
        symbols = machine.overlays[0].symbols
        def count_instruction(uc, address, size, user):
            if not self.write_complete:
                self.sink_instructions += 1
        for name in ("usb_audio_sink_write", "sample_word", "headphone_audio_word"):
            first = symbols[name]
            last = min(address for label, address in symbols.items()
                       if address > first and not label.startswith("$"))
            machine.uc.hook_add(UC_HOOK_CODE, count_instruction, None, first, last - 1)

    def stream_rate(self, rate):
        session, audio, host = self.dac_session(rate)
        machine = session.machine
        if rate == 192000:
            self.meter_copy(machine)
        start = machine.milliseconds()
        measured_us = machine.microseconds()
        sink_instructions = self.sink_instructions
        meter_before = len(self.meter_draws)
        feedback_before = len(host.feedback_times)
        machine.run(until_ms=start + 1300)
        feedback_times = host.feedback_times[feedback_before:]
        self.assertEqual(host.feedback_interval_us, 1000)
        self.assertGreater(len(feedback_times), 1000)
        self.assertEqual({second - first for first, second in zip(feedback_times, feedback_times[1:])}, {1000})
        host.pause_until = machine.microseconds() + 1000000
        self.assertEqual(machine.run(until=lambda: self.write_complete and not host.rx and not host.words,
                                     until_ms=machine.milliseconds() + 5), "condition met")
        sink = machine.overlays[0].symbols["sink"]
        def written_frames():
            return struct.unpack("<I", machine.read_memory(sink + 8, 4))[0]
        machine.run(until=lambda: written_frames() * 2 >= len(host.expected),
                    until_ms=machine.milliseconds() + 5)
        written = written_frames()
        self.assert_stream_clean(audio, host)
        self.assertGreater(written, rate // 3)
        ring, frames = struct.unpack("<2I", machine.read_memory(sink, 8))
        self.assertEqual(frames, 3000)
        self.assertIn(ring, range(0x03004000, 0x0304C000))
        self.assertEqual(audio.dma_ring, ring)
        self.assertEqual(audio.ring_words(), frames * 2)
        self.assertEqual(written * 2, len(host.expected))
        for frame in range(written - 100, written):
            words = struct.unpack("<2I", machine.read_memory(ring + (frame % frames) * 8, 8))
            self.assertEqual(words, tuple(host.expected[frame * 2:frame * 2 + 2]))
        self.assertGreater(len(host.feedback), 100)
        self.assertGreater(len(self.meter_draws) - meter_before, 2)
        self.assertGreater(len({update[5] for update in self.scene_updates}), 4)
        shown = self.scene_updates[-1]
        self.assertEqual(shown[:2], (rate, 32))
        self.assertTrue(1 <= shown[2] <= 10, shown)
        self.assertLess(abs(shown[3]), 1500)
        self.assertEqual(shown[4], 0)
        self.assertGreaterEqual(shown[6], 1)
        self.assertEqual(audio.rate, rate)
        fill = written - (machine.microseconds() - audio.started_us) * rate // 1000000
        self.assertGreater(fill, 0)
        self.assertLess(fill, rate // 50)
        self.assert_healthy(session)
        sink_share = (self.sink_instructions - sink_instructions) * 100000000 / ((machine.microseconds() - measured_us) * machine.core_hz)
        print("\n[USB DAC] %d Hz 32-bit, zero missed packets/underruns, fill %.2f ms; "
              "core 0 polling busy 100%%" % (rate, fill * 1000 / rate))
        if rate == 192000:
            print("[USB DAC sink] %.2f%% of 200 MHz at one cycle/instruction, counted directly including unity gain" % sink_share)
            gap_address = machine.overlays[0].symbols["max_poll_gap_us"]
            max_gap, = struct.unpack("<I", machine.read_memory(gap_address, 4))
            print(f"[USB DAC sink] maximum firmware poll gap {max_gap} us")
            self.assertLessEqual(max_gap, 130)

    def test_usb_audio_streams_44100_asynchronous_bit_exact(self):
        self.stream_rate(44100)

    def test_usb_audio_streams_48000_asynchronous_bit_exact(self):
        self.stream_rate(48000)

    def test_usb_audio_streams_88200_asynchronous_bit_exact(self):
        self.stream_rate(88200)

    def test_usb_audio_streams_96000_asynchronous_bit_exact(self):
        self.stream_rate(96000)

    def test_usb_audio_streams_176400_asynchronous_bit_exact(self):
        self.stream_rate(176400)

    def test_usb_audio_streams_192000_asynchronous_bit_exact(self):
        self.stream_rate(192000)

    def test_usb_audio_switches_both_dacs_between_dop64_and_pcm(self):
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b18=7, b35=28),
                        directory=IDENTITY.data_directory)
        session, audio, host = self.dac_session(176400, 3, volume=volume)
        machine = session.machine
        chips = audio.dac_bus.chips
        dmac = audio.real_dmac
        original_push = host.push
        send_dop = True

        def push(endpoint, payload, packet_type=2):
            if send_dop and endpoint == 1 and packet_type == 2 and host.width >= 3:
                payload = bytearray(payload)
                stride = 2 * host.width
                first = host.sequence - len(payload) // stride
                for frame, start in enumerate(range(0, len(payload), stride), first):
                    marker = 0xFA if frame % 2 else 0x05
                    payload[start + host.width - 1] = payload[start + stride - 1] = marker
            original_push(endpoint, payload, packet_type)

        def await_mode(value):
            result = machine.run(
                until=lambda: dmac.running and all(regs.get(0x070004) == value
                                                   for regs in chips.values()),
                until_ms=machine.milliseconds() + 1000)
            status = ([regs.get(0x070004) for regs in chips.values()], dmac.starts, host.missed)
            self.assertEqual(result, "condition met", status)
            eq = 0xC0 if value == 0x02 else 0
            self.assertEqual([regs.get(0x09000A) for regs in chips.values()], [eq, eq])

        def change_format(rate, width):
            host.enabled = False
            host.format(rate, width)

        await_mode(0x02)
        coeffs_at_176400 = tuple(chips[DAC_LEFT_ADDRESS][0x09000C + offset] for offset in range(15))
        host.push = push
        await_mode(0x52)
        words = struct.unpack("<8I", machine.read_memory(audio.dma_ring, 32))
        self.assertEqual(tuple(word >> 24 for word in words),
                         (0x05, 0x05, 0xFA, 0xFA, 0x05, 0x05, 0xFA, 0xFA))
        send_dop = False
        await_mode(0x02)
        send_dop = True
        await_mode(0x52)
        change_format(176400, 2)
        await_mode(0x02)
        change_format(176400, 4)
        await_mode(0x52)
        change_format(96000, 4)
        await_mode(0x02)
        self.assertEqual(audio.rate, 96000)
        coeffs_at_96000 = tuple(chips[DAC_LEFT_ADDRESS][0x09000C + offset] for offset in range(15))
        self.assertNotEqual(coeffs_at_176400, coeffs_at_96000)
        self.assertGreaterEqual(dmac.starts, 7)
        self.assertEqual(host.missed, 0)
        machine.vbus = False
        result = machine.run(until=lambda: all(regs.get(0x09000A) == 0 for regs in chips.values()),
                             until_ms=machine.milliseconds() + 3000)
        self.assertEqual(result, "condition met")
        self.assert_healthy(session)

    def test_usb_audio_full_speed_retains_adaptive_fallback(self):
        session, audio, host = self.dac_session(48000, 3, False)
        session.machine.run(until_ms=session.machine.milliseconds() + 150)
        self.assertEqual(audio.rate, 48000)
        self.assertGreater(len(host.expected), 4800)
        self.assertEqual(host.feedback, [])
        self.assertIsNone(host.feedback_interval_us)
        self.assert_healthy(session)

    def test_usb_audio_full_speed_drains_before_replaying_stale_frames(self):
        session, audio, host = self.dac_session(48000, 3, False)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 150)
        self.assertTrue(audio.running)
        self.assertGreater(len(host.expected), audio.ring_words())
        host.pause_until = machine.microseconds() + 100000
        self.assertEqual(machine.run(until=lambda: not audio.running,
                                     until_ms=machine.milliseconds() + 30), "condition met")
        consumed = audio.elapsed_us(machine) * audio.rate // 1000000
        self.assertGreaterEqual(consumed, len(host.expected) // 2)
        machine.run(until_ms=machine.milliseconds() + 65)
        self.assertFalse(audio.running)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def test_usb_audio_stops_at_an_empty_ring_and_reprimes_on_return(self):
        session, audio, host = self.dac_session(192000)
        machine = session.machine
        host.pause_until = machine.microseconds() + 20000
        self.assertEqual(machine.run(until=lambda: not audio.running,
                                     until_ms=machine.milliseconds() + 12), "condition met")
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 30), "condition met")
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def assert_stream_clean(self, audio, host):
        machine = audio.machine
        sink = machine.overlays[0].symbols["sink"]
        stats = struct.unpack("<5I", machine.read_memory(sink + 28, 20))
        self.assertEqual(stats, (0, 0, 0, 0, 0), (host.missed, len(self.meter_draws)))
        self.assertEqual(host.missed, 0)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(audio.output_underruns(), 0)

    def watch_volume_redraw(self, machine, symbol, bands):
        from unicorn.arm_const import UC_ARM_REG_LR
        pending = False
        redraw = []

        def applied():
            nonlocal pending
            pending = True

        def drawing():
            nonlocal pending
            if not pending or redraw:
                return
            pending = False
            first = len(bands)
            address = machine.reg(UC_ARM_REG_LR) & ~1

            def drawn():
                if not redraw:
                    redraw.append(bands[first:])

            machine.add_address_hook(address, drawn)

        machine.hook_symbol(symbol, applied)
        machine.hook_symbol("usb_screen_show_in_bands", drawing)
        return redraw

    def assert_volume_redraw(self, machine, redraw):
        self.assertEqual(machine.run(until=lambda: bool(redraw),
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        self.assert_overview_rows(redraw[0])
        return len(redraw[0])

    def watch_overview(self, machine):
        from unicorn.arm_const import UC_ARM_REG_SP
        bands = []
        last_poll_us = None
        self.max_poll_gap_us = 0

        def record_poll():
            nonlocal last_poll_us
            now = machine.microseconds()
            if last_poll_us is not None:
                self.max_poll_gap_us = max(self.max_poll_gap_us, now - last_poll_us)
            last_poll_us = now

        def record_band():
            stack = machine.reg(UC_ARM_REG_SP)
            bands.append(struct.unpack("<4i", machine.read_memory(stack, 16)))

        machine.hook_symbol("usb_poll", record_poll)
        machine.hook_symbol("app_show_usb_area", record_band)
        return bands

    def assert_overview_rows(self, bands):
        self.assertGreater(len(bands), 0)
        self.assertLessEqual(len(bands), MAX_OVERVIEW_ROW_BANDS)
        self.assertTrue(all(x >= OVERVIEW_COLUMN_X and y >= OVERVIEW_ROWS_MIN_Y
                            for x, y, _, _ in bands), min(bands))

    def assert_overview_refresh(self, machine, bands):
        start = machine.milliseconds()
        self.assertEqual(machine.run(until_ms=start + 1100), "time limit")
        meter = [band for band in bands if band[0] < OVERVIEW_COLUMN_X]
        rows = [band for band in bands if band[0] >= OVERVIEW_COLUMN_X]
        self.assertGreater(len(meter), 0)
        widest = max(band[2] for band in meter)
        self.assertLessEqual(widest, MAX_METER_BAND_WIDTH)
        self.assert_overview_rows(rows)
        print(f"\n[USB DAC Overview] widest meter band {widest} px, refresh {len(rows)} bands")

    def assert_player_volume_redraw(self, machine, bands):
        redraw = self.watch_volume_redraw(machine, "hal_audio_set_volume", bands)
        machine.press_key(KEY_VOLUME_UP, delay_ms=20, hold_ms=150)
        count = self.assert_volume_redraw(machine, redraw)
        print(f"[USB DAC Overview] Vol+ {count} bands, maximum USB poll gap {self.max_poll_gap_us} us")
        self.assertGreater(self.max_poll_gap_us, 0)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)

    def test_usb_audio_volume_changes_redraw_only_part_of_the_screen(self):
        session, audio, host = self.dac_session(192000)
        machine = session.machine
        started = audio.started_us
        bands = self.watch_overview(machine)
        self.assert_overview_refresh(machine, bands)
        self.assert_player_volume_redraw(machine, bands)
        self.assert_stream_clean(audio, host)
        redraw = self.watch_volume_redraw(machine, "board_audio_set_attenuation", bands)
        host.setup(0x21, 1, 0x0200, 0x0200, 2, struct.pack("<h", -2560))
        self.assert_volume_redraw(machine, redraw)
        self.assert_stream_clean(audio, host)
        self.assertTrue(audio.running)
        self.assertEqual(audio.started_us, started)
        self.assert_healthy(session)

    def test_usb_audio_gain_change_redraws_the_menu_volume_row_while_streaming(self):
        session, audio, host = self.dac_session(96000)
        machine = session.machine
        bands = self.watch_overview(machine)

        def rows_drawn(*keys):
            for key in keys:
                first = len(bands)
                self.press(machine, key)
                machine.run(until_ms=machine.milliseconds() + 120)
            return {y for _, y, _, _ in bands[first:]}

        rows_drawn(KEY_MENU, *(KEY_VOLUME_UP,) * DAC_MENU_VOLUME_ROW, KEY_PLAY)
        volume_row = rows_drawn(KEY_VOLUME_DOWN)
        rows_drawn(KEY_PLAY, *(KEY_VOLUME_DOWN,) * (DAC_MENU_VOLUME_ROW - DAC_MENU_GAIN_ROW))
        self.assertTrue(volume_row)
        self.assertLessEqual(volume_row, rows_drawn(KEY_PLAY))
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_samples_charging_while_the_menu_suppresses_battery_reads(self):
        session, audio, host = self.dac_session(48000)
        machine = session.machine
        self.press(machine, KEY_MENU)
        reads = machine.trace("hal_power_battery")
        self.assert_usb_charge_sampling(machine)
        self.assertEqual([], reads)
        self.assertTrue(audio.running)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_battery_change_redraws_only_the_header_while_streaming(self):
        session, audio, host = self.dac_session(192000, charging=True)
        machine = session.machine
        bands = self.watch_overview(machine)
        full_redraws = machine.trace("app_show_usb_status")
        machine.run(until_ms=machine.milliseconds() + 1100)
        self.assertEqual([band for band in bands if band[1] == 0], [])
        drawn = len(bands)
        redrawn = len(full_redraws)
        machine.adc_battery_value = BATTERY_CHANGED_RAW
        self.assertEqual(machine.run(until=lambda: any(band[1] == 0 for band in bands[drawn:]),
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 200)
        header = [band for band in bands[drawn:] if band[1] < OVERVIEW_ROWS_MIN_Y]
        self.assertTrue(all(y + height <= OVERVIEW_ROWS_MIN_Y for _, y, _, height in header), header)
        self.assertEqual(len(full_redraws), redrawn)
        print(f"\n[USB DAC battery] header {len(header)} bands, "
              f"maximum USB poll gap {self.max_poll_gap_us} us")
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_header_catches_a_battery_change_made_as_the_session_starts(self):
        from unicorn.arm_const import UC_ARM_REG_LR
        session, machine, asked = self.asked_session(checkpoint=self.install_audio_path)
        machine.host_stays = True
        host = UsbAudioHost(machine, 48000, 4, True)
        host.pause_until = HOST_SILENT_US
        host.enumerate()
        bands = self.watch_overview(machine)
        display = machine.symbols["board_power_display"]
        draws, poked = [], []

        def poke():
            if not poked:
                shown = machine.read_memory(display + 1, 1)[0]
                machine.uc.mem_write(display + 1, bytes([shown + BATTERY_POKE_POINTS]))
                poked.append(len(bands))

        def drawn():
            draws.append(machine.milliseconds())
            if len(draws) == 2:
                machine.add_address_hook(machine.reg(UC_ARM_REG_LR) & ~1, poke)

        machine.hook_symbol("app_show_usb_status", drawn)
        session.run_to_home_screen()
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        for key in (KEY_NEXT, KEY_NEXT, KEY_NEXT, KEY_PLAY):
            self.press(machine, key)
        self.assertEqual(machine.run(until=lambda: poked, until_ms=machine.milliseconds() + 3000),
                         "condition met")
        self.assertEqual(machine.run(until=lambda: any(band[1] == 0 for band in bands[poked[0]:]),
                                     until_ms=machine.milliseconds() + 2500), "condition met")
        self.assert_healthy(session)

    def test_usb_audio_control_payloads_and_menu_keys_survive_live_meter_rendering(self):
        session, audio, host = self.dac_session(96000)
        machine = session.machine
        first = len(host.responses)
        for volume in (-2560, -5120, 0):
            host.setup(0x21, 1, 0x0200, 0x0200, 2, struct.pack("<h", volume))
            host.setup(0xA1, 1, 0x0200, 0x0200, 2)
        self.assertEqual(machine.run(until=lambda: len(host.responses) >= first + 6,
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        values = [struct.unpack("<h", response)[0] for setup, response in host.responses[first:]
                  if setup[:2] == (0xA1, 1)]
        self.assertEqual(values, [-2560, -5120, 0])
        bands = self.watch_overview(machine)
        for key in (350, KEY_NEXT, KEY_PLAY, 500, 500):
            before_bands = len(bands)
            self.press(machine, key)
            if key == KEY_NEXT:
                step_bands = bands[before_bands:]
                self.assertGreater(len(step_bands), 0)
                self.assertLessEqual(len(step_bands), 315)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assertEqual(host.hid, [])
        self.press(machine, KEY_PLAY)
        self.assertEqual(host.hid, [0xCD, 0])
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def assert_volume_hold(self, machine, volumes, key, step):
        volumes.clear()
        start = machine.milliseconds()
        machine.press_key(key, delay_ms=20, hold_ms=650)
        machine.run(until_ms=start + 250)
        self.assertEqual(len(volumes), 1)
        machine.run(until_ms=start + 750)
        self.assertGreaterEqual(len(volumes), 4)
        self.assertEqual(volumes, list(range(volumes[0], volumes[-1] + step, step)))
        released = len(volumes)
        machine.run(until_ms=start + 900)
        self.assertEqual(len(volumes), released)

    def test_usb_audio_remote_keys_emit_consumer_press_and_release(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, _, host = self.dac_session(48000)
        machine = session.machine
        volumes = []
        machine.hook_symbol("hal_audio_set_volume", lambda: volumes.append(machine.reg(UC_ARM_REG_R0)))
        self.press(machine, KEY_PLAY)
        self.assert_volume_hold(machine, volumes, KEY_VOLUME_UP, 1)
        self.assert_volume_hold(machine, volumes, KEY_VOLUME_DOWN, -1)
        self.press(machine, KEY_MENU)
        for _ in range(DAC_MENU_VOLUME_ROW):
            self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_PLAY)
        self.assert_volume_hold(machine, volumes, KEY_VOLUME_UP, 1)
        self.assert_volume_hold(machine, volumes, KEY_VOLUME_DOWN, -1)
        self.assertEqual(host.hid, [0xCD, 0])
        self.assert_healthy(session)

    def test_usb_audio_recovers_from_incomplete_iso_and_interface_reselect(self):
        session, audio, host = self.dac_session(48000, 3, True)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertTrue(audio.running)
        feedback_before = len(host.feedback)
        expected_before = len(host.expected)
        host.trigger_incomplete_iso_out()
        host.trigger_incomplete_iso_in()
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertEqual(host.bad_disables, 0)
        self.assertFalse(host.iso_out_stuck)
        self.assertFalse(host.iso_in_stuck)
        self.assertGreater(len(host.expected), expected_before + 4800)
        self.assertGreater(len(host.feedback), feedback_before + 10)
        self.assertTrue(audio.running)
        responses_before = len(host.responses)
        host.setup(0x01, 11, 0, 1)
        self.assertEqual(machine.run(until=lambda: len(host.responses) > responses_before,
                                     until_ms=machine.milliseconds() + 500), "condition met")
        self.assertEqual(host.bad_disables, 0)
        self.assertFalse(audio.running)
        expected_after_stop = len(host.expected)
        host.setup(0x01, 11, 2, 1)
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 500), "condition met")
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertEqual(host.bad_disables, 0)
        self.assertGreater(len(host.expected), expected_after_stop + 4800)
        host.core.regs[0xB20] &= ~(1 << 31)
        expected_after_drop = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertGreater(len(host.expected), expected_after_drop + 4800)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertTrue(audio.running)
        self.assert_healthy(session)

    def test_usb_audio_feedback_recovers_after_missed_polls_at_both_parities(self):
        for phase_us in (0, 125):
            with self.subTest(phase_us=phase_us):
                session, audio, host = self.dac_session(48000, feedback_phase_us=phase_us)
                machine = session.machine
                machine.run(until_ms=machine.milliseconds() + 20)
                self.assertGreater(len(host.feedback_times), 10)
                self.assertEqual({time % 1000 for time in host.feedback_times}, {phase_us})
                last_received = host.feedback_times[-1]
                before = len(host.feedback_times)
                host.drop_feedback_polls = 3
                self.assertEqual(machine.run(until=lambda: len(host.feedback_times) >= before + 2,
                                             until_ms=machine.milliseconds() + 20), "condition met")
                self.assertEqual(host.drop_feedback_polls, 0)
                self.assertEqual(host.feedback_times[before:before + 2],
                                 [last_received + 4000, last_received + 5000])
                self.assertTrue(audio.running)
                self.assert_stream_clean(audio, host)
                self.assert_healthy(session)

    def test_usb_audio_switches_sample_rates_and_bit_depths_cleanly(self):
        session, audio, host = self.dac_session(48000, 3, True)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertEqual(audio.rate, 48000)
        host.format(96000, 4)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 96000,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        expected_96 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_96 + 12000)
        host.direct_rate(192000)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 192000,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        expected_192 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_192 + 24000)
        host.format(44100, 2)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 44100,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        expected_44 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_44 + 6000)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def test_usb_audio_recovers_from_bus_reset_and_repeated_pause_resume(self):
        from echo_emulator.dac_hardware import RealI2sRegs
        session, audio, host = self.dac_session(48000, 3, True)
        machine = session.machine
        events = []
        audio.i2s.observer = lambda stamp, offset, value: (
            events.append((stamp, "i2s", offset, value))
            if offset in (RealI2sRegs.DMACR, RealI2sRegs.XFER, RealI2sRegs.CLR) else None)
        audio.real_dmac.observer = lambda stamp, kind: events.append((stamp, "dmac", kind, 0))
        for _ in range(2):
            events.clear()
            host.pause_until = machine.microseconds() + 140000
            self.assertEqual(machine.run(until=lambda: not audio.running,
                                         until_ms=machine.milliseconds() + 200), "condition met")
            self.assertEqual(machine.run(
                until=lambda: audio.running and any(
                    event[1:] == ("i2s", RealI2sRegs.XFER, 1) for event in events),
                until_ms=machine.milliseconds() + 300), "condition met")
            tags = [(kind, a, b) for _, kind, a, b in events]
            stop_idx = tags.index(("dmac", "stop", 0))
            dmacr_off = tags.index(("i2s", RealI2sRegs.DMACR, 0), stop_idx + 1)
            xfer_off = tags.index(("i2s", RealI2sRegs.XFER, 0), dmacr_off + 1)
            clr_idx = tags.index(("i2s", RealI2sRegs.CLR, 1), xfer_off + 1)
            start_idx = tags.index(("dmac", "start", 0), clr_idx + 1)
            dmacr_on = tags.index(("i2s", RealI2sRegs.DMACR, 0x110), start_idx + 1)
            tags.index(("i2s", RealI2sRegs.XFER, 1), dmacr_on + 1)
            self.assertGreaterEqual(events[clr_idx][0] - events[xfer_off][0], 150)
            machine.run(until_ms=machine.milliseconds() + 80)
        self.assertEqual(machine.run(until=lambda: not host.rx and not host.words,
                                     until_ms=machine.milliseconds() + 5), "condition met")
        reset_during_feedback = False

        def reset_once():
            nonlocal reset_during_feedback
            if not reset_during_feedback:
                reset_during_feedback = True
                host.trigger_bus_reset(leave_endpoints_enabled=True)
                host.enumerate()

        machine.hook_symbol("usb_audio_sink_feedback", reset_once)
        self.assertEqual(machine.run(until=lambda: not audio.running,
                                     until_ms=machine.milliseconds() + 200), "condition met")
        self.assertTrue(reset_during_feedback)
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        expected_after_reset = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_after_reset + 6000)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def test_usb_audio_page_cycling_keeps_usb_polling_within_budget(self):
        session, audio, host = self.dac_session(192000)
        machine = session.machine
        self.watch_overview(machine)
        for _ in range(4):
            self.press(machine, KEY_BACK)
            machine.run(until_ms=machine.milliseconds() + 120)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_menu_with_active_list_theme_art_stays_within_budget(self):
        import json
        import tempfile
        from PIL import Image
        import theme_pack
        from echo_emulator.fat_volume import Fat32Volume
        from echo_image_harness import IDENTITY, fnv1a

        root = Path(__file__).resolve().parents[4]
        manifest = json.loads((root / "examples/themes/pocket-scope/theme.json").read_text())
        manifest["assets"] = [{"slot": "list", "file": "art.png", "orientation": "landscape",
                               "codec": "indexed"}]
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            image = Image.new("RGB", (480, 222))
            image.putdata([((x * 7) & 255, (y * 5) & 255, ((x + y) * 3) & 255)
                           for y in range(222) for x in range(480)])
            image.save(folder / "art.png")
            (folder / "theme.json").write_text(json.dumps(manifest))
            pack_bytes = theme_pack.build(folder)
        selection = bytearray(1024)
        selection[28:45] = pack_bytes[20:36] + b"\0"
        struct.pack_into("<4sHHIIII", selection, 0, b"DSTS", 1, 0, 1, 17,
                         fnv1a(selection[28:45]), 0)
        struct.pack_into("<I", selection, 24, fnv1a(selection[:24]))
        vol = Fat32Volume()
        vol.add_directory(IDENTITY.data_directory)
        vol.add_directory("themes", IDENTITY.data_directory)
        vol.add_file("scope.gtheme", pack_bytes, directory=IDENTITY.data_directory + "/themes")
        vol.add_file("theme.bin", bytes(selection), directory=IDENTITY.data_directory)

        session, audio, host = self.dac_session(96000, volume=vol)
        machine = session.machine
        self.watch_overview(machine)
        emmc_reads = []
        machine.hook_symbol("emmc_read", lambda: emmc_reads.append(machine.microseconds()))
        art_draws = []
        for symbol in ("theme_art_draw", "theme_background_draw"):
            if symbol in machine.symbols:
                machine.hook_symbol(symbol, lambda: art_draws.append(machine.microseconds()))
        for key in (KEY_MENU, KEY_VOLUME_UP, KEY_VOLUME_UP, KEY_PLAY, KEY_PLAY, KEY_BACK):
            self.press(machine, key)
            machine.run(until_ms=machine.milliseconds() + 120)
        print(f"\n[USB DAC Menu + Theme Art] max USB poll gap {self.max_poll_gap_us} us, "
              f"emmc_reads={len(emmc_reads)}, art_draws={len(art_draws)}")
        self.assertEqual(len(emmc_reads), 0)
        self.assertEqual(len(art_draws), 0)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_real_cs43198_i2c_gain_output_volume_and_rate_switch_while_streaming(self):
        session, machine, asked = self.asked_session(checkpoint=self.install_audio_path)
        machine.host_stays = True
        dac_bus = machine.audio.dac_bus
        real_dmac = machine.audio.real_dmac
        host = UsbAudioHost(machine, 48000, 3, True)
        host.vary_levels = True
        host.enumerate()
        session.run_to_home_screen()
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_NEXT)
        self.press(machine, KEY_PLAY)
        self.assertEqual(machine.run(until=lambda: real_dmac.running,
                                     until_ms=machine.milliseconds() + 4000), "condition met")
        polls_during_ops = [0]
        last_poll_us = [None]
        max_op_gap_us = [0]

        def track_poll():
            now = machine.microseconds()
            polls_during_ops[0] += 1
            if last_poll_us[0] is not None:
                max_op_gap_us[0] = max(max_op_gap_us[0], now - last_poll_us[0])
            last_poll_us[0] = now

        def volume_registers():
            return [chip.get(DAC_VOLUME_A_REGISTER) for chip in dac_bus.chips.values()]

        machine.hook_symbol("usb_poll", track_poll)
        machine.run(until_ms=machine.milliseconds() + 80)
        low_volume = volume_registers()
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        self.press(machine, KEY_MENU)
        for _ in range(DAC_MENU_VOLUME_ROW):
            self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_PLAY)
        self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_VOLUME_DOWN)
        self.press(machine, KEY_PLAY)
        for _ in range(DAC_MENU_VOLUME_ROW - DAC_MENU_GAIN_ROW):
            self.press(machine, KEY_VOLUME_DOWN)
        self.press(machine, KEY_PLAY)
        self.assertTrue(all(regs.get(DAC_GAIN_REGISTER) == 0x30 for regs in dac_bus.chips.values()))
        self.press(machine, KEY_PLAY)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        self.assertEqual(machine.read_memory(machine.overlays[0].symbols["gain_refused"], 1)[0], 0)
        self.assertTrue(real_dmac.running)
        self.assertEqual([value + 2 * HIGH_GAIN_STEPS for value in low_volume], volume_registers())
        self.press(machine, KEY_PLAY)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_LOW_VALUE)
        self.assertEqual(low_volume, volume_registers())
        self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_PLAY)
        self.assertEqual(low_volume, volume_registers())
        self.press(machine, KEY_PLAY)
        self.assertEqual(low_volume, volume_registers())
        host.setup(0x21, 1, 0x0100, 0x0200, 1, b"\x01")
        host.setup(0x21, 1, 0x0100, 0x0200, 1, b"\x00")
        self.press(machine, KEY_BACK)
        machine.run(until_ms=machine.milliseconds() + 120)
        self.assertTrue(real_dmac.running)
        self.assertEqual(host.missed, 0)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(real_dmac.bad_disables, 0)
        self.assertEqual(struct.unpack("<I", machine.read_memory(machine.symbols["stats"] + 8, 4))[0], 0)
        polls_before_switch = polls_during_ops[0]
        host.format(96000, 4)
        self.assertEqual(machine.run(until=lambda: real_dmac.running and
                                     struct.unpack("<I", machine.read_memory(
                                         machine.overlays[0].symbols["open_rate"], 4))[0] == 96000,
                                     until_ms=machine.milliseconds() + 2500), "condition met")
        self.assertGreater(polls_during_ops[0] - polls_before_switch, 500)
        self.assertLess(max_op_gap_us[0], 5000)
        self.assertGreater(dac_bus.transactions, 100)
        self.assertGreaterEqual(real_dmac.starts, 2)
        self.assertEqual(real_dmac.bad_disables, 0)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assert_healthy(session)

    def test_usb_audio_non_ascii_language_with_extra_font_keeps_clean_timing(self):
        lang_dir = Path(__file__).resolve().parents[3] / "assets" / "lang"
        settings_language = slice(19, 24)

        def build_extra(codepoints, codes):
            glyphs = [font_build.GlyphImage(cp, 12, 16, 1, 14, 13,
                                            [(cp + index) % 16 for index in range(12 * 16)])
                      for cp in sorted(codepoints)]
            face = glyph_pack.pack_glyphs(glyphs)
            return glyph_pack.pack_extra_font([face] * glyph_pack.EXTRA_FACES, codes)

        ko_cps = {ord(ch) for ch in (lang_dir / "ko.txt").read_text(encoding="utf-8") if ord(ch) >= 0x100}
        extra_bytes = build_extra(set(range(0x0400, 0x0500)) | set(range(0x3040, 0x3100)) | ko_cps,
                                  ["ru", "ja", "ko"])

        for code in ("ja", "ru", "ko", "pl"):
            with self.subTest(language=code):
                volume = Fat32Volume()
                folder = IDENTITY.data_directory
                volume.add_directory(folder)
                volume.add_directory("lang", directory=folder)
                volume.add_directory("fonts", directory=folder)
                font = extra_bytes
                if code != "ja":
                    pack = lang_pack.language_pack(code, lang_dir, layout=lang_pack.LAYOUT_HEADER)
                    volume.add_file(f"{code}.pack", pack, directory=folder + "/lang")
                    if code == "pl":
                        language, texts = font_recipe.pack_strings(pack)
                        font, plan = font_recipe.build(font_recipe.default_setup(), {language: texts}, [], code,
                                                       font_recipe.Options(fonts_dir=font_recipe.FONTS))
                        self.assertEqual(plan.languages, [code])
                volume.add_file("extra.font", font, directory=folder + "/fonts")
                settings = bytearray(self.saved_settings(0, 15, 0))
                settings[settings_language] = code.encode("ascii").ljust(5, b"\0")
                struct.pack_into("<I", settings, 54, lang_pack.fnv(settings[:54]))
                volume.add_file("settings.bin", bytes(settings), directory=folder)

                session, audio, host = self.dac_session(192000, volume=volume)
                machine = session.machine
                self.watch_overview(machine)
                emmc_reads = [0]
                machine.hook_symbol("emmc_read", lambda: emmc_reads.__setitem__(0, emmc_reads[0] + 1))

                machine.run(until_ms=machine.milliseconds() + 1200)
                self.press(machine, KEY_BACK)
                machine.run(until_ms=machine.milliseconds() + 1200)
                self.press(machine, KEY_MENU)
                self.press(machine, KEY_VOLUME_UP)
                self.press(machine, KEY_BACK)
                machine.run(until_ms=machine.milliseconds() + 300)

                gap_addr = machine.overlays[0].symbols["max_poll_gap_us"]
                max_gap, = struct.unpack("<I", machine.read_memory(gap_addr, 4))
                print(f"\n[USB DAC {code}+extra] emmc_reads={emmc_reads[0]} max_gap={max_gap} us "
                      f"usb_poll_gap={self.max_poll_gap_us} us")
                self.assertEqual(emmc_reads[0], 0)
                self.assertLessEqual(max_gap, 130)
                self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
                self.assert_stream_clean(audio, host)
                self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(EchoImageTest))
