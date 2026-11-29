import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from echo_image_harness import POWER_HOLD_MS, EchoImageHarness, IDENTITY, main, settings_file


STATUS_PIXELS = 480 * 30
HOME_SETTLED_MS = 2200
WIREFRAME_FRAMES_MINIMUM = 10
PLAIN_SPLASH_MS = 1100
SCAN_SETTLE_MS = 2000
TAP_DELAY_MS = 100
TAP_MS = 150
TAP_SETTLE_MS = 350
SLOW_CHARGE_START_MS = 6000
SLOW_TIMEOUT_START_MS = 11000
START_LIGHT_LIMIT_MS = 3000
SHORTEST_TIMEOUT_MS = 10000
CHARGE_DARK_LIMIT_MS = 8000
CLOCK_MILLISECONDS_OFFSET = 12
CHARGE_FIRST_FRAME_MS = 500


def power_settings(press):
    return settings_file(0, b38=7, b51=0x10 if press else 0)


class EchoImageTest(EchoImageHarness):
    def test_optional_extension_load_waits_until_the_first_frame(self):
        session = self.session()
        self.assertEqual('condition met', session.run_to_first_frame())
        self.assertEqual([], session.module_reads('slot_1', 8))
        self.assertEqual([], session.module_reads('slot_2', 8))
        self.assertEqual('condition met', session.run_to_home_screen())
        self.assertTrue(session.module_reads('slot_1', 8))
        self.assert_healthy(session)

    def test_power_is_latched_within_ten_milliseconds_of_reset(self):
        session = self.session()
        self.assertEqual('condition met', session.run_to_first_frame())
        writes = session.machine.gpio_log
        held = next(cycles for cycles, port, _, _, data, direction, _ in writes
                    if port == 2 and data & direction & (1 << 6))
        self.assertLessEqual(held, 24_000 * 10)

    def test_press_leaves_cable_charging_and_hold_keeps_a_tap_in_charge_mode(self):
        from echo_emulator.fat_volume import Fat32Volume
        for press in (False, True):
            volume = Fat32Volume()
            volume.add_directory(IDENTITY.data_directory)
            volume.add_file('settings.bin', power_settings(press), directory=IDENTITY.data_directory)
            session = self.session(volume=volume, vbus_at_start=True)
            machine = session.machine
            machine.host_absent = True
            machine.power_key_released_at_ms = 0
            machine.note('hal_system_return_scratch')
            stops = machine.trace('app_show_splash')
            charge_frames = machine.trace('charge_art_draw')
            self.assertEqual('condition met', session.run_to_first_frame())
            self.assertEqual('condition met',
                             machine.run(until=lambda: 'hal_system_return_scratch' in machine.reached,
                                         until_ms=self.session_module.FRAME_LIMIT_MS))
            scanned = len(charge_frames)
            self.assertEqual('condition met',
                             machine.run(until=lambda: len(charge_frames) > scanned,
                                         until_ms=machine.milliseconds() + SCAN_SETTLE_MS))
            before = len(stops)
            frames = len(charge_frames)
            tap = machine.milliseconds() + TAP_DELAY_MS
            machine.power_key_pressed_at_ms = tap
            machine.power_key_released_at_ms = tap + TAP_MS
            machine.run(until_ms=tap + TAP_MS + TAP_SETTLE_MS)
            self.assertEqual(before + int(press), len(stops))
            if not press:
                self.assertGreater(len(charge_frames), frames)
            self.assert_healthy(session)

    def test_the_wireframe_start_shows_home_sooner_than_the_plain_splash(self):
        session = self.playback_rig().session.reboot()
        machine, panel = session.machine, session.panel
        splash = machine.trace('app_show_splash')
        frames = machine.trace('wire_boot_fade')
        changes = []

        def watch():
            if len(panel.windows) != len(changes):
                changes.append((machine.milliseconds(), hash(tuple(panel.frame[STATUS_PIXELS:]))))
            return False

        machine.run(until=watch, until_ms=HOME_SETTLED_MS)
        home = next(ms for ms, digest in changes if digest == changes[-1][1])
        print('\n[boot] splash %d ms, %d wireframe frames, home %d ms, %d ms after the splash began'
              % (splash[0], len(frames), home, home - splash[0]))
        self.assertGreaterEqual(len(frames), WIREFRAME_FRAMES_MINIMUM)
        self.assertLess(home - splash[0], PLAIN_SPLASH_MS)
        self.assert_healthy(session)


    def slow_start(self, machine, delay_ms, at='hal_system_settle_user_state'):
        delayed = []

        def delay():
            if not delayed:
                delayed.append(machine.milliseconds())
                machine.jump_cycles += delay_ms * machine.core_hz // 1000
                counted = machine.symbols['clock'] + CLOCK_MILLISECONDS_OFFSET
                now = struct.unpack('<I', machine.read_memory(counted, 4))[0]
                machine.uc.mem_write(counted, struct.pack('<I', now + delay_ms))
        machine.hook_symbol(at, delay)
        return delayed

    def charge_start(self, volume=None):
        session = self.session(volume=volume, vbus_at_start=True)
        machine = session.machine
        machine.host_absent = True
        machine.power_key_released_at_ms = 0
        return session, machine

    def test_a_slow_charge_start_draws_the_charge_screen_at_once(self):
        session, machine = self.charge_start()
        delayed = self.slow_start(machine, SLOW_CHARGE_START_MS)
        splash = machine.trace('app_show_splash')
        charge_frames = machine.trace('charge_art_draw')
        self.assertEqual('condition met',
                         machine.run(until=lambda: charge_frames,
                                     until_ms=SLOW_CHARGE_START_MS + START_LIGHT_LIMIT_MS))
        self.assertTrue(delayed)
        self.assertLess(charge_frames[0] - splash[0], CHARGE_FIRST_FRAME_MS)
        self.assertEqual('condition met',
                         machine.run(until=lambda: self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + CHARGE_FIRST_FRAME_MS))
        self.assert_healthy(session)

    def test_a_charge_start_slowed_after_charging_began_lights_the_charge_screen_at_once(self):
        session, machine = self.charge_start()
        delayed = self.slow_start(machine, SLOW_CHARGE_START_MS, 'app_show_splash')
        charge_frames = machine.trace('charge_art_draw')
        self.assertEqual('condition met',
                         machine.run(until=lambda: charge_frames,
                                     until_ms=SLOW_CHARGE_START_MS + START_LIGHT_LIMIT_MS))
        self.assertTrue(delayed)
        self.assertLess(charge_frames[0] - delayed[0], SLOW_CHARGE_START_MS + CHARGE_FIRST_FRAME_MS)
        self.assertEqual('condition met',
                         machine.run(until=lambda: self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + CHARGE_FIRST_FRAME_MS))
        self.assert_healthy(session)

    def test_a_slow_start_keeps_the_shortest_screen_timeout_from_the_first_frame(self):
        from echo_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file('settings.bin', settings_file(0, b7=0), directory=IDENTITY.data_directory)
        session = self.session(volume=volume)
        machine = session.machine
        delayed = self.slow_start(machine, SLOW_TIMEOUT_START_MS)
        self.assertEqual('condition met', session.run_to_first_frame())
        self.assertTrue(delayed)
        self.assertGreater(machine.milliseconds(), SLOW_TIMEOUT_START_MS)
        machine.run(until_ms=machine.milliseconds() + SHORTEST_TIMEOUT_MS // 2)
        self.assertTrue(self.backlight_lit(machine))
        self.assert_healthy(session)

    def test_holding_power_on_the_dark_charge_screen_plays_the_start_animation(self):
        session, machine = self.charge_start()
        charge_frames = machine.trace('charge_art_draw')
        frames = machine.trace('wire_boot_fade')
        self.assertEqual('condition met',
                         machine.run(until=lambda: charge_frames,
                                     until_ms=self.session_module.FRAME_LIMIT_MS))
        self.assertEqual('condition met',
                         machine.run(until=lambda: self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + CHARGE_DARK_LIMIT_MS))
        self.assertEqual('condition met',
                         machine.run(until=lambda: not self.backlight_lit(machine),
                                     until_ms=machine.milliseconds() + CHARGE_DARK_LIMIT_MS))
        self.assertEqual([], frames)
        pressed = machine.milliseconds() + TAP_DELAY_MS
        machine.hold_power(pressed, POWER_HOLD_MS)
        machine.run(until_ms=pressed + POWER_HOLD_MS + HOME_SETTLED_MS)
        self.assertTrue(self.backlight_lit(machine))
        self.assertGreaterEqual(len(frames), WIREFRAME_FRAMES_MINIMUM)
        self.assert_healthy(session)

if __name__ == '__main__':
    sys.exit(main(EchoImageTest))
