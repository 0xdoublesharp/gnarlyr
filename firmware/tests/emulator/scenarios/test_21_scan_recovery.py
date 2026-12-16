import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    main,
    FNV_PRIME,
    fnv1a,
    IDENTITY,
    PROJECT,
    SCAN_RECORD_POLL_MS,
    KEY_NEXT,
    KEY_PLAY,
    MUSIC_ALL_SONGS_ROW,
    summary,
)

TRACK = (PROJECT / "tests" / "fixtures" / "mp3" / "cbr_192_48k_stereo_bare.mp3").read_bytes()
COVER = b"\x89PNG\r\n\x1a\n" + bytes(56)
SCAN_PATH = "/" + IDENTITY.data_directory + "/scan.bin"
COVERS_PATH = "/" + IDENTITY.data_directory + "/covers.bin"
LIBRARY_PATH = "/" + IDENTITY.data_directory + "/library.db"
LIBRARY_VERSION_AT = 4
SCAN_VERSION_AT = 16
SCAN_VERSION_BYTES = 16
STEPS_AFTER_START = 3
GUARD_OFFSET = 512
GUARD_RUNNING = GUARD_OFFSET + 4
GUARD_ATTEMPTS = GUARD_OFFSET + 5
GUARD_MARK = GUARD_OFFSET + 8
GUARD_SKIPS = GUARD_OFFSET + 16
SKIP_SLOTS = 4
PHASE_MASK = 7
PHASE_TAGS = 2
PHASE_COVER = 5
RETRIES = 3
BATCH = 8
STORAGE_EVENT = 6
FAULT_ADDRESS = 0x100
SECTOR = 512
TRACK_BUDGET_US = 500
COST_ALBUMS = 4
COST_TRACKS = 10
GROWTH_TRACKS = 48
GROWTH_ALBUM = "A collection of recordings from a long weekend"


def growth_name(number):
    return f"{number:02} - A song from the live radio sessions.flac"


def growth_volume():
    import library_index
    from player_emulator.fat_volume import Fat32Volume
    from player_emulator.flac_image import FlacImage

    volume = Fat32Volume()
    volume.add_directory(GROWTH_ALBUM)
    sample = FlacImage(240)
    for number in range(1, GROWTH_TRACKS + 1):
        volume.add_file(growth_name(number), directory=GROWTH_ALBUM, source=sample)
    track = library_index.TrackInfo(
        path=f"{GROWTH_ALBUM}/{growth_name(1)}", title="First song", artist="Artist",
        album_artist="Artist", album=GROWTH_ALBUM, genre="Rock", year=2000, disc=1,
        number=1, duration_ms=3000)
    old = library_index.encode_library(library_index.build_library([track]))
    volume.add_directory(IDENTITY.data_directory)
    volume.add_file("library.db", old, 4096, IDENTITY.data_directory)
    volume.add_file("scan.bin", guard_record(1, 1), None, IDENTITY.data_directory)
    return volume


def guard_mark(path, size, phase):
    key = fnv1a(path.encode("utf-8"))
    key = ((key ^ size) * FNV_PRIME) & 0xFFFFFFFF
    return (key & ~PHASE_MASK & 0xFFFFFFFF) | phase


def word(data, offset):
    return int.from_bytes(data[offset:offset + 4], "little")


def guard_record(running, attempts):
    record = bytearray(4096)
    record[GUARD_OFFSET:GUARD_OFFSET + 4] = b"DSSG"
    record[GUARD_RUNNING] = running
    record[GUARD_ATTEMPTS] = attempts
    return bytes(record)


def music_volume(albums=1, tracks=3, root=(), scan=None):
    from player_emulator.fat_volume import Fat32Volume
    volume = Fat32Volume()
    for album in range(1, albums + 1):
        folder = "ALBUM%d" % album
        volume.add_directory(folder)
        for number in range(1, tracks + 1):
            volume.add_file("%02d.MP3" % number, TRACK, None, directory=folder)
        volume.add_file("COVER.PNG", COVER, None, directory=folder)
    for name, data in root:
        volume.add_file(name, data, None)
    volume.add_directory(IDENTITY.data_directory)
    volume.add_directory("debug", IDENTITY.data_directory)
    if scan is not None:
        volume.add_file("scan.bin", scan, None, directory=IDENTITY.data_directory)
    return volume


