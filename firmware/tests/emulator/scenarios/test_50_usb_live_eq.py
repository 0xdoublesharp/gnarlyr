import math
import operator
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import main
from test_48_usb_equalizer import (
    BANDS, FULL_SCALE, GAINS, LARGEST_ERROR, RING_FRAMES, PlayerImageTest as UsbEqualizerTest, signed,
)

RATE = 48000
TOKEN = 0x5A
SET, KEEP, END, DRIVE = 1, 2, 3, 4
STREAMING, DOP, HEARD = 1, 2, 4
PEAK, LOW_SHELF, HIGH_SHELF = 0, 1, 2
TIMEOUT_MS = 5000
SETTLE_FRAMES = 6000
QUIETEST_HEADROOM = 0.5
HEARD_WITHIN_MS = 120
FLAT_GAINS = (0,) * BANDS
CURVE = ((90, 71, 40, LOW_SHELF), (1000, 141, -60, PEAK), (3000, 200, 55, PEAK), (9000, 71, -35, HIGH_SHELF))
PREAMP = -60


def command(kind, token=TOKEN):
    return bytes((2, 1, kind, token)).ljust(64, b"\0")


def parametric(sequence, filters, preamp=PREAMP, token=TOKEN):
    report = struct.pack("<BBBBHBBh", 2, 1, SET, token, sequence, 1, len(filters), preamp)
    for hz, q, gain, kind in filters:
        report += struct.pack("<HHb", hz | 0x8000, q | kind << 10, gain)
    return report.ljust(64, b"\0")


def graphic(sequence, gains, token=TOKEN):
    report = struct.pack("<BBBBHBBh", 2, 1, SET, token, sequence, 0, BANDS, 0)
    return (report + struct.pack("<10b", *gains)).ljust(64, b"\0")


def coefficients(hz, q, gain, kind, rate):
    amplitude = 10 ** (gain / 400)
    angle = 2 * math.pi * hz / rate
    cosine, alpha = math.cos(angle), math.sin(angle) * 50 / q
    if kind == PEAK:
        a0 = 1 + alpha / amplitude
        return ((1 + alpha * amplitude) / a0, -2 * cosine / a0, (1 - alpha * amplitude) / a0,
                -2 * cosine / a0, (1 - alpha / amplitude) / a0)
    sign = 1 if kind == LOW_SHELF else -1
    beta = 2 * math.sqrt(amplitude) * alpha
    above, below = amplitude + 1, amplitude - 1
    a0 = above + sign * below * cosine + beta
    return (amplitude * (above - sign * below * cosine + beta) / a0,
            2 * sign * amplitude * (below - sign * above * cosine) / a0,
            amplitude * (above - sign * below * cosine - beta) / a0,
            -2 * sign * (below + sign * above * cosine) / a0,
            (above + sign * below * cosine - beta) / a0)


def response(samples, filters, level, rate):
    values = [sample * level for sample in samples]
    for band in filters:
        b0, b1, b2, a1, a2 = coefficients(*band, rate)
        x1 = x2 = y1 = y2 = 0.0
        for index, x0 in enumerate(values):
            y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
            x2, x1, y2, y1 = x1, x0, y1, y0
            values[index] = y0
    return values


