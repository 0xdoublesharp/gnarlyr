import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import main
from test_28_usb_audio import (
    KEY_VOLUME_UP, SCENE_BYTES, SCENE_SEARCH_BYTES, DAC_BITS,
    PlayerImageTest as UsbAudioTest,
)

LOOKS = ("levels", "vu", "spectrum", "scope", "quiet")
LOOK_BEFORE_RATE = 8
NEO_VOLUME_UP = 25
SIGNAL_FRAMES = 1 << 16
TONES = ((220, 0.45, 0.0), (440, 0.2, 0.6), (1870, 0.2, 1.4), (6300, 0.1, 2.2))
SETTLE_MS = 300
MEASURE_MS = 600
KEYS_MS = 250
LONGEST_POLL_GAP_US = 130
CHROME_MS = 4000
CHROME_SLACK_MS = 400
HEADER_DRAWN_MS = 300
FEWEST_FRAMES_PER_SECOND = {"levels": 5, "vu": 6, "spectrum": 6, "scope": 6}
# The emulator counts one cycle for each instruction. A DAP Neo needs about 1.7 times as long: on
# 2026-12-26 it had 10 gaps in 5.4 s of silence at 48 kHz, as many as this test at that pace.
PLAYER_PACE = 1.7
# The feedback can make up for one packet in a thousand, which is 8 a second.
MOST_LOST_PACKETS_PER_SECOND = 4


def music(rate):
    def side(frame, turn):
        time = frame / rate
        swell = 0.55 + 0.45 * math.sin(time * 9 + turn)
        total = sum(level * math.sin(2 * math.pi * tone * time * (1 + turn / 7) + phase * (1 + turn))
                    for tone, level, phase in TONES)
        return int(total * swell * 0x50000000) & 0xFFFFFFFF
    table = [(side(frame, 0), side(frame, 1)) for frame in range(SIGNAL_FRAMES)]
    return lambda sequence: table[sequence % SIGNAL_FRAMES]


def run_at_pace(machine, pace):
    set_core_hz = machine.set_core_hz
    machine.set_core_hz = lambda hz: set_core_hz(int(hz / pace))
    machine.set_core_hz(machine.core_hz)


def look_address(machine, rate):
    stage = machine.overlays[0].symbols["dac_stage"]
    scene, = struct.unpack("<I", machine.read_memory(stage, 4))
    if scene != 0:
        data = machine.read_memory(scene, SCENE_BYTES)
        for offset in range(LOOK_BEFORE_RATE, SCENE_SEARCH_BYTES, 4):
            if struct.unpack_from("<I", data, offset)[0] == rate and data[offset + 20] in DAC_BITS:
                return scene + offset - LOOK_BEFORE_RATE
    return None


