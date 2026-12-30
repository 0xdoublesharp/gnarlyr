import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (KEY_HOLD_MS, KEY_NEXT, POWER_HOLD_MS, PROJECT, PlayerImageHarness, IDENTITY, main,
                                settings_file)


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
STALE_ALBUMS = 4
STALE_SCAN_PATH = '/' + IDENTITY.data_directory + '/scan.bin'
SCAN_VERSION_AT = 16
SCAN_VERSION_BYTES = 16
OLDER_BUILD = b'an older build'
SCAN_BUILT_LIMIT_MS = 60000
SLOW_PASS_START_MS = 3500
SLOW_MUSIC_CHECK_MS = 3500
COVERS_IDLE_MS = 3000
PWM_DUTY = 0x08
STALE_RUN_MS = 16000
CHECKED_SWITCH_OFF_MS = 300
SWITCH_OFF_LIMIT_MS = 15000
SCAN_GUARD_SECTOR = 1
SCAN_GUARD_MAGIC = b'DSSG'
SCAN_GUARD_COVERS_BYTE = 7


def power_settings(press):
    return settings_file(0, b38=7, b51=0x10 if press else 0)


def cover_jpeg(seed):
    from PIL import Image
    image = Image.new('RGB', (64, 64), ((seed * 60) & 255, 90, 160))
    output = io.BytesIO()
    image.save(output, 'JPEG', quality=90)
    return output.getvalue()


def album_track(album, art):
    from player_emulator.music_library import id3_frame, syncsafe
    track = (PROJECT / 'tests' / 'fixtures' / 'mp3' / 'cbr_192_48k_stereo_bare.mp3').read_bytes()
    frames = [id3_frame('TIT2', b'\x00Song ' + album, 3), id3_frame('TPE1', b'\x00Artist ' + album, 3),
              id3_frame('TALB', b'\x00' + album, 3),
              id3_frame('APIC', b'\x00image/jpeg\x00\x03\x00' + art, 3)]
    body = b''.join(frames)
    return b'ID3\x03\x00\x00' + syncsafe(len(body)) + body + track


def albums_volume(settings=None):
    from player_emulator.fat_volume import Fat32Volume
    volume = Fat32Volume()
    volume.add_directory(IDENTITY.data_directory)
    if settings is not None:
        volume.add_file('settings.bin', settings, directory=IDENTITY.data_directory)
    volume.add_directory('Music')
    for index in range(STALE_ALBUMS):
        name = 'Album %d' % index
        volume.add_directory(name, 'Music')
        volume.add_file('Track.mp3', album_track(name.encode(), cover_jpeg(index)), directory='Music/' + name,
                        long_name=True)
    return volume


