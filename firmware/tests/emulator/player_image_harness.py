import argparse
import importlib.util
import math
import struct
import sys
import tempfile
import unittest
from collections import OrderedDict
from functools import lru_cache, partial
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / "tools"))
sys.path.insert(0, str(PROJECT.parent / "tools"))

import echo_debug
import image_artifacts
import lang_pack
import make_image
from fnv import FNV_PRIME, fnv1a
from identity import IDENTITY
from player_emulator import music_menu, native_mode

SKIP_EXIT_CODE = 77
BOOT_CACHE_LIMIT = 4
DEFAULT_IMAGE = PROJECT / "build" / "device" / IDENTITY.update_file
DEFAULT_ELF = PROJECT / "build" / "device" / "platform" / "device" / "echo_device.elf"
DEFAULT_USB_OVERLAY_ELF = DEFAULT_ELF.with_name("echo_usb_overlay.elf")
CONFIG = {"image": DEFAULT_IMAGE, "elf": DEFAULT_ELF, "usb_overlay_elf": DEFAULT_USB_OVERLAY_ELF}

FIRST_FRAME_LIMIT_MS = 1000
DEEP_TRACK = 12
FIRST_AUDIO_LIMIT_MS = 1500
TRACK_GAP_LIMIT_MS = 1000
FADE_LIMIT_MS = 1500
STANDBY_MS = 30000
STANDBY_RATE = 44100
STANDBY_SECONDS = 45
STANDBY_RESUME_LIMIT_MS = 400
DAC_MUTED = 0xFF
DAC_RAMP_STEP = 6
KEY_TAP_MS = 150
SCAN_RECORD_POLL_MS = 100
FAT_READS_PER_SECOND_LIMIT = 40
SPIN_POLLS_PER_REST = 10
WAIT_REST_TOLERANCE_MS = 1
KEY_PRESS_DELAY_MS = 20
CLOCK_MILLISECONDS_OFFSET = 12
DATA_READS_PER_SECOND_MINIMUM = 250
WIDTH = 480
HEIGHT = 222
FIRST_ROW = 49
LAST_ROW = FIRST_ROW + HEIGHT - 1
SLOT_SECTORS = 0x2800
CHUNK_SECTORS = 16
BACKLIGHT_HZ = 25000
MINI_STOCK_SIZE = 0x2000004
BOTH_SLOTS_REQUEST = "BOTHSLOT.REQ"
TRIAL_PATH = "/" + IDENTITY.data_directory + "/trial.bin"
TRIAL_RUNNING = 1
TRIAL_PROMOTING = 2
TRIAL_ROLLED_BACK = 3
LOADER_FLAG_VALUE = 0xFFFF18AF
LOADER_FLAG_REGISTER = 0x4C
LOADER_SELECT_REGISTER = 0xC4
LOADER_SELECT_VALUE = 0x01000000
PWM_PERIOD = 0x04
PWM_DUTY = 0x08
MOTION_MAX_SIDE = 104
MOTION_FRAME_MS = 72
MOTION_SETTLE_MS = 1000
MOTION_MEASURE_MS = 3000
MOTION_LOAD_LIMIT_PERCENT = 8
STORE_WORKING = 1
HOME_LISTENING_ROW = 2
HOME_USB_MODE_ROW = 3
HOME_LISTENING_WITH_TRACK_ROW = HOME_LISTENING_ROW + 2
STATS_MOMENTS_ROW = 5
LISTENING_EXPORT_ROW = 4
PWM_CONTROL = 0x0C
PWM_RUN = 0x10003
GPIO_DATA = 0x00
MADCTL_CHOICES = (0x28, 0x68)
MADCTL_COMMAND = 0x36
MADCTL_SWAP = 0x20
MADCTL_MIRROR_ROWS = 0x80
MADCTL_MIRROR_COLUMNS = 0x40
PORTRAIT_COLUMNS = (FIRST_ROW, FIRST_ROW + HEIGHT - 1)
PORTRAIT_LAST_ROW = WIDTH - 1
SETTINGS_VERSION = 1
SETTINGS_ORIENTATION_FIELD = 26
SETTINGS_FILE_BYTES = 78
SETTINGS_EXTENSION = bytes((0x07, 24, 15, 0, 0x60, 0x97, 0x18, 0x52, 0x43, 0x26)) + bytes(6)
SETTINGS_SECOND = bytes((4, 0, 50)) + bytes(13)
REPORT_BYTES = 16384
REPORT_SLOTS = 3
COLD_REPORT_MS = 10000
POWER_HOLD_MS = 2600
DEBUG_FOLDER = IDENTITY.data_directory + "/debug"
USB_SCREEN_CAPTURES = 6
RUN_PATH = "/" + DEBUG_FOLDER + "/run.txt"
TIME_PATH = "/" + IDENTITY.data_directory + "/time.bin"
NOVEMBER_2026 = 1794482460
RESTART_PATH = "/" + DEBUG_FOLDER + "/restart.req"
RESTART_REQUEST = b"RESTART AFTER INSTALL\n"
RESTART_ANSWER = b"CONNECT AFTER RESTART\n"
RECONNECT_WAIT_MS = 6000
CHARGER_MS = 10000
SCRIPT_LIMIT_MS = 40000
RECONNECT_OFF_MS = 1000
QUIET_AFTER_MS = 4000
BOOT_FLAG_CLEAR = 0xFFFF0000
REPORT_START_LIMIT_MS = 250
CABLE_STEADY_MS = 1000
STARTUP_WORK_MS = 2500
CLOCK_TICK_MS = 1
CABLE_NOTICED_LIMIT_MS = 100
CLOCK_SLACK_MS = 5
CODE_WINDOW_BYTES = 0x2666C
PROFILE_BUCKET_BYTES = 128
KEY_PREVIOUS = 35
KEY_NEXT = 100
KEY_PLAY = 250
KEY_BACK = 500
WHEEL_LEAVE_KEY = 150
KEY_HOLD_MS = 150
USB_ANSWER_FILE_TRANSFER = 1
KEY_MENU = 350
NEO_START_SETTLED_MS = 20000
DAC_PROMPT_KEYS = (KEY_NEXT, KEY_NEXT, KEY_NEXT, KEY_PLAY)
DAC_MENU_BRIGHTNESS_ROW = 1
DAC_MENU_SCREEN_OFF_ROW = 2
DAC_MENU_CHARGING_ROW = 3
DAC_MENU_GAIN_ROW = 4
DAC_MENU_HEADPHONES_ROW = 6
DAC_MENU_VOLUME_ROW = 7
DAC_MENU_COMPUTER_ROW = 8
DAC_CHARGE_FULL, DAC_CHARGE_80, DAC_CHARGE_HOLD, DAC_CHARGE_OFF = range(1, 5)
DAC_CHOICES_FIELD = 73
CARE_FIELD = 52
USB_MODES_DAC_STEPS = 2
LEAVE_HOLD_MS = 1200
LEAVE_FORCE_HOLD_MS = 4500
LEAVE_GRACE_MS = 2000
LEAVE_LIMIT_MS = 8000
ACTIVITY_WRITING = 2
TRAFFIC_MEASURE_MS = 2000
STORAGE_MOTION_FRAME_MS = 400
COLUMN_BANDS_LIMIT = 12
DAC_PACKET_FRAMES = 48
DAC_READY_MS = 700
DAC_RATE = 48000
DAC_MEASURE_MS = 2000
USB_PROMPT_MS = 15000
PROMPT_NOTICED_MS = 1000
STARTUP_SETTLED_MS = 5000
CHARGE_LIT_MS = 5000
CONNECT_KEYS = (KEY_PLAY,)
KEY_SETTLE_MS = 350
BACKLIGHT_PIN = 4
SOAK_MINUTE_MS = 60000
ABOUT_PROFILER_ROW = 14
USB_POWER_DOWN = [("grf", 0xB4, 0x00010001), ("grf", 0xB4, 0x000E0004), ("grf", 0xB8, 0x00010001),
                  ("grf", 0x98, 0x00040000), ("cru", 0xC0, 0x00020002), ("cru", 0xC0, 0x00040004),
                  ("cru", 0xC0, 0x00010001), ("cru", 0x80, 0x00800080), ("cru", 0x98, 0x04000400)]
SOFT_DISCONNECT = ("usb", "soft disconnect", 0)
USB_PHY_ON = [("grf", 0xB8, 0x00010000), ("grf", 0xB4, 0x000E0002), ("grf", 0x98, 0x00040004),
              ("grf", 0xB4, 0x00010000)]
USB_PHY_TUNING = [("grf", 0x88, 0x0C000C00), ("grf", 0x84, 0xE01F0003), ("grf", 0x8C, 0x001C0014),
                  ("grf", 0x80, 0x00070004)]
USB_POWER_UP = [("cru", 0x80, 0x00800000), ("cru", 0x98, 0x04000000), ("cru", 0xC0, 0x00020000),
                ("cru", 0xC0, 0x00040000), ("cru", 0xC0, 0x00010000)]
