import struct

import make_image
from unicorn.arm_const import UC_ARM_REG_SP

from .emmc import make_storage_card, synthetic_storage
from .fat_reader import FatReader
from .fat_volume import Fat32Volume, short_name
from .machine import USB_ANSWER_FILE_TRANSFER, Machine
from .profiles import ECHO
from .snapshot import capture_session_snapshot, restore_session_snapshot

LOADER_REQUEST_NAME = "MASKROM.REQ"
LOADER_REQUEST_TEXT = b"MASKROM REQ"
IMAGE_DATE_OFFSET = 0
BRAND_OFFSET = 0x10
BRAND_SIZE = 8
STOCK_SIZE = 0x2000004
FRAME_LIMIT_MS = 20000
LABEL_CALLS = ("label_draw", "label_draw_marquee", "label_draw_wrapped", "label_draw_paragraph")
LABEL_TEXT_OFFSET = 12
SLOT_BYTES = make_image.fw_end(make_image.FW_SIZE)
HOME_QUIET_MS = 400


def home_shown(machine):
    """Home is up after a second whole frame, or once the frames after the first one stop.

    The player sends only the strips that changed, so Home need not repaint the whole panel when
    it shares its background with the frame before it."""
    panel = machine.panel
    seen = {"windows": 0, "since": 0}

    def shown():
        lit = len(panel.lit_sweeps())
        if lit != 1:
            return lit >= 2
        windows = len(panel.windows)
        if windows != seen["windows"]:
            seen.update(windows=windows, since=machine.milliseconds())
        return machine.milliseconds() - seen["since"] >= HOME_QUIET_MS

    return shown


class Clock:
    def cycles(self):
        return 0


def repack(image, header_edit):
    data = bytearray(image)
    header_edit(data, 0)
    header_edit(data, make_image.FW_SIZE)
    end = make_image.fw_end(make_image.FW_SIZE)
    struct.pack_into("<I", data, end, make_image.crc32(data[:end]))
    return bytes(data)


def with_date(image, date):
    value = make_image.bcd_date(date)

    def edit(data, base):
        struct.pack_into("<I", data, base + IMAGE_DATE_OFFSET, value)

    return repack(image, edit)


def with_overlay_code(image, overlay_elf, name, code):
    from .machine import load_symbols

    address = load_symbols(overlay_elf)[name]
    data = bytearray(image)
    start = make_image.USB_OVERLAY_OFFSET
    at = start + address - make_image.OVERLAY_BASE
    data[at:at + len(code)] = code
    size = struct.unpack_from("<I", data, start + 4)[0]
    header = make_image.OVERLAY_HEADER_SIZE
    struct.pack_into("<I", data, start + 8, make_image.crc32(data[start + header:start + size]))
    end = make_image.fw_end(make_image.FW_SIZE)
    struct.pack_into("<I", data, end, make_image.crc32(data[:end]))
    return bytes(data)


def with_brand(image, brand):
    text = make_image.text_field(brand, "brand")

    def edit(data, base):
        data[base + BRAND_OFFSET:base + BRAND_OFFSET + BRAND_SIZE] = text

    return repack(image, edit)


