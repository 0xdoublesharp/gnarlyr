import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import LEAVE_HOLD_MS, PlayerImageHarness, english, main, string_id
from player_emulator.usb_storage_host import phase_summary

CARD_LUN = 1
SECTOR = 512
COMMAND_SECTORS = 256
COMMANDS = int(os.environ.get("ECHO_THROUGHPUT_COMMANDS", "4"))
FIRST_LBA = 8192
SETTLE_MS = 300
CONFIGURE_LIMIT_MS = 2000
INT_DATA_CRC = 1 << 7
FULL_SPEED_PACKET = 64
HOST_MB_PER_S = 40
INSTANT_HOST_MB_PER_S = 400
INSTANT_CARD = {"WRITE_COMMAND_US": 20, "WRITE_BLOCK_US": 0, "READ_COMMAND_US": 20,
                "READ_EXTRA_BLOCK_US": 0}
FULL_SPEED_BYTES = 16 * 1024
FAILING_WORD = 3000
CRU_MMC_DIVIDERS = 0x30
SD_FIELD = 0x00FF
EMMC_FIELD = 0xFF00
SD_CRYSTAL = 0x0080
EMMC_CRYSTAL = 0x8000
PLL_DIVIDERS = {96000000: 1, 200000000: 3}
CARD_TYPE_52_MHZ = 0x03
SWITCH_HIGH_SPEED_TIMING = 0x03B90100
LEAVE_LIMIT_MS = 5000
RECONNECT_LIMIT_MS = 500
PARTIAL_SECTORS = 40
CARD_PAUSE_MS = 300
CMD_UPDATE_CLOCK_ONLY = 1 << 21
STALL_MS = 5000
STALL_LIMIT_MS = STALL_MS + 1000
GONE_MS = 500
WRITE_QUIET_MS = 3000
LEAVE_WAIT_MS = 15000
LEAVE_AT_ONCE_MS = 1000 + 600
LEAVE_FORCE_MS = 3000
# Cover a complete 500 ms meter period even at high-speed card rates.
LCD_PUSH_COMMANDS = 32
LCD_PUSH_NS_PER_PIXEL = 180
WARNINGS = ("STR_USB_UNPLUGGED_HINT", "STR_USB_STOPPED_HINT")


