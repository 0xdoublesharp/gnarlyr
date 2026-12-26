import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    CABLE_STEADY_MS, DAC_MENU_BRIGHTNESS_ROW, DAC_MENU_GAIN_ROW, DAC_MENU_SCREEN_OFF_ROW,
    DAC_MENU_VOLUME_ROW, PlayerImageHarness, IDENTITY, KEY_NEXT,
    KEY_PLAY, LEAVE_HOLD_MS, fnv1a, lang_pack, main, make_image, seal_settings, settings_file,
)
from usb_audio_host import UsbAudioHost
from player_emulator.devices import GINT_USB_RESET
from player_emulator.fat_volume import Fat32Volume
from player_emulator.dac_hardware import (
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
USB_DAC_RING_FRAMES = 4096
KEY_VOLUME_UP = 120
KEY_VOLUME_DOWN = 35
KEY_MENU = 350
KEY_BACK = 500
OVERVIEW_ROWS_MIN_Y = 40
DAC_HEADER_HEIGHT = {"echo": 30, "mini-512": 22, "mini-8gb": 22, "fosi-neo": 42}
MAX_OVERVIEW_ROW_BANDS = 120
MAX_METER_BAND_WIDTH = 120
MAX_USB_POLL_GAP_US = 100
LONGEST_RATE_GAP_MS = 235
HIGH_GAIN_STEPS = 3
BATTERY_CHANGED_RAW = 860
BATTERY_POKE_POINTS = 5
HOST_SILENT_US = 1 << 62
MENU_DRAWN_MS = 300
DAC_TIMEOUT_MS = 10000
DAC_TIMEOUT_FIELD = 61
DAC_TIMEOUT_BIT = 1 << 3
FEEDBACK_ENDPOINT_CONTROL = 0x920
FEEDBACK_ENDPOINT_FIFO = 0x2000
ENDPOINT_ENABLED = 1 << 31
DAC_VOLUME_MAX = 60
FONT_PACK_FACE_OFFSET = 14


def dac_fields(data, rate):
    for offset in range(0, SCENE_SEARCH_BYTES, 4):
        if struct.unpack_from("<I", data, offset)[0] != rate or data[offset + 20] not in DAC_BITS:
            continue
        seconds, underruns, ppm = struct.unpack_from("<IIi", data, offset + 4)
        buffered = struct.unpack_from("<H", data, offset + 18)[0]
        return (rate, data[offset + 20], buffered, ppm, underruns,
                tuple(data[offset + 25:offset + 27]), seconds)
    return None


class PlayerImageTest(PlayerImageHarness):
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
        self.meter_draws = machine.trace("app_render_area")
        from unicorn.arm_const import UC_ARM_REG_LR
        self.scene_updates = []
        stage = machine.overlays[0].symbols["dac_stage"]
        def scene_updated():
            if not machine.overlays[0].loaded(machine):
                return
            pointer, = struct.unpack("<I", machine.read_memory(stage, 4))
            if pointer:
                fields = dac_fields(machine.read_memory(pointer, SCENE_BYTES), rate)
                if fields is not None:
                    self.scene_updates.append(fields)
        machine.hook_symbol("app_render_area", scene_updated)
        completed = set()
        self.write_complete = True
        self.packet_written = lambda: None
        self.sink_instructions = 0
        def leave_packet():
            self.write_complete = True
            self.packet_written()
        def enter_packet():
            self.write_complete = False
            address = machine.reg(UC_ARM_REG_LR) & ~1
            if address not in completed:
                completed.add(address)
                machine.add_address_hook(address, leave_packet)
        machine.hook_symbol("usb_audio_sink_write", enter_packet)
        self.plug_in_dac(session, asked)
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
        self.assertEqual(frames, USB_DAC_RING_FRAMES)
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
            self.assertEqual(len(chips), self.board.dac_chips)
            self.assertEqual([regs.get(0x09000A) for regs in chips.values()], [eq] * self.board.dac_chips)

        def change_format(rate, width):
            host.enabled = False
            host.format(rate, width)

        await_mode(0x02)
        def coefficients():
            return {chip: tuple(regs[0x09000C + offset] for offset in range(15))
                    for chip, regs in chips.items()}

        coeffs_at_176400 = coefficients()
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
        for chip, values in coefficients().items():
            self.assertNotEqual(coeffs_at_176400[chip], values)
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

    def test_ep0_multi_packet_reply_keeps_servicing_isochronous_out(self):
        session, audio, host = self.dac_session(96000)
        machine = session.machine
        responses = len(host.responses)
        missed = host.missed
        delays = []

        def delay_first_control_packet(offset, value):
            host.write_word(offset, value)
            if offset == 0x1000 and len(host.tx.get(0, ())) == 64 and not delays:
                delays.append(machine.microseconds() + 2000)
                host.core.regs[0x900] |= ENDPOINT_ENABLED

        def finish_control_packet_after_delay(offset):
            if offset == 0x900 and delays:
                host.transactions()
                if machine.microseconds() >= delays[0]:
                    host.core.regs[0x900] &= ~ENDPOINT_ENABLED
                    host.core.read_word = host.read_word
            return host.read_word(offset)

        host.core.write_word = delay_first_control_packet
        host.core.read_word = finish_control_packet_after_delay
        host.setup(0xA1, 2, 0x0100, 0x0400, 74)
        self.assertEqual(machine.run(until=lambda: len(host.responses) > responses,
                                     until_ms=machine.milliseconds() + 150), "condition met")
        self.assertEqual(len(delays), 1)
        self.assertEqual(len(host.responses[-1][1]), 74)
        self.assertEqual(host.missed, missed)
        self.assertTrue(audio.running)
        self.assert_healthy(session)

    def test_sustained_dac_packet_idle_powers_down_and_resumes_without_usb_reset(self):
        session, audio, host = self.dac_session(96000)
        machine = session.machine
        stops = machine.trace("dac_path_stop")
        host.pause_until = machine.microseconds() + 2500000
        self.assertEqual(machine.run(until=lambda: bool(stops),
                                     until_ms=machine.milliseconds() + 2000), "condition met")
        self.assertFalse(audio.running)
        self.assertTrue(host.registered)
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        self.assertEqual(len(stops), 1)
        self.assertTrue(host.registered)
        self.assert_healthy(session)

    @staticmethod
    def sink_faults(audio):
        machine = audio.machine
        sink = machine.overlays[0].symbols["sink"]
        return struct.unpack("<5I", machine.read_memory(sink + 28, 20))

    def assert_stream_clean(self, audio, host):
        self.assertEqual(self.sink_faults(audio), (0, 0, 0, 0, 0), (host.missed, len(self.meter_draws)))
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
        machine.hook_symbol("usb_dac_stage_show", drawing)
        return redraw

    def assert_volume_redraw(self, machine, redraw):
        self.assertEqual(machine.run(until=lambda: bool(redraw),
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        self.assert_overview_rows(redraw[0])
        return len(redraw[0])

    def watch_overview(self, machine):
        from unicorn.arm_const import (
            UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)
        registers = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)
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
            bands.append(tuple(struct.unpack("<i", struct.pack("<I", machine.reg(register)))[0]
                               for register in registers))

        self.meter_faces = ()

        def read_faces():
            tick = machine.reg(UC_ARM_REG_R1)
            plan, = struct.unpack("<I", machine.read_memory(tick, 4))
            self.meter_faces = tuple(struct.iter_unpack("<4i", machine.read_memory(plan, 32)))

        machine.hook_symbol("usb_dac_motion_step", read_faces)
        machine.hook_symbol("usb_poll", record_poll)
        machine.hook_symbol("app_render_area", record_band)
        return bands

    def assert_overview_rows(self, bands):
        self.assertGreater(len(bands), 0)
        self.assertLessEqual(len(bands), MAX_OVERVIEW_ROW_BANDS)
        self.assertTrue(all(band[1] >= OVERVIEW_ROWS_MIN_Y for band in bands), min(bands))

    def assert_meter_bands(self, bands):
        self.assertEqual(len(self.meter_faces), 2)
        self.assertTrue(bands)
        for x, y, width, height in bands:
            self.assertTrue(any(left <= x and top <= y and x + width <= left + w and
                                y + height <= top + h for left, top, w, h in self.meter_faces),
                            ((x, y, width, height), self.meter_faces))

    def assert_overview_refresh(self, machine, bands):
        machine.run(until_ms=machine.milliseconds() + 100)
        bands.clear()
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 1100), "time limit")
        self.assert_meter_bands(bands)
        widest = max(band[2] for band in bands)
        self.assertLessEqual(widest, MAX_METER_BAND_WIDTH)
        print(f"\n[USB DAC Overview] widest meter band {widest} px, {len(bands)} bands")

    def assert_player_volume_redraw(self, machine, bands):
        redraw = self.watch_volume_redraw(machine, "hal_audio_set_volume", bands)
        machine.press_key(25 if self.board.has_wheel else KEY_VOLUME_UP, delay_ms=20, hold_ms=150)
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
        attenuated = machine.trace("board_audio_set_attenuation")
        host.setup(0x21, 1, 0x0200, 0x0200, 2, struct.pack("<h", -2560))
        self.assertEqual(machine.run(until=lambda: bool(attenuated),
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        self.assert_overview_refresh(machine, bands)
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

        rows_drawn(KEY_MENU, *(KEY_VOLUME_UP,) * self.dac_row(DAC_MENU_VOLUME_ROW), KEY_PLAY)
        volume_row = rows_drawn(KEY_VOLUME_DOWN)
        rows_drawn(KEY_PLAY, *(KEY_VOLUME_DOWN,) * (DAC_MENU_VOLUME_ROW - DAC_MENU_GAIN_ROW))
        self.assertTrue(volume_row)
        self.assertLessEqual(volume_row, rows_drawn(KEY_PLAY))
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def menu_detail_face(self, machine, theme):
        fonts = {address for name, address in machine.symbols.items() if name.startswith("FONT_")}
        words = struct.unpack("<64I", machine.read_memory(theme, 256))
        start = next(index for index in range(len(words) - 3)
                     if all(word in fonts for word in words[index:index + 4]))
        body = words[start + 1]
        return machine.read_memory(body + FONT_PACK_FACE_OFFSET, 1)[0] - 1

    def test_usb_audio_menu_detail_column_holds_every_volume_figure_while_streaming(self):
        from unicorn.arm_const import UC_ARM_REG_R1

        session, audio, host = self.dac_session(48000)
        machine = session.machine
        themes = []
        machine.hook_symbol("usb_dac_menu_open", lambda: themes.append(machine.reg(UC_ARM_REG_R1)))
        self.open_dac_settings(machine)
        self.assertTrue(themes)
        face = self.menu_detail_face(machine, themes[-1])
        held = {code for held_face, code in self.held_glyphs(machine) if held_face == face}
        for volume in range(DAC_VOLUME_MAX + 1):
            text = f"{volume}/{DAC_VOLUME_MAX}"
            self.assertLessEqual(set(map(ord, text)), held, text)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_samples_charging_without_repainting_the_open_dac_menu(self):
        session, audio, host = self.dac_session(48000)
        machine = session.machine
        self.open_dac_settings(machine)
        machine.run(until_ms=machine.milliseconds() + MENU_DRAWN_MS)
        bands = self.watch_overview(machine)
        reads = machine.trace("hal_power_battery")
        self.assert_usb_charge_sampling(machine)
        bottom = DAC_HEADER_HEIGHT[self.board.name]
        self.assertTrue(all(0 <= y < y + height <= bottom for _, y, _, height in bands), bands)
        rounds = [b for a, b in zip([-1000] + reads, reads) if b - a >= 50]
        self.assertGreater(len(rounds), 1)
        self.assertTrue(all(b - a >= 990 for a, b in zip(rounds, rounds[1:])), reads)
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
        bottom = DAC_HEADER_HEIGHT[self.board.name]
        header = [band for band in bands[drawn:] if band[1] < bottom]
        self.assert_meter_bands([band for band in bands[drawn:] if band[1] >= bottom])
        self.assertEqual(max(y + height for _, y, _, height in header), bottom)
        self.assertEqual(len(full_redraws), redrawn)
        print(f"\n[USB DAC battery] header {len(header)} bands, "
              f"maximum USB poll gap {self.max_poll_gap_us} us")
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_brightness_previews_keeps_and_restores_while_streaming(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, audio, host = self.dac_session(192000)
        machine = session.machine
        self.watch_overview(machine)
        levels = []
        machine.hook_symbol("hal_display_set_brightness",
                            lambda: levels.append(machine.reg(UC_ARM_REG_R0)))
        for key in (KEY_MENU,) + (KEY_VOLUME_UP,) * DAC_MENU_BRIGHTNESS_ROW + (KEY_PLAY,):
            self.press(machine, key)
        player = levels[-1]
        for key, level in ((KEY_VOLUME_UP, 3), (KEY_VOLUME_UP, 6), (KEY_VOLUME_UP, 10),
                           (KEY_BACK, player), (KEY_PLAY, player), (KEY_VOLUME_UP, 3), (KEY_PLAY, 3)):
            self.press(machine, key)
            self.assertEqual(levels[-1], level)
        self.press(machine, KEY_BACK)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.press(machine, KEY_BACK)
        self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=machine.milliseconds() + LEAVE_HOLD_MS + 1000)
        self.assertEqual(levels[-1], player)
        self.assert_dac_choices_saved(session, 1 << 6, 0)
        self.assert_healthy(session)

    def test_dac_charging_choices_drive_the_supply_and_survive_leaving(self):
        def leave(machine):
            self.press(machine, KEY_BACK)
            self.hold_back(machine, LEAVE_HOLD_MS)
            machine.run(until_ms=machine.milliseconds() + LEAVE_HOLD_MS + 500)

        self.check_dac_charging_survives_leaving(leave)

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
        self.plug_in_dac(session, asked)
        self.assertEqual(machine.run(until=lambda: poked, until_ms=machine.milliseconds() + 3000),
                         "condition met")
        self.assertEqual(machine.run(until=lambda: any(band[1] == 0 for band in bands[poked[0]:]),
                                     until_ms=machine.milliseconds() + 2500), "condition met")
        self.assert_healthy(session)

    def menu_key(self, machine, key):
        if key == KEY_MENU:
            self.open_dac_settings(machine)
        elif key == KEY_BACK:
            self.dac_menu_back(machine)
        elif key == KEY_PLAY:
            self.dac_menu_choose(machine)
        elif self.board.has_wheel:
            self.turn(machine, 1)
        else:
            self.press(machine, key)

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
        for key in (KEY_MENU, KEY_NEXT, KEY_PLAY, KEY_BACK, KEY_BACK):
            before_bands = len(bands)
            self.menu_key(machine, key)
            machine.run(until_ms=machine.milliseconds() + MENU_DRAWN_MS)
            if key == KEY_NEXT:
                step_bands = bands[before_bands:]
                self.assertGreater(len(step_bands), 0)
                self.assertLessEqual(len(step_bands), 315)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assertEqual(host.hid, [])
        self.dac_menu_choose(machine)
        self.assertEqual(host.hid, [0xCD, 0])
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def dac_timeout_volume(self, timeout, enabled=False):
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin",
                        settings_file(0, b7=timeout, b61=DAC_TIMEOUT_BIT if enabled else 0),
                        directory=IDENTITY.data_directory)
        return volume

    def tap_dac_power(self, machine, hold_ms=150):
        start = machine.milliseconds()
        machine.hold_power(start + 20, hold_ms)
        machine.run(until_ms=start + hold_ms + 370)

    def test_usb_audio_power_blanks_and_restores_the_dac_menu_during_playback(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, audio, host = self.dac_session(192000, volume=self.dac_timeout_volume(6, True))
        machine = session.machine
        started = audio.started_us
        self.open_dac_settings(machine)
        self.assertTrue(self.backlight_lit(machine))
        self.tap_dac_power(machine)
        self.assertFalse(self.backlight_lit(machine))
        draws = len(self.meter_draws)
        set_volume = []
        machine.hook_symbol("hal_audio_set_volume",
                            lambda: set_volume.append(machine.reg(UC_ARM_REG_R0)))
        self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_PLAY)
        self.assertEqual(set_volume, [36])
        self.assertEqual(host.hid, [0xCD, 0])
        self.assertEqual(len(self.meter_draws), draws)
        self.assertFalse(self.backlight_lit(machine))
        self.tap_dac_power(machine, hold_ms=1100)
        self.assertFalse(self.backlight_lit(machine))
        self.tap_dac_power(machine)
        self.assertTrue(self.backlight_lit(machine))
        self.assertGreater(len(self.meter_draws), draws)
        self.dac_menu_choose(machine)
        self.assertEqual(host.hid, [0xCD, 0])
        self.assertTrue(audio.running)
        self.assertEqual(audio.started_us, started)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_screen_timeout_is_opt_in_and_follows_button_activity(self):
        session, audio, host = self.dac_session(48000, volume=self.dac_timeout_volume(0))
        machine = session.machine
        started = audio.started_us
        machine.run(until_ms=machine.milliseconds() + DAC_TIMEOUT_MS + 250)
        self.assertTrue(self.backlight_lit(machine))
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, DAC_MENU_SCREEN_OFF_ROW)
        self.dac_menu_choose(machine)
        self.dac_menu_back(machine)
        self.assertEqual(host.hid, [])
        machine.run(until_ms=machine.milliseconds() + DAC_TIMEOUT_MS - 7500)
        self.dac_menu_choose(machine)
        pressed = machine.milliseconds()
        machine.run(until_ms=pressed + DAC_TIMEOUT_MS - 1000)
        self.assertTrue(self.backlight_lit(machine))
        self.assertEqual(machine.run(until=lambda: not self.backlight_lit(machine),
                                     until_ms=pressed + DAC_TIMEOUT_MS + 500), "condition met")
        self.assertEqual(host.hid, [0xCD, 0])
        self.assertTrue(audio.running)
        self.assertEqual(audio.started_us, started)
        self.assert_stream_clean(audio, host)
        machine.vbus = False
        self.assertEqual(machine.run(until=lambda: self.backlight_lit(machine) and not audio.running,
                                     until_ms=machine.milliseconds() + 3000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 350)
        path = "/" + IDENTITY.data_directory + "/settings.bin"
        self.assertTrue(session.fat().read(path)[DAC_TIMEOUT_FIELD] & DAC_TIMEOUT_BIT)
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
        up, down = (25, 150) if self.board.has_wheel else (KEY_VOLUME_UP, KEY_VOLUME_DOWN)
        self.dac_menu_choose(machine)
        self.assert_volume_hold(machine, volumes, up, 1)
        self.assert_volume_hold(machine, volumes, down, -1)
        self.open_dac_settings(machine)
        if not self.board.has_wheel:
            self.dac_menu_step(machine, self.dac_row(DAC_MENU_VOLUME_ROW))
            self.dac_menu_choose(machine)
        self.assert_volume_hold(machine, volumes, up, 1)
        self.assert_volume_hold(machine, volumes, down, -1)
        self.assertEqual(host.hid, [0xCD, 0])
        self.assert_healthy(session)

    def test_usb_audio_recovers_from_incomplete_iso_and_interface_reselect(self):
        session, audio, host = self.dac_session(48000, 3, True)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 80)
        self.assertTrue(audio.running)
        # Incomplete ISO OUT can only occur while EP1 OUT is armed with no completed packet queued.
        self.assertEqual(
            machine.run(
                until=lambda: bool(host.core.regs.get(0xB20, 0) & (1 << 31))
                and not host.rx
                and not host.core.regs.get(0xB28, 0),
                until_ms=machine.milliseconds() + 20,
            ),
            "condition met",
        )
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
        reclocks = machine.trace("dac_path_switch_rate")
        stops = machine.trace("dac_path_stop")
        host.format(96000, 4)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 96000,
                                     until_ms=machine.milliseconds() + LONGEST_RATE_GAP_MS), "condition met")
        expected_96 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_96 + 12000)
        host.direct_rate(192000)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 192000,
                                     until_ms=machine.milliseconds() + LONGEST_RATE_GAP_MS), "condition met")
        expected_192 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_192 + 24000)
        host.format(44100, 2)
        self.assertEqual(machine.run(until=lambda: audio.running and audio.rate == 44100,
                                     until_ms=machine.milliseconds() + LONGEST_RATE_GAP_MS), "condition met")
        expected_44 = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_44 + 6000)
        self.assertEqual(len(reclocks), 3)
        self.assertEqual(stops, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def test_usb_audio_recovers_from_bus_reset_and_repeated_pause_resume(self):
        from player_emulator.dac_hardware import RealI2sRegs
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
        for packet_under_way in (False, True):
            self.reset_bus_during_feedback(machine, audio, host, packet_under_way)
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(audio.output_underruns(), 0)
        self.assert_healthy(session)

    def reset_bus_during_feedback(self, machine, audio, host, packet_under_way):
        """Reset the bus as the firmware prepares its feedback, or once it has found no reset and starts the packet."""
        prepared, reset, queued = False, False, False

        def reset_bus():
            nonlocal reset
            reset = True
            host.trigger_bus_reset(leave_endpoints_enabled=True)
            host.enumerate()

        def prepare_feedback():
            nonlocal prepared
            if not prepared and not packet_under_way:
                reset_bus()
            prepared = True

        def read_word(offset):
            value = host.read_word(offset)
            if offset == FEEDBACK_ENDPOINT_CONTROL and prepared and not reset:
                reset_bus()
            return value

        def write_word(offset, value):
            nonlocal queued
            if offset == FEEDBACK_ENDPOINT_FIFO and host.core.interrupts & GINT_USB_RESET:
                queued = True
            else:
                host.write_word(offset, value)

        machine.hook_symbol("feedback", prepare_feedback)
        host.core.read_word, host.core.write_word = read_word, write_word
        self.assertEqual(machine.run(until=lambda: not audio.running,
                                     until_ms=machine.milliseconds() + 200), "condition met")
        host.core.read_word, host.core.write_word = host.read_word, host.write_word
        self.assertTrue(reset)
        self.assertEqual(queued, packet_under_way, "feedback queued while a bus reset was pending")
        self.assertEqual(machine.run(until=lambda: audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        expected_after_reset = len(host.expected)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertGreater(len(host.expected), expected_after_reset + 6000)

    def cycle_pages(self, machine):
        for direction in (1, 1, -1, -1):
            if self.board.has_wheel:
                self.turn(machine, 2 * direction)
            else:
                self.press(machine, KEY_BACK)
            machine.run(until_ms=machine.milliseconds() + 120)

    def test_usb_audio_page_cycling_keeps_usb_polling_within_budget(self):
        session, audio, host = self.dac_session(192000)
        machine = session.machine
        self.watch_overview(machine)
        self.cycle_pages(machine)
        self.assertLessEqual(self.max_poll_gap_us, MAX_USB_POLL_GAP_US)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_a_wall_charger_keeps_local_192000_audio_running(self):
        rate = 192000
        pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * rate
        wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                          16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm

        def no_usb_host(machine):
            machine.usb_answer = None
            machine.host_absent = True

        rig = self.playback_rig(prepare=no_usb_host, files=(("Local.wav", wav),))
        machine = rig.machine
        rig.open_songs()
        rig.play_song(1)
        self.assertEqual(rig.audio.rate, rate)
        self.assertTrue(rig.audio.running)
        started = machine.milliseconds()
        power_down = machine.trace("usb_power_down")
        connections = machine.usb_connect_count
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: machine.usb_connect_count > connections,
                                     until_ms=started + CABLE_STEADY_MS + 1000), "condition met")
        machine.vbus = False
        rig.run_for(400)
        self.assertTrue(power_down)
        self.assertTrue(rig.audio.running)
        self.assertEqual(rig.audio.underruns(started), [])
        self.assert_healthy(rig.session)

    def localized_dac_volume(self, language, extra):
        import font_build
        import glyph_pack

        folder = IDENTITY.data_directory
        volume = Fat32Volume()
        volume.add_directory(folder)
        volume.add_directory("lang", directory=folder)
        pack = lang_pack.language_pack(language)
        volume.add_file(f"{language}.pack", pack, directory=folder + "/lang")
        settings = bytearray(self.saved_settings(0, 15, 0))
        settings[19:24] = language.encode("ascii").ljust(5, b"\0")
        volume.add_file("settings.bin", seal_settings(settings), directory=folder)
        if not extra:
            return volume

        if language == "pl":
            import font_recipe

            code, texts = font_recipe.pack_strings(pack)
            packed, plan = font_recipe.build(font_recipe.default_setup(), {code: texts}, [], language,
                                             font_recipe.Options(fonts_dir=font_recipe.FONTS))
            self.assertEqual(plan.languages, [language])
        else:
            profiles = ("音響龘", "密閉麤")
            face = glyph_pack.pack_glyphs([
                font_build.GlyphImage(ord(char), 14, 14, 0, 13, 15, [7] * 196)
                for char in sorted(set("再生中バッファ時" + "".join(profiles)))
            ])
            packed = glyph_pack.pack_extra_font([face] * glyph_pack.EXTRA_FACES, [language])
            volume.add_file("headphones.bin", self.dac_profiles(profiles), directory=folder)
        fonts = folder + "/fonts"
        volume.add_directory("fonts", directory=folder)
        volume.add_file("extra.font", packed, directory=fonts)
        return volume

    def dac_profiles(self, names):
        profiles = bytearray(148)
        struct.pack_into("<4s4B", profiles, 0, b"DSHP", 1, 0, len(names), 4)
        for index, name in enumerate(names):
            struct.pack_into("<24s4B", profiles, 16 + 32 * index, name.encode(), 0, 60, 0, 0)
        struct.pack_into("<I", profiles, 144, fnv1a(profiles[:144]))
        bank = bytearray(1024)
        struct.pack_into("<4sHHIIII", bank, 0, b"DSHF", 1, 0, 1, len(profiles), fnv1a(profiles), 0)
        struct.pack_into("<I", bank, 24, fnv1a(bank[:24]))
        bank[28:28 + len(profiles)] = profiles
        return bytes(bank)

    def builtin_font_spans(self, session):
        offset = make_image.GLYPH_TABLE_OFFSET
        faces = make_image.table_rows(self.image, offset, make_image.GLYPH_TABLE_MAGIC)
        return [(session.layout[slot] + start // 512, (size + 511) // 512)
                for slot in ("slot_1", "slot_2") for start, size in [(offset, 512), *faces]
                if size]

    def font_reads(self, session, spans, since_ms=0):
        return [(lba, size) for ms, lba, size in session.card.read_log if ms >= since_ms
                and any(lba < first + count and first < lba + size for first, count in spans)]

    def localized_dac_playback(self, language, extra=False):
        volume = self.localized_dac_volume(language, extra)
        session, audio, host = self.dac_session(192000, volume=volume)
        machine = session.machine
        overlay = machine.overlays[0].symbols
        stats = machine.trace("usb_screen_draw_stats")
        stream_started = audio.started_us // 1000
        extra_spans = []
        if extra:
            sectors = session.file_sectors("/" + IDENTITY.data_directory + "/fonts/extra.font")
            extra_spans = [(sectors.start, len(sectors))]
            self.assertTrue(self.font_reads(session, extra_spans), "the DAC fixture must load extra.font")

        self.cycle_pages(machine)
        for key in (KEY_MENU, KEY_PLAY, KEY_VOLUME_UP, KEY_BACK,
                    KEY_VOLUME_UP, KEY_PLAY, KEY_VOLUME_UP, KEY_PLAY, KEY_BACK):
            self.menu_key(machine, key)
        live_extra = self.font_reads(session, extra_spans, stream_started)
        live_builtin = self.font_reads(session, self.builtin_font_spans(session), stream_started)
        gap, = struct.unpack("<I", machine.read_memory(overlay["max_poll_gap_us"], 4))
        gap_pc, = struct.unpack("<I", machine.read_memory(overlay["max_poll_gap_pc"], 4))
        print(f"\n[USB DAC {language}] max_poll_gap_us={gap} missed={host.missed} "
              f"live_extra_font_reads={len(live_extra)} live_builtin_font_reads={len(live_builtin)} "
              f"max_gap_pc={gap_pc:#x}")
        self.assertTrue(stats)
        self.assertEqual(live_extra, [])
        self.assertEqual(live_builtin, [])
        self.assertLessEqual(gap, 130)
        if extra and language == "ja":
            held = {code for face, code in self.held_glyphs(machine) if face >= 21}
            self.assertTrue(set(map(ord, "龘麤")) <= held)
        self.assert_stream_clean(audio, host)
        self.assert_healthy(session)

    def test_usb_audio_japanese_with_extra_font_at_192000(self):
        self.localized_dac_playback("ja", extra=True)

    def test_usb_audio_polish_with_generated_extra_font_at_192000(self):
        self.localized_dac_playback("pl", extra=True)

    def test_usb_audio_russian_stats_at_192000(self):
        self.localized_dac_playback("ru")

    def test_usb_audio_french_at_192000(self):
        self.localized_dac_playback("fr")

    def test_usb_audio_menu_with_active_list_theme_art_stays_within_budget(self):
        import json
        import tempfile
        from PIL import Image
        import theme_pack
        from player_emulator.fat_volume import Fat32Volume
        from player_image_harness import IDENTITY, fnv1a

        root = Path(__file__).resolve().parents[4]
        manifest = json.loads((root / "examples/themes/pocket-scope/theme.json").read_text())
        manifest["assets"] = [{"slot": "list", "file": "art.png", "orientation": "landscape",
                               "codec": "indexed"}]
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            width, height = self.board.display_width, self.board.display_height
            image = Image.new("RGB", (width, height))
            image.putdata([((x * 7) & 255, (y * 5) & 255, ((x + y) * 3) & 255)
                           for y in range(height) for x in range(width)])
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
            self.menu_key(machine, key)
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
        self.plug_in_dac(session, asked)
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
        low_gain = DAC_GAIN_LOW_VALUE if self.board.name == "echo" else 0x10
        medium_gain = 0x30 if self.board.name == "echo" else 0x10
        high_steps = HIGH_GAIN_STEPS if self.board.name == "echo" else 6
        low_volume = volume_registers()
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), low_gain)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), low_gain)
        self.open_dac_settings(machine)
        for _ in range(self.dac_row(DAC_MENU_VOLUME_ROW)):
            self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_PLAY)
        self.press(machine, KEY_VOLUME_UP)
        self.press(machine, KEY_VOLUME_DOWN)
        self.press(machine, KEY_PLAY)
        for _ in range(DAC_MENU_VOLUME_ROW - DAC_MENU_GAIN_ROW):
            self.press(machine, KEY_VOLUME_DOWN)
        self.press(machine, KEY_PLAY)
        self.assertTrue(all(regs.get(DAC_GAIN_REGISTER) == medium_gain for regs in dac_bus.chips.values()))
        self.press(machine, KEY_PLAY)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), DAC_GAIN_HIGH_VALUE)
        self.assertEqual(machine.read_memory(machine.overlays[0].symbols["gain_refused"], 1)[0], 0)
        self.assertTrue(real_dmac.running)
        self.assertEqual([value + 2 * high_steps for value in low_volume], volume_registers())
        self.press(machine, KEY_PLAY)
        self.assertEqual(dac_bus.chips[DAC_LEFT_ADDRESS].get(DAC_GAIN_REGISTER), low_gain)
        self.assertEqual(dac_bus.chips[DAC_RIGHT_ADDRESS].get(DAC_GAIN_REGISTER), low_gain)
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


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
