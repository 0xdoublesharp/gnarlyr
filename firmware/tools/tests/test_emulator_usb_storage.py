import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from player_emulator import usb_storage_host as usb
from player_emulator.devices import DCTL, DCTL_CLEAR_GLOBAL_OUT_NAK, DCTL_SET_GLOBAL_OUT_NAK
from player_emulator.devices import GRSTCTL, GRSTCTL_SOFT_RESET, UsbCore


class StorageHostTest(unittest.TestCase):
    def connect(self, packet=512, rate=8):
        self.now = 0
        self.answers = True
        machine = SimpleNamespace(microseconds=lambda: self.now, host_answers=lambda: self.answers)
        self.core = machine.usb = UsbCore(machine)
        self.host = self.core.host = usb.StorageHost(machine, packet, rate)

    def arm(self, length, packets, inbound=True):
        base = (usb.in_control if inbound else usb.out_control)(usb.BULK)
        self.core.write_word(base + 0x10, packets << usb.COUNT_SHIFT | length)
        self.core.write_word(base, usb.EP_ENABLE | usb.EP_CLEAR_NAK | self.host.packet)

    def write_packet(self, payload):
        for word, in struct.iter_unpack("<I", payload + bytes(-len(payload) % 4)):
            self.core.write_word(0x2000, word)

    def frame(self):
        return self.core.read_word(usb.DSTS) >> UsbCore.FRAME_SHIFT & UsbCore.FRAME_MASK

    def test_the_frame_number_follows_a_live_host_and_stops_with_it(self):
        for packet, period_us in ((512, 125), (64, 1000)):
            with self.subTest(packet=packet):
                self.connect(packet=packet)
                self.now = 5 * period_us
                self.assertEqual(self.frame(), 5)
                self.host.silent = True
                self.now = 9 * period_us
                self.assertEqual(self.frame(), 5)
                self.host.silent = False
                self.assertEqual(self.frame(), 9)
                self.answers = False
                self.now = 12 * period_us
                self.assertEqual(self.frame(), 9)
                self.answers = True
                self.now = (UsbCore.FRAME_MASK + 3) * period_us
                self.assertEqual(self.frame(), 2)

    def test_polling_a_silent_computer_lets_time_pass(self):
        self.connect()
        jumps = []
        self.core.machine.poll_jump = jumps.append
        self.assertEqual(self.core.read_word(usb.GINTSTS), 0)
        self.assertEqual(jumps, [])
        for state in ("silent", "stalled"):
            setattr(self.host, state, True)
            self.assertEqual(self.core.read_word(usb.GINTSTS), 0)
            setattr(self.host, state, False)
        self.assertEqual(jumps, [usb.SILENT_POLL_JUMP_CYCLES] * 2)

    def test_high_speed_in_only_completes_after_all_three_packets_cross_the_bus(self):
        self.connect()
        self.arm(1536, 3)
        for index in range(3):
            payload = bytes([index + 1]) * 512
            self.write_packet(payload)
            self.assertEqual(self.core.read_word(UsbCore.GNPTXSTS), 1 << 16)
            self.now += 63
            self.assertIsNone(self.host.take_in(1))
            self.assertFalse(self.core.read_word(usb.GINTSTS) & usb.GINT_IN_ENDPOINT)
            self.now += 1
            self.assertEqual(self.core.read_word(UsbCore.GNPTXSTS), (2 << 16) | 128)
            self.assertEqual(self.host.take_in(512), payload)
            self.assertEqual(bool(self.core.read_word(usb.GINTSTS) & usb.GINT_IN_ENDPOINT),
                             index == 2)
        self.assertEqual(self.host.events, [(64, "in", 512), (128, "in", 512), (192, "in", 512)])
        self.assertEqual(self.host.faults, [])

    def test_full_speed_queue_blocks_and_short_packet_excludes_padding(self):
        self.connect(packet=64, rate=40)
        self.arm(141, 3)
        self.write_packet(b"A" * 64)
        self.write_packet(b"B" * 64)
        self.assertEqual(self.core.read_word(UsbCore.GNPTXSTS), 96)
        self.now = 52
        self.assertIsNone(self.host.take_in(1))
        self.now = 53
        self.assertEqual(self.core.read_word(UsbCore.GNPTXSTS), (1 << 16) | 112)
        self.write_packet(b"C" * 13)
        self.now = 115
        self.assertIsNone(self.host.take_in(141))
        self.now = 116
        self.assertEqual(self.host.take_in(141), b"A" * 64 + b"B" * 64 + b"C" * 13)
        self.assertIsNone(self.host.take_in(1))
        self.assertEqual(self.host.faults, [])

    def test_overfilling_shared_tx_fifo_is_a_fault_and_does_not_deliver_the_packet(self):
        self.connect()
        self.arm(1024, 2)
        self.write_packet(b"A" * 512)
        self.write_packet(b"B" * 512)
        self.assertEqual(self.host.faults, [("TX FIFO overflow", 512)])
        self.now = 200
        self.assertEqual(self.host.take_in(512), b"A" * 512)
        self.assertIsNone(self.host.take_in(1))
        self.assertFalse(self.core.read_word(usb.GINTSTS) & usb.GINT_IN_ENDPOINT)

    def test_rearming_bulk_in_after_completion_starts_a_new_transfer_without_a_read(self):
        self.connect()
        self.arm(512, 1)
        self.write_packet(b"A" * 512)
        self.now = 65
        self.arm(512, 1)
        self.write_packet(b"B" * 512)
        self.now = 129
        self.assertEqual(self.host.take_in(1024), b"A" * 512 + b"B" * 512)
        self.assertEqual(self.host.events, [(64, "in", 512), (129, "in", 512)])
        self.assertEqual(self.host.faults, [])

    def test_direct_in_control_writes_drain_due_packet_without_prior_read(self):
        cases = (
            ("nak", usb.EP_SET_NAK, usb.EP_NAK_STATUS,
             usb.EP_INT_TRANSFER_DONE | usb.EP_INT_IN_NAK_EFF),
            ("disable", usb.EP_DISABLE, 0,
             usb.EP_INT_TRANSFER_DONE | usb.EP_INT_DISABLED),
            ("disable_nak", usb.EP_DISABLE | usb.EP_SET_NAK, 0,
             usb.EP_INT_TRANSFER_DONE | usb.EP_INT_DISABLED | usb.EP_INT_IN_NAK_EFF),
            ("stall", usb.EP_STALL, usb.EP_STALL, usb.EP_INT_TRANSFER_DONE),
        )
        for name, command, expected_ctl, expected_int in cases:
            with self.subTest(case=name):
                self.connect()
                self.arm(512, 1)
                payload = b"D" * 512
                self.write_packet(payload)
                self.now = 64
                base = usb.in_control(usb.BULK)
                self.core.write_word(base, command)
                self.assertEqual(self.host.take_in(512), payload)
                self.assertEqual(self.host.events, [(64, "in", 512)])
                self.assertEqual(self.core.read_word(base), expected_ctl)
                self.assertEqual(self.core.read_word(base + 0x08), expected_int)
                self.assertEqual(self.host.bad_disables, 0)
                self.assertEqual(self.host.tx_disabled_dirty, set())
                self.assertEqual(self.host.faults, [])

    def test_direct_in_control_writes_preserve_future_packets(self):
        base = usb.in_control(usb.BULK)
        for name, hold, release in (
            ("nak", usb.EP_SET_NAK, usb.EP_CLEAR_NAK),
            ("stall", usb.EP_STALL | usb.EP_ENABLE | 64, usb.EP_ENABLE | 64),
        ):
            with self.subTest(case=name):
                self.connect(packet=64, rate=40)
                self.arm(128, 2)
                self.write_packet(b"A" * 64)
                self.write_packet(b"B" * 64)
                self.now = 60
                self.core.write_word(base, hold)
                self.assertEqual(self.host.take_in(64), b"A" * 64)
                self.assertIsNone(self.host.take_in(1))
                self.assertTrue(self.core.read_word(base) & usb.EP_ENABLE)
                self.assertFalse(self.core.read_word(base + 0x08) & usb.EP_INT_TRANSFER_DONE)
                self.now = 200
                self.assertIsNone(self.host.take_in(1))
                self.core.write_word(base, release)
                self.now = 252
                self.assertIsNone(self.host.take_in(1))
                self.now = 253
                self.assertEqual(self.host.take_in(64), b"B" * 64)
                self.assertTrue(self.core.read_word(base + 0x08) & usb.EP_INT_TRANSFER_DONE)
                self.assertFalse(self.core.read_word(base) & usb.EP_ENABLE)
                self.assertEqual(self.host.bad_disables, 0)
                self.assertEqual(self.host.faults, [])

    def test_direct_in_disable_drains_due_packet_and_drops_future_packet(self):
        self.connect(packet=64, rate=40)
        self.arm(128, 2)
        self.write_packet(b"A" * 64)
        self.write_packet(b"B" * 64)
        self.now = 60
        base = usb.in_control(usb.BULK)
        self.core.write_word(base, usb.EP_DISABLE | usb.EP_SET_NAK)
        self.assertEqual(self.host.take_in(64), b"A" * 64)
        self.now = 200
        self.assertIsNone(self.host.take_in(1))
        self.assertIn(usb.BULK, self.host.tx_disabled_dirty)
        self.assertFalse(self.core.read_word(base) & usb.EP_ENABLE)
        self.assertEqual(self.core.read_word(base + 0x08),
                         usb.EP_INT_DISABLED | usb.EP_INT_IN_NAK_EFF)
        self.assertEqual(self.host.bad_disables, 0)
        self.assertEqual(self.host.faults, [])

    def test_an_out_packet_already_received_survives_a_later_pause(self):
        base = usb.out_control(usb.BULK)
        for register, flag in ((DCTL, DCTL_SET_GLOBAL_OUT_NAK), (base, usb.EP_SET_NAK),
                               (base, usb.EP_STALL | usb.EP_ENABLE)):
            with self.subTest(flag=flag):
                self.connect()
                self.arm(1024, 2, inbound=False)
                self.host.send(b"A" * 512 + b"B" * 512)
                self.now = 65
                self.core.write_word(register, flag)
                self.assertEqual(self.core.read_word(usb.GRXSTSP) >> 17, usb.PACKET_OUT_DATA)
                self.assertEqual([self.core.read_word(0x1000) for _ in range(128)], [0x41414141] * 128)
                self.now = 200
                self.assertEqual(self.core.read_word(usb.GRXSTSR), 0)
                self.assertEqual(self.host.events, [(64, "out", 512)])
                self.assertEqual(self.host.faults, [])

    def test_global_out_nak_pauses_host_and_short_packet_requires_rearm(self):
        self.connect()
        self.arm(1536, 3, inbound=False)
        self.core.write_word(DCTL, DCTL_SET_GLOBAL_OUT_NAK)
        self.host.send(b"A" * 32)
        self.host.send(b"B" * 512)
        self.now = 1000
        self.assertEqual(self.core.read_word(usb.GRXSTSR), 0)
        self.core.write_word(DCTL, DCTL_CLEAR_GLOBAL_OUT_NAK)
        self.now += 3
        self.assertEqual(self.core.read_word(usb.GRXSTSR), 0)
        self.now += 1
        self.assertEqual(self.core.read_word(usb.GRXSTSP) >> 17, usb.PACKET_OUT_DATA)
        self.assertEqual([self.core.read_word(0x1000) for _ in range(8)], [0x41414141] * 8)
        self.assertEqual(self.core.read_word(usb.GRXSTSP) >> 17, usb.PACKET_OUT_DONE)
        self.now += 500
        self.assertEqual(self.core.read_word(usb.GRXSTSR), 0)
        self.arm(512, 1, inbound=False)
        self.now += 64
        self.assertEqual(self.core.read_word(usb.GRXSTSP) >> 17, usb.PACKET_OUT_DATA)
        self.assertEqual(self.core.read_word(0x1000), 0x42424242)
        self.assertEqual(self.host.events, [(1004, "out", 32), (1568, "out", 512)])
        self.assertEqual(self.host.faults, [])

    def test_endpoint_nak_does_not_spend_bus_time_or_disarm_the_transfer(self):
        for inbound in (True, False):
            with self.subTest(inbound=inbound):
                self.connect()
                self.arm(512, 1, inbound)
                base = (usb.in_control if inbound else usb.out_control)(usb.BULK)
                self.core.write_word(base, usb.EP_SET_NAK)
                payload = b"N" * 512
                if inbound:
                    self.write_packet(payload)
                else:
                    self.host.send(payload)
                self.now = 1000
                self.host.deliver()
                self.assertFalse(self.host.events)
                self.core.write_word(base, usb.EP_CLEAR_NAK)
                self.assertTrue(self.core.read_word(base) & usb.EP_ENABLE)
                self.now += 63
                self.host.deliver()
                self.assertFalse(self.host.events)
                self.now += 1
                self.host.deliver()
                self.assertEqual(self.host.events, [(1064, "in" if inbound else "out", 512)])
                self.assertEqual(self.host.faults, [])

    def test_core_reset_drops_pending_bulk_traffic_in_both_directions(self):
        self.connect()
        self.arm(512, 1)
        self.write_packet(b"A" * 512)
        self.arm(512, 1, inbound=False)
        self.host.send(b"B" * 512)
        self.core.write_word(GRSTCTL, GRSTCTL_SOFT_RESET)
        self.now = 200
        self.assertEqual(self.core.read_word(usb.GINTSTS), 0)
        self.assertIsNone(self.host.take_in(1))
        self.assertFalse(self.host.configured())
        self.assertEqual(self.host.events, [])

    def test_bulk_transfer_counter_limits_and_packet_mismatch_are_reported(self):
        for packet, size, count in ((512, 2048, 4), (64, 1024, 16), (512, 513, 1)):
            with self.subTest(size=size):
                self.connect(packet=packet)
                self.arm(size, count)
                self.assertEqual(self.host.faults, [("in", count, size)])
        self.connect()
        self.arm(0, 0, inbound=False)
        self.assertEqual(self.host.faults, [("out", 0, 0)])

    def test_incomplete_commands_are_excluded_and_zero_time_is_a_valid_status(self):
        events = [(0, "out", 31), (0, "in", 13), (2, "out", 31), (4, "in", 512),
                  (5, "out", 31), (6, "in", 512), (7, "in", 512), (9, "in", 13)]
        self.assertEqual([p["command"] for p in usb.command_phases(events)], [0, 5])
        self.assertEqual(usb.phase_summary(events)["longest_packet_gap_us"], 1)


if __name__ == "__main__":
    unittest.main()