class PlayerImageTest(UsbEqualizerTest):
    def observe(self):
        machine = self.bridge.machine
        audio = machine.audio
        if not (self.capturing and audio.running):
            return
        consumed = audio.elapsed_us(machine) * audio.rate // 1000000
        if self.first is None:
            self.first = consumed
        for frame in range(self.first + len(self.played), consumed):
            at = audio.dma_ring + frame % RING_FRAMES * 8
            self.played.append(struct.unpack("<2I", machine.read_memory(at, 8)))

    def live_session(self, gains=FLAT_GAINS):
        self.first = None
        session, audio, host = self.equalized_session(RATE, gains)
        self.capturing = False
        return session, audio, host

    def send(self, host, report):
        host.setup(0x21, 9, 0x0302, 2, 64, report)

    def ask(self, machine, host):
        host.responses.clear()
        host.setup(0xA1, 1, 0x0302, 2, 64)
        self.assertEqual(machine.run(until=lambda: host.responses and host.responses[-1][0][:2] == (0xA1, 1),
                                     until_ms=machine.milliseconds() + 200), "condition met")
        reply = host.responses[-1][1]
        self.assertEqual(reply[:2] + reply[7:8], bytes((2, 1, 10)))
        return {"token": reply[3], "sequence": struct.unpack_from("<H", reply, 4)[0], "flags": reply[6],
                "rate": struct.unpack_from("<I", reply, 8)[0], "left_out": reply[12]}

    def capture(self, machine, host, frames=4000):
        self.played, self.first, self.capturing = [], None, True
        self.assertEqual(machine.run(until=lambda: len(self.played) >= frames,
                                     until_ms=machine.milliseconds() + 1000), "condition met")
        self.capturing = False
        return self.sent_frames(machine, host)

    def sent_frames(self, machine, host):
        left_out = []
        def count():
            if host.only_audio_completion_pending():
                left_out.append(len(host.expected) // 2 - self.overlay_word(machine, "sink", 8))
        self.packet_written = count
        self.assertEqual(machine.run(until=lambda: left_out, until_ms=machine.milliseconds() + 5), "condition met")
        self.packet_written = lambda: None
        return left_out[0]

    def assert_follows(self, machine, host, filters, level):
        skipped = self.capture(machine, host)
        start = skipped + self.first
        self.assertGreaterEqual(start, SETTLE_FRAMES)
        end = start + len(self.played)
        for channel in (0, 1):
            sent = [signed(word) / 256 for word in host.expected[2 * (start - SETTLE_FRAMES) + channel:2 * end:2]]
            expected = response(sent, filters, 1, RATE)[SETTLE_FRAMES:]
            heard = [signed(frame[channel]) >> 8 for frame in self.played]
            gain = sum(map(operator.mul, heard, expected)) / sum(value * value for value in expected)
            self.assertLess(gain, level * 1.001)
            self.assertGreater(gain, level * QUIETEST_HEADROOM)
            self.assertLess(max(abs(value - gain * wanted) for value, wanted in zip(heard, expected)),
                            LARGEST_ERROR, (channel, gain))

    def assert_no_click(self, loudest):
        for channel in (0, 1):
            values = [signed(frame[channel]) >> 8 for frame in self.played]
            bends = [abs(values[at + 1] - 2 * values[at] + values[at - 1]) for at in range(1, len(values) - 1)]
            self.assertLess(max(bends), loudest, (channel, bends.index(max(bends))))

    def largest_bend(self, host, filters, level):
        words = [signed(word) / 256 for word in host.expected[-20000::2]]
        values = response(words, filters, level, RATE)[SETTLE_FRAMES:]
        return max(abs(values[at + 1] - 2 * values[at] + values[at - 1]) for at in range(1, len(values) - 1))

    def heard(self, machine, sequence):
        self.assertEqual(machine.run(until=lambda: self.bridge.active and self.bridge.control()["reply"] != 0
                                     and self.bridge.control()["planned"] >= sequence,
                                     until_ms=machine.milliseconds() + HEARD_WITHIN_MS), "condition met")

    def test_a_curve_from_the_computer_joins_without_a_gap_and_leaves_with_a_silent_computer(self):
        session, audio, host = self.live_session()
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.bridge.starts, 0)
        self.assertEqual(self.ask(machine, host),
                         {"token": 0, "sequence": 0, "flags": STREAMING, "rate": RATE, "left_out": 0})
        bend = self.largest_bend(host, (), 1)
        self.played, self.first, self.capturing = [], None, True
        self.send(host, parametric(1, CURVE))
        sent_at = machine.milliseconds()
        self.heard(machine, 2)
        heard_after = machine.milliseconds() - sent_at
        machine.run(until_ms=machine.milliseconds() + 150)
        self.capturing = False
        level = 10 ** (PREAMP / 200)
        self.assert_no_click(1.3 * max(bend, self.largest_bend(host, CURVE, level)))
        self.assertEqual(self.bridge.starts, 1)
        self.assert_follows(machine, host, CURVE, level)
        reply = self.ask(machine, host)
        self.assertEqual((reply["token"], reply["sequence"], reply["flags"]), (TOKEN, 1, STREAMING | HEARD))
        machine.run(until_ms=sent_at + TIMEOUT_MS - 100)
        self.assertEqual(self.ask(machine, host)["token"], TOKEN)
        machine.run(until_ms=sent_at + TIMEOUT_MS + 300)
        self.assertEqual(self.ask(machine, host)["token"], 0)
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assert_follows(machine, host, (), 1)
        self.assert_stream_clean(audio, host)
        print("\n[USB LIVE EQ] first curve planned %d ms after it was sent" % heard_after)

    def test_dragging_a_filter_plays_every_step_smoothly_and_ends_on_the_last(self):
        session, audio, host = self.live_session(GAINS)
        machine = session.machine
        self.assertEqual(self.bridge.starts, 1)
        machine.run(until_ms=machine.milliseconds() + 100)
        self.played, self.first, self.capturing = [], None, True
        for step in range(20):
            last = tuple((hz + 40 * step, q, gain - 3 * step, kind) if at == 2 else (hz, q, gain, kind)
                         for at, (hz, q, gain, kind) in enumerate(CURVE))
            self.send(host, parametric(step, last))
            machine.run(until_ms=machine.milliseconds() + 40)
        self.capturing = False
        level = 10 ** (PREAMP / 200)
        self.assert_no_click(1.6 * self.largest_bend(host, CURVE, level))
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.ask(machine, host)["sequence"], 19)
        self.assert_follows(machine, host, last, level)
        self.assertEqual(self.bridge.starts, 1)
        saved = self.bridge.control()["sequence"]
        self.send(host, command(END))
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.bridge.control()["sequence"], saved + 1)
        self.assertEqual(tuple(gain * 2 for _, gain in self.published_curve(machine)[0]), GAINS)
        self.assertEqual(self.ask(machine, host)["token"], 0)
        self.assert_stream_clean(audio, host)

    def test_ten_gains_from_the_computer_follow_a_rate_change(self):
        session, audio, host = self.live_session()
        machine = session.machine
        self.send(host, graphic(0, GAINS))
        machine.run(until_ms=machine.milliseconds() + 150)
        self.assertEqual(tuple(gain * 2 for _, gain in self.published_curve(machine)[0]), GAINS)
        host.enabled = False
        host.format(96000, 4)
        self.assertEqual(machine.run(until=lambda: self.bridge.starts == 2 and audio.running,
                                     until_ms=machine.milliseconds() + 1500), "condition met")
        self.send(host, command(KEEP))
        machine.run(until_ms=machine.milliseconds() + 100)
        reply = self.ask(machine, host)
        self.assertEqual((reply["token"], reply["rate"], reply["flags"]), (TOKEN, 96000, STREAMING | HEARD))
        self.assertEqual(tuple(gain * 2 for _, gain in self.published_curve(machine)[0]), GAINS)
        self.assertEqual(audio.output_underruns(), 0)

    def test_dop_stays_untouched_while_the_computer_edits(self):
        if self.board.name.startswith("mini"):
            self.skipTest("this board has no DoP")
        self.first = None
        session, audio, host = self.equalized_session(176400, FLAT_GAINS)
        self.capturing = False
        machine = session.machine
        plain = self.signal

        def marked(sequence):
            marker = (0xFA if sequence % 2 else 0x05) << 24
            return tuple(marker | word >> 8 & 0xFFFF00 for word in plain(sequence))

        host.signal = marked
        machine.run(until_ms=machine.milliseconds() + 300)
        self.send(host, parametric(0, CURVE))
        machine.run(until_ms=machine.milliseconds() + 100)
        reply = self.ask(machine, host)
        self.assertEqual((reply["token"], reply["flags"]), (TOKEN, STREAMING | DOP))
        self.assertFalse(self.bridge.active)
        self.assertEqual(audio.output_underruns(), 0)

    def test_the_computer_can_ask_for_the_drive_to_save(self):
        session, audio, host = self.live_session()
        machine = session.machine
        machine.note("usb_storage_session")
        self.send(host, graphic(0, GAINS))
        machine.run(until_ms=machine.milliseconds() + 100)
        self.send(host, command(DRIVE))
        self.assertEqual(machine.run(until=lambda: "usb_storage_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 3000), "condition met")
        self.assertFalse(self.bridge.active)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