class PlayerImageTest(PlayerImageHarness):
    def fault_while_reading(self, machine, path):
        from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R1
        state = {"open": False}

        def opened():
            state["open"] = machine.read_cstring(machine.reg(UC_ARM_REG_R1)).decode() == path

        def read():
            if state["open"]:
                machine.uc.reg_write(UC_ARM_REG_PC, FAULT_ADDRESS | 1)

        machine.hook_symbol("hal_file_open", opened)
        machine.hook_symbol("hal_file_close", lambda: state.update(open=False))
        machine.hook_symbol("hal_file_read", read)

    def fault_at(self, machine, name):
        from unicorn.arm_const import UC_ARM_REG_PC
        machine.hook_symbol(name, lambda: machine.uc.reg_write(UC_ARM_REG_PC, FAULT_ADDRESS | 1))

    def paths_opened_while_scanning(self, machine):
        from unicorn.arm_const import UC_ARM_REG_R1
        paths = []
        state = {"scanning": False}

        def opened():
            if state["scanning"]:
                path = machine.read_cstring(machine.reg(UC_ARM_REG_R1))
                paths.append(path.decode("utf-8", "replace"))

        machine.hook_symbol("hal_system_borrow_scratch", lambda: state.update(scanning=True))
        machine.hook_symbol("hal_file_open", opened)
        return paths

    def storage_events(self, machine):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        values = []

        def recorded():
            if machine.reg(UC_ARM_REG_R0) == STORAGE_EVENT:
                values.append(machine.reg(UC_ARM_REG_R1))

        machine.hook_symbol("debug_loop_event", recorded)
        return values

    def boot_until_fault(self, session):
        reason = session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertTrue(reason.startswith("fault"), reason)
        self.assertTrue(session.machine.faults)

    def scan_to_the_end(self, session):
        session.machine.stop_at("hal_system_return_scratch")
        reason = session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")

    def covers_to_the_end(self, session):
        machine = session.machine
        machine.continue_past_stop()
        machine.stop_at("hal_system_return_scratch")
        reason = machine.run(until_ms=machine.milliseconds() + self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")

    def guard(self, session):
        return session.fat().read(SCAN_PATH)

    def skips(self, session):
        data = self.guard(session)
        return [word(data, GUARD_SKIPS + 4 * slot) for slot in range(SKIP_SLOTS)]

    def report_after_usb(self, session):
        machine = session.machine
        machine.host_ejects()
        machine.answer_waits_for_key(4)
        machine.stop_at("usb_session_storage_changed")
        machine.vbus = True
        reason = machine.run(until_ms=machine.milliseconds() + self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached usb_session_storage_changed")
        return self.read_report(session)

    def assert_no_scan_at_start(self, session):
        machine = session.machine
        machine.note("hal_system_borrow_scratch")
        steps = []

        def stepped():
            steps.append(machine.milliseconds())
            if len(steps) > STEPS_AFTER_START:
                machine.stop("started")

        self.assertEqual(session.run_to_first_frame(), "condition met")
        machine.hook_symbol("app_step", stepped)
        self.assertEqual(machine.run(until_ms=self.session_module.FRAME_LIMIT_MS), "started")
        self.assertNotIn("hal_system_borrow_scratch", machine.reached)

    def library_version(self, session):
        data = session.fat().read(LIBRARY_PATH) or b""
        return int.from_bytes(data[4:6], "little") if data[:4] == b"DSDB" else None

    def patch_file_start(self, session, path, offset, data):
        lba = session.file_sectors(path).start
        sector = bytearray(session.disk.read(lba, 1))
        sector[offset:offset + len(data)] = data
        session.disk.write(lba, bytes(sector))

    def wait_for_scan_record(self, session, unlike=None):
        machine = session.machine
        deadline = machine.milliseconds() + self.session_module.FRAME_LIMIT_MS
        while self.recorded_version(session) in (None, unlike) and machine.milliseconds() < deadline:
            machine.run(until_ms=machine.milliseconds() + SCAN_RECORD_POLL_MS)
        return self.recorded_version(session)

    def scans_until_library_version(self, session, version):
        machine = session.machine
        machine.stop_at("hal_system_return_scratch")
        deadline = machine.milliseconds() + self.session_module.FRAME_LIMIT_MS
        while self.library_version(session) != version and machine.milliseconds() < deadline:
            if machine.run(until_ms=deadline) == "reached hal_system_return_scratch":
                machine.continue_past_stop()
        return self.library_version(session)

    def test_a_version_one_library_is_rebuilt_at_the_first_start_of_a_new_build(self):
        first = self.session(volume=music_volume())
        self.scan_to_the_end(first)
        self.covers_to_the_end(first)
        first.machine.continue_past_stop()
        current = self.wait_for_scan_record(first)
        self.assertIsNotNone(current)
        self.assertEqual(self.library_version(first), 2)
        self.patch_file_start(first, LIBRARY_PATH, LIBRARY_VERSION_AT, (1).to_bytes(2, "little"))
        self.patch_file_start(first, SCAN_PATH, SCAN_VERSION_AT, b"0.9.0".ljust(SCAN_VERSION_BYTES, b"\0"))
        self.assertEqual(self.library_version(first), 1)
        self.assertEqual(self.recorded_version(first), "0.9.0")
        second = first.reboot()
        self.assertEqual(self.scans_until_library_version(second, 2), 2)
        self.assertEqual(self.built_library_tracks(second), 3)
        second.machine.continue_past_stop()
        self.assertEqual(self.wait_for_scan_record(second, unlike="0.9.0"), current)
        self.assert_healthy(second)

    def test_a_version_one_library_is_rebuilt_at_the_next_start_of_the_same_build(self):
        first = self.session(volume=music_volume())
        self.scan_to_the_end(first)
        self.covers_to_the_end(first)
        first.machine.continue_past_stop()
        current = self.wait_for_scan_record(first)
        self.assertIsNotNone(current)
        self.patch_file_start(first, LIBRARY_PATH, LIBRARY_VERSION_AT, (1).to_bytes(2, "little"))
        self.assertEqual(self.library_version(first), 1)
        second = first.reboot()
        self.assertEqual(self.scans_until_library_version(second, 2), 2)
        self.assertEqual(self.built_library_tracks(second), 3)
        self.assertEqual(self.recorded_version(second), current)
        self.assert_healthy(second)

    def test_rescan_grows_a_readable_index_and_plays_from_it_after_restart(self):
        from player_emulator.audio import AudioPath

        slot = self.with_card(volume=growth_volume())
        first = self.session()
        slot.insert(first.machine)
        before = slot.fat().read(LIBRARY_PATH)
        self.assertEqual(4096, len(before))
        self.assertEqual(1, word(before, 12))
        self.scan_to_the_end(first)
        grown = slot.fat().read(LIBRARY_PATH)
        self.assertGreater(len(grown), len(before))
        self.assertEqual(GROWTH_TRACKS, word(grown, 12))
        self.covers_to_the_end(first)
        self.assertEqual(b"DSS2", slot.fat().read(SCAN_PATH)[:4])
        self.assert_healthy(first)

        second = first.reboot()
        machine = second.machine
        slot.insert(machine)
        audio = AudioPath(machine)
        machine.note("hal_system_return_scratch")
        self.assertEqual("condition met", second.run_to_first_frame())
        self.assertEqual("condition met", second.run_to_home_screen())
        self.assertEqual(grown, slot.fat().read(LIBRARY_PATH))
        for key in [KEY_PLAY] + [KEY_NEXT] * MUSIC_ALL_SONGS_ROW + [KEY_PLAY, KEY_NEXT, KEY_PLAY]:
            self.press(machine, key)
        reason = machine.run(until=lambda: bool(audio.audible),
                             until_ms=machine.milliseconds() + 2000)
        self.assertEqual("condition met", reason)
        self.assertNotIn("hal_system_return_scratch", machine.reached)
        self.assert_healthy(second)
        print(f"\n[FAT32 growth] {GROWTH_TRACKS} tracks, {len(before)} to {len(grown)} bytes")

    def test_a_cover_that_faults_is_skipped_and_reported_on_the_next_start(self):
        cover = "/ALBUM1/COVER.PNG"
        first = self.session(volume=music_volume())
        self.fault_while_reading(first.machine, cover)
        self.boot_until_fault(first)
        mark = guard_mark(cover, len(COVER), PHASE_COVER)
        self.assertEqual(self.guard(first)[GUARD_RUNNING], 1)
        self.assertEqual(word(self.guard(first), GUARD_MARK), mark)
        second = first.reboot()
        events = self.storage_events(second.machine)
        self.scan_to_the_end(second)
        self.assertEqual(self.built_library_tracks(second), 3)
        self.assertIn(mark, self.skips(second))
        self.covers_to_the_end(second)
        self.assertEqual(self.guard(second)[GUARD_RUNNING], 0)
        self.assertIn(mark, events)
        second.machine.continue_past_stop()
        report = self.report_after_usb(second)
        details = [event["kind"] + " " + event["detail"] for event in report["events"]]
        self.assertIn("storage %d" % mark, details)
        self.assert_healthy(second)
        summary("cover fault recovered", second)

    def test_a_track_that_faults_is_narrowed_down_then_skipped(self):
        track = "/ALBUM1/02.MP3"
        first = self.session(volume=music_volume())
        self.fault_while_reading(first.machine, track)
        self.boot_until_fault(first)
        self.assertEqual(word(self.guard(first), GUARD_MARK) & PHASE_MASK, 1)
        second = first.reboot()
        self.fault_while_reading(second.machine, track)
        self.boot_until_fault(second)
        mark = guard_mark(track, len(TRACK), PHASE_TAGS)
        self.assertEqual(word(self.guard(second), GUARD_MARK), mark)
        third = second.reboot()
        self.fault_while_reading(third.machine, track)
        events = self.storage_events(third.machine)
        self.scan_to_the_end(third)
        self.assertEqual(self.built_library_tracks(third), 2)
        self.assertIn(mark, self.skips(third))
        self.assertIn(mark, events)
        self.assert_healthy(third)

    def test_three_stopped_scans_fall_back_to_no_covers_and_a_fourth_stops_retries(self):
        session = self.session(volume=music_volume())
        for attempt in range(1, RETRIES + 1):
            self.fault_at(session.machine, "hal_system_borrow_listing")
            self.boot_until_fault(session)
            self.assertEqual(self.guard(session)[GUARD_ATTEMPTS], attempt)
            session = session.reboot()
        paths = self.paths_opened_while_scanning(session.machine)
        self.scan_to_the_end(session)
        self.assertEqual(self.built_library_tracks(session), 3)
        self.assertNotIn(COVERS_PATH, paths)
        self.assertEqual(self.guard(session)[GUARD_RUNNING], 0)
        self.assert_healthy(session)
        sectors = session.file_sectors(SCAN_PATH)
        session.disk.write(sectors.start + 1, guard_record(1, RETRIES + 1)[SECTOR:2 * SECTOR])
        stopped = session.reboot()
        self.assert_no_scan_at_start(stopped)
        self.assert_healthy(stopped)

    def test_a_waiting_update_comes_before_an_interrupted_scan(self):
        newer = self.newer_image()
        interrupted = guard_record(1, 1)
        resumed = self.session(volume=music_volume(scan=interrupted))
        resumed.machine.stop_at("hal_system_borrow_scratch")
        self.assertEqual(resumed.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS),
                         "reached hal_system_borrow_scratch")
        volume = music_volume(root=[(IDENTITY.update_file, newer)], scan=interrupted)
        waiting = self.session(volume=volume, vbus=True)
        waiting.machine.note("hal_system_borrow_scratch")
        self.assertEqual(self.boot_until_waiting_for_key(waiting), "reached board_wait_for_power_hold")
        self.assertEqual(waiting.machine.reached["trial_module_install"], 1)
        self.assertNotIn("hal_system_borrow_scratch", waiting.machine.reached)
        self.assertEqual(waiting.slot_image("slot_1"), newer[:self.session_module.SLOT_BYTES])

    def scan_time_us(self, stub_guard):
        from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
        from player_emulator.machine import STUB_RETURN
        session = self.session(volume=music_volume(COST_ALBUMS, COST_TRACKS))
        machine = session.machine
        writes = []

        def written():
            if machine.reg(UC_ARM_REG_R2) != GUARD_OFFSET or machine.reg(UC_ARM_REG_R1) != SECTOR * 8:
                return
            writes.append(machine.microseconds())
            if stub_guard:
                machine.uc.reg_write(UC_ARM_REG_R0, 1)
                machine.uc.reg_write(UC_ARM_REG_PC, STUB_RETURN | 1)

        marks = {}
        self.mark(machine, marks, "hal_system_borrow_scratch")
        machine.hook_symbol("hal_file_write_open", written)
        self.scan_to_the_end(session)
        self.assertEqual(self.built_library_tracks(session), COST_ALBUMS * COST_TRACKS)
        return machine.microseconds() - marks["hal_system_borrow_scratch"][1], len(writes)

    def test_marking_files_costs_under_half_a_millisecond_per_track(self):
        guarded_us, writes = self.scan_time_us(False)
        bare_us, _ = self.scan_time_us(True)
        tracks = COST_ALBUMS * COST_TRACKS
        batches = (tracks + BATCH - 1) // BATCH
        self.assertGreaterEqual(writes, 2 + batches)
        self.assertLessEqual(writes, 2 + batches + COST_ALBUMS)
        self.assertLessEqual(guarded_us - bare_us, TRACK_BUDGET_US * tracks)
        print("\n[scan guard] %d tracks, %d guard writes, %.1f ms added to a %.1f ms scan, "
              "%.2f ms per write" % (tracks, writes, (guarded_us - bare_us) / 1000, bare_us / 1000,
                                     (guarded_us - bare_us) / 1000 / max(writes, 1)))


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
