import sys

from bluetooth_fixture import BUDS, BUDS_ADDRESS
from player_image_harness import IDENTITY, PlayerImageHarness, english, main

STORE = f"/{IDENTITY.data_directory}/bluetooth.bin"
CONNECT = b"CL06" + BUDS_ADDRESS
RETRY = b"CH06" + BUDS_ADDRESS
CONNECTED = english("STR_BT_CONNECTED_TO").replace("{0}", BUDS)


def link_commands(radio):
    return [frame for frame in radio.sent() if frame[:2] in (b"CL", b"CH")]


def refuse_first_attempt(radio):
    link = radio.link

    def refuse(letter, address):
        if letter == b"H":
            radio.later(20, b"CH06" + address)
            radio.later(300, b"CHERCLER")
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
        for _ in ("Settings", "Connections"):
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