PROFILED_MS = 1500
LANGUAGE_RAM = 0x0309A800
MISSING_TEXT = "Text is missing: reinstall the update"
MODULE_LOAD_LIMIT_MS = 60
MODULE_REUSE_LIMIT_US = 100
MODULE_PREFIX = "echo_module_"
MUSIC_ALBUMS_ROW = music_menu.row("STR_ALBUMS")
MUSIC_ARTISTS_ROW = music_menu.row("STR_ARTISTS")
MUSIC_COVER_FLOW_ROW = music_menu.row("STR_COVER_FLOW")
MUSIC_ALL_SONGS_ROW = music_menu.row("STR_ALL_SONGS")
MUSIC_PLAYLISTS_ROW = music_menu.row("STR_PLAYLISTS")
MUSIC_AUDIOBOOKS_ROW = music_menu.row("STR_AUDIOBOOKS")
MUSIC_GENRES_ROW = music_menu.row("STR_GENRES")
MUSIC_ROWS_BETWEEN_SONGS_AND_COVER_FLOW = MUSIC_ALL_SONGS_ROW - MUSIC_COVER_FLOW_ROW
SETTINGS_PATH = "/" + IDENTITY.data_directory + "/settings.bin"
BUTTONS_FILE_BYTES = 32
PLAYBACK_BUTTON_COUNT = 8
PLAYBACK_MENU_HOLD = 7
BUTTON_ACTION_AB_REPEAT = 4
SETTINGS_REPEAT_FIELD = 12
REPEAT_ALL = 2
SETTINGS_SOUND_GROUP = 0
SETTINGS_PLAYBACK_GROUP = 1
SETTINGS_DISPLAY_GROUP = 2
SETTINGS_LIBRARY_ROWS_UP = 3
SOUND_EQUALIZER_ROW = 0
SOUND_HEADPHONES_ROW = 3
SOUND_GAIN_ROW = 4
SOUND_SAFE_START_ROW = 7
PLAYBACK_REPEAT_ROW = 1
DISPLAY_HOME_SCREEN_ROW = 9
CONNECTIONS_USB_MODE_ROW = 2
LIBRARY_EJECT_ROWS_UP = 2
LIBRARY_BACKUPS_ROWS_UP = 2
SONG_ADD_TO_MIX_ROW = 3
FIRST_MIX_ROW = 3
MIX_FORMAT_CD74_ROW = 3
STEP_GAP_WITH_A_MODULE_MS = 250
STEPS_AFTER_NOTICE = 20

GAMMA_POSITIVE = (0xF0, 0x0B, 0x12, 0x09, 0x0A, 0x26, 0x39, 0x54, 0x4E, 0x38, 0x13, 0x13, 0x2E,
                  0x34)
GAMMA_NEGATIVE = (0xF0, 0x10, 0x15, 0x0D, 0x0C, 0x07, 0x38, 0x43, 0x4D, 0x3A, 0x16, 0x15, 0x30,
                  0x35)


def expected_init(madctl):
    return [
        (0x11, ()), (0xF0, (0xC3,)), (0xF0, (0x96,)), (0x36, (madctl,)), (0x3A, (0x55,)),
        (0xB4, (0x01,)), (0xB6, (0x20, 0x02, 0x3B)), (0xB7, (0xC6,)), (0xB9, (0x02, 0xE0)),
        (0xC0, (0xC0, 0x64)), (0xC1, (0x1D,)), (0xC2, (0xA7,)), (0xC5, (0x28,)),
        (0xE8, (0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33)), (0xE0, GAMMA_POSITIVE),
        (0xE1, GAMMA_NEGATIVE), (0xF0, (0x3C,)), (0xF0, (0x69,)), (0x35, (0x00,)), (0x29, ()),
        (0x21, ()), (0x2A, (0x00, 0x31, 0x01, 0x0E)), (0x2B, (0x00, 0x00, 0x01, 0xDF)),
        (0x2C, ()),
    ]


@lru_cache(maxsize=None)
def english_catalogue():
    return dict(lang_pack.read_catalogue())


@lru_cache(maxsize=None)
def string_names():
    segments = lang_pack.read_segments(lang_pack.read_catalogue())
    return tuple(entry for _, names in segments for entry in names)


def string_id(name):
    return string_names().index(name)


def english(name):
    return english_catalogue()[name]


def seal_settings(data, *, guide_seen=False):
    data = bytearray(data)
    if guide_seen:
        data[59] |= 1 << 6
    data[54:58] = struct.pack("<I", fnv1a(data[:54]))
    data[74:78] = struct.pack("<I", fnv1a(data[58:74]))
    return bytes(data)


def buttons_file(actions, *, headset_hold_volume=False):
    data = bytearray(BUTTONS_FILE_BYTES)
    data[0:6] = b"DSBT" + bytes((1, PLAYBACK_BUTTON_COUNT))
    data[6] = int(headset_hold_volume)
    for button, action in actions.items():
        data[8 + button] = action
    data[28:32] = struct.pack("<I", fnv1a(data[:28]))
    return bytes(data)


def backlight_drive(machine):
    registers = {offset: value for _, offset, value, *_ in machine.pwm_log}
    period = registers[PWM_PERIOD]
    # The hardware counts the off portion of each cycle.
    return period, period - registers[PWM_DUTY]


def settings_file(orientation, size=SETTINGS_FILE_BYTES, *, guide_seen=False, **fields):
    data = bytearray(size)
    data[0:6] = b"DSST" + bytes((SETTINGS_VERSION, 4))
    data[6:9] = bytes((7, 2, 0))
    data[13], data[14], data[16], data[24] = 13, 2, 35, 1
    data[SETTINGS_ORIENTATION_FIELD] = orientation
    data[28:38] = bytes((20,) * 10)
    data[38:54] = SETTINGS_EXTENSION
    data[58:74] = SETTINGS_SECOND
    for offset, value in fields.items():
        data[int(offset[1:])] = value
    return seal_settings(data, guide_seen=guide_seen)


def attenuation(level):
    if level == 0:
        return DAC_MUTED
    below = max(12 - level, 0)
    return 2 * (60 - level) + (below * (below + 1) * 15 >> 5)


def follow_gain(level, change_db):
    if level == 0 or change_db == 0:
        return level
    target = attenuation(level) + 2 * change_db
    nxt = 60
    while nxt > 0 and attenuation(nxt) < target:
        nxt -= 1
    return nxt


def pin_high_index(machine, port, pin):
    for index, entry in enumerate(machine.gpio_log):
        _, entry_port, _, _, data, direction, _ = entry
        if entry_port == port and data >> pin & 1 and direction >> pin & 1:
            return index
    return None


def pin_ever_output(machine, port, pin):
    return any(entry[1] == port and entry[5] >> pin & 1 for entry in machine.gpio_log)


def summary(name, session):
    machine = session.machine
    panel = machine.panel
    print("\n[%s] %d ms emulated, %d VOP commands, %d windows, %d pixels, %d sweeps, "
          "%d eMMC writes, %d unmodelled registers" % (
              name, machine.milliseconds(), len(panel.groups), len(panel.windows),
              panel.pixel_total, len(panel.sweeps), len(session.card.writes),
              len(machine.unknown_mmio)))


class CardSlot:
    """A microSD card for a scenario: a FAT32 volume holding `files` on a sparse disk,
    inserted into a machine with `insert` (usable as a `prepare` callback) and read back
    with `fat`."""

    SECTORS = 1024 * 1024

    def __init__(self, files=(), volume=None):
        from player_emulator.emmc import SparseDisk
        from player_emulator.fat_volume import Fat32Volume
        self.volume = volume or Fat32Volume()
        for name, data, size in files:
            self.volume.add_file(name, data, size)
        self.disk = SparseDisk(self.SECTORS)
        self.volume.write_to(self.disk, 0)
        self.cards = []

    def insert(self, machine):
        from player_emulator.emmc import SdCard
        card = SdCard(self.disk, machine)
        self.cards.append(card)
        machine.sd_controller.card = card
        machine.card_present = True
        return card

    def remove(self, machine):
        machine.card_present = False
        machine.sd_controller.card = None

    def fat(self):
        from player_emulator.fat_reader import FatReader
        return FatReader(self.disk, 0)


class BootSnapshot:
    def __init__(self, boot):
        from player_emulator.playback import PlaybackSnapshot, Rig

        self.boot = boot
        if isinstance(boot, Rig):
            self.session = boot.session
            self.restore_state = PlaybackSnapshot(boot).restore
        else:
            self.session = boot
            self.restore_state = partial(boot.restore, boot.snapshot())
        self.machine = self.session.machine
        self.uc = self.machine.uc

    def restore(self):
        from unicorn import UcError

        if (self.session.machine is not self.machine or self.machine.uc is not self.uc
                or self.boot.machine is not self.machine
                or getattr(self.boot, "session", self.session) is not self.session):
            return None
        try:
            self.restore_state()
        except (ValueError, UcError):
            return None
        return self.boot


