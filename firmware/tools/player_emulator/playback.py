from collections import Counter

from . import music_menu
from .audio import AudioPath
from .profiles import board_of_image
from .real_volume import real_volume
from .snapshot import capture_rig_snapshot, restore_rig_snapshot

KEYS = {"play": 250, "menu": 350, "back": 500, "previous": 35, "next": 100}
NEO_VOLUME_KEYS = {"next": 25, "previous": 150}
CHORD_STEP_MS = 150
QUIET_MS = 300
SETTLE_LIMIT_MS = 4000
ANIMATION_REPEATS = 2
NEO_DOUBLE_MS = 260
TAP_MS = 150
NEO_TAP_MS = 50
MUSIC_ENTRIES_BEFORE_SONGS = music_menu.row("STR_ALL_SONGS")
ALBUM_COUNT = 2


class Rig:
    def __init__(self, session_module, image, elf, usb_overlay_elf=None, volume=None,
                 module_elfs=(), prepare=None, *, board=None, boot=True, real_dac=True,
                 real_dmac=True):
        volume = volume or real_volume(playable=True, album_count=ALBUM_COUNT)
        self.session = session_module.Session(image, elf, usb_overlay_elf=usb_overlay_elf,
                                              volume=volume, module_elfs=module_elfs,
                                              board=board or board_of_image(image))
        self.machine = self.session.machine
        if self.machine.board.has_balanced:
            self.machine.balanced_plugged = True
        else:
            self.machine.single_ended_plugged = True
        self.audio = AudioPath(self.machine, real_dac=real_dac, real_dmac=real_dmac)
        self.steps = self.machine.trace("app_step")
        if prepare is not None:
            prepare(self.machine)
        if boot:
            self.boot()

    def boot(self):
        self.session.run_to_first_frame()
        self.session.run_to_home_screen()
        self.settle(1000)

    def snapshot(self):
        return capture_rig_snapshot(self)

    def restore(self, snapshot):
        restore_rig_snapshot(self, snapshot)

    def settle(self, quiet=QUIET_MS):
        """Wait until the screen stops changing. Narrow or repeating areas belong to animations."""
        machine = self.machine
        start = machine.milliseconds()
        seen = Counter()
        drawn = len(machine.panel.windows)
        last = start

        def done():
            nonlocal drawn, last
            now = machine.milliseconds()
            windows = machine.panel.windows
            for window in windows[drawn:]:
                area = (window.columns, window.rows)
                seen[area] += 1
                if 2 * window.width >= machine.panel.width and seen[area] <= ANIMATION_REPEATS:
                    last = now
            drawn = len(windows)
            return now - last >= quiet or now - start > SETTLE_LIMIT_MS

        machine.run(until=done)

    def press(self, name, hold=TAP_MS):
        start = self.machine.milliseconds()
        if self.machine.board.has_wheel:
            if name == "play":
                end = self.machine.press_neo_select(delay_ms=20, hold_ms=NEO_TAP_MS if hold == TAP_MS else hold)
            elif name == "next":
                end = self.machine.rotate_wheel(1, delay_ms=20, step_ms=5)
            elif name == "previous":
                end = self.machine.rotate_wheel(-1, delay_ms=20, step_ms=5)
            elif name in ("menu", "back"):
                self.machine.press_key(150, delay_ms=20, hold_ms=140)
                self.machine.rotate_wheel(1 if name == "menu" else -1, delay_ms=70, step_ms=5)
                end = start + 160
            elif name == "vol_up":
                self.machine.press_key(25, delay_ms=20, hold_ms=hold)
                end = start + 20 + hold
            else:
                self.machine.press_key(150, delay_ms=20, hold_ms=hold)
                end = start + 20 + hold
            self.machine.run(until_ms=end + 50 + (NEO_DOUBLE_MS if name == "play" else 0))
            self.settle()
            return start + 20
        self.machine.press_key(KEYS[name], delay_ms=20, hold_ms=hold)
        self.machine.run(until_ms=start + 20 + hold + 50)
        self.settle()
        return start + 20

    def press_many(self, name, count):
        for _ in range(count):
            self.press(name)

    def open_songs(self):
        self.press("play")
        self.press_many("next", MUSIC_ENTRIES_BEFORE_SONGS)
        self.press("play")

    def play_song(self, number):
        self.press_many("next", number - 1)
        return self.press("play")

    def skip(self, name):
        start = self.machine.milliseconds()
        if self.machine.board.has_wheel:
            self.machine.press_neo_select(delay_ms=20, hold_ms=3 * CHORD_STEP_MS)
            self.machine.press_key(NEO_VOLUME_KEYS[name], delay_ms=20 + CHORD_STEP_MS,
                                   hold_ms=CHORD_STEP_MS)
            self.machine.run(until_ms=start + 120 + 3 * CHORD_STEP_MS)
            self.settle()
            return start + 20
        steps = [(KEYS["play"], CHORD_STEP_MS), (KEYS[name], CHORD_STEP_MS),
                 (KEYS["play"], CHORD_STEP_MS)]
        released = self.machine.press_ladder(steps)
        self.machine.run(until_ms=released + 100)
        self.settle()
        return start + 20

    def scroll(self, name, count):
        start = self.machine.milliseconds()
        for _ in range(count):
            self.machine.press_key(KEYS[name], delay_ms=10, hold_ms=100)
            self.run_for(160)
        return start

    def run_for(self, milliseconds):
        self.machine.run(until_ms=self.machine.milliseconds() + milliseconds)

    def longest_gap(self, since, until=None):
        stamps = [stamp for stamp in self.steps if stamp >= since and (until is None or stamp <= until)]
        gaps = [later - earlier for earlier, later in zip(stamps, stamps[1:])]
        return max(gaps) if gaps else 0

    def first_audio_after(self, stamp):
        later = [value for value in self.audio.audible if value >= stamp]
        return later[0] if later else None

    def fat_sector_reads(self, since, until):
        session = self.session
        first = session.layout["volume_start"] + 32
        last = first + session.volume.fat_sectors
        return sum(count for stamp, lba, count in session.card.read_log
                   if since <= stamp < until and first <= lba < last)

    def data_sector_reads(self, since, until):
        session = self.session
        first = session.layout["volume_start"] + session.volume.data_start
        return sum(count for stamp, lba, count in session.card.read_log
                   if since <= stamp < until and lba >= first)


class PlaybackSnapshot:
    """Reuse one booted rig for a sweep. Restore before configuring each variation."""

    def __init__(self, rig):
        self._rig = rig
        self._snapshot = rig.snapshot()

    def restore(self):
        self._rig.restore(self._snapshot)
        return self._rig
