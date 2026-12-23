import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import DAC_PROMPT_KEYS, IDENTITY, main, settings_file
from player_emulator.fat_volume import Fat32Volume
from player_emulator.usb_eq_bridge import CONTROL, UsbEqBridge
from test_28_usb_audio import PlayerImageTest as UsbAudioTest

EQUALIZER_CUSTOM = 7
FLAT = 20
GAINS = (6, -4, 5, -3, 4, 8, -6, 3, -5, 7)
BANDS = 10
CURVES = CONTROL + 36
CURVE_BYTES = 120
TONES = ((997, 0.22), (3100, 0.15), (9001, 0.12))
SIGNAL_FRAMES = 1 << 16
FULL_SCALE = 1 << 23
LARGEST_ERROR = FULL_SCALE / 2000
MEASURE_MS = 160
LAST_PACKET_MS = 2
LONGEST_POLL_GAP_US = 130
RING_FRAMES = 4096
LINK_COPIED = 12
SHORTEST_LEAD_MS = 1


def tones(rate):
    table = []
    for frame in range(SIGNAL_FRAMES):
        value = sum(level * math.sin(2 * math.pi * hz * frame / rate) for hz, level in TONES)
        table.append((int(value * 0x7FFFFFFF) & 0xFFFFFF00, int(-value * 0x3FFFFFFF) & 0xFFFFFF00))
    return lambda sequence: table[sequence % SIGNAL_FRAMES]


def peaking(hz, gain_db, rate):
    amplitude = 10 ** (gain_db / 40)
    angle = 2 * math.pi * hz / rate
    alpha = math.sin(angle) * math.sqrt(0.5)
    a0 = 1 + alpha / amplitude
    cosine = -2 * math.cos(angle)
    return ((1 + alpha * amplitude) / a0, cosine / a0, (1 - alpha * amplitude) / a0,
            cosine / a0, (1 - alpha / amplitude) / a0)


def signed(word):
    return (word ^ 0x80000000) - 0x80000000


def filtered(samples, bands, pre_gain, rate):
    values = [sample * pre_gain for sample in samples]
    for hz, gain_db in bands:
        b0, b1, b2, a1, a2 = peaking(hz, gain_db, rate)
        x1 = x2 = y1 = y2 = 0.0
        for index, x0 in enumerate(values):
            y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
            x2, x1, y2, y1 = x1, x0, y1, y0
            values[index] = y0
    return values