class PlayerImageTest(PlayerImageHarness):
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
        from player_emulator.fat_volume import Fat32Volume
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
        from player_emulator.fat_volume import Fat32Volume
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

    def scan_built(self, session):
        machine = session.machine
        version = self.build_tag().encode()

        def noted():
            stored = session.fat().read(STALE_SCAN_PATH)
            return stored is not None and version in stored[SCAN_VERSION_AT:SCAN_VERSION_AT + SCAN_VERSION_BYTES]

        while machine.milliseconds() < SCAN_BUILT_LIMIT_MS and not noted():
            machine.run(until_ms=machine.milliseconds() + 500)
        self.assertTrue(noted())

    def mark_scan_from_older_build(self, session):
        lba = session.file_sectors(STALE_SCAN_PATH)[0]
        sector = bytearray(session.disk.read(lba, 1))
        sector[SCAN_VERSION_AT:SCAN_VERSION_AT + SCAN_VERSION_BYTES] = OLDER_BUILD.ljust(SCAN_VERSION_BYTES, b'\0')
        session.disk.write(lba, bytes(sector))

    def library_built(self, settings=None):
        built = self.session(volume=albums_volume(settings))
        built.machine.answer_waits_for_key(4)
        self.scan_built(built)
        return built

    def duties(self, machine):
        return [value for _, offset, value, *_ in machine.pwm_log if offset == PWM_DUTY]

    def set_guard_covers_byte(self, session, value):
        lba = session.file_sectors(STALE_SCAN_PATH)[SCAN_GUARD_SECTOR]
        sector = bytearray(session.disk.read(lba, 1))
        self.assertEqual(sector[:4], SCAN_GUARD_MAGIC)
        sector[SCAN_GUARD_COVERS_BYTE] = value
        session.disk.write(lba, bytes(sector))

    def guard_covers_byte(self, session):
        sector = session.disk.read(session.file_sectors(STALE_SCAN_PATH)[SCAN_GUARD_SECTOR], 1)
        self.assertEqual(sector[:4], SCAN_GUARD_MAGIC)
        return sector[SCAN_GUARD_COVERS_BYTE]

    def test_a_cover_pass_stopped_by_a_key_does_not_repeat_the_music_check(self):
        built = self.library_built()
        self.mark_scan_from_older_build(built)
        stopped = built.reboot()
        machine = stopped.machine
        checks = machine.trace('music_walk_run')
        covers = machine.trace('hal_system_borrow_scratch')
        machine.hook_symbol('hal_system_borrow_scratch',
                            lambda: machine.press_key(KEY_NEXT, delay_ms=1, hold_ms=KEY_HOLD_MS))
        machine.run(until_ms=STALE_RUN_MS)
        self.assertTrue(checks and covers)
        self.assertNotEqual(0, self.guard_covers_byte(stopped))
        version = stopped.fat().read(STALE_SCAN_PATH)[SCAN_VERSION_AT:SCAN_VERSION_AT + SCAN_VERSION_BYTES]
        self.assertIn(self.build_tag().encode(), version)
        resumed = stopped.reboot()
        checks = resumed.machine.trace('music_walk_run')
        covers = resumed.machine.trace('hal_system_borrow_scratch')
        resumed.machine.run(until_ms=STALE_RUN_MS)
        self.assertEqual([], checks)
        self.assertTrue(covers)
        self.assertEqual(0, self.guard_covers_byte(resumed))
        self.assert_healthy(stopped)
        self.assert_healthy(resumed)

    def test_a_music_check_switched_off_before_the_cover_pass_is_not_repeated(self):
        built = self.library_built()
        self.mark_scan_from_older_build(built)
        self.set_guard_covers_byte(built, 0)
        checked = built.reboot()
        machine = checked.machine
        checks = machine.trace('music_walk_run')
        covers = machine.trace('hal_system_borrow_scratch')
        self.assertEqual('condition met', machine.run(until=lambda: checks, until_ms=STALE_RUN_MS))
        machine.run(until_ms=machine.milliseconds() + CHECKED_SWITCH_OFF_MS)
        machine.hold_power(machine.milliseconds(), POWER_HOLD_MS)
        reason = machine.run(until_ms=machine.milliseconds() + SWITCH_OFF_LIMIT_MS)
        while reason.startswith('firmware reached') and reason != 'firmware reached board_power_cut':
            machine.continue_past_stop()
            reason = machine.run(until_ms=machine.milliseconds() + SWITCH_OFF_LIMIT_MS)
        self.assertEqual('firmware reached board_power_cut', reason)
        self.assertEqual([], covers)
        self.assertNotEqual(0, self.guard_covers_byte(checked))
        resumed = checked.reboot()
        checks = resumed.machine.trace('music_walk_run')
        covers = resumed.machine.trace('hal_system_borrow_scratch')
        resumed.machine.run(until_ms=STALE_RUN_MS)
        self.assertEqual([], checks)
        self.assertTrue(covers)
        self.assertEqual(0, self.guard_covers_byte(resumed))
        self.assertEqual([], checked.machine.faults)
        self.assert_healthy(resumed)

    def test_a_slow_start_with_pending_covers_plays_the_start_before_the_cover_pass(self):
        built = self.library_built()
        self.set_guard_covers_byte(built, 1)
        session = built.reboot()
        machine = session.machine
        slowed = self.slow_start(machine, SLOW_PASS_START_MS)
        splash = machine.trace('app_show_splash')
        checks = machine.trace('music_walk_run')
        covers = machine.trace('hal_system_borrow_scratch')
        machine.run(until_ms=STALE_RUN_MS)
        self.assertTrue(slowed and splash and covers)
        self.assertEqual([], checks)
        self.assertGreaterEqual(covers[0] - splash[0], COVERS_IDLE_MS)
        self.assertTrue(self.backlight_lit(machine))
        self.assert_healthy(session)

    def test_a_slow_start_with_a_stale_music_record_lights_before_the_cover_pass(self):
        built = self.library_built()
        self.mark_scan_from_older_build(built)
        session = built.reboot()
        machine = session.machine
        slowed = self.slow_start(machine, SLOW_PASS_START_MS)
        checked = self.slow_start(machine, SLOW_MUSIC_CHECK_MS, 'music_walk_run')
        splash = machine.trace('app_show_splash')
        covers = []
        beats = []

        def duty_now():
            # Storage can service the watchdog before the first backlight write.
            duties = self.duties(machine)
            return duties[-1] if duties else None

        machine.hook_symbol('hal_system_borrow_scratch',
                            lambda: covers.append((machine.milliseconds(), duty_now())))
        machine.hook_symbol('hal_system_keep_alive',
                            lambda: beats.append((machine.milliseconds(), duty_now())))
        machine.run(until_ms=STALE_RUN_MS)
        self.assertTrue(slowed and checked and splash and covers)
        duties = self.duties(machine)
        started, duty = covers[0]
        walking = [seen for at, seen in beats if at >= checked[0] + SLOW_MUSIC_CHECK_MS]
        self.assertNotEqual(duties[0], duties[-1])
        self.assertEqual(walking[1], duties[-1])
        self.assertEqual(duty, duties[-1])
        self.assertGreaterEqual(started - checked[0], SLOW_MUSIC_CHECK_MS + COVERS_IDLE_MS)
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
    sys.exit(main(PlayerImageTest))
