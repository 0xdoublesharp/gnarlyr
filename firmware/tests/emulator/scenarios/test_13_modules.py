import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import player_image_harness as image_tests

from player_image_harness import (
    PlayerImageHarness,
    main,
    HEIGHT,
    HOME_LISTENING_WITH_TRACK_ROW,
    IDENTITY,
    KEY_BACK,
    KEY_MENU,
    KEY_NEXT,
    KEY_PLAY,
    MODULE_LOAD_LIMIT_MS,
    MODULE_REUSE_LIMIT_US,
    MUSIC_COVER_FLOW_ROW,
    MUSIC_ROWS_BETWEEN_SONGS_AND_COVER_FLOW,
    REPEAT_ALL,
    SETTINGS_PATH,
    SETTINGS_REPEAT_FIELD,
    PLAYBACK_REPEAT_ROW,
    SETTINGS_PLAYBACK_GROUP,
    STATS_MOMENTS_ROW,
    STEP_GAP_WITH_A_MODULE_MS,
    WIDTH,
    english,
    make_image,
    tempfile,
)

START_MODULE = 15
HOME_AFTER_FIRST_FRAME_MS = 2300
HOME_MIXTAPES_BEFORE_SETTINGS_WITH_TRACK = 6


class PlayerImageTest(PlayerImageHarness):
    def assert_fast_module_reuse(self, machine, number):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB
        from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                                       UC_ARM_REG_SP, UC_ARM_REG_XPSR, UC_CPU_ARM_CORTEX_M3)
        from player_emulator.machine import CRYSTAL_HZ, PAGE, RAM_BASE, RAM_SIZE, STUB_RETURN, TRAMPOLINE
        core = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        core.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        core.mem_map(RAM_BASE, RAM_SIZE)
        core.mem_write(RAM_BASE, machine.read_memory(RAM_BASE, RAM_SIZE))
        core.mem_map(TRAMPOLINE, PAGE)
        core.reg_write(UC_ARM_REG_SP, machine.reg(UC_ARM_REG_SP))
        core.reg_write(UC_ARM_REG_XPSR, 0x01000000)
        core.reg_write(UC_ARM_REG_R0, number)
        core.reg_write(UC_ARM_REG_LR, STUB_RETURN | 1)
        budget = MODULE_REUSE_LIMIT_US * (CRYSTAL_HZ // 1000000)
        core.emu_start(machine.symbols["hal_system_load_module"] | 1, STUB_RETURN, count=budget)
        self.assertEqual(STUB_RETURN, core.reg_read(UC_ARM_REG_PC), "cached module instruction budget")
        self.assertEqual(make_image.MODULE_BASE + make_image.OVERLAY_HEADER_SIZE,
                         core.reg_read(UC_ARM_REG_R0))

    def cold_playing_rig(self):
        rig = self.playback_rig()
        self.open_settings(rig.machine)
        rig.press("back")
        rig.press("next")
        _, settings = self.module(rig.machine, "settings")
        self.assertTrue(settings.loaded(rig.machine))
        return rig

    def test_settings_load_from_slot_1_when_first_opened_and_are_reused_from_the_slot(self):
        from player_emulator.modules import ModuleWatch
        session, machine = self.started_session()
        watch = ModuleWatch(session)
        number, settings = self.module(machine, "settings")
        resident_ms = self.release_to_first_draw_ms(machine, KEY_PLAY)
        self.press(machine, KEY_BACK)
        self.assertEqual(watch.loads(), [])
        self.press(machine, image_tests.KEY_PREVIOUS)
        module_ms = self.release_to_first_draw_ms(machine, KEY_PLAY)
        self.assertLessEqual(module_ms - resident_ms, MODULE_LOAD_LIMIT_MS)
        loads = watch.loads()
        self.assertEqual([(call["module"], call["loaded"]) for call in loads], [(number, True)])
        self.assertLess(loads[0]["us"], MODULE_LOAD_LIMIT_MS * 1000)
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertEqual(session.module_reads("slot_2", number), [])
        self.assertTrue(settings.loaded(machine))
        for key in (KEY_PLAY, KEY_BACK, KEY_BACK, KEY_PLAY, image_tests.KEY_PREVIOUS, KEY_PLAY, KEY_BACK):
            self.press(machine, key)
        about, _ = self.module(machine, "format")
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, True), (about, True), (number, True)])
        self.assertTrue(any(not call["sectors"] for call in watch.calls))
        self.assertTrue(settings.loaded(machine))
        self.assert_fast_module_reuse(machine, number)
        self.assert_module_code_never_written(watch)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        print("\n[module load after a rescan] " + watch.describe(loads[0]))
        restarted = session.reboot()
        again = ModuleWatch(restarted)
        self.assertEqual(restarted.run_to_first_frame(), "condition met")
        restarted.machine.run(until_ms=restarted.machine.milliseconds() + HOME_AFTER_FIRST_FRAME_MS)
        self.open_settings(restarted.machine)
        cold = again.loads()
        tape, _ = self.module(restarted.machine, "tape")
        self.assertEqual([(call["module"], call["loaded"]) for call in cold],
                         [(START_MODULE, True), (tape, True), (START_MODULE, True), (tape, True),
                          (number, True)])
        self.assertLess(max(call["us"] for call in cold), MODULE_LOAD_LIMIT_MS * 1000)
        self.assert_healthy(restarted)
        print("[Settings load after a start] " + again.describe(cold[-1]))
        print("[key release to first pixels] Music, resident: %d ms; Settings, loaded: %d ms"
              % (resident_ms, module_ms))

    def test_a_damaged_module_in_slot_1_is_replaced_by_the_copy_in_slot_2(self):
        from player_emulator.modules import ModuleWatch
        session, machine = self.started_session()
        number, settings = self.module(machine, "settings")
        session.change_module("slot_1", number, 600, lambda byte: byte ^ 0xFF)
        watch = ModuleWatch(session)
        toasts = self.collect_toasts(machine)
        self.open_settings(machine)
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, True)])
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertTrue(session.module_reads("slot_2", number))
        self.assertTrue(settings.loaded(machine))
        self.assertEqual(toasts, [])
        self.press(machine, KEY_PLAY)
        self.assertLess(watch.loads()[0]["us"], MODULE_LOAD_LIMIT_MS * 1000)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        print("\n[module load from slot 2] " + watch.describe(watch.loads()[0]))

    def test_without_an_intact_copy_a_module_screen_stays_shut_and_none_of_it_runs(self):
        from player_emulator.modules import ModuleWatch
        session, machine = self.started_session()
        number, _ = self.module(machine, "settings")
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        watch = ModuleWatch(session)
        watch.count_slot_code(after_module=number)
        toasts = self.collect_toasts(machine)
        self.open_settings(machine)
        self.assert_module_screen_refused(session, watch, toasts, number)
        self.press(machine, KEY_PLAY)
        self.assertEqual(len(toasts), 2)
        self.assertEqual(watch.executed, 0)
        self.assert_healthy(session)

    def test_a_module_built_for_other_code_is_refused_in_slot_1_and_in_both_slots(self):
        from player_emulator.modules import ModuleWatch
        code_crc_at = 12
        session, machine = self.started_session()
        number, settings = self.module(machine, "settings")
        session.change_module("slot_1", number, code_crc_at, lambda byte: byte ^ 1)
        watch = ModuleWatch(session)
        self.open_settings(machine)
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, True)])
        self.assertEqual(session.module_reads("slot_1", number),
                         [(session.module_span("slot_1", number)[0], 1)])
        self.assertTrue(settings.loaded(machine))
        self.assert_healthy(session)
        other, other_machine = self.started_session()
        for slot in ("slot_1", "slot_2"):
            other.change_module(slot, number, code_crc_at, lambda byte: byte ^ 1)
        refused = ModuleWatch(other)
        refused.count_slot_code(after_module=number)
        toasts = self.collect_toasts(other_machine)
        self.open_settings(other_machine)
        self.assert_module_screen_refused(other, refused, toasts, number)
        for slot in ("slot_1", "slot_2"):
            self.assertEqual(other.module_reads(slot, number),
                             [(other.module_span(slot, number)[0], 1)])

    def test_a_usb_session_takes_the_slot_and_the_screen_under_it_gets_its_module_back(self):
        from player_emulator.modules import ModuleWatch
        session, machine = self.started_session()
        watch = ModuleWatch(session)
        number, settings = self.module(machine, "settings")
        machine.note("usb_session_storage_changed")
        machine.note("usb_storage_session")
        self.open_settings(machine)
        for key in ((KEY_NEXT,) * SETTINGS_PLAYBACK_GROUP + (KEY_PLAY,) +
                    (KEY_NEXT,) * PLAYBACK_REPEAT_ROW):
            self.press(machine, key)
        for key in (KEY_PLAY, KEY_NEXT):
            self.press(machine, key)
        self.assertTrue(settings.loaded(machine))
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.reached["usb_storage_session"], 1)
        self.assertFalse(settings.loaded(machine))
        machine.run(until_ms=machine.milliseconds() + 600)
        self.assertTrue(settings.loaded(machine))
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, True)] * 2)
        for key in (KEY_NEXT, KEY_BACK, KEY_NEXT, KEY_PLAY, KEY_BACK, KEY_BACK):
            self.press(machine, key)
        self.assertEqual(len(watch.loads()), 2)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_a_usb_session_restores_about_from_format_then_back_restores_settings(self):
        from player_emulator.modules import ModuleWatch
        session, machine = self.started_session()
        watch = ModuleWatch(session)
        settings_number, settings = self.module(machine, "settings")
        about_number, about = self.module(machine, "format")
        machine.note("usb_session_storage_changed")
        machine.note("usb_storage_session")
        self.open_settings(machine)
        self.press(machine, image_tests.KEY_PREVIOUS)
        self.press(machine, KEY_PLAY)
        self.press(machine, KEY_NEXT)
        self.assertTrue(about.loaded(machine))
        self.assertFalse(settings.loaded(machine))
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(machine.reached["usb_storage_session"], 1)
        self.assertFalse(about.loaded(machine))
        machine.run(until_ms=machine.milliseconds() + 600)
        self.assertTrue(about.loaded(machine))
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(settings_number, True), (about_number, True), (about_number, True)])
        self.press(machine, KEY_BACK)
        self.assertTrue(settings.loaded(machine))
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(settings_number, True), (about_number, True), (about_number, True),
                          (settings_number, True)])
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_now_playing_and_quick_settings_cross_the_module_seam_without_stalling(self):
        from player_emulator.modules import ModuleWatch
        rig = self.cold_playing_rig()
        machine = rig.machine
        watch = ModuleWatch(rig.session)
        number, playing = self.module(machine, "tape")
        equalizer_number, _ = self.module(machine, "equalizer")
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        latencies = [self.release_to_first_draw_ms(machine, key)
                     for key in (KEY_MENU, KEY_BACK, KEY_MENU, KEY_BACK)]
        self.assertLessEqual(max(latencies), MODULE_LOAD_LIMIT_MS)
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, True), (equalizer_number, True), (number, True),
                          (equalizer_number, True), (number, True)])
        self.assertTrue(playing.loaded(machine))
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_module_code_never_written(watch)
        self.assert_healthy(rig.session)
        print("\n[Now Playing / Quick Settings] release to first pixels: %s ms" % latencies)
        print("[first list load] " + watch.describe(watch.loads()[0]))

    def test_modules_change_places_and_a_setting_is_saved_while_a_track_keeps_playing(self):
        from player_emulator.modules import ModuleWatch
        rig = self.playback_rig()
        self.wait_for_initial_music_scan(rig)
        machine, session = rig.machine, rig.session
        watch = ModuleWatch(session)
        settings_number, settings = self.module(machine, "settings")
        views_number, views = self.module(machine, "views")
        pack = make_image.language_packs_in(self.image)[0]
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(1500)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        rig.press_many("back", 3)
        rig.press("previous")
        opened = rig.press("play")
        self.assertTrue(settings.loaded(machine))
        rig.press_many("next", SETTINGS_PLAYBACK_GROUP)
        rig.press("play")
        rig.press_many("next", PLAYBACK_REPEAT_ROW)
        rig.press("play")
        rig.press_many("next", REPEAT_ALL)
        rig.press("play")
        self.assertEqual(session.fat().read(SETTINGS_PATH)[SETTINGS_REPEAT_FIELD], REPEAT_ALL)
        rig.press_many("back", 2)
        rig.press_many("previous", HOME_MIXTAPES_BEFORE_SETTINGS_WITH_TRACK)
        rig.press("play")
        rig.run_for(400)
        self.assertTrue(views.loaded(machine))
        rig.press("back")
        rig.press_many("next", HOME_MIXTAPES_BEFORE_SETTINGS_WITH_TRACK)
        rig.press("play")
        rig.run_for(400)
        self.assertTrue(settings.loaded(machine))
        loads = watch.loads()
        self.assertEqual([(call["module"], call["loaded"]) for call in loads],
                         [(settings_number, True), (views_number, True), (settings_number, True)])
        self.assertLess(max(call["us"] for call in loads), MODULE_LOAD_LIMIT_MS * 1000)
        self.assert_module_code_never_written(watch)
        self.assertTrue(self.loaded_language_pack(session, pack))
        self.assertTrue(self.loaded_language_segment(session, pack, settings_number))
        self.assertEqual(rig.audio.underruns(audible), [])
        self.assertLess(rig.longest_gap(opened), STEP_GAP_WITH_A_MODULE_MS)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        for call in loads:
            print("\n[module change, track playing] " + watch.describe(call), end="")
        print("\n[main loop] longest gap %d ms" % rig.longest_gap(opened))

    def test_a_script_drives_module_screens_takes_their_pictures_and_changes_a_setting(self):
        from player_emulator.modules import ModuleWatch
        from player_emulator.playback import ALBUM_COUNT
        from player_emulator.real_volume import real_volume
        open_cover_flow = ",".join(["down"] * MUSIC_COVER_FLOW_ROW + ["play"])
        script = "\n".join(["build " + self.build_tag(), "play", open_cover_flow, "wait 600",
                            "screenshot coverflow", "set Repeat=All", "down", "wait 300",
                            "back:long", "wait 600", "up", "play", "wait 600",
                            "screenshot settings", "measure 500", "reconnect", ""])
        volume = self.debug_volume(real_volume(playable=True, album_count=ALBUM_COUNT),
                                   run_txt=script.encode("ascii"))
        session, machine = self.ejecting_session(volume)
        watch = ModuleWatch(session)
        settings_number, settings = self.module(machine, "settings")
        tape, _ = self.module(machine, "tape")
        covers, _ = self.module(machine, "playing")
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertTrue(settings.loaded(machine))
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        report = self.read_report(session)
        ran = report["script"]
        self.assertEqual(report["values"]["script.state"], "finished")
        self.assertEqual([line["status"] for line in ran["lines"]], ["ok"] * 16)
        self.assertEqual(ran["screenshots"], [{"slot": 0, "name": "coverflow"},
                                              {"slot": 1, "name": "settings"}])
        loads = watch.loads()
        self.assertEqual([(call["module"], call["loaded"]) for call in loads],
                         [(START_MODULE, True), (START_MODULE, True), (tape, True),
                          (START_MODULE, True), (tape, True), (START_MODULE, True),
                          (tape, True), (START_MODULE, True), (tape, True), (covers, True),
                          (settings_number, True), (covers, True), (settings_number, True)])
        self.assertLess(max(call["us"] for call in loads), MODULE_LOAD_LIMIT_MS * 1000)
        screens = [event["detail"] for event in report["events"] if event["kind"] == "screen"]
        self.assertIn("3 " + english("STR_COVER_FLOW")[:7], screens)
        self.assertIn("2 " + english("STR_SETTINGS")[:7], screens)
        self.assertEqual(session.fat().read(SETTINGS_PATH)[SETTINGS_REPEAT_FIELD], REPEAT_ALL)
        with tempfile.TemporaryDirectory() as directory:
            shots = self.converted_screenshots(session, directory)
            self.assertEqual([(shot["name"], shot["width"], shot["height"]) for shot in shots],
                             [("coverflow", WIDTH, HEIGHT), ("settings", WIDTH, HEIGHT)])
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        print("\n[script on module screens] measure: %s" % ran["measures"][0])

    def test_cover_flow_runs_from_its_module_while_a_track_keeps_playing(self):
        from player_emulator.modules import ModuleWatch
        rig = self.cold_playing_rig()
        machine, session = rig.machine, rig.session
        watch = ModuleWatch(session)
        number, playing = self.module(machine, "playing")
        tape, _ = self.module(machine, "tape")
        pack = make_image.language_packs_in(self.image)[0]
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(1500)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(tape, True)])
        rig.run_for(1500)
        rig.press("back")
        resident_writes = watch.other_writes
        rig.press("back")
        rig.press_many("previous", MUSIC_ROWS_BETWEEN_SONGS_AND_COVER_FLOW)
        self.assertEqual(watch.other_writes, resident_writes)
        opened = rig.press("play")
        rig.run_for(800)
        first = watch.loads()
        self.assertEqual([(call["module"], call["loaded"]) for call in first],
                         [(tape, True), (number, True)])
        self.assertLess(first[1]["us"], MODULE_LOAD_LIMIT_MS * 1000)
        self.assertTrue(session.module_reads("slot_1", number))
        self.assertEqual(session.module_reads("slot_2", number), [])
        self.assertTrue(playing.loaded(machine))
        rig.press_many("next", 3)
        rig.run_for(600)
        rig.press("back")
        rig.press("play")
        rig.run_for(600)
        self.assertEqual(watch.loads(), first)
        reuses = sum(not call["sectors"] for call in watch.calls)
        self.assertGreater(reuses, 0)
        self.assertTrue(playing.loaded(machine))
        self.assert_fast_module_reuse(machine, number)
        self.assert_module_code_never_written(watch)
        self.assertTrue(self.loaded_language_pack(session, pack))
        self.assertTrue(self.loaded_language_segment(session, pack, number))
        self.assertEqual(rig.audio.underruns(audible), [])
        self.assertLess(rig.longest_gap(opened), STEP_GAP_WITH_A_MODULE_MS)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)
        print("\n[module load, track playing] " + watch.describe(first[1]))
        print("[module reuse] %d calls" % reuses)

    def test_about_uses_the_second_format_copy_when_the_first_is_damaged(self):
        session, machine = self.started_session()
        number, about = self.module(machine, "format")
        session.change_module("slot_1", number, 600, lambda byte: byte ^ 0xFF)
        self.open_settings(machine)
        self.press(machine, image_tests.KEY_PREVIOUS)
        self.press(machine, image_tests.KEY_PLAY)
        self.assertTrue(about.loaded(machine))
        self.assertTrue(session.module_reads("slot_2", number))
        self.press(machine, image_tests.KEY_BACK)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        self.assert_healthy(session)

    def test_missing_format_keeps_about_shut_and_settings_usable(self):
        session, machine = self.started_session()
        number, _ = self.module(machine, "format")
        for slot in ("slot_1", "slot_2"):
            session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        toasts = self.collect_toasts(machine)
        self.open_settings(machine)
        self.press(machine, image_tests.KEY_PREVIOUS)
        self.press(machine, image_tests.KEY_PLAY)
        self.assertEqual(toasts, [image_tests.english("STR_SCREEN_MISSING")])
        self.press(machine, image_tests.KEY_NEXT)
        self.press(machine, image_tests.KEY_PLAY)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        self.assert_healthy(session)

    def test_reserve_uses_slot_2_when_slot_1_is_damaged(self):
        session = self.session()
        reserve_number, _ = self.module(session.machine, "reserve")
        session.change_module("slot_1", reserve_number, 600, lambda byte: byte ^ 0xFF)
        session.run_to_home_screen()
        session.machine.run(until_ms=session.machine.milliseconds() + 500)
        self.assertTrue(session.module_reads("slot_1", reserve_number))
        self.assertTrue(session.module_reads("slot_2", reserve_number))
        self.assert_healthy(session)

    def test_reserve_during_playback_restores_the_loaded_audio_dsp_module(self):
        from player_emulator.fat_reader import FatReader
        rig = self.playback_rig()
        self.wait_for_initial_music_scan(rig)
        machine, session = rig.machine, rig.session
        reserve_number, _ = self.module(machine, "reserve")
        _, source = self.module(machine, "source")
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(1000)
        audible = rig.first_audio_after(mark)
        self.assertIsNotNone(audible)
        self.assertTrue(source.loaded(machine))
        reads_before = len(session.module_reads("slot_1", reserve_number))
        rig.press("back", hold=1300)
        rig.press_many("next", HOME_LISTENING_WITH_TRACK_ROW)
        rig.press("play")
        rig.press_many("next", STATS_MOMENTS_ROW)
        rig.press("play")
        rig.press("play")
        reader = FatReader(session.disk, session.layout["volume_start"])
        path = "/" + IDENTITY.data_directory + "/moments.bin"
        machine.run(until=lambda: reader.exists(path) and reader.read(path)[:4] == b"DSMO",
                    until_ms=machine.milliseconds() + 6000)
        self.assertEqual(b"DSMO", reader.read(path)[:4])
        self.assertGreater(len(session.module_reads("slot_1", reserve_number)), reads_before)
        self.assertTrue(source.loaded(machine))
        rig.run_for(1000)
        self.assertEqual(rig.audio.underruns(audible), [])
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_reserve_exfat_creates_files_on_an_exfat_card_and_falls_back_to_slot_2(self):
        import struct
        from player_emulator.emmc import SECTOR, SdCard, SparseDisk

        cluster_shift = 3  # 4 KiB clusters
        card_sectors = 32768  # 16 MiB exFAT volume
        fat_lba = 32
        fat_sectors = 64
        bitmap_lba = fat_lba + fat_sectors
        clusters = (card_sectors - bitmap_lba) >> cluster_shift
        bitmap_bytes = (clusters + 7) // 8
        root_cluster = 4
        disk = SparseDisk(card_sectors)
        boot = bytearray(SECTOR)
        boot[:11] = b"\xeb\x76\x90EXFAT   "
        struct.pack_into("<QIIIII", boot, 72, card_sectors, fat_lba, fat_sectors, bitmap_lba,
                         clusters, root_cluster)
        struct.pack_into("<H", boot, 104, 0x0100)
        boot[108:111] = bytes((9, cluster_shift, 1))
        boot[510:] = b"\x55\xaa"
        disk.write(0, boot)
        fat = bytearray(SECTOR)
        struct.pack_into("<5I", fat, 0, 0xFFFFFFF8, 0xFFFFFFFF, 3, 0xFFFFFFFF, 0xFFFFFFFF)
        disk.write(fat_lba, fat)
        root_lba = bitmap_lba + ((root_cluster - 2) << cluster_shift)
        root = bytearray(SECTOR)
        root[0] = 0x81
        struct.pack_into("<IQ", root, 20, 2, bitmap_bytes)
        disk.write(root_lba, root)
        bitmap = bytearray(SECTOR)
        bitmap[0] = 0x07
        disk.write(bitmap_lba, bitmap)

        session = self.session()
        machine = session.machine
        card = SdCard(disk, machine)
        card.high_speed = True
        machine.card_present = True
        machine.sd_controller.card = card
        reserve_exfat_number, _ = self.module(machine, "reserve_exfat")
        session.change_module("slot_1", reserve_exfat_number, 600, lambda byte: byte ^ 0xFF)
        session.run_to_home_screen()
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assertTrue(session.module_reads("slot_1", reserve_exfat_number))
        self.assertTrue(session.module_reads("slot_2", reserve_exfat_number))
        # Verify the data directory entry was created in the exFAT root directory.
        updated_root = disk.read(root_lba, 1 << cluster_shift)
        self.assertTrue(any(updated_root[off] == 0x85 for off in range(0, len(updated_root), 32)))
        self.assert_healthy(session)



if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