class PlayerImageTest(UsbAudioTest):
    def install_audio_path(self, session):
        super().install_audio_path(session)
        machine = session.machine
        self.bridge = UsbEqBridge(machine.audio, self.elf.with_name("core1_dsd.bin").read_bytes())
        self.bridge.observer = self.observe
        self.played = []
        self.leads = []
        self.capturing = True

    def choose_dac(self, machine):
        if not self.board.name.startswith("mini"):
            super().choose_dac(machine)
            return
        for key in DAC_PROMPT_KEYS[1:]:
            self.press(machine, key)

    def observe(self):
        machine = self.bridge.machine
        audio = machine.audio
        if not (self.capturing and audio.running and self.bridge.active):
            return
        consumed = audio.elapsed_us(machine) * audio.rate // 1000000
        copied = self.overlay_word(machine, "eq_link", LINK_COPIED)
        self.leads.append((copied - consumed) * 1000 / audio.rate)
        for frame in range(len(self.played), consumed):
            at = audio.dma_ring + frame % RING_FRAMES * 8
            self.played.append(struct.unpack("<2I", machine.read_memory(at, 8)))

    def equalized_session(self, rate, gains=GAINS):
        fields = {"b%d" % (28 + band): FLAT + gain for band, gain in enumerate(gains)}
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b18=EQUALIZER_CUSTOM, **fields),
                        directory=IDENTITY.data_directory)
        self.signal = tones(rate)
        return self.dac_session(rate, volume=volume)

    def overlay_word(self, machine, name, offset=0):
        return struct.unpack("<I", machine.read_memory(machine.overlays[0].symbols[name] + offset, 4))[0]

    def published_curve(self, machine):
        slot = self.bridge.control()["sequence"] & 1
        data = machine.read_memory(CURVES + slot * CURVE_BYTES, 36)
        hz = struct.unpack_from("<10H", data)
        gains = struct.unpack_from("<10b", data, 20)
        count, pre_gain = data[30], struct.unpack_from("<H", data, 32)[0]
        return [(hz[band], gains[band] / 2) for band in range(count)], pre_gain / 32768

    def settle_host(self, machine, host):
        host.pause_until = machine.microseconds() + 1000000
        self.assertEqual(machine.run(until=lambda: self.write_complete and not host.rx and not host.words,
                                     until_ms=machine.milliseconds() + 5), "condition met")
        machine.run(until_ms=machine.milliseconds() + LAST_PACKET_MS)

    def check_equalized(self, rate):
        session, audio, host = self.equalized_session(rate)
        machine = session.machine
        machine.uc.mem_write(machine.overlays[0].symbols["max_poll_gap_us"], bytes(4))
        machine.run(until_ms=machine.milliseconds() + MEASURE_MS)
        self.capturing = False
        self.settle_host(machine, host)
        written = self.overlay_word(machine, "sink", 8)
        self.assert_stream_clean(audio, host)
        self.assertEqual(self.bridge.starts, 1)
        bands, pre_gain = self.published_curve(machine)
        self.assertEqual(tuple(gain * 2 for _, gain in bands), GAINS)
        self.assertLess(pre_gain, 1)
        self.compare_played(host, written, bands, pre_gain, rate)
        gap = self.overlay_word(machine, "max_poll_gap_us")
        self.assertLessEqual(gap, LONGEST_POLL_GAP_US)
        self.assertGreater(min(self.leads), SHORTEST_LEAD_MS)
        print("\n[USB EQ] %d Hz, %d filters on core 1 at %d MHz, %d frames played, filtered audio at "
              "least %.2f ms ahead, longest poll gap %d us" % (
                  rate, len(bands), self.bridge.mhz(), len(self.played), min(self.leads), gap))
        return session, audio, host

    def compare_played(self, host, written, bands, pre_gain, rate):
        skipped = len(host.expected) // 2 - written
        self.assertGreaterEqual(skipped, 0)
        self.assertGreater(len(self.played), rate // 10)
        for channel in (0, 1):
            sent = [signed(word) / 256 for word in host.expected[2 * skipped + channel::2]]
            expected = filtered(sent[:len(self.played)], bands, pre_gain, rate)
            errors = [abs((signed(frame[channel]) >> 8) - value)
                      for frame, value in zip(self.played, expected)]
            self.assertLess(max(errors), LARGEST_ERROR, (channel, errors.index(max(errors))))
            self.assertGreater(max(map(abs, expected)), FULL_SCALE / 50)

    def dac_session(self, rate, *arguments, **options):
        from usb_audio_host import UsbAudioHost
        signal = self.signal
        original = UsbAudioHost.enumerate

        def enumerate_with_signal(host):
            host.signal = signal
            original(host)

        UsbAudioHost.enumerate = enumerate_with_signal
        try:
            return super().dac_session(rate, *arguments, **options)
        finally:
            UsbAudioHost.enumerate = original

    def test_ten_filters_play_through_core_1_at_192000(self):
        self.check_equalized(192000)

    def test_ten_filters_play_through_core_1_at_44100(self):
        self.check_equalized(44100)

    def test_a_flat_equalizer_leaves_core_1_off(self):
        session, audio, host = self.equalized_session(192000, (0,) * BANDS)
        session.machine.run(until_ms=session.machine.milliseconds() + 100)
        self.assertEqual(self.bridge.starts, 0)
        self.assert_stream_clean(audio, host)

    def test_a_long_silence_stops_core_1_and_the_next_song_is_filtered_from_its_first_frame(self):
        session, audio, host = self.equalized_session(96000)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 50)
        host.pause_until = machine.microseconds() + 2500000
        self.assertEqual(machine.run(until=lambda: not self.bridge.active and not audio.running,
                                     until_ms=machine.milliseconds() + 2200), "condition met")
        self.assertTrue(host.registered)
        self.check_resumed(session, audio, host)
        self.assertEqual(self.bridge.starts, 2)

    def test_a_short_pause_keeps_core_1_running_and_filters_the_first_frames_after_it(self):
        session, audio, host = self.equalized_session(96000)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 50)
        for _ in range(2):
            host.pause_until = machine.microseconds() + 140000
            self.assertEqual(machine.run(until=lambda: not audio.running,
                                         until_ms=machine.milliseconds() + 200), "condition met")
            self.assertTrue(self.bridge.active)
            self.check_resumed(session, audio, host)
        self.assertEqual(self.bridge.starts, 1)

    def check_resumed(self, session, audio, host):
        machine = session.machine
        host.expected.clear()
        self.played.clear()
        self.leads.clear()
        self.capturing = True
        self.assertEqual(machine.run(until=lambda: self.bridge.active and audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        machine.run(until_ms=machine.milliseconds() + MEASURE_MS)
        self.capturing = False
        self.settle_host(machine, host)
        host.pause_until = 0
        bands, pre_gain = self.published_curve(machine)
        self.compare_played(host, self.overlay_word(machine, "sink", 8), bands, pre_gain, 96000)
        self.assertGreater(min(self.leads), SHORTEST_LEAD_MS)
        self.assertEqual(audio.output_underruns(), 0)

    def test_dop_plays_untouched_with_core_1_off(self):
        if self.board.name.startswith("mini"):
            self.skipTest("this board has no DoP")
        session, audio, host = self.equalized_session(176400)
        machine = session.machine
        self.assertTrue(self.bridge.active)
        plain = self.signal

        def marked(sequence):
            marker = (0xFA if sequence % 2 else 0x05) << 24
            return tuple(marker | word >> 8 & 0xFFFF00 for word in plain(sequence))

        host.signal = marked
        self.assertEqual(machine.run(until=lambda: not self.bridge.active and audio.running,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 50)
        self.settle_host(machine, host)
        written = self.overlay_word(machine, "sink", 8)
        words = host.expected[-200:]
        for index in range(100):
            at = audio.dma_ring + (written - 100 + index) % RING_FRAMES * 8
            self.assertEqual(struct.unpack("<2I", machine.read_memory(at, 8)),
                             tuple(words[2 * index:2 * index + 2]))
        self.assertEqual(self.bridge.starts, 1)

    def test_a_rate_change_restarts_core_1_and_unplugging_stops_it(self):
        session, audio, host = self.equalized_session(96000)
        machine = session.machine
        self.assertEqual(self.bridge.starts, 1)
        host.enabled = False
        host.format(192000, 4)
        self.assertEqual(machine.run(until=lambda: self.bridge.starts == 2 and audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        self.assertEqual(self.bridge.control()["rate"], 192000)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.assertEqual(audio.output_underruns(), 0)
        machine.vbus = False
        self.assertEqual(machine.run(until=lambda: not self.bridge.active and not audio.running,
                                     until_ms=machine.milliseconds() + 4000), "condition met")
        self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