class PlayerImageTest(PlayerImageHarness):
    def storage_host(self, fast=False, packet=SECTOR, rate=HOST_MB_PER_S, volume=None):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.usb_storage_host import ScsiHost, StorageHost
        session = self.session(vbus=True, volume=Fat32Volume())
        machine = session.machine
        machine.pace_storage()
        disk = SparseDisk(1024 * 1024)
        (volume or Fat32Volume(fsinfo=True)).write_to(disk, 0)
        card = SdCard(disk, machine)
        card.high_speed = fast
        session.card.card_type = CARD_TYPE_52_MHZ if fast else 0
        machine.card_present = True
        machine.sd_controller.card = card
        machine.host_stays = True
        host = StorageHost(machine, packet, rate)
        machine.usb.host = host
        machine.note("usb_activity_start")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured,
                                     until_ms=machine.milliseconds() + CONFIGURE_LIMIT_MS),
                         "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        machine.run(until_ms=machine.milliseconds() + SETTLE_MS)
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(CARD_LUN))
        return session, machine, card, disk, host, scsi

    def internal_clock(self, machine):
        return EMMC_CRYSTAL if self.board.sd_nand else PLL_DIVIDERS[machine.pll_hz()] << 8

    def pattern(self, index):
        data = bytearray((index * 7 + offset * 13) & 0xFF for offset in range(COMMAND_SECTORS * SECTOR))
        for offset in range(0, len(data), FULL_SPEED_PACKET):
            struct.pack_into("<II", data, offset, index, offset)
        return bytes(data)

    def clock_fields(self, machine):
        value = machine.cru.regs.get(CRU_MMC_DIVIDERS, 0)
        return value & SD_FIELD, value & EMMC_FIELD

    def measure(self, fast, label=None, rate=HOST_MB_PER_S):
        label = label or (" at high speed" if fast else "")
        session, machine, card, disk, host, scsi = self.storage_host(fast, rate=rate)
        written = [self.pattern(index) for index in range(COMMANDS)]
        writes_before = len(card.writes)
        host.events.clear()
        draws = machine.trace("app_show_usb_area")
        start = machine.microseconds()
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            self.assertEqual(scsi.write(CARD_LUN, lba, data), (0, 0))
        write_us = machine.microseconds() - start
        write_phases = phase_summary(host.events)
        write_draws = len(draws)
        host.events.clear()
        card_writes = card.writes[writes_before:]
        reads_before = len(card.reads)
        start = machine.microseconds()
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            read, status = scsi.read(CARD_LUN, lba, COMMAND_SECTORS)
            self.assertEqual(status, (0, 0))
            self.assertEqual(read, data)
        read_us = machine.microseconds() - start
        read_phases = phase_summary(host.events)
        card_reads = [count for _, _, count in card.reads[reads_before:]]
        total = COMMANDS * COMMAND_SECTORS * SECTOR
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            self.assertEqual(disk.read(lba, COMMAND_SECTORS), data)
        sd = machine.sd_controller
        print(f"\n[usb clocks] {self.board.name} CPU {machine.core_hz}, SD {sd.card_hz()} Hz")
        if rate != INSTANT_HOST_MB_PER_S:
            for elapsed in (write_us, read_us):
                self.assertLessEqual(total / elapsed, min(rate, sd.card_hz() / 2e6))
            self.assertEqual(sd.overspeed, [])
        print("\n[usb throughput%s] card write %.2f MB/s, read %.2f MB/s over %d KiB; "
              "%d card write commands for %d WRITE(10)s, OUT armed for %s packets"
              % (label, total / write_us, total / read_us, total // 1024,
                 len(card_writes), COMMANDS, sorted(set(host.armed_packets))))
        print("[usb screen%s] %.0f screen updates a second while writing"
              % (label, write_draws * 1000000 / write_us))
        for name, phases in (("write", write_phases), ("read", read_phases)):
            print("[usb phases%s] %s: CBW to first data %.0f us, data %.0f us, last data to CSW "
                  "%.0f us, CSW to next CBW %.0f us (longest %.0f us), longest packet gap %.0f us"
                  % (label, name, phases["to_data_us"], phases["data_us"],
                     phases["to_status_us"], phases["next_command_us"], phases["longest_gap_us"],
                     phases["longest_packet_gap_us"]))
        self.assertEqual([count for _, _, count in card_writes], [COMMAND_SECTORS] * COMMANDS)
        self.assertEqual(card_reads, [COMMAND_SECTORS] * COMMANDS)
        self.assertEqual(max(host.in_sizes), 3 * SECTOR)
        self.assertEqual(host.faults, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assert_healthy(session)
        return session, machine, card

    def test_with_an_instant_card_the_firmware_sets_the_pace(self):
        from player_emulator import emmc
        saved = {name: getattr(emmc, name) for name in INSTANT_CARD}
        for name, value in INSTANT_CARD.items():
            setattr(emmc, name, value)
        try:
            self.measure(fast=True, label=" with an instant card", rate=INSTANT_HOST_MB_PER_S)
        finally:
            for name, value in saved.items():
                setattr(emmc, name, value)

    def test_card_writes_stream_one_command_each_and_read_back_intact(self):
        session, machine, card = self.measure(fast=False)
        self.assertEqual(self.clock_fields(machine), (SD_CRYSTAL, EMMC_CRYSTAL))
        self.assertNotIn(SWITCH_HIGH_SPEED_TIMING,
                         [argument for _, index, argument in session.card.commands if index == 6])

    def test_both_cards_use_the_pll_during_the_session_and_return_to_the_crystal(self):
        session, machine, card = self.measure(fast=True)
        self.assertEqual(machine.core_hz, 200000000)
        divider = PLL_DIVIDERS[machine.pll_hz()]
        self.assertEqual(self.clock_fields(machine), (divider, self.internal_clock(machine)))
        self.assertEqual(machine.sd_controller.card_hz(), machine.pll_hz() // (divider + 1))
        self.assertEqual(machine.emmc_controller.card_hz(),
                         24000000 if self.board.sd_nand else machine.sd_controller.card_hz())
        self.assertEqual(card.switches, [0x00FFFFF1, 0x80FFFFF1])
        self.assertEqual(not self.board.sd_nand,
                         sum(index == 6 and argument == SWITCH_HIGH_SPEED_TIMING
                             for _, index, argument in session.card.commands))
        machine.note("usb_session_stop_listening")
        machine.host_stays = False
        machine.vbus = False
        self.assertEqual(machine.run(until=lambda: "usb_session_stop_listening" in machine.reached,
                                     until_ms=machine.milliseconds() + LEAVE_LIMIT_MS),
                         "condition met")
        self.assertEqual(self.clock_fields(machine), (SD_CRYSTAL, EMMC_CRYSTAL))

    def leave_storage(self, machine, scsi, stop=True):
        if stop:
            machine.stop_at("app_start_after_storage")
        self.assertEqual(scsi.eject(CARD_LUN), (0, 0))
        self.assertTrue(scsi.until_ready(0))
        self.assertEqual(scsi.eject(0), (0, 0))
        if stop:
            self.assertEqual(machine.run(until_ms=machine.milliseconds() + LEAVE_LIMIT_MS),
                             "reached app_start_after_storage")

    def notices_on_leaving(self, machine, scsi):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        notices = []
        machine.hook_symbol("app_show_notice", lambda: notices.append(
            tuple(machine.read_cstring(machine.reg(register)).decode()
                  for register in (UC_ARM_REG_R0, UC_ARM_REG_R1))))
        machine.stub_symbol("board_wait_for_key", lambda m: None)
        self.leave_storage(machine, scsi)
        return notices

    def test_a_session_whose_writes_all_succeed_ends_without_a_warning(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(1)), (0, 0))
        self.assertEqual(self.notices_on_leaving(machine, scsi), [])
        self.assert_healthy(session)

    def clocked_calls(self, machine, card, name):
        from types import SimpleNamespace
        from player_emulator.bench import Calls

        class ClockedCalls(Calls):
            def entered(self):
                super().entered()
                self.open[-1].update(entry_hz=machine.core_hz, read_hz=[])

            def returned(self, back):
                before = len(self.records)
                super().returned(back)
                if len(self.records) > before:
                    self.records[-1]["exit_hz"] = machine.core_hz

        calls = ClockedCalls(SimpleNamespace(machine=machine, card=card), name)
        if not calls.present:
            machine.hook_symbol(name, calls.entered)
        return calls

    def clocked_scan(self, machine, card):
        scans = self.clocked_calls(machine, card, "music_walk_run")
        read_blocks = card.read_blocks

        def clocked_read(index, argument, count):
            if scans.open:
                scans.open[-1]["read_hz"].append(machine.core_hz)
            return read_blocks(index, argument, count)

        card.read_blocks = clocked_read
        return scans.records

    def test_checking_music_on_sd_after_usb(self):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume(fsinfo=True)
        folders = 128
        for index in range(folders):
            name = f"ALB{index:05d}"
            volume.add_directory(name)
            volume.add_file("SONG.MP3", data=bytes(SECTOR), directory=name)
        session, machine, card, disk, host, scsi = self.storage_host(fast=True, volume=volume)
        self.assertEqual(scsi.write(CARD_LUN, 1, disk.read(1, 1)), (0, 0))
        self.leave_storage(machine, scsi, stop=False)
        walks = self.clocked_calls(machine, card, "walk_music")
        scans = self.clocked_scan(machine, card)
        machine.answer_waits_for_key(2)
        self.assertEqual(machine.run(until=lambda: bool(walks.records),
                                     until_ms=machine.milliseconds() + LEAVE_LIMIT_MS), "condition met")
        walk = walks.records[0]
        print(f"\n[SD music] {folders} folders, {walk['read_commands']} reads, "
              f"{walk['read_sectors']} sectors, {walk['end_us'] - walk['start_us']} us")
        self.assertGreaterEqual(walk["read_commands"], folders)
        self.assertEqual(walk["entry_hz"], 96000000)
        self.assertEqual(len(scans), 1)
        self.assertEqual(scans[0]["entry_hz"], 200000000)
        self.assertGreaterEqual(len(scans[0]["read_hz"]), folders)
        self.assertEqual(set(scans[0]["read_hz"]), {200000000})
        self.assertEqual(scans[0]["exit_hz"], 200000000)
        self.assertEqual(walk["exit_hz"], walk["entry_hz"])
        self.assertEqual(machine.sd_controller.overspeed, [])
        self.assert_healthy(session)

    def test_fast_card_keeps_its_rate_for_local_io_after_usb(self):
        from player_emulator.machine import PAGE, TRAMPOLINE
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        data = self.pattern(9)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, data), (0, 0))
        self.leave_storage(machine, scsi)
        self.assertEqual(machine.core_hz, 96000000)
        scratch = TRAMPOLINE + PAGE
        machine.uc.mem_map(scratch, PAGE)
        start = machine.microseconds()
        for offset in range(0, len(data), PAGE):
            lba = FIRST_LBA + offset // SECTOR
            self.assertEqual(self.call_firmware(machine, "sd_read", 0, lba, PAGE // SECTOR, scratch), 1)
            self.assertEqual(machine.read_memory(scratch, PAGE), data[offset:offset + PAGE])
        read = machine.microseconds()
        for offset in range(0, len(data), PAGE):
            lba = FIRST_LBA + COMMAND_SECTORS + offset // SECTOR
            machine.uc.mem_write(scratch, data[offset:offset + PAGE])
            self.assertEqual(self.call_firmware(machine, "sd_write", 0, lba, PAGE // SECTOR, scratch), 1)
        elapsed = machine.microseconds() - read
        print(f"\n[local SD after USB] {machine.sd_controller.card_hz()} Hz, "
              f"write {len(data) / elapsed:.3f}, read {len(data) / (read - start):.3f} MB/s")
        self.assertEqual(disk.read(FIRST_LBA + COMMAND_SECTORS, COMMAND_SECTORS), data)
        self.assertEqual(machine.sd_controller.overspeed, [])
        self.assert_healthy(session)
        self.assertEqual(self.clock_fields(machine)[0], PLL_DIVIDERS[machine.pll_hz()])
        self.assertEqual(self.clock_fields(machine)[1], self.internal_clock(machine))
        self.assertEqual(machine.emmc_controller.card_hz(),
                         24000000 if self.board.sd_nand else
                         machine.pll_hz() // (PLL_DIVIDERS[machine.pll_hz()] + 1))

    def test_screen_updates_during_usb_transfers_keep_servicing_usb_without_dma_fallbacks(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        if self.board.panel_bus == "vop":
            machine.dmac.model_push_time(LCD_PUSH_NS_PER_PIXEL)
        written = [self.pattern(index) for index in range(LCD_PUSH_COMMANDS)]
        pushed_before = machine.dmac.pushed_pixels
        draws = machine.trace("app_show_usb_area")
        host.events.clear()
        start = machine.microseconds()
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            self.assertEqual(scsi.write(CARD_LUN, lba, data), (0, 0))
        write_us = machine.microseconds() - start
        write_phases = phase_summary(host.events)
        host.events.clear()
        start = machine.microseconds()
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            read, status = scsi.read(CARD_LUN, lba, COMMAND_SECTORS)
            self.assertEqual(status, (0, 0))
            self.assertEqual(read, data)
        read_us = machine.microseconds() - start
        read_phases = phase_summary(host.events)
        for index, data in enumerate(written):
            lba = FIRST_LBA + index * COMMAND_SECTORS
            self.assertEqual(disk.read(lba, COMMAND_SECTORS), data)
        total = LCD_PUSH_COMMANDS * COMMAND_SECTORS * SECTOR
        longest_gap = max(write_phases["longest_packet_gap_us"],
                          read_phases["longest_packet_gap_us"])
        print(f"\n[usb lcd push] {len(draws)} screen updates in {(write_us + read_us) / 1000:.1f} ms, "
              f"{machine.dmac.pushed_pixels - pushed_before} DMA pixels, "
              f"write {total / write_us:.2f} MB/s, read {total / read_us:.2f} MB/s, "
              f"longest packet gap {longest_gap:.0f} us")
        self.assertGreater(len(draws), 0)
        if self.board.panel_bus == "vop":
            self.assertGreater(machine.dmac.pushed_pixels, pushed_before)
        if "board_panel_push_fallbacks" in machine.symbols:
            self.assertEqual(self.call_firmware(machine, "board_panel_push_fallbacks"), 0)
        if "push_failed" in machine.symbols:
            self.assertEqual(machine.read_memory(machine.symbols["push_failed"], 1)[0], 0)
        self.assertEqual(host.faults, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assert_healthy(session)

    def test_a_card_write_error_reaches_the_host_and_drops_the_card_to_the_crystal(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        self.assertEqual(self.clock_fields(machine)[0], PLL_DIVIDERS[machine.pll_hz()])
        controller = machine.sd_controller
        accept = controller.accept_word
        state = {"words": 0}

        def failing_word(value):
            accept(value)
            state["words"] += 1
            if state["words"] == FAILING_WORD:
                controller.raise_status(INT_DATA_CRC)

        controller.accept_word = failing_word
        status, residue = scsi.write(CARD_LUN, FIRST_LBA, self.pattern(0))
        self.assertEqual((status, residue), (1, COMMAND_SECTORS * SECTOR))
        controller.accept_word = accept
        sense, status = scsi.request_sense(CARD_LUN)
        self.assertEqual(status, (0, 0))
        self.assertEqual((sense[2], sense[12]), (0x03, 0x0C))
        self.assertEqual(self.clock_fields(machine), (SD_CRYSTAL, self.internal_clock(machine)))
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(1)), (0, 0))
        self.assertEqual(disk.read(FIRST_LBA, COMMAND_SECTORS), self.pattern(1))
        self.assertEqual(self.notices_on_leaving(machine, scsi),
                         [(english("STR_USB_WRITE_ERRORS"), english("STR_USB_WRITE_ERRORS_HINT"))])
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        self.assert_healthy(session)

    def interrupt_a_write(self, machine, controller, host, scsi, sectors=PARTIAL_SECTORS):
        from player_emulator.usb_storage_host import command_block, rw10
        scsi.tag += 1
        length = COMMAND_SECTORS * SECTOR
        host.send(command_block(scsi.tag, length, False, CARD_LUN,
                                rw10(0x2A, FIRST_LBA, COMMAND_SECTORS)))
        host.send(self.pattern(0)[:sectors * SECTOR])
        machine.run(until=lambda: controller.write_target and
                    len(controller.write_words) > SECTOR // 4 * 4,
                    until_ms=machine.milliseconds() + SETTLE_MS)
        self.assertIsNotNone(controller.write_target)

    def reconnect(self, machine, host):
        for queue in (host.out_queue, host.rx, host.reading, host.tx, host.armed_packets):
            queue.clear()
        host.in_bytes.clear()
        host.out_due_us = None
        deadline = machine.milliseconds() + RECONNECT_LIMIT_MS
        machine.usb_reset_ack = False
        machine.usb.raise_reset()
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack, until_ms=deadline),
                         "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured, until_ms=deadline), "condition met")

    def assert_drives_work(self, disk, scsi):
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertTrue(scsi.until_ready(0))
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(1)), (0, 0))
        self.assertEqual(scsi.read(CARD_LUN, FIRST_LBA, COMMAND_SECTORS), (self.pattern(1), (0, 0)))
        self.assertEqual(disk.read(FIRST_LBA, COMMAND_SECTORS), self.pattern(1))
        self.assertEqual(scsi.read(0, 0, 1)[1], (0, 0))

    def test_a_usb_reset_while_the_card_waits_for_data_leaves_both_drives_working(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        controller = machine.sd_controller
        execute, clear_fifo = controller.execute, controller.clear_fifo
        write_word = controller.write_word
        state = {"starved": False}

        def starved_execute(value):
            if state["starved"] and not value & CMD_UPDATE_CLOCK_ONLY:
                return
            execute(value)

        def reset_word(offset, value):
            if offset == 0 and value & 1:
                state["starved"] = False
            write_word(offset, value)

        def keep_fifo():
            if not state["starved"]:
                clear_fifo()

        controller.execute, controller.write_word = starved_execute, reset_word
        controller.clear_fifo = keep_fifo
        self.interrupt_a_write(machine, controller, host, scsi)
        state["starved"] = True
        controller.transfer.advance = lambda now, limit: None
        self.reconnect(machine, host)
        self.assertFalse(state["starved"])
        self.assert_drives_work(disk, scsi)
        self.assert_healthy(session)

    def test_a_usb_reset_while_the_card_is_busy_leaves_both_drives_working(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        controller = machine.sd_controller
        self.interrupt_a_write(machine, controller, host, scsi)
        execute = controller.execute

        def busy_after_stop(value):
            execute(value)
            if value & 0x3F == 12:
                controller.hold_busy(CARD_PAUSE_MS * 1000)

        controller.execute = busy_after_stop
        self.reconnect(machine, host)
        controller.execute = execute
        self.assert_drives_work(disk, scsi)
        self.assert_healthy(session)

    def test_card_removed_during_unplug_warning_stays_on_the_crystal(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(6)), (0, 0))
        machine.stub_symbol("board_wait_for_key", lambda m: setattr(m, "card_present", False))
        machine.stop_at("usb_session_storage_changed")
        machine.host_stays = False
        machine.vbus = False
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + LEAVE_LIMIT_MS),
                         "reached usb_session_storage_changed")
        self.assertFalse(machine.card_present)
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        self.assert_healthy(session)

    def test_crystal_demoted_card_stays_on_the_crystal_across_usb(self):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.usb_storage_host import ScsiHost, StorageHost
        session = self.session(vbus=False, volume=Fat32Volume())
        machine = session.machine
        volume = Fat32Volume(fsinfo=True)
        volume.add_directory("ALB00000")
        volume.add_file("SONG.MP3", data=bytes(SECTOR), directory="ALB00000")
        disk = SparseDisk(1024 * 1024)
        volume.write_to(disk, 0)
        card = SdCard(disk, machine)
        card.high_speed = True
        session.card.card_type = CARD_TYPE_52_MHZ
        machine.card_present = True
        machine.sd_controller.card = card
        self.assertEqual(session.run_to_home_screen(), "condition met")
        stopped = [False]

        def at_step():
            if not stopped[0]:
                stopped[0] = True
                machine.stop("reached app_step")

        machine.hook_symbol("app_step", at_step)
        self.assertEqual(machine.run(until_ms=machine.milliseconds() + 1000), "reached app_step")
        self.assertEqual(self.clock_fields(machine)[0], PLL_DIVIDERS[machine.pll_hz()])
        machine.sd_controller.inject_fifo_read_error(10, INT_DATA_CRC)
        self.call_firmware(machine, "walk_music", 0xFFFFFFFF)
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        self.call_firmware(machine, "hal_system_set_usb_answer", 1)
        machine.pace_storage()
        machine.host_stays = True
        host = StorageHost(machine, SECTOR, HOST_MB_PER_S)
        machine.usb.host = host
        machine.note("usb_activity_start")
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=machine.milliseconds() + 4000), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured,
                                     until_ms=machine.milliseconds() + CONFIGURE_LIMIT_MS),
                         "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=machine.milliseconds() + 4000), "condition met")
        machine.run(until_ms=machine.milliseconds() + SETTLE_MS)
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        data = self.pattern(7)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, data), (0, 0))
        self.leave_storage(machine, scsi)
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        self.assertEqual(disk.read(FIRST_LBA, COMMAND_SECTORS), data)
        self.assert_healthy(session)

    def test_a_card_read_error_at_speed_fails_that_read_and_the_repeat_reads_at_the_crystal(self):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        data = self.pattern(2)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, data), (0, 0))
        machine.sd_controller.inject_fifo_read_error(FAILING_WORD, INT_DATA_CRC)
        _, status = scsi.read(CARD_LUN, FIRST_LBA, COMMAND_SECTORS)
        self.assertEqual(status, (1, COMMAND_SECTORS * SECTOR))
        sense, _ = scsi.request_sense(CARD_LUN)
        self.assertEqual((sense[2], sense[12]), (0x03, 0x11))
        self.assertEqual(self.clock_fields(machine)[0], SD_CRYSTAL)
        read, status = scsi.read(CARD_LUN, FIRST_LBA, COMMAND_SECTORS)
        self.assertEqual((read, status), (data, (0, 0)))
        self.assert_healthy(session)

    def test_at_full_speed_streamed_transfers_keep_to_the_cores_packet_limit(self):
        session, machine, card, disk, host, scsi = self.storage_host(packet=FULL_SPEED_PACKET)
        data = self.pattern(3)[:FULL_SPEED_BYTES]
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, data), (0, 0))
        read, status = scsi.read(CARD_LUN, FIRST_LBA, FULL_SPEED_BYTES // SECTOR)
        self.assertEqual((read, status), (data, (0, 0)))
        self.assertEqual(host.faults, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assertEqual(max(host.armed_packets), 15)
        self.assertEqual(max(host.in_sizes), 15 * FULL_SPEED_PACKET)
        self.assert_healthy(session)

    def test_hot_inserting_sd_card_during_usb_storage_keeps_polling_usb(self):
        from player_emulator.emmc import SdCard, SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.usb_storage_host import ScsiHost, StorageHost
        session = self.session(vbus=True, volume=Fat32Volume())
        machine = session.machine
        machine.pace_storage()
        disk = SparseDisk(1024 * 1024)
        Fat32Volume(fsinfo=True).write_to(disk, 0)
        card = SdCard(disk, machine)
        card.high_speed = True
        machine.card_present = False
        machine.sd_controller.card = card
        machine.host_stays = True
        host = StorageHost(machine, SECTOR, HOST_MB_PER_S)
        machine.usb.host = host
        machine.note("usb_activity_start")
        session.run_to_first_frame()
        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=host.configured,
                                     until_ms=machine.milliseconds() + CONFIGURE_LIMIT_MS),
                         "condition met")
        self.assertEqual(machine.run(until=lambda: "usb_activity_start" in machine.reached,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        scsi = ScsiHost(machine, host)
        self.assertTrue(scsi.until_ready(0))
        self.assertEqual(scsi.test_unit_ready(CARD_LUN)[0], 1)
        sd_active = [False]
        polls_during_sd = [0]
        from unicorn.arm_const import UC_ARM_REG_LR
        returns = set()

        def leave_sd():
            sd_active[0] = False

        def enter_sd():
            sd_active[0] = True
            address = machine.reg(UC_ARM_REG_LR) & ~1
            if address not in returns:
                returns.add(address)
                machine.add_address_hook(address, leave_sd)

        def note_poll():
            if sd_active[0]:
                polls_during_sd[0] += 1

        machine.hook_symbol("sd_start", enter_sd)
        machine.hook_symbol("usb_poll", note_poll)
        machine.card_present = True
        machine.run(until_ms=machine.milliseconds() + 400)
        self.assertTrue(scsi.until_ready(CARD_LUN))
        self.assertGreater(polls_during_sd[0], 0)
        data = self.pattern(5)
        started = machine.microseconds()
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, data), (0, 0))
        written = machine.microseconds()
        self.assertEqual(scsi.read(CARD_LUN, FIRST_LBA, COMMAND_SECTORS), (data, (0, 0)))
        elapsed = machine.microseconds() - written
        print(f"\n[hot insert] {machine.sd_controller.card_hz()} Hz, "
              f"write {len(data) / (written - started):.3f}, read {len(data) / elapsed:.3f} MB/s")
        self.assertEqual(self.clock_fields(machine)[0], PLL_DIVIDERS[machine.pll_hz()])
        self.assertEqual(machine.sd_controller.overspeed, [])
        self.assertEqual(host.faults, [])
        self.assertEqual(host.bad_disables, 0)
        self.assertEqual(host.unflushed_fifo_uses, 0)
        self.assertEqual(host.unflushed_tx_disables, 0)
        self.assert_healthy(session)

    def reconnects_after_silence(self, send):
        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(0)), (0, 0))
        connects = []
        connected = machine.usb_connected

        def record_connect():
            connects.append(machine.milliseconds())
            connected()

        machine.usb_connected = record_connect
        machine.run(until_ms=machine.milliseconds() + 2 * STALL_LIMIT_MS)
        self.assertEqual(connects, [])
        send(host, scsi)
        silent_ms = machine.milliseconds()
        machine.run(until=lambda: connects, until_ms=silent_ms + STALL_LIMIT_MS)
        self.assertTrue(connects, "the player kept waiting for a silent computer")
        self.assertGreaterEqual(connects[0] - silent_ms, STALL_MS)
        host.silent = False
        self.reconnect(machine, host)
        self.assert_drives_work(disk, scsi)
        self.assertEqual(len(connects), 1)
        self.assert_healthy(session)

    def test_a_computer_that_never_collects_a_finished_write_gets_a_new_connection(self):
        from player_emulator.usb_storage_host import command_block, rw10

        def write_without_an_answer(host, scsi):
            scsi.tag += 1
            data = self.pattern(1)
            host.send(command_block(scsi.tag, len(data), False, CARD_LUN,
                                    rw10(0x2A, FIRST_LBA, COMMAND_SECTORS)))
            host.send(data)
            machine = host.machine
            machine.run(until=lambda: not host.out_queue and host.tx,
                        until_ms=machine.milliseconds() + SETTLE_MS)
            host.silent = True

        self.reconnects_after_silence(write_without_an_answer)

    def test_a_computer_that_stops_in_the_middle_of_a_write_gets_a_new_connection(self):
        from player_emulator.usb_storage_host import command_block, rw10

        def half_a_write(host, scsi):
            scsi.tag += 1
            host.send(command_block(scsi.tag, COMMAND_SECTORS * SECTOR, False, CARD_LUN,
                                    rw10(0x2A, FIRST_LBA, COMMAND_SECTORS)))
            host.send(self.pattern(1)[:PARTIAL_SECTORS * SECTOR])
            host.machine.run(until=lambda: not host.out_queue,
                             until_ms=host.machine.milliseconds() + SETTLE_MS)
            host.silent = True

        self.reconnects_after_silence(half_a_write)

    def watched_storage(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        session, machine, card, disk, host, scsi = self.storage_host(fast=True)
        self.assertTrue(scsi.until_ready(0))
        shown = set()
        machine.hook_symbol("i18n_text", lambda: shown.add(machine.reg(UC_ARM_REG_R0)))
        connects = []
        connected = machine.usb_connected

        def record_connect():
            connects.append(machine.milliseconds())
            connected()

        machine.usb_connected = record_connect
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(4)
        return session, machine, host, scsi, shown, connects

    def warnings(self, shown):
        return [name for name in WARNINGS if string_id(name) in shown]

    def leaves_by(self, machine, until_ms):
        ended = machine.run(until=lambda: "usb_card_speed_down" in machine.reached, until_ms=until_ms)
        self.assertEqual(ended, "condition met", "the player stayed on the USB screen")
        self.assertEqual(self.session_ended(machine), "condition met")

    def half_a_write(self, host, scsi):
        from player_emulator.usb_storage_host import command_block, rw10

        scsi.tag += 1
        host.send(command_block(scsi.tag, COMMAND_SECTORS * SECTOR, False, CARD_LUN,
                                rw10(0x2A, FIRST_LBA, COMMAND_SECTORS)))
        host.send(self.pattern(1)[:PARTIAL_SECTORS * SECTOR])
        host.machine.run(until=lambda: not host.out_queue,
                         until_ms=host.machine.milliseconds() + SETTLE_MS)

    def hold_on_a_dead_link(self, before):
        session, machine, host, scsi, shown, connects = self.watched_storage()
        machine.note("usb_card_speed_down")
        before(machine, host, scsi)
        host.silent = True
        machine.run(until_ms=machine.milliseconds() + GONE_MS + 100)
        shown.clear()
        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        self.leaves_by(machine, pressed + LEAVE_AT_ONCE_MS)
        self.assertNotIn(string_id("STR_USB_EJECT_FIRST"), shown)
        self.assertEqual(connects, [])
        self.assert_healthy(session)
        return self.warnings(shown)

    def test_a_hold_leaves_at_once_when_the_computer_is_gone(self):
        self.assertEqual(self.hold_on_a_dead_link(lambda machine, host, scsi: None), [])

    def test_a_hold_leaves_a_dead_link_without_a_warning_after_a_finished_write(self):
        def finished_write(machine, host, scsi):
            self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(0)), (0, 0))
            machine.run(until_ms=machine.milliseconds() + WRITE_QUIET_MS)

        self.assertEqual(self.hold_on_a_dead_link(finished_write), [])

    def test_a_hold_leaves_a_dead_link_with_a_warning_after_half_a_write(self):
        self.assertEqual(self.hold_on_a_dead_link(
            lambda machine, host, scsi: self.half_a_write(host, scsi)), ["STR_USB_STOPPED_HINT"])

    def test_a_second_hold_leaves_a_computer_that_never_ejects(self):
        session, machine, host, scsi, shown, connects = self.watched_storage()
        machine.note("usb_card_speed_down")
        pressed = self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=pressed + LEAVE_HOLD_MS + LEAVE_WAIT_MS + 300)
        self.assertIn(string_id("STR_USB_EJECT_FIRST"), shown)
        self.assertTrue(scsi.until_ready(0))
        self.assertNotIn("usb_card_speed_down", machine.reached)
        shown.clear()
        pressed = self.hold_back(machine, LEAVE_FORCE_MS + 100)
        machine.run(until_ms=pressed + LEAVE_FORCE_MS - 200)
        self.assertIn(string_id("STR_USB_KEEP_HOLDING"), shown)
        self.assertNotIn("usb_card_speed_down", machine.reached)
        self.leaves_by(machine, pressed + LEAVE_FORCE_MS + 600)
        self.assertEqual(self.warnings(shown), ["STR_USB_STOPPED_HINT"])
        self.assertEqual(connects, [])
        self.assert_healthy(session)

    def leave_as_the_recovery_comes_due(self, owe):
        session, machine, host, scsi, shown, connects = self.watched_storage()
        machine.note("usb_card_speed_down")
        owe(host, scsi)
        host.stalled = True
        stalled_ms = machine.milliseconds()
        self.hold_back(machine, LEAVE_HOLD_MS)
        machine.run(until_ms=stalled_ms + STALL_MS - 500)
        self.assertNotIn("usb_card_speed_down", machine.reached)
        self.leaves_by(machine, stalled_ms + STALL_LIMIT_MS)
        self.assertEqual(connects, [])
        self.assert_healthy(session)
        return self.warnings(shown)

    def test_a_recovery_due_while_leaving_a_read_leaves_instead_of_reconnecting(self):
        from player_emulator.usb_storage_host import command_block, rw10

        def uncollected_read(host, scsi):
            scsi.tag += 1
            host.send(command_block(scsi.tag, COMMAND_SECTORS * SECTOR, True, CARD_LUN,
                                    rw10(0x28, FIRST_LBA, COMMAND_SECTORS)))
            host.machine.run(until=lambda: host.tx,
                             until_ms=host.machine.milliseconds() + SETTLE_MS)

        self.assertEqual(self.leave_as_the_recovery_comes_due(uncollected_read), [])

    def test_a_recovery_due_while_leaving_a_write_leaves_with_a_warning(self):
        self.assertEqual(self.leave_as_the_recovery_comes_due(self.half_a_write),
                         ["STR_USB_STOPPED_HINT"])

    def test_pulling_the_cable_warns_only_when_the_computer_was_there_or_had_written(self):
        def write(scsi):
            self.assertEqual(scsi.write(CARD_LUN, FIRST_LBA, self.pattern(0)), (0, 0))

        for name, before, silent, warnings in (
                ("gone and unused", lambda scsi: None, True, []),
                ("gone after a write", write, True, ["STR_USB_UNPLUGGED_HINT"]),
                ("still there", lambda scsi: None, False, ["STR_USB_UNPLUGGED_HINT"])):
            with self.subTest(name):
                session, machine, host, scsi, shown, _ = self.watched_storage()
                before(scsi)
                host.silent = silent
                machine.run(until_ms=machine.milliseconds() + GONE_MS + 200)
                shown.clear()
                machine.vbus = False
                self.assertEqual(self.session_ended(machine), "condition met")
                self.assertEqual(self.warnings(shown), warnings)
                self.assert_healthy(session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
