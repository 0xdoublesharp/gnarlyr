import json
import statistics
import struct
import sys
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness, IDENTITY, KEY_NEXT, MUSIC_ALL_SONGS_ROW, MUSIC_COVER_FLOW_ROW,
    main, settings_file,
)

PLAYER_PUSH_NS_PER_PIXEL = 180
SONGS = 400
SCREEN_MHZ = 96
MOTION_MHZ = 200
SLIDE_INTERVAL_MAX_MS = 34
SLIDE_INTERVAL_SD_MS = 3.0
FLING_INTERVAL_MIN_MS = 70
FLING_INTERVAL_MAX_MS = 110
SLIDE_STEP_MAX_PX = 80
FLING_MS = 2500
COVER_FLOW_HOLD_MS = 1500
COVER_FLOW_START_FRAMES = 3
COVER_FLOW_STEPS = 12
WAVE_RATE = 44100
WAVE_SECONDS = 20
COVER_FLOW_STEP_MS = 80
COVER_FLOW_FRAME_MS = 33
COVER_FLOW_ONE = 256
COVER_FLOW_IN_VIEW = 5 * COVER_FLOW_ONE // 2
COVER_SLOTS = 7
COVER_SLOT_HEADER = 8
COVER_SLOT_BYTES = COVER_SLOT_HEADER + 56 * 56 * 2
COVER_SIZE_HALF = 1
COVER_STATE_EMPTY = 0
COVER_STATES_DRAWN = (1, 3)
LIBRARY_READS = ("library_read_album", "library_read_group", "library_read_string")
COVER_FLOW_READS_PER_FRAME = 24
SONG_LIST_HELD_READS = 300


@lru_cache(maxsize=1)
def cover_records(keys):
    import cover_export
    records = {}
    for index, key in enumerate(keys):
        red, green, blue = index * 37 % 256, index * 91 % 256, index * 53 % 256
        full = [cover_export.rgb565((red + column) % 256, (green + row) % 256, blue)
                for row in range(cover_export.FULL_SIZE) for column in range(cover_export.FULL_SIZE)]
        half = full[::2][:cover_export.HALF_SIZE * cover_export.HALF_SIZE]
        records[key] = cover_export.pack_pixels(full) + cover_export.pack_pixels(half)
    return cover_export.encode_records(records)


def tone_wave():
    pcm = struct.pack("<8h", 0, 0, 2828, 2828, 0, 0, -2828, -2828) * (WAVE_RATE * WAVE_SECONDS // 4)
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ", 16, 1, 2,
                       WAVE_RATE, WAVE_RATE * 4, 4, 16, b"data", len(pcm)) + pcm


