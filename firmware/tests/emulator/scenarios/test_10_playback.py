import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import player_image_harness as image_tests

from player_image_harness import (
    PlayerImageHarness,
    main,
    DAC_MUTED,
    IDENTITY,
    KEY_TAP_MS,
    MUSIC_AUDIOBOOKS_ROW,
    PROJECT,
    STANDBY_MS,
    STANDBY_RATE,
    STANDBY_RESUME_LIMIT_MS,
    make_image,
    struct,
)


SESSION_SAVE_LOAN_MS = 10
SOUND_PREVENT_CLIPPING_ROW = 9


class PlayerImageTest(PlayerImageHarness):
    def assert_decoding_with(self, machine, module):
        """When a song starts, saving it borrows the decoder's memory for a few milliseconds."""
        self.assertEqual("condition met", machine.run(
            until=lambda: module.loaded(machine), until_ms=machine.milliseconds() + 20))

    def test_analog_seek_clears_old_pcm_and_output_changes_fade(self):
        from player_emulator.audio import RING_BYTES, PRODUCED_OFFSET
        rig = self.standby_rig()
        rig.open_songs()
        rig.play_song(1)
        machine = rig.machine
        target = rig.audio.volumes[-1][1]
        starts = []

        def check_ring():
            produced = struct.unpack("<I", machine.read_memory(
                rig.audio.engine + PRODUCED_OFFSET, 4))[0]
            starts.append(self.counter_frame(rig, 0))
            if produced * 8 < RING_BYTES:
                tail = machine.read_memory(rig.audio.ring + produced * 8, RING_BYTES - produced * 8)
                self.assertEqual(bytes(len(tail)), tail)

        machine.hook_symbol("dac_path_start_transfer", check_ring)
        before = len(rig.audio.volumes)
        self.stop_between_passes(machine)
        self.call_firmware(machine, "hal_audio_seek", 5000)
        self.assertEqual([5 * STANDBY_RATE], starts)
        values = [value for _, value in rig.audio.volumes[before:]]
        self.assertIn(DAC_MUTED, values)
        self.assertEqual(target, values[-1])
        for output in (1, 2, 0):
            before = len(rig.audio.volumes)
            self.call_firmware(machine, "hal_audio_set_output", output)
            values = [value for _, value in rig.audio.volumes[before:]]
            self.assertIn(DAC_MUTED, values)
            self.assertEqual(target, values[-1])
        self.call_firmware(machine, "dac_path_guard", 1)
        self.assertEqual(DAC_MUTED, rig.audio.volumes[-1][1])
        self.call_firmware(machine, "dac_path_guard", 0)
        self.assertLess(rig.audio.volumes[-1][1], DAC_MUTED)
        for plugged in (False, True):
            machine.balanced_plugged = plugged
            self.assertEqual(0, self.call_firmware(machine, "board_jack_poll"))
            self.assertEqual(1, self.call_firmware(machine, "board_jack_settling"))
            self.assertEqual(DAC_MUTED, rig.audio.volumes[-1][1])
            for sample in range(6):
                self.assertEqual(int(sample == 5), self.call_firmware(machine, "board_jack_poll"))
                self.assertEqual(DAC_MUTED, rig.audio.volumes[-1][1])
            if plugged:
                for _ in range(23):
                    self.assertEqual(1, self.call_firmware(machine, "board_jack_settling"))
                    self.assertEqual(0, self.call_firmware(machine, "board_jack_poll"))
                    self.assertEqual(DAC_MUTED, rig.audio.volumes[-1][1])
                self.assertEqual(0, self.call_firmware(machine, "board_jack_settling"))
                self.call_firmware(machine, "dac_path_guard", 0)
                self.assertEqual(target, rig.audio.volumes[-1][1])
            else:
                self.assertEqual(0, self.call_firmware(machine, "board_jack_settling"))
        self.assert_healthy(rig.session)

    def test_unplugged_boot_stays_muted_and_insertion_holds_guard_until_seated(self):
        from player_image_harness import GPIO_DATA
        rig = self.playback_rig(prepare=lambda machine: setattr(machine, "balanced_plugged", False))
        machine = rig.machine
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(200)
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        self.assertTrue(all(value == DAC_MUTED for _, value in rig.audio.volumes), rig.audio.volumes)
        machine.balanced_plugged = True
        rig.run_for(150)
        self.assertEqual(1, machine.read_memory(machine.symbols["guarded"], 1)[0])
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        rig.run_for(250)
        self.assertEqual(0, machine.read_memory(machine.symbols["guarded"], 1)[0])
        self.assertEqual(0, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        self.assertLess(rig.audio.volumes[-1][1], DAC_MUTED)
        self.assert_healthy(rig.session)

    def test_m4b_files_outside_named_folders_are_on_the_audiobook_shelf(self):
        from player_emulator.playback import Rig
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.fat_reader import FatReader
        from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R3
        volume = Fat32Volume()
        volume.add_directory("Downloads")
        volume.add_directory("Writer", directory="Downloads")
        volume.add_directory("Other")
        fixtures = PROJECT / "tests/fixtures/m4b_music/Audiobooks"
        volume.add_file("Chapters.m4b", (fixtures / "Chpl Book.m4b").read_bytes(),
                        directory="Downloads/Writer")
        volume.add_file("Whole.m4b", (fixtures / "Plain Book.m4b").read_bytes(), directory="Other")
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        counts, items = [], []

        def count_entry():
            machine.add_address_hook(machine.reg(UC_ARM_REG_LR) & ~1,
                                     lambda: counts.append(machine.reg(UC_ARM_REG_R0)))

        def item_entry():
            position, address = machine.reg(UC_ARM_REG_R2), machine.reg(UC_ARM_REG_R3)

            pending = [True]

            def returned():
                if pending[0] and machine.reg(UC_ARM_REG_R0):
                    kind, _, index = struct.unpack("<BBH", machine.read_memory(address, 4))
                    items.append((position, kind, index))
                pending[0] = False
            machine.add_address_hook(machine.reg(UC_ARM_REG_LR) & ~1, returned)

        machine.hook_symbol("spoken_shelf_count", count_entry)
        machine.hook_symbol("spoken_shelf_item", item_entry)
        rig.press("play")
        rig.press_many("next", MUSIC_AUDIOBOOKS_ROW)
        rig.press("play")
        self.assertEqual([2], counts)
        unique = {position: (kind, index) for position, kind, index in items}
        self.assertEqual({0, 1}, set(unique))
        reader = FatReader(rig.session.disk, rig.session.layout["volume_start"])
        database = reader.read(f"/{IDENTITY.data_directory}/library.db")
        sections = [struct.unpack_from("<IIHH", database, 8 + 12 * index) for index in range(10)]
        strings = sections[9][0]

        def text(offset):
            begin = strings + offset
            return database[begin:database.index(b"\x00", begin)].decode("utf-8")

        labels = set()
        for kind, index in unique.values():
            if kind == 3:
                offset = struct.unpack_from("<I", database, sections[5][0] + 16 * index)[0]
            else:
                self.assertEqual(2, kind)
                offset = struct.unpack_from("<I", database, sections[0][0] + 32 * index + 4)[0]
            labels.add(text(offset))
        self.assertEqual({"Chapters", "Other/Whole.m4b"}, labels)
        self.assertEqual(0, sections[0][3])
        self.assert_healthy(rig.session)

    def test_replay_gain_uses_saved_peak_limits_and_live_changes_without_restarting_dma(self):
        import replay_gain
        rig, pattern = self.replay_gain_rig(1)
        rig.open_songs()
        started = rig.play_song(1)
        self.assert_normalized_pcm(rig, pattern, 65536)
        plays = len(rig.audio.plays)
        rig.press("back", hold=1300)
        rig.press("previous")
        rig.press("play")
        rig.press("play")
        rig.press_many("next", SOUND_PREVENT_CLIPPING_ROW)
        rig.press("play")
        rig.run_for(400)
        self.assertEqual(plays, len(rig.audio.plays))
        self.assert_normalized_pcm(rig, pattern, replay_gain.amplitude(600))
        node = next(child for child in rig.session.volume.directory(
            IDENTITY.data_directory).children if child.name == "settings.bin")
        sector = (rig.session.layout["volume_start"] + rig.session.volume.data_start
                  + (node.first - 2) * rig.session.volume.sectors_per_cluster)
        saved = rig.session.disk.read(sector, 1)[:58]
        self.assertEqual(image_tests.SETTINGS_VERSION, saved[4])
        self.assertEqual(1, saved[5])
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_replay_gain_album_mode_reaches_real_pcm_across_pause_and_resume(self):
        import replay_gain
        rig, pattern = self.replay_gain_rig(2)
        rig.open_songs()
        started = rig.play_song(1)
        self.assert_normalized_pcm(rig, pattern, replay_gain.amplitude(-1200))
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.press("play")
        rig.run_for(400)
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assert_normalized_pcm(rig, pattern, replay_gain.amplitude(-1200))
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_a_long_pause_rests_in_standby_and_play_resumes_at_the_same_sample_with_a_fade(self):
        rig = self.standby_rig()
        machine = rig.machine
        stops = machine.trace("dac_path_stop")
        first_frames = []
        machine.hook_symbol("dac_path_start_transfer",
                            lambda: first_frames.append(self.counter_frame(rig, 0)))
        rig.open_songs()
        rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.running, until_ms=machine.milliseconds() + 3000))
        rig.run_for(1500)
        target = rig.audio.volumes[-1][1]
        paused_at = rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        paused_frame = self.next_played_frame(rig)
        pause_fade = [entry for entry in rig.audio.volumes if entry[0] >= paused_at]
        self.assert_ramp(pause_fade, DAC_MUTED)
        self.assertEqual("condition met", machine.run(
            until=lambda: stops and stops[-1] > paused_at,
            until_ms=paused_at + STANDBY_MS + 2000))
        self.assertGreaterEqual(stops[-1] - paused_at, STANDBY_MS)
        self.assertFalse(rig.audio.running)
        resting = [value for stamp, value in rig.audio.volumes if stamp > pause_fade[-1][0]]
        self.assertTrue(all(value == DAC_MUTED for value in resting), resting)
        pressed_at = rig.press("play", hold=KEY_TAP_MS)
        self.assertTrue(rig.audio.running)
        started_ms = rig.audio.started_us // 1000
        self.assertLess(started_ms - (pressed_at + KEY_TAP_MS), STANDBY_RESUME_LIMIT_MS)
        resumed_frame = first_frames[-1]
        self.assertLessEqual(0, paused_frame - resumed_frame)
        self.assertLessEqual(paused_frame - resumed_frame, STANDBY_RATE // 1000)
        self.assertTrue(all(value == DAC_MUTED for stamp, value in rig.audio.volumes
                            if pressed_at <= stamp < started_ms))
        fade_in = [entry for entry in rig.audio.volumes if entry[0] >= started_ms]
        self.assertGreater(fade_in[0][1], target)
        self.assert_ramp(fade_in, target)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_wma_player_runs_both_arm_cores_and_seeks_with_asf_pre_roll(self):
        from player_emulator.core1_bridge import CORE1_WMA, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R1
        volume = Fat32Volume()
        volume.add_file("A.wma", (PROJECT / "tests/fixtures/wma/v2seek.wma").read_bytes())
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        bridge = Core1Bridge(rig.audio, {CORE1_WMA: self.elf.with_name("core1_wma.bin").read_bytes()})
        machine = rig.machine
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 1300))
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 44100 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_WMA], bridge.started)
        _, wma = self.module(machine, "ape_wma")
        self.assertEqual("condition met", machine.run(
            until=lambda: wma.loaded(machine),
            until_ms=machine.milliseconds() + SESSION_SAVE_LOAN_MS))
        control = struct.unpack("<31I", machine.read_memory(0x01020100, 124))
        self.assertEqual((44100, 2, 29, 88064), (control[1], control[2], control[3], control[6]))
        self.assertLessEqual(control[7], 57330 - 22050)
        self.assert_healthy(rig.session)

    def test_a_damaged_wma_file_says_it_cannot_be_read(self):
        from player_emulator.core1_bridge import CORE1_WMA, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        data = bytearray((PROJECT / "tests/fixtures/wma/v2seek.wma").read_bytes())
        data[struct.unpack_from("<Q", data, 16)[0]] ^= 0xFF
        volume = Fat32Volume()
        volume.add_file("A.wma", bytes(data))
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        Core1Bridge(rig.audio, {CORE1_WMA: self.elf.with_name("core1_wma.bin").read_bytes()})
        toasts = self.collect_toasts(rig.machine)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1000)
        self.assertIn("Couldn't read track", toasts)
        self.assertNotIn("Only WMA Standard (v1/v2) plays", toasts)
        self.assertEqual([], rig.audio.audible)
        self.assert_healthy(rig.session)

    def decoded_runs(self, machine):
        from player_emulator.core1 import CONTROL, CONTROL_SLOTS, SLOT_BYTES, SLOT_FULL
        runs = {}

        def note():
            for slot in range(2):
                state, generation, result, first, count = struct.unpack(
                    "<5I", machine.read_memory(CONTROL + CONTROL_SLOTS + SLOT_BYTES * slot, 20))
                if state == SLOT_FULL:
                    runs.setdefault(generation, set()).add((first, count, result))

        machine.hook_symbol("core1_source_fill", note)
        return runs

    def finished_run(self, blocks):
        from player_emulator.core1 import BLOCK, RESULT_END, RESULT_READY
        ready = sorted(block for block in blocks if block[2] == RESULT_READY)
        self.assertEqual({(0, 0, RESULT_END)}, blocks - set(ready))
        for (first, count, _), (following, _, _) in zip(ready, ready[1:]):
            self.assertGreater(count, 0)
            self.assertLessEqual(count, BLOCK)
            self.assertEqual(first + count, following)
        return ready[0][0], ready[-1][0] + ready[-1][1]

    def test_wma_with_eight_frames_per_packet_plays_to_the_end_from_a_seek_and_from_the_start(self):
        from player_emulator.core1 import RESULT_END
        from player_emulator.core1_bridge import CORE1_WMA, Core1Bridge
        from unicorn.arm_const import UC_ARM_REG_R1
        fixture = (PROJECT / "tests/fixtures/wma/v2ms128.wma").read_bytes()
        rig = self.playback_rig(files=(("01 Seek.wma", fixture), ("02 Start.wma", fixture)))
        bridge = Core1Bridge(rig.audio, {CORE1_WMA: self.elf.with_name("core1_wma.bin").read_bytes()})
        machine = rig.machine
        plays = []

        def seek_the_first_play():
            if not plays:
                machine.uc.reg_write(UC_ARM_REG_R1, 1600)
            plays.append(machine.milliseconds())

        machine.hook_symbol("hal_audio_play", seek_the_first_play)
        runs = self.decoded_runs(machine)
        toasts = self.collect_toasts(machine)
        rig.open_songs()
        started = rig.play_song(1)
        limit = machine.milliseconds() + 12000
        quiet = 0
        while quiet < 2 and machine.milliseconds() < limit:
            rig.run_for(500)
            quiet = quiet + 1 if not rig.audio.running else 0
        self.assertNotIn("Couldn't read track", toasts)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual({CORE1_WMA}, set(bridge.started))
        finished = [self.finished_run(blocks) for _, blocks in sorted(runs.items())
                    if (0, 0, RESULT_END) in blocks]
        self.assertEqual([(18432, 88064), (0, 88064)], finished)
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)

    def test_an_m4a_probe_without_its_audio_module_reports_nothing_unsupported(self):
        from player_emulator.core1_bridge import CORE1_M4A, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        raw = (PROJECT / "tests/fixtures/m4a_music/Aac Artist/Aac Album/02 Tail.m4a").read_bytes()
        volume = Fat32Volume()
        volume.add_file("A.m4a", raw)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        Core1Bridge(rig.audio, {CORE1_M4A: self.elf.with_name("core1_m4a.bin").read_bytes()})
        machine = rig.machine
        number, dsp = self.module(machine, "dsp")
        for slot in ("slot_1", "slot_2"):
            rig.session.change_module(slot, number, 32, lambda byte: byte ^ 1)
        toasts = self.collect_toasts(machine)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1000)
        self.assertFalse(dsp.loaded(machine))
        self.assertIn("Couldn't read track", toasts)
        self.assertNotIn("Only AAC and ALAC M4A play", toasts)
        self.assertEqual([], rig.audio.audible)
        self.assert_healthy(rig.session)

    def test_ape_player_runs_both_arm_cores_and_resumes_at_the_saved_sample(self):
        from player_emulator.core1_bridge import CORE1_APE, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R1
        volume = Fat32Volume()
        volume.add_file("A.ape", (PROJECT / "tests/fixtures/ape/seek16.ape").read_bytes())
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        bridge = Core1Bridge(rig.audio, {CORE1_APE: self.elf.with_name("core1_ape.bin").read_bytes()})
        machine = rig.machine
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 36900))
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 32000 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_APE], bridge.started)
        _, ape = self.module(machine, "ape_wma")
        self.assert_decoding_with(machine, ape)
        control = struct.unpack("<31I", machine.read_memory(0x01020100, 124))
        self.assertEqual((8000, 1, 16, 295936, 294912),
                         (control[1], control[2], control[3], control[6], control[7]))
        self.assert_healthy(rig.session)

    def test_wavpack_player_runs_both_arm_cores_and_resumes_at_the_saved_sample(self):
        from player_emulator.core1_bridge import CORE1_WAVPACK, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R1
        import echo_sync
        import library_index
        volume = Fat32Volume()
        volume.add_file("A.wv", (PROJECT / "tests/fixtures/wavpack/seek.wv").read_bytes())
        track = library_index.TrackInfo(path="A.wv", title="A", artist="A", album_artist="A",
                                        album="A", genre="Rock", year=2000, disc=1, number=1,
                                        duration_ms=1500)
        database = library_index.encode_library(library_index.build_library([track]))
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("library.db", database, None, IDENTITY.data_directory)
        version = IDENTITY.version + "-" + self.build_tag()
        record = (b"DSS2" + bytes(12) + version.encode()[:15].ljust(16, b"\0") + bytes(20) +
                  struct.pack("<I", echo_sync.FOLDER_ORDER_REVISION))
        volume.add_file("scan.bin", record, 4096, IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        bridge = Core1Bridge(rig.audio, {CORE1_WAVPACK: self.elf.with_name("core1_ape.bin").read_bytes()})
        machine = rig.machine
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 1077))
        rig.open_songs()
        started = machine.milliseconds()
        machine.press_key(image_tests.KEY_PLAY, delay_ms=20, hold_ms=KEY_TAP_MS)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 32000 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_WAVPACK], bridge.started)
        _, dsd = self.module(machine, "dsd")
        self.assert_decoding_with(machine, dsd)
        control = struct.unpack("<31I", machine.read_memory(0x01020100, 124))
        self.assertEqual((8000, 1, 16, 12001, 8192),
                         (control[1], control[2], control[3], control[6], control[7]))
        self.assert_healthy(rig.session)

    def test_opus_player_seeks_on_the_core1_opus_program_and_pauses_without_restarting(self):
        from player_emulator.core1_bridge import CORE1_OPUS
        from unicorn.arm_const import UC_ARM_REG_R1
        rig, bridge = self.opus_rig()
        machine = rig.machine
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 1000))
        _, ogg = self.module(machine, "ogg")
        rig.open_songs()
        started = rig.play_song(2)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 48000 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_OPUS], bridge.started)
        self.assert_decoding_with(machine, ogg)
        control = struct.unpack("<31I", machine.read_memory(0x01020100, 124))
        self.assertEqual((48000, 2, 24, 96000, 48000), (control[1], control[2], control[3],
                                                         control[6], control[7]))
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertEqual([CORE1_OPUS], bridge.started)
        self.assert_healthy(rig.session)

    def test_ogg_player_switches_between_the_vorbis_and_opus_programs(self):
        from player_emulator.core1_bridge import CORE1_OPUS, CORE1_VORBIS
        rig, bridge = self.opus_rig()
        machine = rig.machine
        rig.open_songs()
        first = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 44100 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(first))
        second = rig.skip("next")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 48000 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(second))
        third = rig.skip("previous")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 44100 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(third))
        self.assertEqual([CORE1_VORBIS, CORE1_OPUS, CORE1_VORBIS], bridge.started[:3])
        self.assert_healthy(rig.session)

    def test_vorbis_player_runs_both_arm_cores_and_switches_audio_modules(self):
        rig, bridge = self.vorbis_rig(mixed=True)
        machine = rig.machine
        _, dsp = self.module(machine, "dsp")
        number, vorbis = self.module(machine, "ogg")
        rig.session.change_module("slot_1", number, 32, lambda byte: byte ^ 1)
        rig.open_songs()
        first = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(first))
        self.assertTrue(dsp.loaded(machine))
        second = rig.skip("next")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 44100 and rig.audio.running,
            until_ms=machine.milliseconds() + 2000), {
                "active": bridge.active, "instructions": bridge.core.instructions,
                "pc": hex(machine.current_pc()),
                "control": struct.unpack("<31I", machine.read_memory(0x01020100, 124)),
                "core1": struct.unpack("<31I", bridge.core.uc.mem_read(0x01020100, 124))})
        self.assertIsNotNone(rig.first_audio_after(second))
        self.assertGreater(bridge.starts, 0)
        self.assert_decoding_with(machine, vorbis)
        self.assertTrue(rig.session.module_reads("slot_2", number))
        third = rig.skip("previous")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 32000 and rig.audio.running,
            until_ms=machine.milliseconds() + 2000))
        self.assertIsNotNone(rig.first_audio_after(third))
        self.assert_decoding_with(machine, dsp)
        self.assert_healthy(rig.session)

    def test_vorbis_player_opens_at_a_saved_position_and_pauses_without_reconfiguration(self):
        from unicorn.arm_const import UC_ARM_REG_R1
        rig, bridge = self.vorbis_rig()
        machine = rig.machine
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 1400))
        from unicorn import UC_HOOK_MEM_READ
        from unicorn.arm_const import UC_ARM_REG_PC
        waiting = machine.symbols["board_audio_vorbis_wait"]
        end = min(address for address in machine.symbols.values() if address > waiting)
        injected = []

        def late_old_slot(uc, access, address, size, value, user):
            pc = uc.reg_read(UC_ARM_REG_PC)
            if not injected and waiting <= pc < end:
                uc.mem_write(0x01020134, struct.pack("<5I", 1, 0, 0, 0, 64))
                injected.append(True)

        machine.uc.hook_add(UC_HOOK_MEM_READ, late_old_slot, None, 0x01020134, 0x01020137)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.running,
            until_ms=machine.milliseconds() + 2000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual(44100, rig.audio.rate)
        self.assertEqual(1, bridge.starts)
        self.assertEqual([True], injected)
        rig.press("play")
        self.assertGreater(rig.audio.suspend_depth, 0)
        rig.press("play")
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertEqual(1, bridge.starts)
        self.assert_healthy(rig.session)

    def test_vorbis_player_refuses_two_damaged_audio_modules(self):
        rig, bridge = self.vorbis_rig()
        number, vorbis = self.module(rig.machine, "ogg")
        for slot in ("slot_1", "slot_2"):
            rig.session.change_module(slot, number, 32, lambda byte: byte ^ 1)
        rig.open_songs()
        rig.play_song(1)
        self.assertGreater(bridge.starts, 0)
        self.assertEqual([], rig.audio.audible)
        self.assertFalse(vorbis.loaded(rig.machine))
        for slot in ("slot_1", "slot_2"):
            self.assertTrue(rig.session.module_reads(slot, number))
        self.assert_healthy(rig.session)

    def test_aiff_and_aifc_keep_pcm_and_dma_continuous_at_the_queue_boundary(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from pcm_fixture import aiff
        volume = Fat32Volume()
        pattern = [0, 2828, 4000, 2828, 0, -2828, -4000, -2828] * 1400
        volume.add_file("A.aiff", aiff(struct.pack(">" + "h" * len(pattern), *pattern),
                                         channels=1))
        volume.add_file("B.aifc", aiff(struct.pack("<" + "h" * len(pattern), *pattern),
                                         channels=1, compression=b"sowt"))
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        starts = []
        samples = self.capture_output(rig, 2 * len(pattern))
        rig.machine.hook_symbol("dmac_start_loop", lambda: starts.append(True))
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(650)
        self.assertEqual(1, len(starts))
        self.assertEqual(2 * len(pattern), len(samples))
        for index, sample in enumerate(samples):
            value = (pattern[index % len(pattern)] << 16) & 0xffffffff
            self.assertEqual((value, value), sample, index)
        self.assert_healthy(rig.session)

    def test_converted_files_keep_the_waveform_and_dma_continuous_at_the_queue_boundary(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        volume = Fat32Volume()
        pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * 250
        wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                          16, 1, 1, 8000, 16000, 2, 16, b"data", len(pcm)) + pcm
        volume.add_file("A.wav", wav)
        volume.add_file("B.wav", wav)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        starts = []
        factor = 4
        boundary = 2000 * factor
        total = 2 * boundary
        samples = self.capture_output(rig, total)
        machine.hook_symbol("dmac_start_loop", lambda: starts.append(machine.milliseconds()))
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(650)
        self.assertEqual(total, len(samples))
        self.assertEqual(1, len(starts), starts)
        period = 8 * factor
        for frame in range(boundary - 3 * period, boundary + 3 * period):
            self.assertEqual(samples[10 * period + frame % period], samples[frame], frame)
        self.assert_healthy(rig.session)

    def test_converted_stereo_matches_the_filter_and_leaves_core_0_mostly_idle(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        rate, total = 16000, 14400
        left = [index * 7919 % 20000 - 10000 for index in range(rate * 3)]
        right = [index * 104729 % 16000 - 8000 for index in range(rate * 3)]
        pcm = b"".join(struct.pack("<hh", *pair) for pair in zip(left, right))
        wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                          16, 1, 2, rate, rate * 4, 4, 16, b"data", len(pcm)) + pcm
        volume = Fat32Volume()
        volume.add_file("Speech.wav", wav)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        samples = self.capture_output(rig, total)

        def busy_us():
            return struct.unpack("<12I", machine.read_memory(machine.symbols["stats"], 48))[10]

        rig.open_songs()
        started = rig.play_song(1)
        machine.run(until=lambda: len(samples) >= total, until_ms=machine.milliseconds() + 3000)
        busy, since = busy_us(), machine.microseconds()
        rig.run_for(1000)
        share = (busy_us() - busy) / (machine.microseconds() - since)
        self.assertEqual(32000, rig.audio.rate)
        self.assertEqual([], rig.audio.underruns(started))
        got = [tuple((word - (word >> 31 << 32)) >> 8 for word in samples[frame])
               for frame in range(total)]
        wanted = self.converted_reference(([value << 8 for value in left],
                                           [value << 8 for value in right]), 2, total)
        self.assertEqual(wanted, got)
        self.assertLess(share, 0.2)
        self.assert_healthy(rig.session)

    def test_speech_plays_through_the_independent_audio_module_while_a_menu_module_changes(self):
        rig = self.speech_rig()
        number, dsp = self.module(rig.machine, "dsp")
        self.assertEqual(number, make_image.AUDIO_MODULE_NUMBER)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual(32000, rig.audio.rate)
        self.assertTrue(dsp.loaded(rig.machine))
        self.assertTrue(rig.session.module_reads("slot_1", number))
        rig.press("back", hold=1300)
        rig.press("previous")
        rig.press("play")
        _, settings = self.module(rig.machine, "settings")
        self.assertTrue(settings.loaded(rig.machine),
                        {overlay.name: overlay.loaded(rig.machine)
                         for overlay in rig.machine.modules})
        self.assertTrue(dsp.loaded(rig.machine))
        _, process = self.module(rig.machine, "process")
        self.assertTrue(process.loaded(rig.machine))
        rig.run_for(200)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def test_the_independent_audio_module_parses_and_seeks_real_aac_packets(self):
        from player_emulator.core1_bridge import CORE1_M4A, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R1
        raw = (PROJECT / "tests/fixtures/m4a_music/Aac Artist/Aac Album/02 Tail.m4a").read_bytes()
        volume = Fat32Volume()
        volume.add_file("A.m4a", raw)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        bridge = Core1Bridge(rig.audio,
                             {CORE1_M4A: self.elf.with_name("core1_m4a.bin").read_bytes()})
        machine = rig.machine
        self.assertNotIn("mp4_probe", machine.symbols)
        self.assertNotIn("mp4_cursor_seek", machine.symbols)
        self.assertNotIn("mp4_cursor_next", machine.symbols)
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 500))
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.rate == 44100 and rig.audio.running,
            until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertEqual([CORE1_M4A], bridge.started)
        _, dsp = self.module(machine, "dsp")
        self.assertTrue(dsp.loaded(machine))
        control = struct.unpack("<31I", machine.read_memory(0x01020100, 124))
        self.assertEqual((44100, 2, 24, 1024, 44100),
                         (control[1], control[2], control[3], control[4], control[6]))
        self.assertGreater(control[7], 0)
        self.assert_healthy(rig.session)

    def test_fragmented_m4b_plays_from_a_chapter_on_both_arm_cores(self):
        from player_emulator.core1_bridge import CORE1_M4A, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        from unicorn.arm_const import UC_ARM_REG_R0

        volume = Fat32Volume()
        volume.add_directory("Audiobooks")
        fixture = PROJECT / "tests/fixtures/m4b_fragmented.m4b"
        volume.add_file("Fragmented Book.m4b", fixture.read_bytes(), directory="Audiobooks")
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        bridge = Core1Bridge(rig.audio, {CORE1_M4A: self.elf.with_name("core1_m4a.bin").read_bytes()})
        machine = rig.machine
        requested = []
        def note_track():
            track = machine.reg(UC_ARM_REG_R0)
            requested.append(struct.unpack("<II", machine.read_memory(track + 4, 8)))

        machine.hook_symbol("hal_audio_play", note_track)
        rig.press("play")
        rig.press_many("next", MUSIC_AUDIOBOOKS_ROW)
        rig.press("play")
        rig.press("play", hold=1000)
        rig.press("next")
        frames = self.capture_played(rig, 4096)
        started = rig.press("play")
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.first_audio_after(started) is not None and len(frames) >= 4096,
            until_ms=machine.milliseconds() + 2000))
        self.assertEqual((400, 700), requested[0])
        self.assertTrue(any(any(frame) for frame in frames))
        self.assertEqual([CORE1_M4A], bridge.started)
        _, fragments = self.module(machine, "m4a_fragment")
        self.assertTrue(fragments.loaded(machine))
        self.assert_healthy(rig.session)

    def test_unavailable_flac_core_refuses_the_track_without_starting_output(self):
        rig = self.playback_rig()
        rig.machine.stub_symbol("board_core1_start_stream", lambda machine: 0)
        starts = rig.machine.trace("dmac_start_loop")
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(500)
        self.assertIsNone(rig.first_audio_after(mark))
        self.assertEqual(starts, [])
        self.assert_healthy(rig.session)

    def test_flac_header_and_seek_use_the_source_bank_with_slot_fallback(self):
        from unicorn.arm_const import UC_ARM_REG_R1
        rig = self.playback_rig()
        machine = rig.machine
        self.assertNotIn("flac_read_header", machine.symbols)
        self.assertNotIn("flac_seek", machine.symbols)
        number, source = self.module(machine, "source")
        rig.session.change_module("slot_1", number, 600, lambda byte: byte ^ 0xFF)
        headers, seeks = [], []
        machine.hook_symbol("flac_read_header", lambda: headers.append(source.loaded(machine)))
        machine.hook_symbol("flac_seek", lambda: seeks.append(source.loaded(machine)))
        machine.hook_symbol("hal_audio_play", lambda: machine.uc.reg_write(UC_ARM_REG_R1, 1000))
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: rig.audio.running, until_ms=machine.milliseconds() + 3000))
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertTrue(headers)
        self.assertTrue(seeks)
        self.assertTrue(all(headers + seeks))
        for slot in ("slot_1", "slot_2"):
            self.assertTrue(rig.session.module_reads(slot, number))
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def test_flac_refuses_missing_processing_banks_without_starting_output(self):
        rig = self.playback_rig()
        number, process = self.module(rig.machine, "process")
        for slot in ("slot_1", "slot_2"):
            rig.session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNone(rig.first_audio_after(started))
        self.assertFalse(process.loaded(rig.machine))
        self.assertEqual([], rig.audio.audible)
        for slot in ("slot_1", "slot_2"):
            self.assertTrue(rig.session.module_reads(slot, number))
        self.assert_healthy(rig.session)

    def test_flac_refuses_missing_source_banks_without_starting_output(self):
        rig = self.playback_rig()
        number, source = self.module(rig.machine, "source")
        for slot in ("slot_1", "slot_2"):
            rig.session.change_module(slot, number, 600, lambda byte: byte ^ 0xFF)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNone(rig.first_audio_after(started))
        self.assertFalse(source.loaded(rig.machine))
        self.assertEqual([], rig.audio.audible)
        for slot in ("slot_1", "slot_2"):
            self.assertTrue(rig.session.module_reads(slot, number))
        self.assert_healthy(rig.session)

    def test_converted_wav_to_flac_replaces_the_source_bank_and_keeps_pcm_continuous(self):
        import subprocess
        import tempfile
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        rate, factor = 22050, 2
        pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * 1654
        wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                          16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm
        with tempfile.TemporaryDirectory() as directory:
            encoded = Path(directory) / "B.flac"
            subprocess.run(["ffmpeg", "-v", "error", "-f", "wav", "-i", "pipe:0", "-c:a",
                            "flac", "-compression_level", "0", "-threads", "1", str(encoded)],
                           input=wav, check=True)
            flac = encoded.read_bytes()
        volume = Fat32Volume()
        volume.add_file("A.wav", wav)
        volume.add_file("B.flac", flac)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        number, source = self.module(machine, "source")
        dsp_number, dsp = self.module(machine, "dsp")
        headers, starts = [], []
        machine.hook_symbol("flac_read_header", lambda: headers.append(source.loaded(machine)))
        machine.hook_symbol("dmac_start_loop", lambda: starts.append(machine.milliseconds()))
        boundary = len(pcm) // 2 * factor
        samples = self.capture_output(rig, 2 * boundary)
        rig.open_songs()
        started = rig.play_song(1)
        rig.run_for(1500)
        self.assertEqual(2 * boundary, len(samples))
        self.assertEqual([True], headers)
        self.assertTrue(dsp.loaded(machine))
        self.assertTrue(rig.session.module_reads("slot_1", number))
        first = rig.session.module_span("slot_1", dsp_number)[0]
        self.assertGreaterEqual(rig.session.module_reads("slot_1", dsp_number).count((first, 1)), 2)
        self.assertEqual(1, len(starts))
        period = 8 * factor
        for frame in range(boundary - 3 * period, boundary + 3 * period):
            self.assertEqual(samples[10 * period + frame % period], samples[frame], frame)
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def damage_flac_program(self, session, slot):
        lba = session.layout[slot] + image_tests.make_image.CORE1_FLAC_OFFSET // 512 + 1
        sector = bytearray(session.disk.read(lba, 1))
        sector[40] ^= 0xFF
        session.disk.write(lba, bytes(sector))
        session.before = session.disk.snapshot()

    def test_ogg_to_flac_queue_reuses_the_audio_bank_only_after_ogg_is_finished(self):
        import subprocess
        import tempfile
        from player_emulator.core1_bridge import CORE1_FLAC, CORE1_VORBIS, Core1Bridge
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        vorbis = (PROJECT / "tests/fixtures/vorbis/seek44.ogg").read_bytes()
        page = vorbis.rfind(b"OggS")
        boundary = struct.unpack_from("<Q", vorbis, page + 6)[0]
        level = 9000
        wav = self.tagged_wav("B", "Next", 44100, 20, level)
        with tempfile.TemporaryDirectory() as directory:
            encoded = Path(directory) / "B.flac"
            subprocess.run(["ffmpeg", "-v", "error", "-f", "wav", "-i", "pipe:0", "-c:a",
                            "flac", "-threads", "1", str(encoded)], input=wav, check=True)
            flac = encoded.read_bytes()
        volume = Fat32Volume()
        volume.add_file("A.ogg", vorbis)
        volume.add_file("B.flac", flac)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        programs = {CORE1_FLAC: self.elf.with_name("core1.bin").read_bytes(),
                    CORE1_VORBIS: self.elf.with_name("core1_vorbis.bin").read_bytes()}
        bridge = Core1Bridge(rig.audio, programs)
        machine = rig.machine
        _, ogg = self.module(machine, "ogg")
        _, source = self.module(machine, "source")
        reads, headers, starts = [], [], []
        machine.hook_symbol("ogg_stream_read", lambda: reads.append(ogg.loaded(machine)))
        machine.hook_symbol("flac_read_header", lambda: headers.append(source.loaded(machine)))
        machine.hook_symbol("dmac_start_loop", lambda: starts.append(machine.milliseconds()))
        samples = self.capture_output(rig, boundary + 4410)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertEqual("condition met", machine.run(
            until=lambda: len(samples) == boundary + 4410,
            until_ms=machine.milliseconds() + 7000))
        self.assertEqual([CORE1_VORBIS, CORE1_FLAC], bridge.started)
        self.assertTrue(reads)
        self.assertTrue(all(reads))
        self.assertEqual([True], headers)
        self.assertEqual(1, len(starts))
        expected = (level << 8, -(level << 8))
        for frame in range(boundary + 1000, boundary + 4410, 97):
            self.assertEqual(expected, tuple(self.sample_value(word) for word in samples[frame]))
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)

    def test_flac_plays_from_the_second_core_program_copy_after_a_bad_crc(self):
        rig = self.playback_rig()
        self.damage_flac_program(rig.session, "slot_1")
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(500)
        self.assertIsNotNone(rig.first_audio_after(mark), {
            "active": rig.audio.core1.active, "starts": rig.audio.core1.starts,
            "requested": rig.audio.requested_program,
            "control": struct.unpack("<31I", rig.machine.read_memory(0x01020100, 124)),
            "core_pc": hex(rig.audio.core1.core.pc) if rig.audio.core1.core else None,
            "loaded": rig.machine.read_memory(0x01000000, 8).hex(),
            "faults": rig.machine.faults,
        })
        self.assertTrue(rig.audio.core1.active)
        self.assertIn(0, rig.audio.core1.started)
        self.assertEqual(rig.audio.underruns(mark), [])
        self.assert_healthy(rig.session)

    def test_two_bad_flac_program_copies_refuse_the_track_without_core_execution(self):
        rig = self.playback_rig()
        for slot in ("slot_1", "slot_2"):
            self.damage_flac_program(rig.session, slot)
        rig.open_songs()
        mark = rig.play_song(1)
        rig.run_for(500)
        self.assertIsNone(rig.first_audio_after(mark))
        self.assertEqual(rig.audio.core1.starts, 0)
        self.assert_healthy(rig.session)

    def test_id3v2_tagged_flac_plays_as_flac_with_consistent_read_stats(self):
        import subprocess
        import tempfile
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        wav = self.tagged_wav("Tagged", "Tagged", 44100, 15, 4000)
        with tempfile.TemporaryDirectory() as directory:
            encoded = Path(directory) / "raw.flac"
            subprocess.run(["ffmpeg", "-v", "error", "-f", "wav", "-i", "pipe:0", "-c:a",
                            "flac", "-compression_level", "0", "-threads", "1", str(encoded)],
                           input=wav, check=True)
            raw = encoded.read_bytes()
        id3v23 = b"ID3\x03\x00\x00\x00\x00\x00\x10" + bytes(16) + raw
        id3v24 = b"ID3\x04\x00\x00\x00\x00\x00\x10" + bytes(16) + raw
        volume = Fat32Volume()
        volume.add_file("A.flac", id3v23)
        volume.add_file("B.flac", id3v24)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        rig.open_songs()
        first = rig.play_song(1)
        rig.run_for(500)
        self.assertIsNotNone(rig.first_audio_after(first))
        self.assertEqual(0, rig.audio.requested_program)
        values = struct.unpack("<12I", rig.machine.read_memory(rig.machine.symbols["stats"], 48))
        blocks, read_max_us, read_total_us = values[3], values[8], values[9]
        self.assertGreater(blocks, 0)
        self.assertLessEqual(read_total_us // blocks, read_max_us)
        second = rig.skip("next")
        rig.run_for(400)
        self.assertIsNotNone(rig.first_audio_after(second))
        self.assertEqual(0, rig.audio.requested_program)
        self.assert_healthy(rig.session)

    def test_flac_to_wav_stops_core1_and_failed_play_shuts_down_idle_path(self):
        import subprocess
        import tempfile
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        first_wav = self.tagged_wav("Alpha", "Alpha", 44100, 15, 4000)
        wav = self.tagged_wav("Beta", "Beta", 44100, 15, 4000)
        third_wav = self.tagged_wav("Gamma", "Gamma", 44100, 15, 4000)
        with tempfile.TemporaryDirectory() as directory:
            first_path = Path(directory) / "A.flac"
            third_path = Path(directory) / "C.flac"
            for raw, out in ((first_wav, first_path), (third_wav, third_path)):
                subprocess.run(["ffmpeg", "-v", "error", "-f", "wav", "-i", "pipe:0", "-c:a",
                                "flac", "-compression_level", "0", "-threads", "1", str(out)],
                               input=raw, check=True)
            first_flac = first_path.read_bytes()
            third_flac = third_path.read_bytes()
        volume = Fat32Volume()
        volume.add_file("A.flac", first_flac)
        volume.add_file("B.wav", wav)
        volume.add_file("C.flac", third_flac)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        stops = machine.trace("dac_path_stop")
        rig.open_songs()
        first = rig.play_song(1)
        rig.run_for(300)
        self.assertIsNotNone(rig.first_audio_after(first))
        self.assertEqual(1, machine.read_memory(machine.symbols["using_core1"], 1)[0])
        self.assertTrue(rig.audio.core1.active)
        second = rig.skip("next")
        rig.run_for(300)
        self.assertIsNotNone(rig.first_audio_after(second))
        self.assertEqual(0, machine.read_memory(machine.symbols["using_core1"], 1)[0])
        self.assertFalse(rig.audio.core1.active)
        machine.stub_symbol("board_core1_start_stream", lambda current: 0)
        before_stops = len(stops)
        rig.skip("next")
        self.assertEqual(0, machine.read_memory(machine.symbols["transferring"], 1)[0])
        self.assertEqual(1, machine.read_memory(machine.symbols["path_up"], 1)[0])
        rig.run_for(3500)
        self.assertGreater(len(stops), before_stops)
        self.assertEqual(0, machine.read_memory(machine.symbols["path_up"], 1)[0])
        self.assert_healthy(rig.session)

    def test_stop_audio_path_powers_down_acodec_and_gates_audio_clocks(self):
        from player_emulator.dac_hardware import RealCs43198Bus
        from player_emulator.devices import GPIO_DATA, RegisterFile
        from player_emulator.machine import PAGE, TRAMPOLINE
        from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_PRIMASK, UC_ARM_REG_R0
        session = self.session()
        session.run_to_first_frame()
        session.run_to_home_screen()
        machine = session.machine
        acodec = RegisterFile()
        acodec.regs[0x200] = 1 << 2
        acodec.regs[0x214] = 0
        machine.map_device(RegisterFile(), 0x40030000, PAGE)
        machine.map_device(RealCs43198Bus(machine), 0x40040000, PAGE)
        machine.map_device(acodec, 0x40090000, PAGE)
        stopped_gates = (0x10, 0x11, 0x12, 0x13, 0x82, 0x83)
        kept_gates = (0x0E, 0x96)
        for gate in stopped_gates + kept_gates:
            machine.cru.write_word(0x80 + 4 * (gate // 16), 1 << (gate % 16 + 16))
        returned = TRAMPOLINE + 0x904
        machine.add_address_hook(returned, lambda: machine.stop("dac API returned"))

        def invoke(symbol, r0=None):
            self.assertEqual("condition met", machine.run(
                until=lambda: machine.exception_depth == 0 and machine.reg(UC_ARM_REG_PRIMASK) == 0,
                until_ms=machine.milliseconds() + 2000))
            context = machine.uc.context_save()
            if r0 is not None:
                machine.uc.reg_write(UC_ARM_REG_R0, r0)
            machine.uc.reg_write(UC_ARM_REG_LR, returned | 1)
            machine.uc.reg_write(UC_ARM_REG_PC, machine.symbols[symbol] | 1)
            self.assertEqual("dac API returned", machine.run(until_ms=machine.milliseconds() + 2000))
            machine.uc.context_restore(context)

        machine.uc.mem_write(machine.symbols["guarded"], b"\x01")
        invoke("dac_path_output_on")
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        invoke("dac_path_set_muted", 0)
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        machine.uc.mem_write(machine.symbols["guarded"], b"\x00")
        invoke("dac_path_output_on")
        self.assertEqual(1, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        invoke("dac_path_set_muted", 0)
        self.assertEqual(0, machine.gpio[2].regs.get(GPIO_DATA, 0) >> 1 & 1)
        invoke("dac_path_stop")
        self.assertEqual(0, acodec.regs[0x200] & (1 << 2))
        self.assertEqual((1 << 2) | (1 << 0), acodec.regs[0x214] & ((1 << 2) | (1 << 0)))
        for gate in stopped_gates:
            word = machine.cru.regs.get(0x80 + 4 * (gate // 16), 0)
            self.assertEqual(1, word >> (gate % 16) & 1, hex(gate))
        for gate in kept_gates:
            word = machine.cru.regs.get(0x80 + 4 * (gate // 16), 0)
            self.assertEqual(0, word >> (gate % 16) & 1, hex(gate))
        self.assert_healthy(session)



if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
