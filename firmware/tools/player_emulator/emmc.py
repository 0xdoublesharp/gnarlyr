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
FIFO_WORDS = 32
REFERENCE_BUS_BITS = 4
BLOCK_FRAME_CLOCKS = 1 + 16 + 1
MMC_CTYPE = 0x18
MMC_HCON = 0x70
CTYPE_4_BIT = 1
CTYPE_8_BIT = 0x10000
INT_DATA_CRC = 1 << 7
INT_DATA_TIMEOUT = 1 << 9
INT_FIFO_ERROR = 1 << 11
STATUS_CARD_BUSY = 1 << 9
STATUS_DATA_BUSY = 1 << 10
MMC_CLKDIV = 0x08
MMC_CLKENA = 0x10
MMC_PWREN = 0x04
CARD_POWER_OFF_MS = 5
CLKENA_CARD_CLOCK = 0x1

CTRL_RESET_BITS = 0x7
CTRL_FIFO_RESET = 0x2
FIFOTH_RESET_VALUE = (FIFO_WORDS - 1) << 16
HCON_VALUE = 0x04E534C1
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
            if any(chunk) or self.generated(lba + index) is not None:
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


def block_wire_clocks(bits):
    return SECTOR * 8 // bits + BLOCK_FRAME_CLOCKS