def library_volume(count, version, covers=False):
    import echo_sync
    import library_index
    from player_emulator.fat_volume import Fat32Volume
    tracks = []
    for index in range(count):
        letter = chr(ord('A') + min(25, index * 26 // count))
        name = f"{letter} artist {index:05d}"
        tracks.append(library_index.TrackInfo(
            path=f"Music/{index:05d}.wav", title=f"{letter} song {index:05d}", artist=name,
            album_artist=name, album=f"{letter} album {index:05d}", genre="Rock", year=2000,
            disc=1, number=1, duration_ms=60000))
    database = library_index.encode_library(library_index.build_library(tracks))
    volume = Fat32Volume()
    volume.add_directory(IDENTITY.data_directory)
    volume.add_file("library.db", database, None, IDENTITY.data_directory)
    record = (b"DSS2" + bytes(12) + version.encode()[:15].ljust(16, b"\0") + bytes(20) +
              struct.pack("<I", echo_sync.FOLDER_ORDER_REVISION))
    volume.add_file("scan.bin", record, 4096, IDENTITY.data_directory)
    if covers:
        import cover_export
        keys = tuple(cover_export.album_key(track.album_artist, track.album) for track in tracks)
        volume.add_file("covers.bin", cover_records(keys), None, IDENTITY.data_directory)
        volume.add_directory("Music")
        volume.add_file("00000.wav", tone_wave(), None, "Music")
    return volume


class MotionWatch:
    def __init__(self, machine):
        from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1,
                                       UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)
        self.machine = machine
        self.frames = []
        self.current = None
        self.pushes = []
        self.open_push = None
        self.returns = set()
        self.reg = {"lr": UC_ARM_REG_LR, "r0": UC_ARM_REG_R0, "r1": UC_ARM_REG_R1,
                    "r2": UC_ARM_REG_R2, "r3": UC_ARM_REG_R3, "sp": UC_ARM_REG_SP}
        machine.hook_symbol("frame_stats_record", self.stats)
        machine.hook_symbol("frame_pacer_done", self.done)
        machine.hook_symbol("hal_display_write", self.push)
        machine.hook_symbol("list_view_draw", self.list_drawn)
        machine.hook_symbol("cover_flow_draw_order", self.flow_drawn)
        machine.hook_symbol("draw_shifted", self.shifted)

    def shifted(self):
        frame = self.frame()
        if frame["offset"] is None:
            x = self.value("r2")
            frame["offset"] = abs(x - (1 << 32) if x >= 1 << 31 else x)

    def value(self, name):
        return self.machine.reg(self.reg[name])

    def frame(self):
        if self.current is None:
            self.current = {"start_us": self.machine.microseconds(), "pushes": [],
                            "core_hz": self.machine.core_hz, "offset": None}
        return self.current

    def stats(self):
        pointer, value = self.value("r0"), self.value("r1")
        frame = self.frame()
        frame.setdefault("stats", []).append((pointer, value))
        if len(frame["stats"]) >= 4 and frame.get("now_ms") is not None:
            self.frames.append(frame)
            self.current = None

    def done(self):
        frame = self.frame()
        frame["now_ms"] = self.value("r1")
        frame["changed"] = bool(self.value("r2"))
        frame["urgent"] = bool(self.value("r3"))
        frame["end_us"] = self.machine.microseconds()

    def push(self):
        machine = self.machine
        back = self.value("lr") & ~1
        self.open_push = {"start_us": machine.microseconds(), "sp": self.value("sp"),
                          "area": (self.value("r0"), self.value("r1"), self.value("r2"),
                                   self.value("r3"))}
        if back not in self.returns:
            self.returns.add(back)
            machine.add_address_hook(back, self.pushed)

    def pushed(self):
        push = self.open_push
        if push is None or push["sp"] != self.value("sp"):
            return
        self.open_push = None
        push["end_us"] = self.machine.microseconds()
        del push["sp"]
        self.pushes.append(push)
        self.frame()["pushes"].append(push)

    def list_drawn(self):
        frame = self.frame()
        if frame["offset"] is None:
            view = self.value("r0")
            frame["offset"] = struct.unpack("<ii", self.machine.read_memory(view + 12, 8))

    def flow_drawn(self):
        frame = self.frame()
        if frame["offset"] is None:
            position = self.value("r0")
            frame["offset"] = position - (1 << 32) if position >= 1 << 31 else position

    def since(self, start_ms, end_ms=None):
        return [frame for frame in self.frames if frame["start_us"] >= start_ms * 1000 and
                (end_ms is None or frame["start_us"] <= end_ms * 1000)]


class CoverWatch:
    def __init__(self, machine):
        from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                       UC_ARM_REG_R3)
        self.machine = machine
        self.reg = {"r0": UC_ARM_REG_R0, "r1": UC_ARM_REG_R1,
                    "r2": UC_ARM_REG_R2, "r3": UC_ARM_REG_R3}
        self.slots = None
        self.reads = []
        self.frames = []
        machine.hook_symbol("cover_cache_read", self.read)
        machine.hook_symbol("cover_flow_draw_order", self.drawn)

    def value(self, name):
        return self.machine.reg(self.reg[name])

    def read(self):
        if self.value("r2") & 0xFF != COVER_SIZE_HALF:
            return
        cache, pixels = self.value("r0"), self.value("r3")
        self.slots = cache + (pixels - COVER_SLOT_HEADER - cache) % COVER_SLOT_BYTES
        self.reads.append(self.machine.milliseconds())

    def slot(self, position):
        address = self.slots + position % COVER_SLOTS * COVER_SLOT_BYTES
        return struct.unpack("<iHBB", self.machine.read_memory(address, COVER_SLOT_HEADER))

    def drawn(self):
        position, count = self.value("r0"), self.value("r1")
        position -= (1 << 32) if position >= 1 << 31 else 0
        if self.slots is None or (self.frames and self.frames[-1]["raw"] == position):
            return
        center = (position + COVER_FLOW_ONE // 2) // COVER_FLOW_ONE
        visible = [album for album in range(max(center - 3, 1), min(center + 4, count))
                   if abs(album * COVER_FLOW_ONE - position) < COVER_FLOW_IN_VIEW]
        held = {album: self.slot(album) for album in visible}
        self.frames.append({"ms": self.machine.milliseconds(), "raw": position,
                            "position": position / COVER_FLOW_ONE,
                            "strange": sum(slot[0] != album or slot[2] not in COVER_STATES_DRAWN
                                           for album, slot in held.items()),
                            "empty": sum(slot[2] == COVER_STATE_EMPTY for slot in held.values())})


def pixels_of(frame):
    return sum(push["area"][2] * push["area"][3] for push in frame["pushes"])


def summary(frames, offsets=None):
    sent = [frame for frame in frames if frame["pushes"]]
    starts = [frame["start_us"] for frame in sent]
    gaps = [(later - earlier) / 1000 for earlier, later in zip(starts, starts[1:])]
    model = [pixels_of(frame) * PLAYER_PUSH_NS_PER_PIXEL / 1e6 for frame in sent]
    drawn = [(frame["end_us"] - frame["start_us"]) / 1000 for frame in sent]
    emulated_push = [sum(push["end_us"] - push["start_us"] for push in frame["pushes"]) / 1000
                     for frame in sent]
    result = {
        "frames": len(sent),
        "interval_mean_ms": round(statistics.mean(gaps), 2) if gaps else None,
        "interval_sd_ms": round(statistics.pstdev(gaps), 2) if gaps else None,
        "interval_max_ms": round(max(gaps), 2) if gaps else None,
        "interval_min_ms": round(min(gaps), 2) if gaps else None,
        "intervals_ms": [round(gap, 1) for gap in gaps],
        "render_ms": [round(value, 1) for value in drawn],
        "emulated_push_ms": [round(value, 2) for value in emulated_push],
        "strips": [len(frame["pushes"]) for frame in sent],
        "pixels": [pixels_of(frame) for frame in sent],
        "player_push_model_ms": [round(value, 1) for value in model],
        "core_mhz": [frame["core_hz"] // 1000000 for frame in sent],
        "now_ms": [frame["now_ms"] for frame in sent],
        "stats_us": [[value for _, value in frame["stats"]] for frame in sent],
    }
    if offsets is not None:
        values = [offsets(frame) for frame in sent]
        result["offsets"] = values
        steps = [later - earlier for earlier, later in zip(values, values[1:])
                 if isinstance(later, int) and isinstance(earlier, int)]
        result["steps"] = steps
    return result


class PlayerImageTest(PlayerImageHarness):
    def motion_rig(self, covers=False, transition=None):
        from player_emulator.playback import Rig
        holder = {}

        def prepare(machine):
            holder["watch"] = MotionWatch(machine)

        volume = library_volume(SONGS, IDENTITY.version + "-" + self.build_tag(), covers)
        if transition is not None:
            volume.add_file("settings.bin", settings_file(0, b61=transition), 4096,
                            IDENTITY.data_directory)
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs, prepare=prepare, boot=False)
        self.dismiss_welcome(rig)
        rig.machine.dmac.model_push_time(PLAYER_PUSH_NS_PER_PIXEL)
        rig.settle(1000)
        return rig, holder["watch"]

    def report(self, name, result):
        print("\n[motion %s] %s" % (name, json.dumps(result)))

    def assert_even_slide(self, result):
        self.assertEqual({MOTION_MHZ}, set(result["core_mhz"]), result)
        self.assertLessEqual(result["interval_max_ms"], SLIDE_INTERVAL_MAX_MS, result)
        self.assertLessEqual(result["interval_sd_ms"], SLIDE_INTERVAL_SD_MS, result)
        steps = [step for step in result["steps"] if step > 0]
        self.assertLessEqual(max(steps), SLIDE_STEP_MAX_PX, result)

    def test_a_slide_at_rest_moves_at_the_full_clock_in_even_frames(self):
        rig, watch = self.motion_rig()
        reads = []
        rig.machine.hook_symbol("emmc_read", lambda: reads.append(rig.machine.microseconds()))
        for key, name in (("play", "slide forward"), ("back", "slide back")):
            start = rig.press(key)
            frames = [frame for frame in watch.since(start) if isinstance(frame["offset"], int)]
            result = summary(frames, lambda frame: frame["offset"])
            self.report(name, result)
            self.assert_even_slide(result)
            self.assertEqual([], [stamp for stamp in reads
                                  if frames[0]["start_us"] <= stamp <= frames[-1]["start_us"]])
        rig.settle(1000)
        self.assertEqual(SCREEN_MHZ * 1000000, rig.machine.pll_hz())
        self.assert_healthy(rig.session)

    def test_screen_transitions_finish_on_the_same_content_and_measure_pushes(self):
        settled = {}
        for mode, name in ((4, "off"), (0, "horizontal"), (1, "vertical"), (2, "wipe"),
                           (3, "fade")):
            with self.subTest(mode=name):
                rig, watch = self.motion_rig(transition=mode)
                machine = rig.machine
                starts = []
                machine.hook_symbol("app_start_slide",
                                    lambda: starts.append(machine.microseconds() / 1000))
                for key in ("play", "back"):
                    count = len(starts)
                    rig.press(key)
                    rig.settle(350)
                    self.assertEqual(len(starts), count + 1)
                    result = summary(watch.since(starts[-1], starts[-1] + 260))
                    self.report(f"{name} {key}", result)
                    if mode == 4:
                        self.assertEqual(result["frames"], 1, result)
                    else:
                        self.assertGreater(result["frames"], 1, result)
                    content = tuple(machine.panel.frame[480 * 48:])
                    if key in settled:
                        self.assertTrue(settled[key] == content, (name, key))
                    else:
                        settled[key] = content
                self.assert_healthy(rig.session)

    def test_held_list_steps_come_evenly_and_never_at_the_coasting_clock(self):
        rig, watch = self.motion_rig()
        machine = rig.machine
        rig.press("play")
        rig.press_many("next", MUSIC_ALL_SONGS_ROW)
        rig.press("play")
        rig.settle(1000)
        start = machine.milliseconds() + 20
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=FLING_MS)
        rig.run_for(FLING_MS + 100)
        rig.settle()
        result = summary(watch.since(start), lambda frame: frame["offset"])
        self.report("list fling", result)
        self.assertGreater(result["frames"], 10, result)
        self.assertGreaterEqual(min(result["core_mhz"]), SCREEN_MHZ, result)
        repeats = result["intervals_ms"][1:]
        self.assertGreaterEqual(min(repeats), FLING_INTERVAL_MIN_MS, result)
        self.assertLessEqual(max(repeats), FLING_INTERVAL_MAX_MS, result)
        self.assert_healthy(rig.session)

    def open_cover_flow(self, rig):
        rig.press("play")
        rig.press_many("next", MUSIC_COVER_FLOW_ROW)
        rig.press("play")
        rig.settle(1500)

    def ready_cover_flow(self):
        rig, watch = self.motion_rig(covers=True)
        covers = CoverWatch(rig.machine)
        self.open_cover_flow(rig)
        return rig, watch, covers

    def shown_covers(self, covers, start):
        shown = [frame for frame in covers.frames if frame["ms"] >= start]
        self.assertGreater(len(shown), COVER_FLOW_STEPS)
        return shown

    def test_cover_flow_steps_show_every_cover_as_itself(self):
        rig, watch, covers = self.ready_cover_flow()
        machine = rig.machine
        start = machine.milliseconds()
        for step in range(COVER_FLOW_STEPS):
            machine.press_key(KEY_NEXT, delay_ms=20 + step * COVER_FLOW_STEP_MS, hold_ms=45)
        rig.run_for(COVER_FLOW_STEPS * COVER_FLOW_STEP_MS + 20)
        result = summary(watch.since(start), lambda frame: frame["offset"])
        shown = self.shown_covers(covers, start)
        result["strange"] = [frame["strange"] for frame in shown]
        self.report("cover flow covers steps", result)
        self.assertGreater(shown[-1]["position"] - shown[0]["position"], COVER_FLOW_STEPS - 2, result)
        self.assertEqual(0, sum(result["strange"]), result)
        self.assertLess(result["interval_mean_ms"], COVER_FLOW_FRAME_MS, result)
        self.assert_healthy(rig.session)

    def test_cover_flow_held_never_shows_an_empty_cover(self):
        rig, watch, covers = self.ready_cover_flow()
        machine = rig.machine
        start = machine.milliseconds() + 20
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=COVER_FLOW_HOLD_MS)
        rig.run_for(COVER_FLOW_HOLD_MS + 1000)
        result = summary(watch.since(start, start + COVER_FLOW_HOLD_MS), lambda frame: frame["offset"])
        result["update_us"] = [stats[0] for stats in result["stats_us"]]
        shown = self.shown_covers(covers, start)
        result["reads"] = len([stamp for stamp in covers.reads if stamp >= start])
        self.report("cover flow covers hold", result)
        self.assertGreater(shown[-1]["position"] - shown[0]["position"], 2 * COVER_FLOW_STEPS, result)
        self.assertEqual(0, sum(frame["empty"] for frame in shown), result)
        self.assertEqual(0, shown[-1]["strange"], result)
        self.assertLessEqual(result["reads"], len(shown) + 1, result)
        self.assert_healthy(rig.session)

    def test_music_plays_without_a_gap_while_cover_flow_loads_covers(self):
        rig, watch, covers = self.ready_cover_flow()
        machine = rig.machine
        rig.press_many("play", 2)
        rig.run_for(1500)
        rig.press_many("back", 2)
        rig.settle(500)
        start = machine.milliseconds()
        for step in range(COVER_FLOW_STEPS):
            machine.press_key(KEY_NEXT, delay_ms=20 + step * COVER_FLOW_STEP_MS, hold_ms=45)
        rig.run_for(COVER_FLOW_STEPS * COVER_FLOW_STEP_MS + 500)
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=COVER_FLOW_HOLD_MS)
        rig.run_for(COVER_FLOW_HOLD_MS + 1000)
        shown = self.shown_covers(covers, start)
        levels = [level for stamp, level in rig.audio.levels if stamp >= start]
        self.report("cover flow music", {"levels": len(levels), "least": min(levels, default=None),
                                         "rate": rig.audio.rate, "frames": len(shown)})
        self.assertGreater(len(levels), 0)
        self.assertGreater(shown[-1]["position"] - shown[0]["position"], 3 * COVER_FLOW_STEPS)
        self.assertGreater(len([stamp for stamp in covers.reads if stamp >= start]), COVER_FLOW_STEPS)
        self.assertEqual([], rig.audio.underruns(start))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(0, sum(frame["empty"] for frame in shown))
        self.assert_healthy(rig.session)

    def watch_library_reads(self, machine):
        reads = []
        for name in LIBRARY_READS:
            machine.hook_symbol(name, lambda: reads.append(machine.microseconds()))
        return reads

    def held_reads(self, rig, watch, reads, name):
        machine = rig.machine
        start = machine.milliseconds() + 20
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=COVER_FLOW_HOLD_MS)
        rig.run_for(COVER_FLOW_HOLD_MS + 1000)
        end = start + COVER_FLOW_HOLD_MS
        result = summary(watch.since(start, end), lambda frame: frame["offset"])
        result["update_us"] = [stats[0] for stats in result["stats_us"]]
        result["library_reads"] = len([stamp for stamp in reads if start * 1000 <= stamp <= end * 1000])
        self.report(name, result)
        return result

    def test_a_held_cover_flow_draws_its_letter_without_reading_the_library(self):
        rig, watch = self.motion_rig(covers=True)
        reads = self.watch_library_reads(rig.machine)
        self.open_cover_flow(rig)
        result = self.held_reads(rig, watch, reads, "cover flow hold reads")
        self.assertGreater(result["frames"], COVER_FLOW_HOLD_MS / FLING_INTERVAL_MIN_MS, result)
        self.assertLessEqual(result["library_reads"],
                             result["frames"] * COVER_FLOW_READS_PER_FRAME, result)
        self.assert_healthy(rig.session)

    def test_a_held_song_list_draws_its_letter_without_reading_the_library(self):
        rig, watch = self.motion_rig()
        reads = self.watch_library_reads(rig.machine)
        rig.press("play")
        rig.press_many("next", MUSIC_ALL_SONGS_ROW)
        rig.press("play")
        rig.settle(1000)
        result = self.held_reads(rig, watch, reads, "song list hold reads")
        self.assertLessEqual(result["library_reads"], SONG_LIST_HELD_READS, result)
        self.assert_healthy(rig.session)

    def test_cover_flow_moves_at_the_full_clock_after_its_first_frames(self):
        rig, watch = self.motion_rig()
        machine = rig.machine
        rig.press("play")
        rig.press_many("next", MUSIC_COVER_FLOW_ROW)
        rig.press("play")
        rig.settle(1500)
        start = machine.milliseconds() + 20
        machine.press_key(KEY_NEXT, delay_ms=20, hold_ms=COVER_FLOW_HOLD_MS)
        rig.run_for(COVER_FLOW_HOLD_MS + 1000)
        result = summary(watch.since(start), lambda frame: frame["offset"])
        self.report("cover flow hold", result)
        self.assertIn(MOTION_MHZ, result["core_mhz"][COVER_FLOW_START_FRAMES:], result)
        rig.settle(1000)
        self.assertEqual(SCREEN_MHZ * 1000000, machine.pll_hz())
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
