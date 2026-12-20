import struct
from collections import deque

from .devices import (
    CMD_DATA, CMD_START, CMD_UPDATE_CLOCK_ONLY, CMD_WRITE, INT_COMMAND_DONE,
    INT_DATA_OVER, INT_RESPONSE_TIMEOUT, MMC_BYTCNT, MMC_CMD, MMC_CMDARG, MMC_CTRL,
    MMC_FIFO, MMC_FIFOTH, MMC_RESP0, MMC_RINTSTS, MMC_STATUS, STATUS_FIFO_COUNT_SHIFT,
    STATUS_FIFO_EMPTY, RegisterFile)

SECTOR = 512
IDB_MAGIC = 0xFCDC8C3B
IDB_FIRST = 0x40
IDB_STRIDE = 0x400
IDB_COPIES = 5
IDB_SYSTEM_MIB = 0x202
IDB_TAG = 0x20A
FIRMWARE_START = 0x2000
SECTORS_PER_MIB = 0x800
SLOT_2_OFFSET = 0x2800
SLOT_2_AT_HALF_MIB = 2 * SLOT_2_OFFSET // SECTORS_PER_MIB
EXT_CSD_SECTOR_COUNT = 212
READY_TRANSFER_STATUS = 0x900
OCR_READY_SECTOR_MODE = 0xC0FF8080
OCR_BUSY = 0x00FF8000
HIGH_CAPACITY_REQUEST = 0x40000000

READ_COMMAND_US = 250
READ_EXTRA_BLOCK_US = 25
WRITE_COMMAND_US = 900
WRITE_BLOCK_US = 70
STATUS_COMMAND_US = 15
POLL_JUMP_CYCLES = 240
FIFO_COUNT_LIMIT = 0x1FFF
STATUS_CARD_BUSY = 1 << 9
STATUS_DATA_BUSY = 1 << 10
MMC_CLKDIV = 0x08
MMC_CLKENA = 0x10
MMC_PWREN = 0x04
CARD_POWER_OFF_MS = 5
CLKENA_CARD_CLOCK = 0x1

CTRL_RESET_BITS = 0x7
CTRL_FIFO_RESET = 0x2
FIFOTH_RESET_VALUE = 0x000F0000
EXT_CSD_CARD_TYPE = 196
EXT_CSD_HS_TIMING = 185
EMMC_SWITCH_HIGH_SPEED = 0x03B90100
STATUS_SWITCH_ERROR = 1 << 7
SWITCH_STATUS_BYTES = 64
SWITCH_SUPPORT_BYTE = 13
SWITCH_RESULT_BYTE = 16
SWITCH_HIGH_SPEED = 0x02
SWITCH_SET = 0x80000000
CRU_MMC_DIVIDERS = 0x30
CRYSTAL_SOURCE = 0x80
DIVIDER_MASK = 0x1F
CRYSTAL_HZ = 24000000