def media_ticks(block_us):
    return max(0, block_us * CRYSTAL_HZ // 1000000 - block_wire_clocks(REFERENCE_BUS_BITS))


class CardTransfer:
    """Move whole words at the framed wire rate plus the profile's clock-independent media time."""

    def __init__(self, controller, writing):
        self.card = controller.card
        self.writing = writing
        self.level = 0
        self.last = controller.busy_until
        self.fraction = 0
        ctype = controller.regs.get(MMC_CTYPE, 0)
        bits = 8 if ctype & CTYPE_8_BIT else 4 if ctype & CTYPE_4_BIT else 1
        block_us = WRITE_BLOCK_US if writing else READ_EXTRA_BLOCK_US
        card_hz = controller.card_hz()
        ticks = block_wire_clocks(bits) * CRYSTAL_HZ + media_ticks(block_us) * card_hz
        self.period = ticks * controller.machine.core_hz
        self.rate = card_hz * CRYSTAL_HZ * (SECTOR // 4)

    def advance(self, now, limit):
        if now <= self.last:
            return
        elapsed = now - self.last
        self.last = now
        words, self.fraction = divmod(elapsed * self.rate + self.fraction, self.period)
        if self.writing:
            self.level = max(0, self.level - words)
            if not self.level:
                self.fraction = 0
        else:
            self.level = min(limit, self.level + words)
            if self.level == limit:
                self.fraction = 0


class DwMmc(RegisterFile):
    def __init__(self, machine, card, clock_shift=0):
        super().__init__()
        self.machine = machine
        self.card = card
        self.paced = False
        self.transfer = None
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
        self.regs = {MMC_FIFOTH: FIFOTH_RESET_VALUE, MMC_HCON: HCON_VALUE}
        self.inject_fifo_read_error(0, 0)

    def hard_reset(self):
        commands = len(self.card.commands) if self.card is not None else 0
        self.resets.append((self.machine.milliseconds(), commands))
        self.regs = {MMC_FIFOTH: FIFOTH_RESET_VALUE, MMC_HCON: HCON_VALUE}
        self.clock_enabled = False
        self.clock_divider = 0
        self.clear_fifo()
        self.inject_fifo_read_error(0, 0)

    def clear_fifo(self):
        self.read_queue.clear()
        self.write_words = []
        self.write_target = None
        self.transfer = None
        self.busy_until = 0

    def advance_transfer(self):
        transfer = self.transfer
        if transfer is None:
            return
        if transfer.card is not self.card:
            self.clear_fifo()
            self.raise_status(INT_DATA_TIMEOUT)
            return
        transfer.advance(self.machine.cycles(), min(FIFO_WORDS, len(self.read_queue)))
        if transfer.writing:
            if transfer.level or len(self.write_words) != self.write_target[2] * SECTOR // 4:
                return
            self.commit_write()
        elif transfer.level == len(self.read_queue):
            self.raise_status(INT_DATA_OVER)
        else:
            return
        self.transfer = None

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
        if self.paced:
            self.advance_transfer()
            if (not self.read_queue or self.machine.cycles() < self.busy_until or
                    (self.transfer and not self.transfer.level)):
                self.raise_status(INT_FIFO_ERROR)
                return 0
            if self.transfer:
                self.transfer.level -= 1
        elif not self.read_queue or self.busy():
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
        if offset in (MMC_STATUS, MMC_RINTSTS):
            waiting = self.busy()
            self.advance_transfer()
            if offset == MMC_RINTSTS:
                value = super().read_word(offset)
                return value & ~INT_DATA_OVER if waiting else value
            count = 0 if waiting else min(len(self.read_queue), FIFO_WORDS)
            busy = (STATUS_DATA_BUSY if self.read_queue else STATUS_CARD_BUSY) if waiting else 0
            if self.transfer:
                count = self.transfer.level
                busy = STATUS_DATA_BUSY
            empty = STATUS_FIFO_EMPTY if count == 0 else 0
            return empty | (count << STATUS_FIFO_COUNT_SHIFT) | busy
        return super().read_word(offset)

    def write_word(self, offset, value):
        if offset == MMC_RINTSTS:
            self.regs[offset] = self.regs.get(offset, 0) & ~value
        elif offset == MMC_CTRL:
            if value & CTRL_FIFO_RESET:
                self.clear_fifo()
            if value & CTRL_RESET_BITS == CTRL_RESET_BITS:
                self.regs[MMC_FIFOTH] = FIFOTH_RESET_VALUE
                self.regs[MMC_RINTSTS] = 0
                self.regs[MMC_CTYPE] = 0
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
        if self.transfer and bits & (INT_DATA_CRC | INT_DATA_TIMEOUT):
            self.clear_fifo()
        self.regs[MMC_RINTSTS] = self.regs.get(MMC_RINTSTS, 0) | bits

    def execute(self, value):
        if value & CMD_UPDATE_CLOCK_ONLY:
            self.clock_enabled = bool(self.regs.get(MMC_CLKENA, 0) & CLKENA_CARD_CLOCK)
            self.clock_divider = self.regs.get(MMC_CLKDIV, 0) & 0xFF
            return
        index = value & 0x3F
        if index in (0, 12):
            self.clear_fifo()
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
        if self.paced and value & CMD_DATA:
            microseconds = WRITE_COMMAND_US if value & CMD_WRITE else READ_COMMAND_US
        elif value & CMD_DATA and value & CMD_WRITE:
            microseconds = WRITE_COMMAND_US + WRITE_BLOCK_US * count * scale
        elif value & CMD_DATA:
            microseconds = READ_COMMAND_US + READ_EXTRA_BLOCK_US * (count - 1) * scale
        else:
            microseconds = STATUS_COMMAND_US
        return int(microseconds * self.machine.core_hz // 1000000)

    def start_data(self, index, argument, value):
        count = max(1, self.regs.get(MMC_BYTCNT, SECTOR) // SECTOR)
        instant_card = READ_EXTRA_BLOCK_US == WRITE_BLOCK_US == 0
        self.transfer = None
        if self.paced and not instant_card:
            self.transfer = CardTransfer(self, bool(value & CMD_WRITE))
        if value & CMD_WRITE:
            self.write_target = (self.card, argument, count)
            self.write_words = []
            return
        data = self.card.read_blocks(index, argument, count)
        self.read_queue = deque(struct.unpack("<%dI" % (len(data) // 4), data))
        if self.transfer is None:
            self.raise_status(INT_DATA_OVER)

    def accept_word(self, value):
        self.advance_transfer()
        if self.write_target is None:
            if self.paced:
                self.raise_status(INT_FIFO_ERROR)
            return
        card, _, count = self.write_target
        if card is not self.card:
            self.clear_fifo()
            return
        if self.transfer:
            if self.transfer.level >= FIFO_WORDS or len(self.write_words) >= count * SECTOR // 4:
                self.raise_status(INT_FIFO_ERROR)
                return
            self.transfer.level += 1
        self.write_words.append(value)
        if self.transfer is None and len(self.write_words) == count * SECTOR // 4:
            self.commit_write()

    def commit_write(self):
        card, address, _ = self.write_target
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