class Session:
    def __init__(self, image, elf_path, files=(), vbus_after_first_frame=False, volume=None,
                 vbus_at_start=False, reuse=None, usb_overlay_elf=None, rest_in_waits=True,
                 module_elfs=(), usb_answer=USB_ANSWER_FILE_TRANSFER, optional_hooks=(),
                 system_mib=None, board=ECHO, panel_id=None):
        self.image = image
        self.elf_path = elf_path
        self.usb_overlay_elf = usb_overlay_elf
        self.module_elfs = module_elfs
        self.board = getattr(reuse, "board", board)
        self.panel_id = getattr(reuse, "panel_id", panel_id)
        system_mib = system_mib or self.board.system_mib
        if reuse is not None:
            volume = reuse.volume
            card = make_storage_card(self.board, reuse.disk, Clock())
            self.layout = reuse.layout
        else:
            if volume is None:
                volume = Fat32Volume.for_board(self.board, system_mib)
                for name, data, size in files:
                    volume.add_file(name, data, size)
            card, self.layout = synthetic_storage(Clock(), self.image, volume, self.board,
                                                   system_mib)
        self.card = card
        self.disk = card.disk
        self.machine = Machine(self.image, elf_path, card, usb_overlay_elf, rest_in_waits,
                               module_elfs, optional_hooks, board=self.board, panel_id=self.panel_id)
        if reuse is not None:
            self.machine.rtc_bus.registers[:] = reuse.machine.rtc_bus.registers
            self.machine.rtc_bus.present = reuse.machine.rtc_bus.present
        card.machine = self.machine
        self.volume = volume
        self.before = self.disk.snapshot()
        self.vbus_after_first_frame = vbus_after_first_frame
        self.machine.vbus = vbus_at_start
        self.machine.usb_answer = usb_answer

    def snapshot(self):
        return capture_session_snapshot(self)

    def restore(self, snapshot):
        restore_session_snapshot(self, snapshot)

    def reboot(self, image=None, vbus_after_first_frame=False,
               usb_answer=USB_ANSWER_FILE_TRANSFER):
        return Session(image or self.image, self.elf_path, reuse=self,
                       vbus_after_first_frame=vbus_after_first_frame,
                       usb_overlay_elf=self.usb_overlay_elf, module_elfs=self.module_elfs,
                       usb_answer=usb_answer)

    def write_slots(self, image):
        self.disk.write(self.layout["slot_1"], image)
        self.disk.write(self.layout["slot_2"], image)

    def damage_usb_overlay(self, slot):
        lba = self.layout[slot] + make_image.USB_OVERLAY_OFFSET // 512 + 1
        sector = bytearray(self.disk.read(lba, 1))
        sector[0] ^= 0xFF
        self.disk.write(lba, bytes(sector))
        self.before = self.disk.snapshot()

    def module_span(self, slot, number):
        offset, size = make_image.modules_in(self.image)[number - 1]
        return self.layout[slot] + offset // 512, (size + 511) // 512

    def change_module(self, slot, number, at, change):
        """Change one byte of a stored module: `at` counts from the module's header."""
        lba = self.module_span(slot, number)[0] + at // 512
        sector = bytearray(self.disk.read(lba, 1))
        sector[at % 512] = change(sector[at % 512])
        self.disk.write(lba, bytes(sector))
        self.before = self.disk.snapshot()

    def module_reads(self, slot, number):
        first, count = self.module_span(slot, number)
        return [(lba, sectors) for _, lba, sectors in self.card.reads
                if first <= lba < first + count]

    def language_pack_span(self, slot):
        entry = make_image.LANGUAGE_TABLE_OFFSET + 8
        offset, size = struct.unpack_from("<II", self.image, entry)
        return self.layout[slot] + offset // 512, (size + 511) // 512

    def damage_language_pack(self, slot):
        lba = self.language_pack_span(slot)[0] + 1
        sector = bytearray(self.disk.read(lba, 1))
        sector[0] ^= 0xFF
        self.disk.write(lba, bytes(sector))
        self.before = self.disk.snapshot()

    def damage_language_segment(self, slot, segment):
        entry = make_image.LANGUAGE_TABLE_OFFSET + 8
        offset, size = struct.unpack_from("<II", self.image, entry)
        row = offset + 60 + 16 * segment
        start, length = struct.unpack_from("<II", self.image, row + 4)
        position = offset + start + length - 2
        lba = self.layout[slot] + position // 512
        sector = bytearray(self.disk.read(lba, 1))
        sector[position % 512] ^= 0x01
        self.disk.write(lba, bytes(sector))
        self.before = self.disk.snapshot()

    def language_pack_reads(self, slot):
        first, count = self.language_pack_span(slot)
        return [(lba, sectors) for _, lba, sectors in self.card.reads
                if first <= lba < first + count]

    def usb_overlay_reads(self, slot):
        first = self.layout[slot] + make_image.USB_OVERLAY_OFFSET // 512
        last = first + make_image.USB_OVERLAY_CAPACITY // 512
        return [(lba, count) for _, lba, count in self.card.reads if first <= lba < last]

    def root_entry_start(self, name):
        raw = short_name(name)
        cluster = self.layout["volume_start"] + self.volume.cluster_lba(2)
        data = self.disk.read(cluster, self.volume.sectors_per_cluster)
        for offset in range(0, len(data), 32):
            if data[offset:offset + 11] == raw:
                return data[offset:offset + 32]
        return None

    def fat(self):
        return FatReader(self.disk, self.layout["volume_start"])

    def file_sectors(self, path):
        reader = self.fat()
        _, first, size = reader.find(path)
        start = reader.data_start + (first - 2) * reader.sectors_per_cluster
        return range(start, start + (size + 511) // 512)

    def file_exists(self, name):
        return self.root_entry_start(name) is not None

    def fat_entry(self, cluster):
        lba = self.layout["volume_start"] + 32 + cluster // 128
        return struct.unpack_from("<I", self.disk.read(lba, 1), cluster % 128 * 4)[0] & 0x0FFFFFFF

    @property
    def panel(self):
        return self.machine.panel

    def collect_labels(self):
        """The text of every label the firmware draws from now on, in order. Lit frames alone do
        not show that text loaded: without its language pack the player draws each word as a
        question mark."""
        labels = []

        def drawn():
            text = struct.unpack("<I", self.machine.read_memory(
                self.machine.reg(UC_ARM_REG_SP) + LABEL_TEXT_OFFSET, 4))[0]
            if text:
                labels.append(self.machine.read_cstring(text).decode("utf-8", "replace"))

        for name in LABEL_CALLS:
            self.machine.hook_symbol(name, drawn)
        return labels

    def run_to_first_frame(self):
        machine = self.machine
        reason = machine.run(until=lambda: len(self.panel.lit_sweeps()) >= 1,
                             until_ms=FRAME_LIMIT_MS)
        if self.vbus_after_first_frame and reason == "condition met":
            machine.vbus = True
        return reason

    def run_to_home_screen(self):
        return self.machine.run(until=home_shown(self.machine), until_ms=FRAME_LIMIT_MS)

    def run_until_reset(self):
        return self.machine.run(until_ms=FRAME_LIMIT_MS)

    def run_until_waiting_for_key(self, presses=0, limit_ms=FRAME_LIMIT_MS):
        self.machine.answer_waits_for_key(presses)
        return self.machine.run(until_ms=limit_ms)

    def run_through_update_check(self, limit_ms=FRAME_LIMIT_MS):
        self.machine.answer_waits_for_key(1)
        self.machine.stop_at("usb_session_storage_changed")
        return self.machine.run(until_ms=limit_ms)

    def written_ranges(self):
        return [(lba, count) for _, lba, count in self.card.writes]

    def file_lba(self, name):
        cluster = self.volume.first_cluster(name)
        return self.layout["volume_start"] + self.volume.cluster_lba(cluster)

    def read_file(self, name, length):
        return self.disk.read(self.file_lba(name), (length + 511) // 512)[:length]

    def slot_image(self, slot):
        return self.disk.read(self.layout[slot], SLOT_BYTES // 512)

    def changed_sectors(self):
        after = self.disk.sectors
        keys = set(after) | set(self.before)
        return sorted(lba for lba in keys if after.get(lba) != self.before.get(lba))