class SparseDisk:
    def __init__(self, sector_count):
        self.sector_count = sector_count
        self.sectors = {}
        self.sources = []

    def add_source(self, first_lba, size, source):
        self.sources.append((first_lba, (size + SECTOR - 1) // SECTOR, source))

    def generated(self, lba):
        for first, count, source in self.sources:
            if first <= lba < first + count:
                return first, source
        return None

    def read_sector(self, lba):
        stored = self.sectors.get(lba)
        if stored is not None:
            return stored
        found = self.generated(lba)
        if found is None:
            return bytes(SECTOR)
        first, source = found
        return source.read((lba - first) * SECTOR, SECTOR)

    def read(self, lba, count):
        return b"".join(self.read_sector(lba + index) for index in range(count))

    def write(self, lba, data):
        for index in range(len(data) // SECTOR):
            chunk = data[index * SECTOR:(index + 1) * SECTOR]
            if any(chunk):
                self.sectors[lba + index] = bytes(chunk)
            else:
                self.sectors.pop(lba + index, None)

    def snapshot(self):
        return dict(self.sectors)


class EmmcCard:
    def __init__(self, disk, machine):
        self.disk = disk
        self.machine = machine
        self.writes = []
        self.reads = []
        self.read_log = []
        self.accesses = []
        self.commands = []
        self.pending_write = None
        self.failed_starts = 0
        self.starts = 0
        self.card_type = 0
        self.high_speed_timing = False
        self.reject_high_speed = False
        self.reject_timing_status = False
        self.check_timing = False

    def ext_csd(self):
        data = bytearray(SECTOR)
        struct.pack_into("<I", data, EXT_CSD_SECTOR_COUNT, self.disk.sector_count)
        data[EXT_CSD_CARD_TYPE] = self.card_type
        data[EXT_CSD_HS_TIMING] = int(self.high_speed_timing)
        return bytes(data)

    def cid(self):
        return (0x11223344, 0x5566A1B2, 0x778899AA, 0xBBCCDDEE)

    def command(self, index, argument):
        self.commands.append((self.machine.cycles(), index, argument))
        if index == 0:
            self.starts += 1
            self.high_speed_timing = False
            self.check_timing = False
            return ()
        if index == 1:
            return (0, 0, 0, 0) if self.starts <= self.failed_starts else (OCR_READY_SECTOR_MODE, 0, 0, 0)
        if index == 2 or index == 9:
            return self.cid()
        if index == 6 and argument == EMMC_SWITCH_HIGH_SPEED:
            if not self.card_type & 3 or self.reject_high_speed:
                return (READY_TRANSFER_STATUS | STATUS_SWITCH_ERROR, 0, 0, 0)
            self.high_speed_timing = True
            self.check_timing = True
        if index == 13 and self.check_timing:
            self.check_timing = False
            if self.reject_timing_status:
                return (READY_TRANSFER_STATUS | STATUS_SWITCH_ERROR, 0, 0, 0)
        return (READY_TRANSFER_STATUS, 0, 0, 0)

    def clock_limit_hz(self):
        if self.high_speed_timing and self.card_type & 2:
            return 52000000
        return 26000000

    def read_blocks(self, index, argument, count):
        if index == 8:
            return self.ext_csd()
        self.reads.append((self.machine.cycles(), argument, count))
        self.read_log.append((self.machine.milliseconds(), argument, count))
        self.accesses.append(("R", argument, count))
        return self.disk.read(argument, count)

    def write_blocks(self, argument, data):
        count = len(data) // SECTOR
        self.writes.append((self.machine.stamp(), argument, count))
        self.accesses.append(("W", argument, count, struct.unpack_from("<I", data)[0]))
        self.disk.write(argument, data)


class DwMmc(RegisterFile):
    def __init__(self, machine, card, clock_shift=0):
        super().__init__()
        self.machine = machine
        self.card = card
        self.clock_shift = clock_shift
        self.read_queue = deque()
        self.write_words = []
        self.write_target = None
        self.busy_until = 0
        self.program_busy_us = 0
        self.resets = []
        self.clock_enabled = False
        self.clock_divider = 0
        self.overspeed = []
        self.regs[MMC_FIFOTH] = FIFOTH_RESET_VALUE
        self.inject_fifo_read_error(0, 0)

    def hard_reset(self):
        commands = len(self.card.commands) if self.card is not None else 0
        self.resets.append((self.machine.milliseconds(), commands))
        self.regs = {MMC_FIFOTH: FIFOTH_RESET_VALUE}
        self.clock_enabled = False
        self.clock_divider = 0
        self.read_queue.clear()
        self.write_words = []
        self.write_target = None
        self.busy_until = 0
        self.inject_fifo_read_error(0, 0)

    def busy(self):
        remaining = self.busy_until - self.machine.cycles()
        if remaining > 0:
            self.machine.poll_jump(min(remaining, POLL_JUMP_CYCLES))
        return self.busy_until > self.machine.cycles()

    def read(self, offset, size):
        if offset == MMC_FIFO:
            return self.read_fifo()
        return super().read(offset, size)

    def inject_fifo_read_error(self, after_words, status):
        self.read_error_after = after_words
        self.read_error_status = status

    def read_fifo(self):
        if not self.read_queue or self.busy():
            return 0
        value = self.read_queue.popleft()
        if self.read_error_after > 0:
            self.read_error_after -= 1
            if self.read_error_after == 0:
                self.raise_status(self.read_error_status)
        return value

    def read_word(self, offset):
        if offset == MMC_FIFO:
            return self.read_fifo()
        if offset == MMC_STATUS:
            waiting = self.busy()
            count = 0 if waiting else min(len(self.read_queue), FIFO_COUNT_LIMIT)
            empty = STATUS_FIFO_EMPTY if count == 0 else 0
            busy_flag = STATUS_DATA_BUSY if self.read_queue else STATUS_CARD_BUSY
            return empty | (count << STATUS_FIFO_COUNT_SHIFT) | (busy_flag if waiting else 0)
        if offset == MMC_RINTSTS:
            value = super().read_word(offset)
            return value & ~INT_DATA_OVER if self.busy() else value
        return super().read_word(offset)

    def write_word(self, offset, value):
        if offset == MMC_RINTSTS:
            self.regs[offset] = self.regs.get(offset, 0) & ~value
        elif offset == MMC_CTRL:
            if value & CTRL_FIFO_RESET or value & CTRL_RESET_BITS == CTRL_RESET_BITS:
                self.read_queue.clear()
                self.write_words = []
            self.regs[offset] = value & ~CTRL_RESET_BITS
        elif offset == MMC_FIFO:
            self.accept_word(value)
        elif offset == MMC_CMD:
            self.regs[offset] = value & ~CMD_START
            if value & CMD_START:
                self.execute(value)
        elif offset == MMC_PWREN:
            self.regs[offset] = value
            power = getattr(self.card, "power", None)
            if power is not None:
                power(bool(value & 1), self.machine.milliseconds())
        else:
            super().write_word(offset, value)

    def raise_status(self, bits):
        self.regs[MMC_RINTSTS] = self.regs.get(MMC_RINTSTS, 0) | bits

    def execute(self, value):
        if value & CMD_UPDATE_CLOCK_ONLY:
            self.clock_enabled = bool(self.regs.get(MMC_CLKENA, 0) & CLKENA_CARD_CLOCK)
            self.clock_divider = self.regs.get(MMC_CLKDIV, 0) & 0xFF
            return
        index = value & 0x3F
        argument = self.regs.get(MMC_CMDARG, 0)
        if self.card is None or not self.clock_enabled:
            self.raise_status(INT_COMMAND_DONE | INT_RESPONSE_TIMEOUT)
            return
        hz = self.card_hz()
        if hz > self.card.clock_limit_hz():
            self.overspeed.append((index, hz))
            self.raise_status(INT_COMMAND_DONE | INT_RESPONSE_TIMEOUT)
            return
        response = self.card.command(index, argument)
        if response is None:
            self.raise_status(INT_COMMAND_DONE | INT_RESPONSE_TIMEOUT)
            return
        self.busy_until = self.machine.cycles() + self.latency_cycles(index, value)
        for position in range(4):
            self.regs[MMC_RESP0 + 4 * position] = response[position] if position < len(response) else 0
        self.raise_status(INT_COMMAND_DONE)
        if value & CMD_DATA:
            self.start_data(index, argument, value)

    def card_hz(self):
        field = (self.machine.cru.regs.get(CRU_MMC_DIVIDERS, 0) >> self.clock_shift) & 0xFF
        parent = CRYSTAL_HZ if field & CRYSTAL_SOURCE else self.machine.pll_hz()
        source = parent // ((field & DIVIDER_MASK) + 1)
        return source // max(1, self.clock_divider * 2)

    def block_scale(self):
        return min(1.0, CRYSTAL_HZ / max(1, self.card_hz()))

    def latency_cycles(self, index, value):
        count = max(1, self.regs.get(MMC_BYTCNT, SECTOR) // SECTOR)
        scale = self.block_scale()
        if value & CMD_DATA and value & CMD_WRITE:
            microseconds = WRITE_COMMAND_US + WRITE_BLOCK_US * count * scale
        elif value & CMD_DATA:
            microseconds = READ_COMMAND_US + READ_EXTRA_BLOCK_US * (count - 1) * scale
        else:
            microseconds = STATUS_COMMAND_US
        return int(microseconds * self.machine.core_hz // 1000000)

    def start_data(self, index, argument, value):
        count = max(1, self.regs.get(MMC_BYTCNT, SECTOR) // SECTOR)
        if value & CMD_WRITE:
            self.write_target = (self.card, argument, count)
            self.write_words = []
            return
        data = self.card.read_blocks(index, argument, count)
        self.read_queue = deque(struct.unpack("<%dI" % (len(data) // 4), data))
        self.raise_status(INT_DATA_OVER)

    def accept_word(self, value):
        if self.write_target is None:
            return
        card, address, count = self.write_target
        if card is not self.card:
            self.write_target = None
            self.write_words = []
            return
        self.write_words.append(value)
        if len(self.write_words) == count * SECTOR // 4:
            data = struct.pack("<%dI" % len(self.write_words), *self.write_words)
            self.write_target = None
            self.write_words = []
            card.write_blocks(address, data)
            self.hold_busy(self.program_busy_us)
            self.raise_status(INT_DATA_OVER)

    def hold_busy(self, microseconds):
        until = self.machine.cycles() + int(microseconds * self.machine.core_hz // 1000000)
        self.busy_until = max(self.busy_until, until)


def build_idb(system_mib):
    block = bytearray(2 * SECTOR)
    struct.pack_into("<I", block, 0, IDB_MAGIC)
    struct.pack_into("<H", block, IDB_SYSTEM_MIB, system_mib)
    block[IDB_TAG:IDB_TAG + 4] = b"NANO"
    return bytes(block)


def synthetic_storage(machine, image, volume, board, system_mib):
    firmware_end = FIRMWARE_START + system_mib * SECTORS_PER_MIB
    slot_2_offset = system_mib * SECTORS_PER_MIB // 2 if board.slot_2_half_area else SLOT_2_OFFSET
    slot_2 = FIRMWARE_START + slot_2_offset
    volume_start = firmware_end + board.user_gap_mib * SECTORS_PER_MIB
    capacity = (board.capacity_mib * SECTORS_PER_MIB if board.capacity_mib is not None
                else volume_start + volume.sector_count)
    image_sectors = (len(image) + SECTOR - 1) // SECTOR
    if board.slot_2_half_area and (image_sectors > slot_2_offset or image_sectors > firmware_end - slot_2):
        raise ValueError("the image does not fit both emulated firmware slots")
    if volume_start + volume.sector_count > capacity:
        raise ValueError("the user volume does not fit the emulated storage profile")
    disk = SparseDisk(capacity)
    for copy in range(IDB_COPIES):
        disk.write(IDB_FIRST + copy * IDB_STRIDE, build_idb(system_mib))
    disk.write(FIRMWARE_START, image)
    disk.write(slot_2, image)
    volume.write_to(disk, volume_start)
    layout = {
        "slot_1": FIRMWARE_START,
        "slot_2": slot_2,
        "volume_start": volume_start,
        "volume_sectors": volume.sector_count,
    }
    return make_storage_card(board, disk, machine), layout


class SdCard(EmmcCard):
    stuck = False
    high_speed = False
    off_since_ms = None
    power_cycles = 0
    reject_high_speed_data = False
    high_speed_busy = False

    def power(self, on, now_ms):
        if not on:
            self.off_since_ms = now_ms if self.off_since_ms is None else self.off_since_ms
            return
        if self.off_since_ms is not None and now_ms - self.off_since_ms >= CARD_POWER_OFF_MS:
            self.stuck = False
            self.power_cycles += 1
        self.off_since_ms = None

    def command(self, index, argument):
        self.commands.append((self.machine.cycles(), index, argument))
        if self.stuck:
            return None
        if index == 0:
            self.high_speed_timing = False
            return ()
        if index == 8:
            return (0x1AA, 0, 0, 0)
        if index == 41:
            return (OCR_READY_SECTOR_MODE if argument & HIGH_CAPACITY_REQUEST else OCR_BUSY, 0, 0, 0)
        if index == 3:
            return (0x12340000, 0, 0, 0)
        if index == 9:
            csd = (1 << 126) | ((self.disk.sector_count // 1024 - 1) << 48) | (9 << 22)
            if self.high_speed:
                csd |= 1 << 94
            return tuple((csd >> (32 * word)) & 0xFFFFFFFF for word in range(4))
        return (READY_TRANSFER_STATUS, 0, 0, 0)

    def clock_limit_hz(self):
        return 50000000 if self.high_speed_timing else 25000000

    def read_blocks(self, index, argument, count):
        if index == 13:
            status = bytearray(64)
            status[10] = 0x90
            return bytes(status)
        if index == 6:
            return self.switch_status(argument)
        return super().read_blocks(index, argument, count)

    def switch_status(self, argument):
        status = bytearray(SWITCH_STATUS_BYTES)
        capable = self.high_speed and not self.high_speed_busy
        switched = capable and not (argument & SWITCH_SET and self.reject_high_speed_data)
        status[SWITCH_SUPPORT_BYTE] = SWITCH_HIGH_SPEED if self.high_speed else 0
        status[SWITCH_RESULT_BYTE] = 1 if switched else 0xF
        status[17] = 1
        status[29] = SWITCH_HIGH_SPEED if self.high_speed_busy else 0
        if switched and argument & SWITCH_SET:
            self.high_speed_timing = True
        self.switches = getattr(self, "switches", []) + [argument]
        return bytes(status)


class SdNandCard(SdCard):
    high_speed = True

    def command(self, index, argument):
        if self.stuck or index not in (1, 2, 9, 41):
            return super().command(index, argument)
        self.commands.append((self.machine.cycles(), index, argument))
        if index == 1:
            return None
        if index == 2:
            return self.cid()
        if index == 41:
            return (OCR_READY_SECTOR_MODE & ~HIGH_CAPACITY_REQUEST, 0, 0, 0)
        count = self.disk.sector_count
        multiplier = 6
        units = count // (1 << (multiplier + 2))
        csd = ((int(self.high_speed) << 94) | (9 << 80) | ((units - 1) << 62) |
               (multiplier << 47) | (9 << 22))
        return tuple((csd >> (32 * word)) & 0xFFFFFFFF for word in range(4))

    def lba(self, address, count):
        first, remainder = divmod(address, SECTOR)
        if remainder or first + count > self.disk.sector_count:
            raise ValueError(f"invalid SD NAND data address {address:#x} for {count} sectors")
        return first

    def read_blocks(self, index, argument, count):
        if index in (17, 18):
            argument = self.lba(argument, count)
        return super().read_blocks(index, argument, count)

    def write_blocks(self, argument, data):
        return super().write_blocks(self.lba(argument, len(data) // SECTOR), data)


def make_storage_card(board, disk, machine):
    kind = SdNandCard if board.sd_nand else EmmcCard
    return kind(disk, machine)
