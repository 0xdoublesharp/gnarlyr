import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    STARTUP_WORK_MS,
    PlayerImageHarness,
    main,
    BACKLIGHT_HZ,
    GPIO_DATA,
    IDENTITY,
    HEIGHT,
    KEY_HOLD_MS,
    KEY_NEXT,
    LOADER_FLAG_REGISTER,
    LOADER_FLAG_VALUE,
    LOADER_SELECT_REGISTER,
    LOADER_SELECT_VALUE,
    MADCTL_CHOICES,
    MADCTL_MIRROR_COLUMNS,
    MADCTL_MIRROR_ROWS,
    PWM_CONTROL,
    PWM_PERIOD,
    PWM_RUN,
    WIDTH,
    backlight_drive,
    expected_init,
    pin_ever_output,
    pin_high_index,
    settings_file,
    summary,
)


from player_emulator.devices import CMD_UPDATE_CLOCK_ONLY, MMC_CMD
from player_emulator.emmc import CRU_MMC_DIVIDERS, CRYSTAL_SOURCE
from player_emulator.fat_volume import Fat32Volume
from player_emulator.real_volume import real_volume


CLOCK_PROGRAM_REGISTERS = (0x00, 0x04, 0x08, 0x10)
CABLE_HOLD_MS = 2000