class PlayerImageHarness(unittest.TestCase):
    def assert_glyph_capacity(self, machine):
        bitmap = machine.symbols["INTER_REGULAR_16_BITMAP"]
        boot_font_in_arena = 0x03094000 <= bitmap < LANGUAGE_RAM
        expected = 100 if boot_font_in_arena else 124
        slots = int.from_bytes(machine.read_memory(machine.symbols["slot_count"], 4), "little")
        self.assertEqual(expected, slots)

    @classmethod
    def setUpClass(cls):
        from player_emulator import session
        from player_emulator.profiles import BOARDS
        cls.board = BOARDS[CONFIG.get("board", "echo")]
        cls.update_file = {"echo": IDENTITY.update_file, "mini-512": IDENTITY.mini["update_file"],
                           "mini-8gb": IDENTITY.mini_8gb["update_file"],
                           "fosi-neo": IDENTITY.fosi_neo["update_file"]}[cls.board.name]
        cls.session_module = session
        cls.image = Path(CONFIG["image"]).read_bytes()
        cls._newer_image = None
        cls.elf = CONFIG["elf"]
        cls.usb_overlay_elf = CONFIG["usb_overlay_elf"]
        cls.module_elfs = image_artifacts.module_elfs(Path(cls.elf).parents[2])
        cls.boot_cache = OrderedDict()
        cls.addClassCleanup(cls.boot_cache.clear)
        cls.boot_inputs = (Path(CONFIG["image"]).resolve(), Path(cls.elf).resolve(),
                           Path(cls.usb_overlay_elf).resolve())

    def cached_boot(self, mode, media, factory):
        if not CONFIG.get("reuse_boots"):
            return factory()
        key = (self.boot_inputs, native_mode(), mode, media)
        saved = self.boot_cache.pop(key, None)
        boot = saved.restore() if saved is not None else None
        if boot is None:
            boot = factory()
            saved = BootSnapshot(boot)
        self.addCleanup(self.return_boot, key, saved)
        return boot

    def return_boot(self, key, saved):
        self.boot_cache[key] = saved
        self.boot_cache.move_to_end(key)
        if len(self.boot_cache) > BOOT_CACHE_LIMIT:
            self.boot_cache.popitem(last=False)

    def session(self, files=(), image=None, vbus=False, volume=None, rest_in_waits=True,
                usb_answer=USB_ANSWER_FILE_TRANSFER, vbus_at_start=False, system_mib=None, *,
                checkpoint=None):
        def create():
            session = self.session_module.Session(
                image or self.image, self.elf, files=files, vbus_after_first_frame=vbus,
                volume=volume, usb_overlay_elf=self.usb_overlay_elf, rest_in_waits=rest_in_waits,
                module_elfs=self.module_elfs, usb_answer=usb_answer, vbus_at_start=vbus_at_start,
                system_mib=system_mib, board=self.board)
            if checkpoint is not None:
                checkpoint(session)
            return session

        if image is not None or volume is not None or not CONFIG.get("reuse_boots"):
            return create()
        files = tuple(tuple(file) for file in files)
        if any(data is not None and type(data) is not bytes for _, data, _ in files):
            return create()
        mode = ("session", vbus, rest_in_waits, usb_answer, vbus_at_start, system_mib,
                checkpoint.__func__ if checkpoint is not None else None)
        return self.cached_boot(mode, files, create)

    def with_card(self, files=(), volume=None):
        return CardSlot(files, volume)

    def backlight_lit(self, machine):
        controls = [value for _, offset, value, *_ in machine.pwm_log if offset == PWM_CONTROL]
        backlight = machine.gpio[2].regs.get(GPIO_DATA, 0) >> BACKLIGHT_PIN & 1
        return backlight == 1 and controls[-1:] not in ([], [0])

    def assert_healthy(self, session):
        machine = session.machine
        self.assertEqual(machine.faults, [])
        self.assertEqual(machine.panics, [])
        self.assertEqual(machine.usb.fifo_faults, [])
        audio = getattr(machine, "audio", None)
        if audio is not None and audio.real_dmac is not None:
            self.assertEqual(0, audio.real_dmac.bad_disables)

    def stop_between_passes(self, machine):
        """Leave the audio code, which a function called from here must not interrupt."""
        stops = []

        def stop():
            if not stops:
                stops.append(machine.milliseconds())
                machine.stop("between passes")

        machine.hook_symbol("player_update", stop)
        self.assertEqual("between passes", machine.run(until_ms=machine.milliseconds() + 1000))

    def call_firmware(self, machine, name, value=0, *args):
        from player_emulator.machine import TRAMPOLINE
        from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_PRIMASK, UC_ARM_REG_R0
        from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3

        returned = TRAMPOLINE + 0x904
        if returned not in machine.entries:
            machine.add_address_hook(returned, lambda: machine.stop("returned"))
        context = machine.uc.context_save()
        try:
            machine.uc.reg_write(UC_ARM_REG_R0, value)
            for register, arg in zip((UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
                machine.uc.reg_write(register, arg)
            machine.uc.reg_write(UC_ARM_REG_LR, returned | 1)
            machine.uc.reg_write(UC_ARM_REG_PRIMASK, 0)
            machine.uc.reg_write(UC_ARM_REG_PC, machine.symbols[name] | 1)
            self.assertEqual("returned", machine.run(until_ms=machine.milliseconds() + 3000))
            return machine.reg(UC_ARM_REG_R0)
        finally:
            machine.uc.context_restore(context)

    def assert_only_the_user_volume_changed(self, session):
        layout = session.layout
        first = layout["volume_start"]
        last = first + layout["volume_sectors"]
        for _, lba, count in session.card.writes:
            self.assertTrue(first <= lba and lba + count <= last, (lba, count))
        for lba in session.changed_sectors():
            self.assertTrue(first <= lba < last, lba)

    def assert_windows_inside_panel(self, panel):
        drawn = [window for window in panel.windows if window.pixels > 0]
        self.assertTrue(drawn)
        for window in drawn:
            self.assertTrue(0 <= window.columns[0] <= window.columns[1] < WIDTH, window.columns)
            self.assertTrue(FIRST_ROW <= window.rows[0] <= window.rows[1] <= LAST_ROW,
                            window.rows)
            self.assertEqual(window.pixels, window.width * window.height)
        self.assertEqual(panel.out_of_range, 0)

    def portrait_windows(self, panel):
        return [window for window in panel.windows if window.columns == PORTRAIT_COLUMNS and window.pixels > 0]

    def wait_for_welcome(self, session):
        machine = session.machine
        labels = session.collect_labels()
        welcome = english("STR_WELCOME")
        self.assertEqual(machine.run(until=lambda: welcome in labels,
                                     until_ms=machine.milliseconds() + 15000), "condition met")
        data = session.fat().read(SETTINGS_PATH)
        revision = (data[59] >> 6) | ((data[72] >> 5) << 2)
        self.assertGreater(revision, 0)

    def dismiss_welcome(self, rig):
        self.wait_for_welcome(rig.session)
        rig.settle()
        rig.press("back")

    def session_after_guide(self):
        """Long idle periods on Home with the introduction already acknowledged."""
        session = self.session()
        self.assertEqual(session.run_to_home_screen(), "condition met")
        self.wait_for_welcome(session)
        return session.reboot()

    def boot_saved_orientation(self, orientation):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", settings_file(orientation), directory=IDENTITY.data_directory)
        session = self.session(volume=volume)
        panel = session.panel
        reason = session.machine.run(
            until=lambda: sum(w.pixels for w in self.portrait_windows(panel)) >= WIDTH * HEIGHT,
            until_ms=self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "condition met")
        return session

    def assert_turned_before_the_first_portrait_frame(self, session, madctl_change):
        panel = session.panel
        init = panel.init_commands()
        landscape = dict(init)[MADCTL_COMMAND][0]
        self.assertEqual(init, expected_init(landscape))
        turns = [params for command, params in panel.groups if command == MADCTL_COMMAND][1:]
        self.assertEqual(turns, [[madctl_change(landscape & ~MADCTL_SWAP)]])
        first = panel.windows.index(self.portrait_windows(panel)[0])
        for window in panel.windows[first:]:
            self.assertEqual(window.columns, PORTRAIT_COLUMNS)
            self.assertTrue(0 <= window.rows[0] <= window.rows[1] <= PORTRAIT_LAST_ROW)
        self.assertEqual(max(window.rows[1] for window in panel.windows[first:]),
                         PORTRAIT_LAST_ROW)
        self.assert_healthy(session)

    def usb_supply_pins(self, machine):
        pin_b = self.board.power_pair_pin_b
        return (machine.gpio[0].regs[GPIO_DATA] >> 14 & 1,
                machine.gpio[2].regs[GPIO_DATA] >> pin_b & 1)

    def assert_usb_supply_held(self, machine, start):
        pin_b = 1 << self.board.power_pair_pin_b
        for _, port, _, _, data, direction, _ in machine.gpio_log[start:]:
            if port in (0, 2):
                pin = 1 << 14 if port == 0 else pin_b
                self.assertTrue(data & direction & pin)
        self.assertEqual((1, 1), self.usb_supply_pins(machine))

    def assert_usb_charge_sampling(self, machine):
        snapshot = machine.symbols["board_power_snapshot"]
        charging = (1, 1, 0, 0)
        idle = (0, 1, 0, 1)

        def status():
            return struct.unpack("<4B", machine.read_memory(snapshot + 2, 4))

        machine.charge_pin_low = True
        machine.run(until_ms=machine.milliseconds() + 500)
        self.assertEqual(charging, status())
        self.assertEqual((1, 1), self.usb_supply_pins(machine))
        resume = machine.milliseconds() + 1250
        pause = resume + 500
        writes = len(machine.gpio_log)
        machine.charge_pin_low = False
        machine.at_ms(resume, lambda: setattr(machine, "charge_pin_low", True))
        machine.at_ms(pause, lambda: setattr(machine, "charge_pin_low", False))
        self.assertEqual("time limit", machine.run(
            until=lambda: status() != charging, until_ms=pause + 1900), status())
        self.assertEqual("condition met", machine.run(
            until=lambda: status() == idle, until_ms=pause + 2600), status())
        self.assertEqual((1, 1), self.usb_supply_pins(machine))
        machine.charge_pin_low = True
        self.assertEqual("condition met", machine.run(
            until=lambda: status() == charging, until_ms=machine.milliseconds() + 500), status())
        self.assert_usb_supply_held(machine, writes)

    def built_library_tracks(self, session):
        for data in self.volume_sectors(session):
            if data[:4] == b"DSDB":
                return struct.unpack_from("<I", data, 12)[0]
        return 0

    def volume_sectors(self, session):
        start = session.layout["volume_start"]
        return [data for lba, data in session.disk.sectors.items() if lba >= start]

    def recorded_version(self, session):
        for data in self.volume_sectors(session):
            if data[:4] == b"DSS2":
                return bytes(data[16:32]).rstrip(b"\0").decode("ascii")
        return None

    def recorded_entries(self, session):
        for data in self.volume_sectors(session):
            if data[:4] == b"DSS2":
                return int.from_bytes(data[12:16], "little")
        return None

    def assert_every_write_read_back(self, accesses):
        for index, access in enumerate(accesses):
            if access[0] != "W":
                continue
            lba, count = access[1], access[2]
            covered = []
            for later in accesses[index + 1:]:
                if later[0] != "R" or len(covered) >= count:
                    break
                covered.extend(range(later[1], later[1] + later[2]))
            self.assertEqual(covered[:count], list(range(lba, lba + count)))

    def trial_record(self, session):
        reader = session.fat()
        if not reader.exists(TRIAL_PATH):
            return None
        data = reader.read(TRIAL_PATH)
        self.assertEqual(data[:4], b"DSUT")
        self.assertEqual(data[7], 1)
        self.assertEqual(data[6], data[4] ^ data[5] ^ 0x5A)
        return data[4], data[5]

    @classmethod
    def newer_image(cls):
        if cls._newer_image is None:
            cls._newer_image = cls.session_module.with_date(cls.image, (2099, 1, 1))
        return cls._newer_image

    def interrupt_slot_1_install(self, session, newer):
        slot_bytes = self.session_module.SLOT_BYTES
        partial = bytearray(newer[:slot_bytes])
        chunk = CHUNK_SECTORS * 512
        partial[:chunk] = b"\xff" * chunk
        kept = make_image.USB_OVERLAY_OFFSET
        partial[kept:] = self.image[kept:slot_bytes]
        session.disk.write(session.layout["slot_1"], bytes(partial))
        session.before = session.disk.snapshot()
        return bytes(partial)

    def assert_update_refused(self, update):
        session = self.session(files=[update], vbus=True)
        session.machine.note("trial_module_install")
        session.machine.note("updater_check")
        session.run_to_first_frame()
        self.assertEqual(session.run_until_waiting_for_key(presses=1),
                         "reached board_wait_for_key")
        self.assertEqual(session.machine.reached["updater_check"], 1)
        self.assertNotIn("trial_module_install", session.machine.reached)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        summary("refused " + update[0], session)

    def refuse_an_update(self, rest_in_waits, press_at_ms=None, late_ms=0):
        from player_emulator.machine import PLAY_KEY_ADC
        mini = self.session_module.with_brand(self.image, "EchoPod")
        session = self.session(files=[("ECHOV497.IMG", mini, None)], vbus=True,
                               rest_in_waits=rest_in_waits)
        machine = session.machine
        machine.note("updater_check")
        polls = machine.trace("board_input_take_key_press")
        session.run_to_first_frame()
        waits = []

        def waiting():
            waits.append(machine.milliseconds())
            machine.reached["board_wait_for_key"] = len(waits)
            if len(waits) > 1:
                machine.stop("reached board_wait_for_key")
                return
            if not rest_in_waits:
                machine.stub_symbol("board_profile_wait", lambda _: None)
            at = press_at_ms if press_at_ms is not None else waits[0] + KEY_PRESS_DELAY_MS
            machine.press_key(PLAY_KEY_ADC, delay_ms=at - waits[0])
            if late_ms:
                machine.at_ms(at, lambda: self.advance_clock(machine, late_ms))

        machine.hook_symbol("board_wait_for_key", waiting)
        self.assertEqual(machine.run(until_ms=self.session_module.FRAME_LIMIT_MS),
                         "reached board_wait_for_key")
        self.assert_healthy(session)
        return session, polls, waits[0]

    def advance_clock(self, machine, milliseconds):
        machine.jump_cycles += milliseconds * machine.core_hz // 1000
        counted = machine.symbols["clock"] + CLOCK_MILLISECONDS_OFFSET
        now = struct.unpack("<I", machine.read_memory(counted, 4))[0]
        machine.uc.mem_write(counted, struct.pack("<I", now + milliseconds))

    def boot_until_waiting_for_key(self, session):
        session.machine.note("trial_module_install")
        session.machine.note("updater_check")
        session.run_to_first_frame()
        session.machine.answer_waits_for_key(2)
        session.machine.stop_at("usb_session_storage_changed")
        session.machine.stop_at("board_wait_for_power_hold")
        return session.machine.run(until_ms=self.session_module.FRAME_LIMIT_MS)

    def reports(self, session):
        """(path, parsed report) of every report file on the drive, newest first."""
        reader = session.fat()
        found = []
        for slot in range(REPORT_SLOTS):
            path = "/%s/report%d.txt" % (DEBUG_FOLDER, slot)
            data = reader.read(path)
            if data is not None:
                self.assertEqual(len(data), REPORT_BYTES)
                found.append((path, echo_debug.parse_report(data.decode("ascii"))))
        return sorted(found, key=lambda item: -item[1]["values"]["report.sequence"])

    def report_path(self, session):
        return self.reports(session)[0][0]

    def read_report(self, session):
        return self.reports(session)[0][1]

    def mark(self, machine, marks, name, after=None):
        def reached():
            if after is None or after in marks:
                marks.setdefault(name, (machine.stamp(), machine.microseconds()))

        machine.hook_symbol(name, reached)

    def staying_storage_session(self, quiet=True):
        from unicorn.arm_const import UC_ARM_REG_R0

        from player_emulator.usb_storage_host import StorageHost

        session = self.session(vbus=True)
        machine = session.machine
        machine.host_stays = True
        machine.charge_pin_low = True
        host = StorageHost(machine)
        machine.usb.host = host
        machine.stub_symbol("msc_finished", lambda machine: 0)
        state = {"quiet": quiet}
        started = "usb_activity_start" if "usb_activity_start" in machine.overlays[0].symbols \
            else "usb_wait_for_host"
        if started == "usb_activity_start":
            machine.stub_symbol("usb_activity_quiet", lambda machine: int(state["quiet"]))
        for name in (started, "usb_session_storage_changed", "board_wait_for_key"):
            machine.note(name)
        applied = []
        machine.hook_symbol("time_file_take", lambda: applied.append(machine.reg(UC_ARM_REG_R0)))
        removed = machine.trace("msc_remove_media") if started == "usb_activity_start" else []
        session.run_to_first_frame()
        self.mount_drives(machine, host, lambda: started in machine.reached)
        machine.run(until_ms=machine.milliseconds() + 300)
        return session, machine, state, applied, removed

    def mount_drives(self, machine, host, started):
        from player_emulator.usb_storage_host import ScsiHost

        self.assertEqual(machine.run(until=lambda: machine.usb_reset_ack,
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        host.enumerate()
        self.assertEqual(machine.run(until=lambda: started() and host.configured(),
                                     until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        self.assertTrue(ScsiHost(machine, host).until_ready(0))

    def hold_back(self, machine, hold_ms):
        pressed = machine.milliseconds() + 20
        key = WHEEL_LEAVE_KEY if machine.board.has_wheel else KEY_BACK
        machine.press_key(key, delay_ms=20, hold_ms=hold_ms)
        return pressed

    def session_ended(self, machine):
        return machine.run(until=lambda: "usb_session_storage_changed" in machine.reached,
                           until_ms=machine.milliseconds() + LEAVE_LIMIT_MS)

    def poll_stamps(self, machine, name="usb_poll"):
        stamps = []
        machine.hook_symbol(name, lambda: stamps.append(machine.microseconds()))
        return stamps

    def poll_rate(self, machine, milliseconds, polls=None):
        polls = self.poll_stamps(machine) if polls is None else polls
        start = machine.microseconds()
        machine.run(until_ms=machine.milliseconds() + milliseconds)
        stamps = [stamp for stamp in polls if stamp >= start]
        gaps = [later - earlier for earlier, later in zip(stamps, stamps[1:])]
        return len(stamps) * 1000 / milliseconds, max(gaps) if gaps else 0

    def install_audio_path(self, session):
        from player_emulator.audio import AudioPath
        if self.board.has_balanced:
            session.machine.balanced_plugged = True
        else:
            session.machine.single_ended_plugged = True
        AudioPath(session.machine)

    def dac_session(self, volume=None):
        session = self.session(volume=volume, usb_answer=None, checkpoint=self.install_audio_path)
        machine = session.machine
        machine.host_stays = True
        for name in ("usb_dac_session", "usb_storage_session", "board_audio_stream_open"):
            machine.note(name)
        asked = machine.trace("app_ask_usb_mode")
        self.plug_in_dac(session, asked)
        self.assertEqual(machine.run(until=lambda: "usb_dac_session" in machine.reached,
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        machine.run(until_ms=machine.milliseconds() + DAC_READY_MS)
        return session, machine, machine.audio

    def overlay_address(self, machine, name):
        return machine.overlays[0].symbols[name]

    def stream_into_dac(self, machine):
        from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1
        audio = self.overlay_address(machine, "audio")

        def packet_at(milliseconds):
            level = 0.1 + 0.9 * abs(math.sin(milliseconds / 400))
            return b"".join(struct.pack("<hh", int(level * 30000 * math.sin(index / 8)),
                                        int(level * 15000 * math.sin(index / 8)))
                            for index in range(DAC_PACKET_FRAMES))

        packet = packet_at(0)
        buffer = self.overlay_address(machine, "write_buffer")
        machine.uc.mem_write(buffer, packet)
        alt_and_changes = bytearray(machine.read_memory(audio + 4, 3))
        alt_and_changes[0] = 1
        alt_and_changes[2] |= 1
        machine.uc.mem_write(audio + 4, bytes(alt_and_changes))
        machine.uc.mem_write(audio + 12, struct.pack("<I", DAC_RATE))
        state = {"due": machine.microseconds(), "sent": 0, "late_us": 0}
        receive = self.overlay_address(machine, "receive_stream")

        def inject():
            now = machine.microseconds()
            if now < state["due"]:
                return
            state["late_us"] = max(state["late_us"], now - state["due"])
            state["due"] += 1000
            state["sent"] += 1
            if state["sent"] % 20 == 0:
                machine.uc.mem_write(buffer, packet_at(state["sent"]))
            machine.uc.reg_write(UC_ARM_REG_R0, buffer)
            machine.uc.reg_write(UC_ARM_REG_R1, len(packet))
            machine.uc.reg_write(UC_ARM_REG_PC, receive | 1)

        machine.hook_symbol("usb_poll", inject)
        return state

    def press(self, machine, key):
        start = machine.milliseconds()
        machine.press_key(key, delay_ms=20, hold_ms=KEY_HOLD_MS)
        machine.run(until_ms=start + 20 + KEY_HOLD_MS + KEY_SETTLE_MS)

    def open_about(self, machine):
        self.open_settings(machine)
        self.press(machine, KEY_PREVIOUS)  # Quick guide
        self.press(machine, KEY_PREVIOUS)  # About
        self.press(machine, KEY_PLAY)

    def switch_profiler_on(self, machine):
        self.open_about(machine)
        row = ABOUT_PROFILER_ROW - (self.board.name != "echo")
        for key in [KEY_NEXT] * row + [KEY_PLAY]:
            self.press(machine, key)

    def index_of(self, log, sequence, start=0):
        for index in range(start, len(log) - len(sequence) + 1):
            if log[index:index + len(sequence)] == sequence:
                return index
        return None

    def asked_session(self, vbus_at_start=False, *, volume=None, checkpoint=None):
        session = self.session(volume=volume, usb_answer=None, vbus_at_start=vbus_at_start,
                               checkpoint=checkpoint)
        machine = session.machine
        for name in ("usb_session_storage_changed", "usb_storage_session", "usb_dac_session"):
            machine.note(name)
        machine.answer_waits_for_key(4)
        return session, machine, machine.trace("app_ask_usb_mode")

    def assert_asked_without_enumerating(self, session, asked, count):
        machine = session.machine
        self.assertEqual(len(asked), count)
        self.assertEqual(machine.usb_log[-1][1], "soft disconnect")
        self.assertFalse(machine.usb_reset_ack)
        for name in ("usb_session_storage_changed", "usb_storage_session", "usb_dac_session"):
            self.assertNotIn(name, machine.reached)
        if self.board.has_power_pair:
            self.assertEqual(self.usb_supply_pins(machine), (1, 1))

    def usb_ready_home(self, session):
        self.assertEqual(session.run_to_home_screen(), "condition met")
        if self.board.has_wheel:
            session.machine.run(until_ms=NEO_START_SETTLED_MS)

    def usb_music_volume(self):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume(fsinfo=True)
        volume.add_file("Song.wav", self.tagged_wav("Song", "Album", 48000, 300, 4000))
        return volume

    def plug_in_dac(self, session, asked):
        machine = session.machine
        self.usb_ready_home(session)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.choose_dac(machine)

    def choose_dac(self, machine):
        if not self.board.has_wheel:
            for key in DAC_PROMPT_KEYS[0 if self.board.has_usb_supply_control else 1:]:
                self.press(machine, key)
            return
        machine.run(until_ms=machine.milliseconds() + KEY_SETTLE_MS)
        for _ in DAC_PROMPT_KEYS[:-1]:
            self.turn(machine, 1)
        self.press_center(machine)

    def turn(self, machine, detents):
        start = machine.milliseconds()
        machine.rotate_wheel(detents, delay_ms=20)
        machine.run(until_ms=start + 20 + KEY_SETTLE_MS)

    def press_center(self, machine, hold_ms=KEY_HOLD_MS):
        start = machine.milliseconds()
        machine.press_neo_select(delay_ms=20, hold_ms=hold_ms)
        machine.run(until_ms=start + 20 + hold_ms + KEY_SETTLE_MS)

    def choose_connect(self, machine):
        if self.board.has_wheel:
            start = machine.milliseconds()
            machine.press_neo_select(delay_ms=20, hold_ms=KEY_HOLD_MS)
            machine.run(until_ms=start + 20 + KEY_HOLD_MS + KEY_SETTLE_MS)
            return
        for key in CONNECT_KEYS:
            self.press(machine, key)

    def charging_on_a_charger(self):
        from unicorn import UC_HOOK_MEM_WRITE
        session, machine, asked = self.asked_session()
        machine.host_absent = True
        charge_frames = machine.trace("charge_art_draw")
        dark = []
        panel_asleep = machine.symbols["panel_asleep"]

        def record_sleep(uc, access, address, size, asleep, user):
            if asleep:
                dark.append(machine.milliseconds())

        machine.uc.hook_add(UC_HOOK_MEM_WRITE, record_sleep, None, panel_asleep, panel_asleep)
        self.usb_ready_home(session)
        machine.run(until_ms=STARTUP_SETTLED_MS)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: machine.usb_pulled_up,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS +
                                     PROMPT_NOTICED_MS), "condition met")
        self.assertEqual(asked, [])
        self.assertEqual([event for _, event in machine.usb_log], ["soft disconnect", "pull-up on"])
        self.hold_power(machine)
        self.assertEqual(machine.run(until=lambda: charge_frames,
                                     until_ms=machine.milliseconds() + POWER_HOLD_MS + 3000),
                         "condition met")
        machine.run(until_ms=machine.milliseconds() + CHARGE_LIT_MS + PROMPT_NOTICED_MS)
        self.assertTrue(dark)
        self.assertEqual(asked, [])
        self.assertTrue(machine.usb_pulled_up)
        return session, machine, asked, charge_frames, dark

    def writes_after_last_disconnect(self, machine, since=0):
        log = machine.register_log[since:]
        last = len(log) - 1 - log[::-1].index(SOFT_DISCONNECT)
        return log[last + 1:]

    def build_tag(self):
        return self.image[0x30:0x38].rstrip(b"\0").decode("ascii")

    def debug_volume(self, volume=None, root=(), **debug_files):
        from player_emulator.fat_volume import Fat32Volume
        volume = volume or Fat32Volume()
        for name, data in root:
            volume.add_file(name, data, None)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_directory("debug", IDENTITY.data_directory)
        for name, data in debug_files.items():
            volume.add_file(name.replace("_", "."), data, None, DEBUG_FOLDER)
        return volume

    def ejecting_session(self, volume, notes=(), before_start=None, usb_answer=USB_ANSWER_FILE_TRANSFER):
        session = self.session(volume=volume, usb_answer=usb_answer)
        machine = session.machine
        if before_start is not None:
            before_start(machine)
        for name in ("usb_session_storage_changed", "debug_script_take", "hal_system_usb_reconnect",
                     "debug_restart_after_install", "board_restart", "trial_module_install",
                     "board_wait_for_power_hold", *notes):
            machine.note(name)
        machine.host_ejects()
        machine.answer_waits_for_key(4)
        session.run_to_first_frame()
        machine.vbus = True
        return session, machine

    def run_until_reconnect_request(self, machine):
        reached = machine.reached
        return machine.run(until=lambda: reached.get("hal_system_usb_reconnect", 0) >= 1,
                           until_ms=machine.milliseconds() + SCRIPT_LIMIT_MS)

    def log_time(self, machine, text, occurrence=0):
        return [stamp for stamp, event in machine.usb_log if event.startswith(text)][occurrence]

    def print_usb_log(self, title, machine, extra=()):
        events = sorted(list(machine.usb_log) + list(extra))
        print("\n[%s] USB events: %s" % (title, "; ".join("%d ms %s" % item for item in events)))

    def converted_screenshots(self, session, directory):
        volume = Path(directory) / "volume"
        session.fat().extract("/" + DEBUG_FOLDER, volume / IDENTITY.data_directory / "debug")
        return echo_debug.Tool(volume=volume).screenshots(Path(directory) / "png")["screenshots"]

    def run_probe_script(self, lines):
        script = ("build %s\n%s\nreconnect\n" % (self.build_tag(), "\n".join(lines))).encode("ascii")
        session, machine = self.ejecting_session(self.debug_volume(run_txt=script))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        return session, machine, self.read_report(session)

    def soaking_session(self, lines):
        """A player whose script has just taken the USB supply away for a soak."""
        script = ("build %s\n%s\n" % (self.build_tag(), "\n".join(lines))).encode("ascii")
        session, machine = self.ejecting_session(self.debug_volume(run_txt=script))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assertEqual(self.run_until_supply(machine, (0, 0), SCRIPT_LIMIT_MS), "condition met")
        return session, machine

    @staticmethod
    def dac_gauge(machine, initial_mv):
        from unicorn.arm_const import UC_ARM_REG_R0
        millivolts = [initial_mv]

        def battery_gauge(machine):
            count = 8 if millivolts[0] else 0
            reading = [millivolts[0]] * count + [0] * (64 - count) + [count, count]
            machine.uc.mem_write(machine.reg(UC_ARM_REG_R0), struct.pack("<66I", *reading))

        machine.stub_symbol("board_battery_gauge", battery_gauge)
        return millivolts

    def dac_row(self, row):
        if not self.board.has_dac_charge and row > DAC_MENU_CHARGING_ROW:
            row -= 1
        if self.board.has_wheel and row > DAC_MENU_VOLUME_ROW:
            row -= 1
        return row

    def dac_menu_back(self, machine):
        if self.board.has_wheel:
            self.press_center(machine, LEAVE_HOLD_MS)
        else:
            self.press(machine, KEY_BACK)

    def open_dac_settings(self, machine):
        if self.board.has_wheel:
            self.press_center(machine, LEAVE_HOLD_MS)
        else:
            self.press(machine, KEY_MENU)

    def dac_menu_step(self, machine, count):
        for _ in range(abs(count)):
            if self.board.has_wheel:
                self.turn(machine, 1 if count > 0 else -1)
            else:
                self.press(machine, KEY_NEXT if count > 0 else KEY_PREVIOUS)

    def dac_menu_choose(self, machine):
        if self.board.has_wheel:
            self.press_center(machine)
        else:
            self.press(machine, KEY_PLAY)

    def assert_dac_supply(self, machine, millivolts, level, pins):
        millivolts[0] = level
        self.assertEqual(self.run_until_supply(machine, pins, 2500), "condition met", (level, pins))
        machine.run(until_ms=machine.milliseconds() + 1500)
        self.assertEqual(self.usb_supply_pins(machine), pins, (level, pins))

    def check_dac_charging_choices(self, session, machine):
        """Walks the charging list and checks both supply pins above, below and far below its limits."""
        millivolts = self.dac_gauge(machine, 4100)
        full, slow, off = (1, 1), (0, 1), (0, 0)
        if self.board.has_usb_supply_control:
            expected = {DAC_CHARGE_FULL: (full, full, full), DAC_CHARGE_80: (off, slow, full),
                        DAC_CHARGE_HOLD: (off, slow, slow), DAC_CHARGE_OFF: (off, off, off)}
        else:
            expected = {DAC_CHARGE_OFF: (off, off, off)}
        self.assert_dac_supply(machine, millivolts, 4100, full)
        self.open_dac_settings(machine)
        self.dac_menu_step(machine, DAC_MENU_CHARGING_ROW)
        for supplies in expected.values():
            millivolts[0] = 4100
            self.dac_menu_choose(machine)
            self.dac_menu_step(machine, 1)
            self.dac_menu_choose(machine)
            for level, supply in zip((4100, 3850, 3650), supplies):
                self.assert_dac_supply(machine, millivolts, level, supply)
        self.assert_dac_supply(machine, millivolts, 3500, full)
        self.assert_dac_supply(machine, millivolts, 4100, off)

    def assert_dac_choices_saved(self, session, choices, care):
        path = "/" + IDENTITY.data_directory + "/settings.bin"
        saved = session.fat().read(path)
        self.assertEqual(saved[DAC_CHOICES_FIELD], choices)
        self.assertEqual(saved[CARE_FIELD] & 0x18, care)

    def enter_dac(self, machine, sessions, count):
        if count == 1:
            self.choose_dac(machine)
        else:
            self.dac_menu_step(machine, USB_MODES_DAC_STEPS)
            self.dac_menu_choose(machine)
        self.assertEqual(machine.run(until=lambda: len(sessions) == count,
                                     until_ms=machine.milliseconds() + 6000), "condition met")
        machine.run(until_ms=machine.milliseconds() + DAC_READY_MS)

    def check_dac_charging_survives_leaving(self, leave):
        session, machine, asked = self.asked_session(checkpoint=self.install_audio_path)
        machine.host_stays = True
        sessions = machine.trace("usb_dac_session")
        self.usb_ready_home(session)
        machine.run(until_ms=machine.milliseconds() + STARTUP_WORK_MS)
        machine.vbus = True
        self.assertEqual(machine.run(until=lambda: asked,
                                     until_ms=machine.milliseconds() + CABLE_STEADY_MS + 2000),
                         "condition met")
        self.enter_dac(machine, sessions, 1)
        self.check_dac_charging_choices(session, machine)
        leave(machine)
        self.assertEqual(self.run_until_supply(machine, (1, 1), 3000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 2000)
        self.assertEqual(self.usb_supply_pins(machine), (1, 1))
        self.assert_dac_choices_saved(session, DAC_CHARGE_OFF << 3, 0)
        self.enter_dac(machine, sessions, 2)
        self.assertEqual(self.run_until_supply(machine, (0, 0), 3000), "condition met")
        machine.vbus = False
        machine.run(until_ms=machine.milliseconds() + CABLE_STEADY_MS + 3000)
        self.assert_healthy(session)

    def run_until_supply(self, machine, pins, limit_ms):
        return machine.run(until=lambda: self.usb_supply_pins(machine) == pins,
                           until_ms=machine.milliseconds() + limit_ms)

    def soak_of(self, report):
        self.assertEqual(len(report["script"]["soaks"]), 1)
        return report["script"]["soaks"][0]

    def i2c1_state(self, machine):
        return (machine.grf.regs.get(0x44, 0) >> 8 & 0xF, machine.grf.regs.get(0xBC, 0) >> 2 & 3,
                machine.cru.regs.get(0xA0, 0) >> 4 & 1, machine.cru.regs.get(0xC4, 0) >> 11 & 1)

    @staticmethod
    def time_file(utc, offset):
        return echo_debug.time_file_bytes(utc, offset)

    def time_session(self, data, written_before_power_on=False, rtc_valid=True):
        """A session whose host leaves a time file: one written during the session unless asked.

        The emulated host writes nothing while connected, so a file meant to arrive during the
        session is on the drive from the start and the start-up removal is passed over."""
        volume = self.debug_volume()
        volume.add_file("time.bin", data, None, IDENTITY.data_directory)
        def keep(machine):
            if not rtc_valid:
                machine.rtc_bus.registers[2] |= 0x80
            if not written_before_power_on:
                machine.stub_symbol("board_wall_time_forget_file", lambda machine: 0)
        session, machine = self.ejecting_session(volume, before_start=keep)
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        sets = []
        machine.hook_symbol("board_wall_time_set", lambda: sets.append(
            (machine.reg(UC_ARM_REG_R0), machine.reg(UC_ARM_REG_R1))))
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        machine.run(until_ms=machine.milliseconds() + QUIET_AFTER_MS)
        return session, machine, sets


    def hold_power(self, machine):
        machine.power_key_released_at_ms = machine.milliseconds() + POWER_HOLD_MS

    def check_usb_charge_shutdown(self, screen_off):
        session, machine = self.ejecting_session(self.debug_volume())
        machine.note("debug_report_write")
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        machine.run(until_ms=COLD_REPORT_MS + 500)
        _, settings = self.module(machine, "settings")
        self.assertTrue(settings.loaded(machine))
        if screen_off:
            machine.power_key_released_at_ms = machine.milliseconds() + KEY_HOLD_MS
            machine.run(until_ms=machine.power_key_released_at_ms + KEY_SETTLE_MS)
            self.assertEqual(machine.gpio[2].regs[GPIO_DATA] & 1 << BACKLIGHT_PIN, 0)
        self.hold_power(machine)
        machine.run(until=lambda: machine.reached.get("debug_report_write", 0) >= 2,
                    until_ms=machine.milliseconds() + 8000)
        machine.run(until_ms=machine.milliseconds() + 1000)
        newest, older = self.reports(session)
        self.assertEqual((newest[1]["values"]["report.sequence"], newest[1]["values"]["report.reason"],
                          newest[1]["values"]["report.cold_start"]), (2, "shutdown", 0))
        self.assertEqual((older[1]["values"]["report.reason"], older[1]["values"]["report.cold_start"]),
                         ("usb_session", 1))
        self.assertNotEqual(newest[0], older[0])
        self.assertEqual(newest[1]["values"]["power.vbus"], 1)
        self.assertEqual(newest[1]["values"]["usb.last_end"], "ejected")
        self.assertEqual(machine.panics, [])
        self.assertIsNone(machine.reset_requested)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)
        machine.note("hal_system_request_usb_mode")
        from player_emulator.playback import KEYS
        connections = machine.usb_connect_count
        self.press(machine, KEYS["menu"])
        self.assertTrue(settings.loaded(machine))
        self.press(machine, KEY_PLAY)
        self.assertEqual(machine.reached.get("hal_system_request_usb_mode", 0), 1)
        self.assertEqual((connections, machine.usb_connect_count), (2, 2))
        self.assert_healthy(session)

    def cold_session_on(self, earlier):
        session = earlier.reboot()
        machine = session.machine
        machine.note("usb_session_storage_changed")
        machine.answer_waits_for_key(4)
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        return session

    def run_usb_sessions(self, session, count):
        reached = session.machine.reached
        return session.machine.run(
            until=lambda: reached.get("usb_session_storage_changed", 0) >= count,
            until_ms=session.machine.milliseconds() + self.session_module.FRAME_LIMIT_MS)

    def loaded_language_pack(self, session, pack=None):
        pack = pack if pack is not None else make_image.language_packs_in(self.image)[0]
        resident = lang_pack.pack_info(pack)["segments"][0]
        end = resident["offset"] + resident["size"]
        return session.machine.read_memory(LANGUAGE_RAM, end) == pack[:end]

    def loaded_language_segment(self, session, pack, module):
        segments = lang_pack.pack_info(pack)["segments"]
        resident = segments[0]["offset"] + segments[0]["size"]
        segment = next(item for item in segments if item["module"] == module)
        start = segment["offset"]
        stored = pack[start:start + segment["size"]]
        return session.machine.read_memory(LANGUAGE_RAM + lang_pack.aligned(resident), len(stored)) == stored

    def extension_loaded(self, session):
        offset, size = make_image.modules_in(self.image)[make_image.EXTENSION_MODULE_NUMBER - 1]
        stored = self.image[offset:offset + size]
        return session.machine.read_memory(make_image.EXTENSION_MODULE_BASE, size) == stored

    def extension2_loaded(self, session):
        offset, size = make_image.modules_in(self.image)[make_image.EXTENSION2_MODULE_NUMBER - 1]
        stored = self.image[offset:offset + size]
        return session.machine.read_memory(make_image.EXTENSION2_MODULE_BASE, size) == stored

    def realistic_boot(self, sectors_per_cluster, next_free, usb_ms, gap_ms):
        from player_emulator.real_volume import real_volume
        volume = real_volume(sectors_per_cluster=sectors_per_cluster, next_free=next_free)
        session = self.session(volume=volume)
        machine = session.machine
        machine.vbus = True
        listens = machine.trace("usb_session_listen")
        steps = machine.trace("app_step")
        machine.answer_waits_for_key(5)
        self.assertEqual(session.run_to_first_frame(), "condition met")
        self.assertLess(machine.milliseconds(), FIRST_FRAME_LIMIT_MS)
        self.assertEqual(session.run_to_home_screen(), "condition met")
        machine.run(until=lambda: listens, until_ms=usb_ms)
        self.assertTrue(listens)
        self.assertGreaterEqual(listens[0], CABLE_STEADY_MS)
        self.assertLess(listens[0], usb_ms)
        self.assertLess(machine.milliseconds(), 20000)
        points = list(steps) + [machine.milliseconds()]
        gaps = [later - earlier for earlier, later in zip(points, points[1:])]
        self.assertLess(max(gaps), gap_ms)
        self.assertEqual(machine.watchdog_resets, 0)
        self.assertGreater(machine.watchdog_kicks, 0)
        self.assert_healthy(session)
        summary("realistic %d sectors per cluster" % sectors_per_cluster, session)

    def held_glyphs(self, machine):
        def word(name):
            return struct.unpack("<I", machine.read_memory(machine.symbols[name], 4))[0]

        memory = machine.read_memory(word("slots"), word("held_bytes"))
        glyphs, offset = set(), 0
        while offset < len(memory):
            key, codepoint, width, height = struct.unpack_from("<IxxHxxBB", memory, offset)
            self.assertEqual(key & 0xFFFF, codepoint)
            glyphs.add(((key >> 16) - 1, codepoint))
            offset += (16 + (width * height + 1) // 2 + 3) & ~3
        self.assertEqual(offset, len(memory))
        return glyphs

    def playback_rig(self, prepare=None, *, files=None):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig

        def create():
            volume = None
            if files is not None:
                volume = Fat32Volume()
                for name, data in files:
                    volume.add_file(name, data)
            return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                       volume=volume, module_elfs=self.module_elfs, prepare=prepare, board=self.board)

        if files is not None:
            files = tuple((name, data) for name, data in files)
        if prepare is not None or any(type(data) is not bytes for _, data in files or ()):
            return create()
        return self.cached_boot("playback", files, create)

    def wait_for_initial_music_scan(self, rig):
        scan_path = f"/{IDENTITY.data_directory}/scan.bin"

        def scan_saved():
            record = rig.session.fat().read(scan_path)
            return record is not None and record.startswith(b"DSS2")

        self.assertEqual(rig.machine.run(until=scan_saved,
                                         until_ms=self.session_module.FRAME_LIMIT_MS), "condition met")
        rig.settle()

    def speech_rig(self, rate=8000):
        pattern = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828)
        pcm = pattern * (rate * 30 // 8)
        wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                          16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm
        return self.playback_rig(files=(("Speech.wav", wav),))

    def replay_gain_rig(self, mode, clipping=True, equalizer=0, gains=None, extra_files=()):
        from player_emulator.playback import Rig
        from player_emulator.fat_volume import Fat32Volume
        pattern = (0, 14142, 20000, 14142, 0, -14142, -20000, -14142)
        pcm = struct.pack("<8h", *pattern) * (44100 * 30 // 8)
        frames = bytearray()
        values = {"REPLAYGAIN_TRACK_GAIN": "+6.00 dB", "REPLAYGAIN_ALBUM_GAIN": "-12.00 dB",
                  "REPLAYGAIN_TRACK_PEAK": "1", "REPLAYGAIN_ALBUM_PEAK": "1"}
        for key, value in values.items():
            payload = b"\x00" + key.encode() + b"\x00" + value.encode()
            frames += b"TXXX" + struct.pack(">I", len(payload)) + b"\x00\x00" + payload
        size = len(frames)
        tag = b"ID3\x03\x00\x00" + bytes((size >> shift & 127 for shift in (21, 14, 7, 0))) + frames
        body = (b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 44100, 88200, 2, 16)
                + b"data" + struct.pack("<I", len(pcm)) + pcm
                + b"id3 " + struct.pack("<I", len(tag)) + tag + bytes(len(tag) % 2))
        volume = Fat32Volume()
        volume.add_file("Speech.wav", b"RIFF" + struct.pack("<I", len(body)) + body)
        volume.add_directory(IDENTITY.data_directory)
        settings = bytearray(settings_file(0, 4096, b5=mode | (4 if clipping else 0), b13=60,
                                           b18=equalizer, b27=1))
        settings[28:38] = bytes((20,) * 10) if gains is None else bytes(20 + gain for gain in gains)
        volume.add_file("settings.bin", seal_settings(settings), directory=IDENTITY.data_directory)
        for name, data in extra_files:
            volume.add_file(name, data, directory=IDENTITY.data_directory)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs), pattern

    def assert_normalized_pcm(self, rig, pattern, gain):
        from player_emulator.audio import PRODUCED_OFFSET, RING_BYTES
        produced = struct.unpack("<I", rig.machine.read_memory(
            rig.audio.engine + PRODUCED_OFFSET, 4))[0]
        self.assertGreater(produced, 128)
        for frame in range(produced - 128, produced):
            value = (pattern[frame % len(pattern)] * 256 * gain + 32768) >> 16
            value = max(-8388608, min(8388607, value))
            expected = value << 8 & 0xFFFFFFFF
            offset = rig.audio.ring + frame % (RING_BYTES // 8) * 8
            self.assertEqual((expected, expected), struct.unpack(
                "<II", rig.machine.read_memory(offset, 8)), frame)

    def standby_rig(self):
        return self.cached_boot("standby", (), self.boot_standby_rig)

    def boot_standby_rig(self):
        from player_emulator.fat_volume import Fat32Volume
        from player_emulator.playback import Rig
        block = bytearray(65536 * 4)
        block[0::4] = bytes(range(256)) * 256
        block[1::4] = bytes(value for value in range(256) for _ in range(256))
        frames = STANDBY_RATE * STANDBY_SECONDS
        pcm = bytearray()
        for high in range(frames // 65536 + 1):
            block[2::4] = bytes((high,)) * 65536
            pcm += block
        pcm = bytes(pcm[:frames * 4])
        header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ", 16, 1,
                             2, STANDBY_RATE, STANDBY_RATE * 4, 4, 16, b"data", len(pcm))
        volume = Fat32Volume()
        volume.add_file("Counter.wav", header + pcm)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", self.saved_settings(4, 15, shuffle=0),
                        directory=IDENTITY.data_directory)
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume, module_elfs=self.module_elfs)

    def counter_frame(self, rig, frame):
        from player_emulator.audio import RING_BYTES
        offset = rig.audio.ring + frame % (RING_BYTES // 8) * 8
        left, right = struct.unpack("<II", rig.machine.read_memory(offset, 8))
        return (right >> 16) << 16 | left >> 16

    def next_played_frame(self, rig):
        played = rig.audio.elapsed_us(rig.machine) * rig.audio.rate // 1000000
        return self.counter_frame(rig, played)

    def assert_ramp(self, volumes, end):
        values = [value for _, value in volumes]
        self.assertEqual(end, values[-1], values)
        for earlier, later in zip(values, values[1:]):
            self.assertLessEqual(abs(later - earlier), DAC_RAMP_STEP, values)
            self.assertGreaterEqual((later - earlier) * (end - values[0]), 0, values)

    def vorbis_rig(self, mixed=False):
        from player_emulator.core1_bridge import CORE1_VORBIS, Core1Bridge
        files = []
        if mixed:
            rate = 8000
            pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * (rate * 30 // 8)
            wav = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ",
                              16, 1, 1, rate, rate * 2, 2, 16, b"data", len(pcm)) + pcm
            files.append(("A.wav", wav))
        files.append(("B.ogg", (PROJECT / "tests/fixtures/vorbis/seek44.ogg").read_bytes()))
        rig = self.playback_rig(files=files)
        program = self.elf.with_name("core1_vorbis.bin").read_bytes()
        return rig, Core1Bridge(rig.audio, {CORE1_VORBIS: program})

    def opus_rig(self):
        from player_emulator.core1_bridge import CORE1_OPUS, CORE1_VORBIS, Core1Bridge
        files = (("B.ogg", (PROJECT / "tests/fixtures/vorbis/seek44.ogg").read_bytes()),
                 ("C.opus", (PROJECT / "tests/fixtures/opus/stereo48.opus").read_bytes()))
        rig = self.playback_rig(files=files)
        programs = {CORE1_VORBIS: self.elf.with_name("core1_vorbis.bin").read_bytes(),
                    CORE1_OPUS: self.elf.with_name("core1_opus.bin").read_bytes()}
        return rig, Core1Bridge(rig.audio, programs)

    def tagged_wav(self, title, album, rate, tenths, level):
        frames = bytearray()
        for frame_id, text in (("TIT2", title), ("TALB", album), ("TPE1", album), ("TRCK", "1")):
            payload = b"\x00" + text.encode()
            frames += frame_id.encode() + struct.pack(">I", len(payload)) + b"\x00\x00" + payload
        size = len(frames)
        tag = b"ID3\x03\x00\x00" + bytes((size >> shift & 127 for shift in (21, 14, 7, 0))) + frames
        pcm = struct.pack("<hh", level, -level) * (rate * tenths // 10)
        body = (b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, rate, rate * 4, 4, 16)
                + b"data" + struct.pack("<I", len(pcm)) + pcm
                + b"id3 " + struct.pack("<I", len(tag)) + tag + bytes(len(tag) % 2))
        return b"RIFF" + struct.pack("<I", len(body)) + body

    def transition_settings(self, tenths):
        return self.saved_settings(4 | 1 << 3, tenths, shuffle=1)

    def saved_settings(self, comfort, tenths, shuffle, speed_step=0):
        settings = bytearray(settings_file(0, 4096, b5=0, b11=shuffle, b13=60, b27=1))
        settings[38:42] = bytes((comfort, 13, tenths, speed_step & 0xFF))
        return seal_settings(settings)

    def watch_transition(self, rig, boundary, length):
        from player_emulator.audio import PRODUCED_OFFSET, RING_BYTES
        from player_emulator.direct import InstructionCounter
        from unicorn import UC_HOOK_MEM_WRITE
        machine, ring, slots = rig.machine, rig.audio.ring, RING_BYTES // 8
        watch = {"frames": {}, "last": 0, "instructions": InstructionCounter(active=True),
                 "marks": {boundary - 2 * length: None, boundary - length: None,
                           boundary + length: None}}
        _, effects = self.module(machine, "effects")
        fade = sorted(address for name, address in effects.symbols.items() if "fade" in name)
        after = min(address for address in effects.symbols.values() if address > fade[-1])

        def busy_us():
            return struct.unpack("<12I", machine.read_memory(machine.symbols["stats"], 48))[10]

        def capture(uc, access, address, size, value, user):
            produced, consumed = struct.unpack("<II", machine.read_memory(
                rig.audio.engine + PRODUCED_OFFSET, 8))
            slot = (address - ring) // 8
            ahead = (slot - produced) % slots
            free = slots - (produced - consumed)
            frame = produced + ahead if ahead < free else produced - (slots - ahead)
            if frame >= 2 * boundary or size not in (4, 8):
                return
            pair = watch["frames"].setdefault(frame, [None, None])
            watch["last"] = max(watch["last"], frame)
            pair[(address - ring) % 8 // 4] = value & 0xFFFFFFFF
            if size == 8:
                pair[1] = (value >> 32) & 0xFFFFFFFF
            for mark, seen in watch["marks"].items():
                if seen is None and produced >= mark:
                    watch["marks"][mark] = (machine.microseconds(), busy_us())

        machine.uc.hook_add(UC_HOOK_MEM_WRITE, capture, None, ring, ring + RING_BYTES - 1)
        watch["instructions"].watch(machine.uc, fade[0], after - 1)
        return watch

    def transition_load(self, watch, length, label):
        (t0, b0), (t1, b1), (t2, b2) = (watch["marks"][key] for key in sorted(watch["marks"]))
        steady, fading = (b1 - b0) / (t1 - t0), (b2 - b1) / (t2 - t1)
        print("\n[%s] core 0 busy %.1f %% before, %.1f %% during the fades; "
              "ramp %.1f instructions per output frame"
              % (label, 100 * steady, 100 * fading, watch["instructions"].count / (2 * length)))
        return fading

    @staticmethod
    def sample_value(word):
        return (word - (word >> 31 << 32)) >> 8

    def transition_volume(self, files, tenths):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        for name, data in files:
            volume.add_file(name, data)
        volume.add_directory(IDENTITY.data_directory)
        volume.add_file("settings.bin", self.transition_settings(tenths),
                        directory=IDENTITY.data_directory)
        return volume

    def tagged_opus(self, title, album):
        import io
        import mutagen.oggopus
        stream = io.BytesIO((PROJECT / "tests/fixtures/opus/stereo48.opus").read_bytes())
        tagged = mutagen.oggopus.OggOpus(stream)
        tagged.tags["title"], tagged.tags["album"] = [title], [album]
        tagged.tags["tracknumber"] = ["1"]
        stream.seek(0)
        tagged.save(stream)
        return stream.getvalue()

    def capture_output(self, rig, total):
        from player_emulator.audio import PRODUCED_OFFSET, RING_BYTES
        machine, ring, frames = rig.machine, rig.audio.ring, RING_BYTES // 8
        samples = []

        def capture():
            produced = struct.unpack("<I", machine.read_memory(
                rig.audio.engine + PRODUCED_OFFSET, 4))[0]
            while len(samples) < min(produced, total):
                slot = len(samples) % frames
                samples.append(struct.unpack("<II", machine.read_memory(ring + slot * 8, 8)))

        machine.hook_symbol("audio_engine_pump", capture)
        return samples

    def limit_audio_service(self, rig, interval_us):
        from player_emulator.machine import STUB_RETURN
        from unicorn.arm_const import UC_ARM_REG_PC
        machine, last = rig.machine, [None]

        def service():
            now = machine.microseconds()
            if last[0] is not None and now - last[0] < interval_us:
                machine.uc.reg_write(UC_ARM_REG_PC, STUB_RETURN | 1)
                return
            last[0] = now

        machine.hook_symbol("hal_audio_service", service)

    def capture_played(self, rig, total):
        from player_emulator.audio import RING_BYTES
        from unicorn import UC_HOOK_MEM_WRITE
        machine, audio, frames, done = rig.machine, rig.audio, [], [None]

        def played(*_):
            if not audio.running:
                return
            ring_frames = audio.ring_words() // 2
            now = audio.elapsed_us(machine) * audio.rate // 1000000
            done[0] = now if done[0] is None else done[0]
            while done[0] < now and len(frames) < total:
                slot = done[0] % ring_frames
                frames.append(struct.unpack("<II", machine.read_memory(audio.dma_ring + slot * 8, 8)))
                done[0] += 1

        machine.hook_symbol("audio_engine_pump", played)
        machine.uc.hook_add(UC_HOOK_MEM_WRITE, played, None, audio.ring,
                            audio.ring + RING_BYTES - 1)
        return frames

    def tone_level(self, words, rate, frequency):
        values = [(word - 2 ** 32 if word & 0x80000000 else word) / 2 ** 31 for word in words]
        step = 2 * math.pi * frequency / rate
        real = sum(value * math.cos(step * index) for index, value in enumerate(values))
        imaginary = sum(value * math.sin(step * index) for index, value in enumerate(values))
        return math.hypot(real, imaginary) / len(values)

    def converted_reference(self, channels, factor, count):
        import audio_resample_table
        rows = [audio_resample_table.coefficients(12 * phase // factor) for phase in range(factor)]
        frames = []
        for frame in range(count):
            cursor, phase = divmod(frame, factor)
            first = cursor - audio_resample_table.LEFT
            pair = []
            for samples in channels:
                total = sum(coefficient * samples[first + tap]
                            for tap, coefficient in enumerate(rows[phase])
                            if 0 <= first + tap < len(samples))
                pair.append(max(-8388608, min(8388607, (total + (1 << 29)) >> 30)))
            frames.append(tuple(pair))
        return frames

    def idle_counter(self, machine):
        idle = [0]

        def rest(machine):
            before = machine.microseconds()
            machine.idle_until_interrupt()
            idle[0] += machine.microseconds() - before
            machine.uc.emu_stop()

        machine.stub_symbol("board_profile_wait", rest)
        return idle

    def busy_percent(self, rig, idle, milliseconds):
        machine = rig.machine
        started_us, idle_before = machine.microseconds(), idle[0]
        rig.run_for(milliseconds)
        elapsed = machine.microseconds() - started_us
        return 100.0 * (1 - (idle[0] - idle_before) / elapsed)

    def motion_windows(self, machine, since):
        return [window for window in machine.panel.windows
                if window.cycles >= since and window.width <= MOTION_MAX_SIDE
                and window.width == window.height]

    def open_endless_export(self, rig):
        machine = rig.machine
        machine.stub_symbol("listening_export_step", lambda machine: STORE_WORKING)
        machine.note("listening_export_step")
        rig.press("back", hold=1300)
        rig.press_many("next", HOME_LISTENING_WITH_TRACK_ROW)
        rig.press("play")
        rig.press_many("next", LISTENING_EXPORT_ROW)
        rig.press("play")
        rig.run_for(MOTION_SETTLE_MS)
        self.assertGreater(machine.reached.get("listening_export_step", 0), 0)

    def measure_motion_load(self, rig, label):
        machine = rig.machine
        idle = self.idle_counter(machine)
        rig.open_songs()
        started = rig.play_song(1)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.open_endless_export(rig)
        since = machine.cycles()
        animated = self.busy_percent(rig, idle, MOTION_MEASURE_MS)
        windows = self.motion_windows(machine, since)
        self.assertGreaterEqual(len(windows), MOTION_MEASURE_MS * 12 // 1000)
        self.assertLessEqual(len(windows), MOTION_MEASURE_MS * 15 // 1000 + 1)
        machine.stub_symbol("wire_motion_due", lambda machine: 0)
        rig.run_for(MOTION_FRAME_MS * 2)
        since = machine.cycles()
        still = self.busy_percent(rig, idle, MOTION_MEASURE_MS)
        self.assertEqual([], self.motion_windows(machine, since))
        self.assertEqual([], rig.audio.underruns(started))
        self.assert_healthy(rig.session)
        print("\n[%s] core 0 busy with the motion %.1f %%, without it %.1f %%, rate %d Hz, "
              "%d motion frames in %d ms" % (label, animated, still, rig.audio.rate, len(windows),
                                              MOTION_MEASURE_MS))
        return animated, still

    def module(self, machine, name):
        for overlay in machine.modules:
            if overlay.name == MODULE_PREFIX + name:
                return overlay.number, overlay
        self.fail("the image has no module named " + name)

    def collect_toasts(self, machine):
        from unicorn.arm_const import UC_ARM_REG_R1
        toasts = []
        machine.hook_symbol("toast_show", lambda: toasts.append(
            machine.read_cstring(machine.reg(UC_ARM_REG_R1)).decode("utf-8", "replace")))
        return toasts

    def assert_module_code_never_written(self, watch):
        self.assertEqual(watch.code_writes, [])

    def started_session(self, prepare=None, **options):
        """A player that has finished its first start (files made, library scanned) and rests."""
        if prepare is None:
            session = self.session(checkpoint=self.boot_started_session, **options)
        else:
            session = self.session(**options)
            prepare(session)
            self.boot_started_session(session)
        return session, session.machine

    def boot_started_session(self, session):
        machine = session.machine
        machine.note("hal_system_return_scratch")
        machine.answer_waits_for_key(4)
        machine.run(until=lambda: "hal_system_return_scratch" in machine.reached,
                    until_ms=self.session_module.FRAME_LIMIT_MS)
        machine.run(until_ms=machine.milliseconds() + 1500)

    def release_to_first_draw_ms(self, machine, key):
        """Tap a key and return how long after its release the panel got its next pixels."""
        released = machine.milliseconds() + 20 + KEY_HOLD_MS
        machine.press_key(key, delay_ms=20, hold_ms=KEY_HOLD_MS)
        machine.run(until_ms=released)
        windows = len(machine.panel.windows)
        machine.run(until=lambda: len(machine.panel.windows) > windows, until_ms=released + 1000)
        drawn = machine.milliseconds()
        machine.run(until_ms=released + KEY_SETTLE_MS)
        return drawn - released

    def open_settings(self, machine):
        self.press(machine, KEY_PREVIOUS)
        self.press(machine, KEY_PLAY)

    def assert_module_screen_refused(self, session, watch, toasts, number):
        machine = session.machine
        self.assertEqual(toasts, [english("STR_SCREEN_MISSING")])
        self.assertEqual([(call["module"], call["loaded"]) for call in watch.loads()],
                         [(number, False)])
        self.assertEqual(watch.executed, 0)
        self.assertFalse(any(machine.read_memory(make_image.MODULE_BASE,
                                                 make_image.MODULE_CAPACITY)))
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)


def prerequisites_missing():
    if importlib.util.find_spec("unicorn") is None:
        return "unicorn is not installed"
    for path in (CONFIG["image"], CONFIG["elf"]):
        if not Path(path).exists():
            return "%s is missing" % path
    return None


def parse_arguments(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument("--board", default="echo")
    parser.add_argument("--image", type=Path, default=DEFAULT_IMAGE)
    parser.add_argument("--elf", type=Path, default=DEFAULT_ELF)
    parser.add_argument("--usb-overlay-elf", type=Path, default=DEFAULT_USB_OVERLAY_ELF)
    parser.add_argument("--tempo-tool", type=Path, default=PROJECT / "build/dev/tests/audio_tempo_tool")
    parser.add_argument("--reuse-boots", action="store_true")
    parser.add_argument("tests", nargs="*")
    return parser.parse_args(argv)


def main(test_case, argv=None):
    arguments = parse_arguments(argv)
    CONFIG["board"] = arguments.board
    CONFIG["image"] = arguments.image
    CONFIG["elf"] = arguments.elf
    CONFIG["usb_overlay_elf"] = arguments.usb_overlay_elf
    CONFIG["tempo_tool"] = arguments.tempo_tool
    CONFIG["reuse_boots"] = arguments.reuse_boots
    reason = prerequisites_missing()
    if reason:
        print("SKIP: " + reason)
        return SKIP_EXIT_CODE
    loader = unittest.defaultTestLoader
    if arguments.tests:
        suite = loader.loadTestsFromNames(arguments.tests, sys.modules[test_case.__module__])
    else:
        suite = loader.loadTestsFromTestCase(test_case)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1
