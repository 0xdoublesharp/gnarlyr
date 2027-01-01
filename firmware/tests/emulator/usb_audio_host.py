import struct
from collections import deque

# The core queues a packet's bytes and then a note that ends the transfer. The endpoint reports the
# transfer as done only once the player has taken the note.
TRANSFER_DONE_AFTER = {2: 3, 6: 4}
ENDPOINT_EVENTS = {3: 1, 4: 8}


class UsbAudioHost:
    def __init__(self, machine, rate=48000, width=4, high=True):
        self.machine = machine
        self.core = machine.usb
        self.original_read = self.core.read_word
        self.original_write = self.core.write_word
        self.core.read_word = self.read_word
        self.core.write_word = self.write_word
        self.high = high
        self.rate = rate
        self.width = width
        self.rx = deque()
        self.words = deque()
        self.requests = deque()
        self.pending = None
        self.control = bytearray()
        self.responses = []
        self.tx = {}
        self.hid = []
        self.feedback = []
        self.feedback_times = []
        self.feedback_interval_us = None
        self.feedback_phase_us = 0
        self.drop_feedback_polls = 0
        self.feedback_value = (rate << 16) // 8000
        self.accumulator = 0
        self.sequence = 0
        self.expected = []
        self.missed = 0
        self.enabled = False
        self.next_packet = None
        self.next_request = 0
        self.registered = False
        self.pause_until = 0
        self.bus_started = False
        self.in_due = {}
        self.vary_levels = False
        self.signal = None
        self.global_out_nak = False
        self.incomp_iso_out = False
        self.incomp_iso_in = False
        self.iso_out_stuck = False
        self.iso_in_stuck = False
        self.bad_disables = 0
        self.fifo_rx_dirty = False
        self.fifo_tx_dirty = set()
        self.tx_disabled_dirty = set()
        self.unflushed_fifo_uses = 0
        self.unflushed_tx_disables = 0

    def trigger_incomplete_iso_out(self):
        self.incomp_iso_out = True
        self.iso_out_stuck = True

    def trigger_incomplete_iso_in(self):
        self.incomp_iso_in = True
        self.iso_in_stuck = True
        self.core.regs[0x920] = self.core.regs.get(0x920, 0) | (1 << 31)
        self.in_due.pop(1, None)

    def trigger_bus_reset(self, leave_endpoints_enabled=False):
        self.rx.clear()
        self.words.clear()
        self.requests.clear()
        self.pending = None
        self.control.clear()
        self.in_due.clear()
        self.feedback_interval_us = None
        self.enabled = False
        self.next_packet = None
        self.registered = False
        self.global_out_nak = False
        self.incomp_iso_out = False
        self.incomp_iso_in = False
        self.iso_out_stuck = False
        self.iso_in_stuck = False
        if not leave_endpoints_enabled:
            for ep in range(3):
                self.core.regs[0x900 + ep * 0x20] = 0
                self.core.regs[0x908 + ep * 0x20] = 0
                self.core.regs[0xB00 + ep * 0x20] = 0
                self.core.regs[0xB08 + ep * 0x20] = 0
        self.core.raise_reset()

    def direct_rate(self, rate):
        self.rate = rate
        self.feedback_value = (rate << 16) // 8000
        if self.high:
            self.setup(0x21, 1, 0x0100, 0x0400, 4, struct.pack("<I", rate))
        else:
            self.setup(0x22, 1, 0x0100, 1, 3, struct.pack("<I", rate)[:3])

    def global_out_nak_effective(self):
        return self.global_out_nak and not self.rx

    def setup(self, kind, request, value=0, index=0, length=0, payload=b""):
        self.requests.append((struct.pack("<BBHHH", kind, request, value, index, length), payload))

    def enumerate(self):
        self.setup(0x80, 6, 0x0100, length=18)
        self.setup(0x80, 6, 0x0200, length=1024)
        self.setup(0x80, 6, 0x0600, length=10)
        self.setup(0x80, 6, 0x0700, length=1024)
        self.setup(0, 9, 1)
        if self.high:
            self.setup(0xA1, 2, 0x0100, 0x0400, 74)
        self.format(self.rate, self.width)
        self.setup(0x81, 6, 0x2200, 2, 255)

    def format(self, rate, width):
        self.setup(0x01, 11, 0, 1)
        self.rate, self.width = rate, width
        self.feedback_value = (rate << 16) // 8000
        if self.high:
            self.setup(0x21, 1, 0x0100, 0x0400, 4, struct.pack("<I", rate))
        else:
            self.setup(0x22, 1, 0x0100, 1, 3, struct.pack("<I", rate)[:3])
        self.setup(0x01, 11, width - 1, 1)

    def push(self, endpoint, payload, packet_type=2):
        self.rx.append((endpoint, payload, packet_type))
        control = 0xB00 + endpoint * 0x20
        self.core.regs[control] = self.core.regs.get(control, 0) & ~(1 << 31)
        self.rx.append((endpoint, b"", TRANSFER_DONE_AFTER[packet_type]))

    def only_audio_completion_pending(self):
        # The sink returns after reading the payload, before usb_poll consumes its completion.
        return not self.words and tuple(self.rx) == ((1, b"", TRANSFER_DONE_AFTER[2]),)

    def read_feedback_interval(self):
        offset = 0
        intervals = set()
        while offset < len(self.control):
            length, kind = self.control[offset:offset + 2]
            assert 2 <= length <= len(self.control) - offset
            if kind == 5 and length == 7 and self.control[offset + 2] == 0x81:
                intervals.add(self.control[offset + 6])
            offset += length
        if self.high:
            assert len(intervals) == 1
            interval = intervals.pop()
            assert 1 <= interval <= 16
            self.feedback_interval_us = 125 << (interval - 1)
        else:
            assert not intervals

    def complete_request(self):
        if self.pending is None:
            return
        if self.pending[:2] == (0x01, 11):
            self.enabled = self.pending[2] != 0
            self.next_packet = None
        if (self.pending[:3] == (0x80, 6, 0x0200) and len(self.control) >= 9
                and struct.unpack_from("<H", self.control, 2)[0] == len(self.control)):
            self.read_feedback_interval()
        self.responses.append((self.pending, bytes(self.control)))
        self.pending = None
        self.control.clear()
        self.next_request = self.machine.microseconds() + 250

    def poll_feedback(self, frame_us):
        if frame_us % self.feedback_interval_us != self.feedback_phase_us:
            return False
        if self.drop_feedback_polls:
            self.drop_feedback_polls -= 1
            return False
        self.feedback_value = int.from_bytes(self.tx[1][:4], "little")
        self.feedback.append(self.feedback_value)
        self.feedback_times.append(frame_us)
        return True

    def transactions(self):
        now = self.machine.microseconds()
        if self.in_due:
            for endpoint, due in tuple(self.in_due.items()):
                if due <= now:
                    if endpoint == 1 and not self.poll_feedback(due):
                        self.trigger_incomplete_iso_in()
                        continue
                    self.core.regs[0x900 + endpoint * 0x20] &= ~(1 << 31)
                    self.core.regs[0x908 + endpoint * 0x20] = 1
                    del self.in_due[endpoint]
        elif not self.requests and self.next_packet is not None and now < self.next_packet:
            return
        if self.registered and now >= self.next_request and self.pending is None and not self.rx:
            if self.requests and self.core.regs.get(0xB00, 0) & (1 << 31):
                raw, payload = self.requests.popleft()
                self.pending = struct.unpack("<BBHHH", raw)
                self.control.clear()
                self.push(0, raw, 6)
                if payload:
                    self.rx.append((0, payload, 2))
            elif not self.requests and self.enabled and self.next_packet is None:
                self.next_packet = now + (125 if self.high else 1000)
        period = 125 if self.high else 1000
        if self.next_packet is not None and self.enabled:
            while self.next_packet <= now:
                if self.next_packet >= self.pause_until:
                    self.stream_packet()
                self.next_packet += period

    def stream_packet(self):
        self.accumulator += self.feedback_value if self.high else (self.rate << 16) // 1000
        count, self.accumulator = divmod(self.accumulator, 1 << 16)
        control = self.core.regs.get(0xB20, 0)
        if not (control & (1 << 31)) or (control & (1 << 17)) or self.iso_out_stuck or self.global_out_nak:
            self.missed += 1
            return
        data = bytearray()
        expected = []
        for _ in range(count):
            left = (0x12345678 + self.sequence) & 0xFFFFFFFF
            right = (0xFEDCBA98 - self.sequence) & 0xFFFFFFFF
            if self.vary_levels:
                shift = (self.sequence // (self.rate // 8)) % 5
                left >>= shift
                right = (0x654321FE - self.sequence) >> (4 - shift)
            if self.signal is not None:
                left, right = self.signal(self.sequence)
            self.sequence += 1
            if self.width == 4:
                expected.extend((left, right))
                continue
            for word in (left, right):
                sample = word.to_bytes(4, "little")[4 - self.width:]
                data.extend(sample)
                expected.append(int.from_bytes(sample, "little") << (8 * (4 - self.width)))
        if self.width == 4:
            data = struct.pack("<%dI" % len(expected), *expected)
        maximum = self.core.regs[0xB20] & 0x7FF
        if len(data) > maximum:
            raise AssertionError(("packet exceeds MPS", len(data), maximum))
        self.push(1, data)
        self.expected.extend(expected)

    def read_word(self, offset):
        if offset == 0x014:
            self.transactions()
            events = self.original_read(offset) & ~(1 << 7)
            if self.rx:
                events |= 1 << 4
            elif self.global_out_nak:
                events |= 1 << 7
            regs = self.core.regs.get
            if regs(0xB08) or regs(0xB28):
                events |= 1 << 19
            if regs(0x908) or regs(0x928) or regs(0x948):
                events |= 1 << 18
            if self.incomp_iso_in:
                events |= 1 << 20
            if self.incomp_iso_out:
                events |= 1 << 21
            return events
        if offset == 0x1000:
            return self.words.popleft()
        if 0x900 <= offset < 0x1000:
            return 256 if offset in (0x918, 0x938, 0x958) else self.core.regs.get(offset, 0)
        if offset == 0x808:
            return ((self.machine.microseconds() // (125 if self.high else 1000)) & 0x3FFF) << 8 | (0 if self.high else 6)
        if offset == 0x818:
            regs = self.core.regs
            return ((1 if regs.get(0x908) else 0) | (2 if regs.get(0x928) else 0)
                    | (4 if regs.get(0x948) else 0) | (1 << 16 if regs.get(0xB08) else 0)
                    | (1 << 17 if regs.get(0xB28) else 0))
        if offset == 0x020:
            endpoint, payload, packet_type = self.rx.popleft()
            if packet_type in ENDPOINT_EVENTS:
                control = 0xB00 + endpoint * 0x20
                self.core.regs[control + 8] = self.core.regs.get(control + 8, 0) | ENDPOINT_EVENTS[packet_type]
            self.words.extend(struct.unpack("<%dI" % ((len(payload) + 3) // 4), payload + bytes(-len(payload) % 4)))
            return endpoint | len(payload) << 4 | packet_type << 17
        return self.original_read(offset)

    def write_word(self, offset, value):
        if offset in (0x024, 0x028, 0x104, 0x108):
            self.fifo_rx_dirty = True
            self.fifo_tx_dirty.update((0, 1, 2))
            self.original_write(offset, value)
            return
        if offset == 0x010:
            if value & (1 << 4):
                self.fifo_rx_dirty = False
            if value & (1 << 5):
                fifo_num = (value >> 6) & 0x1F
                if fifo_num == 0x10:
                    self.fifo_tx_dirty.clear()
                    self.tx_disabled_dirty.clear()
                else:
                    self.fifo_tx_dirty.discard(fifo_num)
                    self.tx_disabled_dirty.discard(fifo_num)
            self.original_write(offset, value)
            return
        if offset == 0x014:
            if value & (1 << 20):
                self.incomp_iso_in = False
            if value & (1 << 21):
                self.incomp_iso_out = False
            if value & (1 << 12) and self.bus_started:
                self.registered = True
                self.core.interrupts |= 1 << 13
        if offset == 0x804:
            self.bus_started = not value & 2
            if value & (1 << 9):
                self.global_out_nak = True
            if value & (1 << 10):
                self.global_out_nak = False
        if offset in (0x908, 0x928, 0x948, 0xB08, 0xB28):
            self.core.regs[offset] = self.core.regs.get(offset, 0) & ~value
            return
        if offset in (0x900, 0x920, 0x940, 0xB00, 0xB20):
            current = self.core.regs.get(offset, 0)
            is_in = offset < 0xB00
            ep_num = (offset - (0x900 if is_in else 0xB00)) // 0x20
            nak = current & (1 << 17)
            if value & (1 << 27):
                nak = 1 << 17
                if is_in:
                    self.core.regs[offset + 8] = self.core.regs.get(offset + 8, 0) | (1 << 6)
            elif value & (1 << 26):
                nak = 0
            if value & (1 << 30):
                can_disable = (not is_in and self.global_out_nak_effective() and not (value & (1 << 31))) or (
                    is_in and not (value & (1 << 31)))
                if current & (1 << 31) and not can_disable:
                    self.bad_disables += 1
                    value = (current | (1 << 17)) & ~(1 << 30)
                else:
                    value = (value & ~((1 << 31) | (1 << 30))) | nak
                    self.core.regs[offset + 8] = self.core.regs.get(offset + 8, 0) | (1 << 1)
                    if is_in and current & (1 << 31):
                        self.tx_disabled_dirty.add(ep_num)
                        self.in_due.pop(ep_num, None)
                    if offset == 0xB20:
                        self.iso_out_stuck = False
                    elif offset == 0x920:
                        self.iso_in_stuck = False
            else:
                if (value & (1 << 31)) and not is_in and ep_num > 0 and self.fifo_rx_dirty:
                    self.unflushed_fifo_uses += 1
                if (value & (1 << 31)) and is_in:
                    if ep_num in self.fifo_tx_dirty:
                        self.unflushed_fifo_uses += 1
                    if ep_num in self.tx_disabled_dirty:
                        self.unflushed_tx_disables += 1
                if current & (1 << 31) and not (value & (1 << 31)):
                    if ep_num > 0 and not (value & ((1 << 26) | (1 << 27))):
                        self.bad_disables += 1
                    value |= 1 << 31
                value = (value & ~(1 << 17)) | nak
            if value & (1 << 29):
                value |= 1 << 16
            elif value & (1 << 28):
                value &= ~(1 << 16)
            if offset == 0x900 and value & (1 << 31) and self.core.regs.get(0x910, 0) & 0x7FFFF == 0:
                value &= ~(1 << 31)
                self.complete_request()
            self.core.regs[offset] = value & ~((1 << 26) | (1 << 27) | (1 << 28) | (1 << 29))
            return
        if offset in (0x910, 0x930, 0x950):
            self.tx[(offset - 0x910) // 0x20] = bytearray()
            self.core.regs[offset] = value
            return
        if offset in (0x1000, 0x2000, 0x3000):
            endpoint = offset // 0x1000 - 1
            if endpoint in self.fifo_tx_dirty:
                self.unflushed_fifo_uses += 1
            if endpoint in self.tx_disabled_dirty:
                self.unflushed_tx_disables += 1
            buffer = self.tx.setdefault(endpoint, bytearray())
            buffer.extend(value.to_bytes(4, "little"))
            length = self.core.regs.get(0x910 + endpoint * 0x20, 0) & 0x7FFFF
            if len(buffer) >= length:
                payload = bytes(buffer[:length])
                self.core.regs[0x900 + endpoint * 0x20] &= ~(1 << 31)
                self.core.regs[0x908 + endpoint * 0x20] = 1
                if endpoint == 0:
                    self.control.extend(payload)
                    if len(self.control) >= self.pending[4] or length < 64:
                        if self.pending[:2] == (0x01, 11):
                            self.enabled = self.pending[2] != 0
                            self.next_packet = None
                        self.complete_request()
                elif endpoint == 2:
                    assert len(payload) == 3 and payload[0] == 1, payload.hex()
                    self.hid.append(int.from_bytes(payload[1:], "little"))
                if endpoint > 0:
                    now = self.machine.microseconds()
                    if endpoint == 1:
                        assert self.feedback_interval_us is not None and length == 4
                        parity = (self.core.regs[0x920] >> 16) & 1
                        next_frame = now // 125 + 1
                        due = (next_frame + ((next_frame ^ parity) & 1)) * 125
                    else:
                        due = now + 8000
                    self.core.regs[0x900 + endpoint * 0x20] |= 1 << 31
                    self.core.regs[0x908 + endpoint * 0x20] = 0
                    self.in_due[endpoint] = due
            return
        self.original_write(offset, value)