class PlayerImageTest(PlayerImageHarness):
    def test_normal_boot_initialises_the_panel_and_draws_the_first_frame(self):
        session = self.session()
        self.assertEqual(session.run_to_first_frame(), "condition met")
        fonts = Path(__file__).resolve().parents[3] / "src/fonts/fonts.c"
        bitmap = fonts.read_text().split("static const uint8_t INTER_REGULAR_16_BITMAP[] = {", 1)[1]
        expected = bytes.fromhex(" ".join(re.findall(r"0x(..)", bitmap.split("};", 1)[0])))
        address = session.machine.symbols["INTER_REGULAR_16_BITMAP"]
        self.assertEqual(bytes(session.machine.uc.mem_read(address, len(expected))), expected)
        panel = session.panel
        init = panel.init_commands()
        madctl = dict(init)[0x36][0]
        self.assertIn(madctl, MADCTL_CHOICES)
        self.assertEqual(init, expected_init(madctl))
        self.assertEqual(len(panel.sweeps), 2)
        clear, first = panel.sweeps
        self.assertEqual((clear.windows, clear.nonzero), ((HEIGHT + 3) // 4, 0))
        self.assertEqual(first.windows, 10)
        self.assertEqual(first.nonzero, WIDTH * HEIGHT)
        self.assertEqual(panel.painted_pixels(), WIDTH * HEIGHT)
        self.assert_windows_inside_panel(panel)
        self.assert_healthy(session)
        summary("first frame", session)

    def test_a_saved_portrait_turns_the_panel_before_the_first_frame(self):
        session = self.boot_saved_orientation(1)
        self.assert_turned_before_the_first_portrait_frame(
            session, lambda upright: upright ^ MADCTL_MIRROR_ROWS)
        summary("portrait", session)

    def test_a_saved_flipped_portrait_mirrors_the_other_axis(self):
        session = self.boot_saved_orientation(2)
        self.assert_turned_before_the_first_portrait_frame(
            session, lambda upright: upright ^ MADCTL_MIRROR_COLUMNS)

    def test_a_saved_flipped_landscape_turns_before_anything_is_lit(self):
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(3), directory=IDENTITY.data_directory)
        session = self.session(volume=volume)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        panel = session.panel
        landscape = dict(panel.init_commands())[0x36][0]
        turned = max(index for index, (command, _) in enumerate(panel.groups) if command == 0x36)
        self.assertEqual(panel.groups[turned][1], [landscape ^ MADCTL_MIRROR_ROWS ^ MADCTL_MIRROR_COLUMNS])
        drawn = sum(command == 0x2C for command, _ in panel.groups[:turned])
        self.assertEqual(sum(window.nonzero for window in panel.windows[:drawn]), 0)
        self.assertEqual(panel.out_of_range, 0)
        self.assert_healthy(session)

    def test_normal_boot_reaches_the_home_screen_using_only_the_user_volume(self):
        session = self.session()
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine = session.machine
        panel = session.panel
        self.assertEqual(len(panel.lit_sweeps()), 2)
        self.assertEqual(panel.painted_pixels(), WIDTH * HEIGHT)
        self.assertGreater(panel.colors(), 8)
        self.assert_windows_inside_panel(panel)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        self.assertFalse(machine.vbus)
        self.assertTrue(machine.watchdog_running)
        self.assertGreater(machine.watchdog_kicks, 0)
        self.assertGreater(len(session.card.reads), 0)
        summary("home screen", session)

    def storage_clock_session(self, card_type=2, emmc_error=None, sd_error=False):
        session = self.session(volume=Fat32Volume())
        session.card.card_type = card_type
        if emmc_error is not None:
            setattr(session.card, emmc_error, True)
        card = self.with_card().insert(session.machine)
        card.high_speed = True
        card.reject_high_speed_data = sd_error
        self.assertEqual(session.run_to_home_screen(), "condition met")
        return session

    def test_card_clocks_park_on_the_crystal_before_each_pll_transition(self):
        session = self.storage_clock_session()
        machine = session.machine
        sd, emmc = machine.sd_controller, machine.emmc_controller
        self.assertEqual((sd.card_hz(), emmc.card_hz()), (48000000, 48000000))
        write = machine.cru.write_word

        def watch_cru(offset, value):
            if offset in CLOCK_PROGRAM_REGISTERS:
                fields = machine.cru.regs[CRU_MMC_DIVIDERS]
                self.assertEqual(fields & 0x8080, 0x8080)
            if offset == CRU_MMC_DIVIDERS:
                if value & 0x009F0000:
                    self.assertFalse(sd.clock_enabled)
                if value & 0x9F000000:
                    self.assertFalse(emmc.clock_enabled)
            write(offset, value)

        machine.cru.write_word = watch_cru
        for pll_mhz, card_hz in ((200, 50000000), (96, 48000000), (24, 24000000), (200, 50000000)):
            self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", pll_mhz), 1)
            self.assertEqual((sd.card_hz(), emmc.card_hz()), (card_hz, card_hz))
            self.assertTrue(sd.clock_enabled and emmc.clock_enabled)
        self.assertEqual(sd.overspeed + emmc.overspeed, [])
        self.assert_healthy(session)

    def test_a_stuck_mmc_clock_update_aborts_the_pll_transition(self):
        session = self.storage_clock_session()
        machine = session.machine
        sd = machine.sd_controller
        execute = sd.execute

        def stuck_update(value):
            if value & CMD_UPDATE_CLOCK_ONLY:
                sd.regs[MMC_CMD] = value
            else:
                execute(value)

        sd.execute = stuck_update
        self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", 200), 0)
        self.assertEqual(machine.pll_hz(), 96000000)
        self.assertEqual(sd.card_hz(), 48000000)
        self.assert_healthy(session)

    def test_rejected_high_speed_negotiation_leaves_both_cards_at_24_mhz(self):
        for emmc_error in ("reject_high_speed", "reject_timing_status"):
            with self.subTest(emmc_error=emmc_error):
                session = self.storage_clock_session(emmc_error=emmc_error, sd_error=True)
                machine = session.machine
                self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", 200), 1)
                sd, emmc = machine.sd_controller, machine.emmc_controller
                self.assertEqual((sd.card_hz(), emmc.card_hz()), (24000000, 24000000))
                self.assertEqual(sd.card.switches, [0x00FFFFF1, 0x80FFFFF1])
                self.assertEqual(sd.overspeed + emmc.overspeed, [])
                self.assert_only_the_user_volume_changed(session)
                self.assert_healthy(session)

    def test_a_26_mhz_emmc_uses_the_200_mhz_pll_only(self):
        session = self.storage_clock_session(card_type=1)
        machine = session.machine
        emmc = machine.emmc_controller
        self.assertEqual(emmc.card_hz(), 24000000)
        self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", 200), 1)
        self.assertEqual(emmc.card_hz(), 25000000)
        self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", 96), 1)
        self.assertEqual(emmc.card_hz(), 24000000)
        self.assertEqual(machine.cru.regs[CRU_MMC_DIVIDERS] >> 8, CRYSTAL_SOURCE)
        self.assert_healthy(session)

    def test_warm_restart_sends_card_idle_commands_at_crystal_speed(self):
        session = self.storage_clock_session()
        machine = session.machine
        sd, emmc = machine.sd_controller, machine.emmc_controller
        self.assertEqual(self.call_firmware(machine, "hal_system_set_clock_mhz", 200), 1)
        idle_clocks = []

        def watch_idle(controller):
            command = controller.card.command

            def run(index, argument):
                if index == 0:
                    idle_clocks.append(controller.card_hz())
                return command(index, argument)

            controller.card.command = run

        watch_idle(sd)
        watch_idle(emmc)
        self.call_firmware(machine, "emmc_quiesce")
        self.call_firmware(machine, "sd_quiesce")
        self.assertEqual(idle_clocks, [24000000, 24000000])
        self.assert_healthy(session)

    def test_power_hold_comes_first_and_on_battery_the_usb_supply_pins_stay_low(self):
        session = self.session()
        session.run_to_home_screen()
        machine = session.machine
        self.assertIsNotNone(pin_high_index(machine, 2, 6))
        self.assertIsNone(pin_high_index(machine, 0, 14))
        self.assertIsNone(pin_high_index(machine, 2, 0))
        self.assertTrue(pin_ever_output(machine, 0, 14))
        self.assertTrue(pin_ever_output(machine, 2, 0))
        self.assertEqual(machine.gpio[2].regs[GPIO_DATA] >> 6 & 1, 1)
        self.assertEqual(machine.gpio[2].regs[4] >> 6 & 1, 1)
        self.assertEqual(self.usb_supply_pins(machine), (0, 0))
        self.assertFalse(pin_ever_output(machine, 2, 1))

    def test_started_by_the_cable_the_usb_supply_pins_go_high_after_the_power_hold(self):
        session = self.session_module.Session(self.image, self.elf, vbus_at_start=True,
                                              usb_overlay_elf=self.usb_overlay_elf,
                                              module_elfs=self.module_elfs)
        machine = session.machine
        self.assertEqual(session.run_to_first_frame(), "condition met")
        hold = pin_high_index(machine, 2, 6)
        charge = pin_high_index(machine, 0, 14)
        supply = pin_high_index(machine, 2, 0)
        self.assertIsNotNone(hold)
        self.assertIsNotNone(charge)
        self.assertIsNotNone(supply)
        self.assertLess(hold, charge)
        self.assertLess(hold, supply)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))

    def test_the_usb_supply_pins_follow_the_cable_and_a_waking_screen_leaves_them_alone(self):
        session = self.session()
        machine = session.machine
        session.run_to_home_screen()
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        self.assertEqual(self.usb_supply_pins(machine), (0, 0))
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assertEqual(self.run_until_supply(machine, (0, 0), CABLE_HOLD_MS + 500), "condition met")
        self.assertEqual(machine.usb_log, [])
        self.assert_healthy(session)

    def test_a_cable_dropout_shorter_than_the_hold_leaves_the_usb_supply_pins_on(self):
        session = self.session()
        machine = session.machine
        session.run_to_home_screen()
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        machine.vbus = True
        machine.run(until_ms=machine.milliseconds() + 200)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        machine.vbus = False
        changed = machine.run(until=lambda: self.usb_supply_pins(machine) != (1, 1),
                              until_ms=machine.milliseconds() + CABLE_HOLD_MS - 100)
        self.assertEqual(changed, "time limit")
        machine.vbus = True
        changed = machine.run(until=lambda: self.usb_supply_pins(machine) != (1, 1),
                              until_ms=machine.milliseconds() + 800)
        self.assertEqual(changed, "time limit")
        self.assert_healthy(session)

    def test_before_the_main_loop_core_1_is_parked_and_unused_clocks_are_stopped(self):
        session = self.session()
        machine = session.machine
        session.run_to_home_screen()
        parked = [("cru", 0xCC, 0x00040004), ("cru", 0xC8, 0x00070007), ("cru", 0xC4, 0x40004000),
                  ("cru", 0x8C, 0x03FF03FF), ("cru", 0x90, 0x1F0F1F0F), ("cru", 0x80, 0x00040004),
                  ("cru", 0xA4, 0x00040004), ("cru", 0x88, 0x00070007), ("cru", 0x84, 0xFCD0FCD0),
                  ("cru", 0xA0, 0x7FF27FF2), ("cru", 0xA4, 0x00020002), ("cru", 0x80, 0x1B201B20)]
        written = [entry for entry in machine.register_log if entry in parked]
        self.assertEqual(written[:len(parked)], parked)
        self.assert_healthy(session)

    def home_at_brightness(self, level):
        volume = real_volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b6=level), directory=IDENTITY.data_directory)
        session = self.session(volume=volume)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        return session

    def test_a_resting_screen_at_full_brightness_coasts_at_24_mhz_and_a_key_returns_to_96_mhz(self):
        session = self.home_at_brightness(10)
        machine = session.machine
        machine.run(until=lambda: machine.coast_log and machine.coast_log[-1][1] == 4,
                    until_ms=machine.milliseconds() + 5000)
        self.assertEqual(machine.coast_log[-1][1], 4)
        self.assertEqual(machine.core_hz, 24_000_000)
        coasting_since = machine.milliseconds()
        machine.run(until_ms=coasting_since + 1500)
        self.assertEqual(machine.milliseconds() - coasting_since, 1500)
        frames = len(machine.panel.groups)
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=KEY_HOLD_MS)
        machine.run(until=lambda: len(machine.panel.groups) > frames,
                    until_ms=machine.milliseconds() + 1000)
        self.assertGreater(len(machine.panel.groups), frames)
        self.assertEqual(machine.coast_log[-1][1], 1)
        self.assertEqual(machine.core_hz, 96_000_000)
        self.assert_healthy(session)

    def test_home_navigation_keeps_the_backlight_clock_steady_at_brightness_two(self):
        session = self.home_at_brightness(2)
        machine = session.machine
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        clock = machine.pclk_hz()
        coast = len(machine.coast_log)
        windows = len(machine.panel.groups)
        for _ in range(3):
            self.press(machine, KEY_NEXT)
        self.assertGreater(len(machine.panel.groups), windows)
        self.assertEqual(machine.coast_log[coast:], [])
        self.assertEqual(clock, 48_000_000)
        self.assertEqual(machine.pclk_hz(), clock)
        self.assert_healthy(session)

    def test_backlight_runs_at_25_to_26_khz_and_only_after_the_first_frame(self):
        session = self.session()
        session.run_to_home_screen()
        machine = session.machine
        periods = [(value, pclk) for _, offset, value, pclk, _ in machine.pwm_log
                   if offset == PWM_PERIOD]
        self.assertTrue(periods)
        for value, pclk in periods:
            self.assertLessEqual(BACKLIGHT_HZ, pclk // value)
            self.assertLessEqual(pclk // value, 26_100)
        self.assertIn(PWM_RUN, [value for _, offset, value, _, _ in machine.pwm_log
                                if offset == PWM_CONTROL])
        first_frame_marker = session.panel.lit_sweeps()[0].groups
        self.assertGreaterEqual(machine.pwm_log[0][4], first_frame_marker)
        backlight = pin_high_index(machine, 2, 4)
        self.assertGreaterEqual(machine.gpio_log[backlight][6], first_frame_marker)

    def test_starting_playback_at_brightness_one_keeps_the_backlight_pwm_running(self):
        from player_emulator.playback import ALBUM_COUNT, Rig
        volume = real_volume(playable=True, album_count=ALBUM_COUNT)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(0, b6=1), directory=IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf, volume=volume,
                  module_elfs=self.module_elfs)
        rig.open_songs()
        machine = rig.machine
        self.assertEqual(machine.pll_hz(), 96_000_000)
        period, on = backlight_drive(machine)
        self.assertEqual(on, period * 4 // 100)
        first = len(machine.pwm_log)
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual(machine.pll_hz(), 200_000_000)
        self.assertEqual(machine.pwm_log[first:], [])
        self.assert_healthy(rig.session)

    def test_loader_request_is_consumed_and_the_loader_reboot_is_reached(self):
        session = self.session(files=[("MASKROM.REQ", b"MASKROM REQ\n", None)])
        self.assertEqual(session.run_until_reset(), "system reset requested")
        machine = session.machine
        self.assert_healthy(session)
        self.assertEqual(session.read_file("MASKROM.REQ", 12), bytes(11) + b"\n")
        layout = session.layout
        volume = range(layout["volume_start"], layout["volume_start"] + layout["volume_sectors"])
        self.assertEqual([(lba, count) for _, lba, count in session.card.writes],
                         [(session.file_lba("MASKROM.REQ"), 1)])
        request = session.file_lba("MASKROM.REQ")
        self.assertIn(request, volume)
        written = next(i for i, access in enumerate(session.card.accesses) if access[0] == "W")
        self.assertTrue(any(access[0] == "R" and access[1] <= request < access[1] + access[2]
                            for access in session.card.accesses[written + 1:]))
        self.assertEqual(session.changed_sectors(), [session.file_lba("MASKROM.REQ")])
        flag = [(stamp, value) for stamp, value in machine.pmu_flag_writes
                if value == LOADER_FLAG_VALUE]
        self.assertEqual(len(flag), 1)
        self.assertEqual(machine.pmu.regs[LOADER_FLAG_REGISTER], LOADER_FLAG_VALUE & 0xFFFF)
        self.assertGreater(flag[0][0], session.card.writes[0][0])
        select = [value for _, offset, value in machine.grf_log if offset == LOADER_SELECT_REGISTER]
        self.assertEqual(select[-1], LOADER_SELECT_VALUE)
        self.assertEqual(machine.systick.vtor, 0)
        self.assertEqual(session.panel.lit_sweeps(), [])
        summary("loader request", session)

    def test_a_loader_request_with_other_text_is_left_alone(self):
        session = self.session(files=[("MASKROM.REQ", b"MASKROM RES\n", None)])
        self.assertEqual(session.run_to_first_frame(), "condition met")
        self.assertIsNone(session.machine.reset_requested)
        self.assertEqual(session.machine.pmu_flag_writes, [])
        self.assertEqual(session.read_file("MASKROM.REQ", 12), b"MASKROM RES\n")
        self.assert_only_the_user_volume_changed(session)

    def test_systick_pends_its_interrupt_when_the_counter_reaches_zero(self):
        from player_emulator import devices

        class Clock:
            now = 0

            def cycles(self):
                return self.now

            def poll_jump(self, cycles):
                pass

        clock = Clock()
        systick = devices.Systick(clock)
        systick.write_word(devices.SYSTICK_RELOAD, 99)
        systick.write_word(devices.SYSTICK_CTRL, 1 | devices.SYSTICK_TICKINT)
        readings = []
        for clock.now in (0, 98, 99, 100):
            pending = systick.read_word(devices.SCB_ICSR) == devices.ICSR_PENDSTSET
            readings.append((systick.read_word(devices.SYSTICK_CURRENT), pending))
        self.assertEqual(readings, [(99, False), (1, False), (0, True), (99, True)])
        systick.write_word(devices.SCB_ICSR, devices.ICSR_PENDSTCLR)
        self.assertFalse(systick.pending())

    def test_a_masked_clock_read_never_lets_a_second_tick_pass_undelivered(self):
        from unicorn.arm_const import UC_ARM_REG_PRIMASK
        from player_emulator import devices

        machine = self.session().machine
        systick = machine.systick
        systick.write_word(devices.SYSTICK_RELOAD, 999)
        systick.write_word(devices.SYSTICK_CTRL, 1 | devices.SYSTICK_TICKINT)
        machine.uc.reg_write(UC_ARM_REG_PRIMASK, 1)
        for _ in range(100):
            systick.read_word(devices.SYSTICK_CURRENT)
        self.assertEqual(systick.wraps() - systick.delivered_wraps, 1)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
