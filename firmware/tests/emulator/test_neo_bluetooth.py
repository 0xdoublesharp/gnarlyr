import struct
import sys

from bluetooth_fixture import BUDS, BUDS_ADDRESS, bluetooth_store
from player_image_harness import IDENTITY, PlayerImageHarness, english, main

STORE = f"/{IDENTITY.data_directory}/bluetooth.bin"
CONNECT = b"CL06" + BUDS_ADDRESS
RETRY = b"CH06" + BUDS_ADDRESS
CONNECTED = english("STR_BT_CONNECTED_TO").replace("{0}", BUDS)
DISCONNECTED = english("STR_BT_DISCONNECTED_FROM").replace("{0}", BUDS)
NEO_ROUTE_PIN = 1
NEO_MUTE_PIN = 8
NEO_CENTER_PIN = 14


def link_commands(radio):
    return [frame for frame in radio.sent() if frame[:2] in (b"CL", b"CH")]


def refuse_first_attempt(radio):
    link = radio.link

    def refuse(letter, address):
        if letter == b"H":
            radio.later(20, b"CH06" + address)
            radio.later(300, b"CHERCLER")
            radio.later(600, b"CLOKCHOK")
            radio.link = link

    radio.link = refuse


class PlayerImageTest(PlayerImageHarness):
    def nearby_headphones(self):
        from player_emulator.bluetooth import Headphones

        def prepare(machine):
            machine.single_ended_plugged = False
            machine.bluetooth.headphones = Headphones(BUDS_ADDRESS, BUDS, discoverable=True)

        rig = self.playback_rig(prepare=prepare, files=())
        rig.press("play")
        rig.press("back")
        rig.press("previous")
        rig.press("play")
        rig.press_many("next", 5)
        rig.press("play")
        rig.press("play")
        rig.press("play")
        rig.run_for(600)
        rig.press("next")
        rig.press("play")
        rig.run_for(1300)
        rig.press("next")
        return rig

    def streaming_rig(self, prefer_bluetooth, first_tenths=300):
        from player_emulator.bluetooth import Headphones
        from player_emulator.playback import Rig

        volume = self.debug_volume()
        volume.add_file("Test.wav", self.tagged_wav("Test", "Routes", 44100, first_tenths, 4000))
        volume.add_file("Two.wav", self.tagged_wav("Two", "Routes", 44100, 440, -4000))
        saved = bluetooth_store(False, prefer_bluetooth=prefer_bluetooth)
        volume.add_file("bluetooth.bin", saved, None, IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs, boot=False)
        rig.machine.bluetooth.headphones = Headphones(BUDS_ADDRESS, BUDS)
        toasts = self.collect_toasts(rig.machine)
        rig.boot()
        self.wait_for_initial_music_scan(rig)
        self.wait_for_notice(rig, toasts, CONNECTED, 1)
        return rig, toasts

    def wait_for_notice(self, rig, toasts, notice, count):
        rig.machine.run(until=lambda: toasts.count(notice) >= count,
                        until_ms=rig.machine.milliseconds() + 4500)
        rig.run_for(1000)
        self.assertEqual(count, toasts.count(notice), toasts)

    def check_output(self, rig, playing, wireless):
        from player_emulator.devices import GPIO_DATA, GPIO_DIRECTION

        pins = rig.machine.gpio[2].regs
        self.assertFalse(pins.get(GPIO_DIRECTION, 0) & (1 << NEO_CENTER_PIN))
        self.assertEqual(wireless, bool(pins.get(GPIO_DATA, 0) & (1 << NEO_ROUTE_PIN)))
        self.assertEqual(wireless, rig.machine.bluetooth.streaming)
        if playing:
            self.assertFalse(pins.get(GPIO_DATA, 0) & (1 << NEO_MUTE_PIN))
            frame = rig.machine.read_memory(rig.audio.real_dmac.current_sar(), 8)
            self.assertNotEqual(bytes(8), frame)
        self.assertEqual(playing, rig.audio.running and not rig.audio.suspend_depth)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(0, rig.audio.real_dmac.bad_disables)
        self.assertEqual([], rig.machine.bluetooth.gated_accesses)

    def check_track_changes(self):
        rig, _ = self.streaming_rig(True, first_tenths=40)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(600)
        self.check_output(rig, True, True)
        machine, audio = rig.machine, rig.audio
        mark = machine.milliseconds()
        starts = []

        def capture_start():
            starts.append(list(struct.iter_unpack("<ii", machine.read_memory(audio.ring, 1600 * 8))))

        machine.hook_symbol("dac_path_start_transfer", capture_start)
        for direction, sign in (("next", -1), ("previous", 1)):
            starts.clear()
            rig.skip(direction)
            self.check_output(rig, True, True)
            self.assertEqual(1, len(starts))
            samples = starts[0]
            for channel, polarity in enumerate((sign, -sign)):
                levels = [frame[channel] * polarity for frame in samples]
                self.assertEqual(0, levels[0], direction)
                self.assertGreater(levels[660], 0)
                self.assertLess(levels[660], levels[-1])
                self.assertLess(max(abs(b - a) for a, b in zip(levels, levels[1:])), levels[-1] // 100)

        # The automatic handoff to the second, opposite-polarity song stays gapless.
        starts.clear()
        rig.run_for(4300)
        self.check_output(rig, True, True)
        self.assertEqual(0, len(starts))
        frame = (audio.source(machine) - audio.dma_ring) // 8
        left, right = struct.unpack("<ii", machine.read_memory(audio.dma_ring + frame * 8, 8))
        self.assertLess(left, 0)
        self.assertGreater(right, 0)
        self.assertEqual([], machine.bluetooth.stream_frames(mark))
        self.assert_healthy(rig.session)

    def check_routing(self, prefer_bluetooth):
        rig, toasts = self.streaming_rig(prefer_bluetooth)
        radio = rig.machine.bluetooth
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(600)
        self.check_output(rig, True, prefer_bluetooth)
        rig.press("play")
        rig.run_for(600)
        self.check_output(rig, False, False)
        rig.machine.single_ended_plugged = prefer_bluetooth
        rig.run_for(600)
        rig.press("play")
        rig.run_for(600)
        self.check_output(rig, True, True)
        radio.walk_away()
        self.wait_for_notice(rig, toasts, DISCONNECTED, 1)
        self.check_output(rig, prefer_bluetooth, False)
        self.check_reconnect(rig, toasts, prefer_bluetooth)
        self.assert_healthy(rig.session)

    def check_reconnect(self, rig, toasts, wired):
        radio = rig.machine.bluetooth
        mark = rig.machine.milliseconds()
        radio.later(20, b"CHOKCLOK")
        rig.run_for(500)
        self.assertEqual(1, toasts.count(CONNECTED))
        self.check_output(rig, wired, False)
        radio.come_back(reconnect=True)
        self.wait_for_notice(rig, toasts, CONNECTED, 2)
        self.check_output(rig, wired, wired)
        if not wired:
            self.assertNotIn("on", radio.stream_frames(mark))
            rig.press("play")
            rig.run_for(600)
            self.check_output(rig, True, True)
            self.check_earbuds_in_case(rig, toasts)

    def check_earbuds_in_case(self, rig, toasts):
        from unicorn.arm_const import UC_ARM_REG_R0

        radio = rig.machine.bluetooth
        radio.walk_away()
        radio.rx.extend(b"CTOK")
        self.wait_for_notice(rig, toasts, DISCONNECTED, 2)
        self.check_output(rig, False, False)
        toasts.clear()
        rig.press("play")
        wired_levels = []
        rig.machine.hook_symbol("hal_audio_set_wired_level",
                                lambda: wired_levels.append(rig.machine.reg(UC_ARM_REG_R0)))
        rig.press("vol_up")
        rig.press("vol_up")
        self.assertEqual(2, len(wired_levels))
        self.assertGreater(wired_levels[-1], wired_levels[0])
        seeks = rig.machine.trace("hal_audio_seek")
        # The Neo wheel opens Quick Menu on Play. Select Seek, then confirm the preview.
        rig.press_many("previous", 2)
        rig.press("play")
        rig.press("next")
        self.assertEqual([], seeks)
        rig.press("play")
        rig.run_for(1000)
        self.assertEqual(1, len(seeks))
        skips = rig.machine.trace("player_skip")
        rig.machine.press_key(25, delay_ms=20, hold_ms=80)
        rig.machine.press_key(25, delay_ms=180, hold_ms=400)
        rig.run_for(800)
        self.assertEqual(1, len(skips))
        self.assertTrue(radio.powered)
        rig.press("menu")
        rig.press("back")
        rig.press("play")
        rig.run_for(600)
        connecting = english("STR_BT_RECONNECTING").replace("{0}", BUDS)
        self.assertEqual(1, toasts.count(connecting), toasts)
        self.assertFalse(radio.powered)
        self.check_output(rig, False, False)
        radio.come_back()
        rig.press("play")
        self.wait_for_notice(rig, toasts, CONNECTED, 1)
        self.check_output(rig, True, True)

    def test_streaming_routes_track_pause_link_loss_and_reconnect(self):
        self.check_track_changes()
        for preferred in (True, False):
            with self.subTest(prefer_bluetooth=preferred):
                self.check_routing(preferred)

    def test_quick_settings_reconnects_after_a_pause_from_the_earbuds(self):
        rig, toasts = self.streaming_rig(prefer_bluetooth=False)
        radio = rig.machine.bluetooth
        rig.machine.single_ended_plugged = False
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(3500)
        self.check_output(rig, True, True)
        radio.rx.extend(b"CP")
        rig.run_for(600)
        self.check_output(rig, False, False)

        rig.press("menu")
        rig.press("next")
        rig.press("play")
        rig.press("next")
        rig.press("play")
        self.wait_for_notice(rig, toasts, DISCONNECTED, 1)
        mark = rig.machine.milliseconds()
        rig.press("play")
        self.wait_for_notice(rig, toasts, CONNECTED, 2)
        self.assertTrue(any(cmd.startswith(b"CQ") for cmd in radio.sent(mark)))
        self.check_output(rig, False, False)
        rig.press("back")
        rig.press("back")
        rig.press("play")
        rig.run_for(600)
        self.check_output(rig, True, True)
        self.assert_healthy(rig.session)

    def check_reboot(self, session):
        from player_emulator.bluetooth import Headphones

        machine = session.machine
        radio = machine.bluetooth
        radio.headphones = Headphones(BUDS_ADDRESS, BUDS)
        radio.in_range = False
        toasts = self.collect_toasts(machine)
        session.run_to_home_screen()
        machine.run(until=lambda: CONNECT in radio.sent(), until_ms=machine.milliseconds() + 5000)
        self.assertEqual([CONNECT], link_commands(radio))
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertNotIn(CONNECTED, toasts)
        radio.come_back()
        machine.run(until=lambda: CONNECTED in toasts, until_ms=machine.milliseconds() + 8000)
        self.assertIn(CONNECTED, toasts)
        self.assertEqual([CONNECT, CONNECT], link_commands(radio))
        self.assertFalse(any(frame.startswith(b"CS") for frame in radio.sent()))
        self.assertNotIn("on", radio.stream_frames())
        self.assertEqual([], radio.gated_accesses)
        self.assert_healthy(session)

    def test_failed_pairing_retries_and_reconnects_after_reboot(self):
        rig = self.nearby_headphones()
        radio = rig.machine.bluetooth
        toasts = self.collect_toasts(rig.machine)
        refuse_first_attempt(radio)
        rig.press("play")
        rig.run_for(5000)
        self.assertEqual([CONNECT, RETRY], link_commands(radio))
        self.assertNotIn(CONNECTED, toasts)
        self.assertEqual(0, rig.session.fat().read(STORE)[4])
        rig.press("play")
        rig.run_for(3500)
        self.assertEqual([CONNECT, RETRY, CONNECT], link_commands(radio))
        self.assertEqual(1, toasts.count(CONNECTED))
        self.assertEqual(b"\x01" + BUDS_ADDRESS, rig.session.fat().read(STORE)[4:11])
        self.assertNotIn("on", radio.stream_frames())
        self.assertEqual([], radio.gated_accesses)
        self.assert_healthy(rig.session)
        self.check_reboot(rig.session.reboot())


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