class DacLooksTest(UsbAudioTest):
    def start(self, rate):
        self.session_under_test, self.audio, self.host = self.dac_session(rate)
        self.host.signal = music(rate)
        self.machine = self.session_under_test.machine
        self.rate = rate
        self.look_address = None
        self.frames = []
        self.watch_frames()
        self.machine.run(until=self.found_look, until_ms=self.machine.milliseconds() + 1500)
        self.assertIsNotNone(self.look_address)

    def watch_frames(self):
        from unicorn.arm_const import UC_ARM_REG_LR
        machine = self.machine
        returns = set()
        started = []

        def finished():
            if started:
                self.frames.append(machine.microseconds() - started.pop())

        def entered():
            started[:] = [machine.microseconds()]
            address = machine.reg(UC_ARM_REG_LR) & ~1
            if address not in returns:
                returns.add(address)
                machine.add_address_hook(address, finished)

        machine.hook_symbol("usb_dac_motion_step", entered)

    def found_look(self):
        self.look_address = self.look_address or look_address(self.machine, self.rate)
        return self.look_address is not None

    def word(self, name):
        return struct.unpack("<I", self.machine.read_memory(self.machine.overlays[0].symbols[name], 4))[0]

    def clear_word(self, name):
        self.machine.uc.mem_write(self.machine.overlays[0].symbols[name], bytes(4))

    def gap_place(self):
        address = self.word("max_poll_gap_pc")
        return max(((place, name) for name, place in self.machine.overlays[0].symbols.items()
                    if place <= address and not name.startswith("$")), default=(0, "nowhere"))[1]

    def measure(self, name, milliseconds):
        machine = self.machine
        self.frames.clear()
        self.clear_word("max_poll_gap_us")
        begun = machine.microseconds()
        machine.run(until_ms=machine.milliseconds() + milliseconds)
        spent = machine.microseconds() - begun
        gap = self.word("max_poll_gap_us")
        rate = len(self.frames) * 1_000_000 / spent
        average = sum(self.frames) / max(1, len(self.frames)) / 1000
        print("[DAC look] %6d Hz %-14s %4.1f frames a second, %5.1f ms each, %5.1f ms at most, "
              "%4.1f%% of the time, longest poll gap %d us in %s" % (
                  self.rate, name, rate, average, max(self.frames or [0]) / 1000,
                  sum(self.frames) * 100 / spent, gap, "%s (%#x)" % (self.gap_place(), self.word("max_poll_gap_pc"))), flush=True)
        self.assert_stream_clean(self.audio, self.host)
        self.assertLessEqual(gap, LONGEST_POLL_GAP_US, name)
        return rate

    def choose(self, look):
        self.machine.uc.mem_write(self.look_address, bytes([look]))

    def press_volume(self):
        self.press(self.machine, NEO_VOLUME_UP if self.machine.board.has_wheel else KEY_VOLUME_UP)

    def every_look(self, rate):
        self.start(rate)
        for look, name in enumerate(LOOKS):
            self.choose(look)
            self.clear_word("session")
            self.measure(name + " enter", SETTLE_MS)
            self.assertGreaterEqual(self.measure(name, MEASURE_MS),
                                    FEWEST_FRAMES_PER_SECOND.get(name, 0), name)
            self.press_volume()
            self.measure(name + " keys", KEYS_MS)
        self.assert_healthy(self.session_under_test)

    def test_the_header_leaves_four_seconds_after_a_key_and_the_next_key_brings_it_back(self):
        self.start(96000)
        machine = self.machine
        bands = self.watch_overview(machine)
        header = []
        machine.hook_symbol("app_render_area", lambda: header.append(machine.milliseconds())
                            if bands[-1][1] == 0 else None)
        self.choose(LOOKS.index("vu"))
        machine.run(until_ms=machine.milliseconds() + CHROME_MS + CHROME_SLACK_MS)
        for look, name in enumerate(LOOKS[1:], 1):
            self.choose(look)
            pressed = machine.milliseconds()
            header.clear()
            self.press_volume()
            self.assertTrue(header, name)
            self.assertLess(header[0] - pressed, HEADER_DRAWN_MS, name)
            shown = header[-1]
            machine.run(until_ms=pressed + CHROME_MS + CHROME_SLACK_MS)
            left = [time for time in header if time > shown]
            self.assertTrue(left, name)
            self.assertGreaterEqual(left[0] - pressed, CHROME_MS, name)
        self.assert_stream_clean(self.audio, self.host)
        self.assert_healthy(self.session_under_test)

    def every_look_at_the_pace_of_a_player(self, rate):
        self.start(rate)
        run_at_pace(self.machine, PLAYER_PACE)
        lost = {}
        for look, name in enumerate(LOOKS):
            self.choose(look)
            begun, missed = self.machine.microseconds(), self.host.missed
            for _ in range(2):
                self.press_volume()
                self.machine.run(until_ms=self.machine.milliseconds() + MEASURE_MS)
            seconds = (self.machine.microseconds() - begun) / 1_000_000
            lost[name] = round((self.host.missed - missed) / seconds, 1)
        print("[DAC look] %6d Hz at a player's pace, packets lost a second: %s" % (rate, lost), flush=True)
        self.assertEqual(self.sink_faults(self.audio), (0, 0, 0, 0, 0), lost)
        self.assertLessEqual(max(lost.values()), MOST_LOST_PACKETS_PER_SECOND, lost)
        self.assertEqual(self.audio.output_underruns(), 0)

    def test_every_look_keeps_up_with_48000_at_the_pace_of_a_player(self):
        self.every_look_at_the_pace_of_a_player(48000)

    def test_every_look_keeps_up_with_192000_at_the_pace_of_a_player(self):
        self.every_look_at_the_pace_of_a_player(192000)

    def test_every_look_streams_48000_without_a_gap(self):
        self.every_look(48000)

    def test_every_look_streams_96000_without_a_gap(self):
        self.every_look(96000)

    def test_every_look_streams_192000_without_a_gap(self):
        self.every_look(192000)


for name in dir(UsbAudioTest):
    if name.startswith("test_") and name not in vars(DacLooksTest):
        setattr(DacLooksTest, name, None)

PlayerImageTest = DacLooksTest

if __name__ == "__main__":
    raise SystemExit(main(PlayerImageTest))
