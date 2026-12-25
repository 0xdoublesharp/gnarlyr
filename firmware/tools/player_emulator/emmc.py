import struct
from collections import deque

from .devices import (
    CMD_DATA, CMD_START, CMD_UPDATE_CLOCK_ONLY, CMD_WRITE, INT_COMMAND_DONE,
    INT_DATA_OVER, INT_RESPONSE_TIMEOUT, MMC_BYTCNT, MMC_CMD, MMC_CMDARG, MMC_CTRL,
    MMC_FIFO, MMC_FIFOTH, MMC_RESP0, MMC_RINTSTS, MMC_STATUS, STATUS_FIFO_COUNT_SHIFT,
    STATUS_FIFO_EMPTY, RegisterFile)
from .profiles import (
    ECHO, FIRMWARE_START, SECTORS_PER_MIB, STORAGE_EMMC, STORAGE_EMMC_BYTES, STORAGE_SD_NAND,
    STORAGE_SILENT)

SECTOR = 512
IDB_MAGIC = 0xFCDC8C3B
IDB_FIRST = 0x40
IDB_STRIDE = 0x400
IDB_COPIES = 5
IDB_SYSTEM_MIB = 0x202
IDB_TAG = 0x20A
SLOT_2_AT_HALF_MIB = ECHO.system_mib
MBR_CODE = bytes.fromhex("33c08ed0bc007cfb5007501ffcbe1b7c")
MBR_ENTRY = 446
MBR_FAT32 = 0x0B
MBR_FIRST_CHS = bytes((1, 1, 0))
MBR_LAST_CHS = bytes((0xFE, 0xFF, 0xFF))
EXT_CSD_SECTOR_COUNT = 212
READY_TRANSFER_STATUS = 0x900
STANDBY_STATUS = 0x700
STATUS_OUT_OF_RANGE = 1 << 31
STATUS_ADDRESS_ERROR = 1 << 30
OCR_READY_SECTOR_MODE = 0xC0FF8080
OCR_READY_BYTE_MODE = 0x80FF8080
OCR_POWERING_UP = 0x00FF8080
OCR_BUSY_POLLS = 1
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
EMMC_SWITCH_BUS_WIDTHS = (0x03B70000, 0x03B70100, 0x03B70200)
EMMC_CSD_SECTOR_MODE = 3 << 126 | 4 << 122 | 0x32 << 96 | 9 << 80 | 0xFFF << 62 | 7 << 47 | 9 << 22
DATA_COMMANDS = (17, 18, 24, 25)
SD_NAND_COMMANDS = (0, 2, 3, 6, 7, 8, 9, 12, 13, 16, *DATA_COMMANDS, 23, 41, 42, 55)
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


def response_words(value):
    return tuple((value >> (32 * word)) & 0xFFFFFFFF for word in range(4))


def byte_mode_csd(sector_count):
    multiplier = 6
    units = sector_count // (1 << (multiplier + 2))
    return (9 << 80) | ((units - 1) << 62) | (multiplier << 47) | (9 << 22)


class EmmcCard:
    """An eMMC that answers only what the standard lets it answer: commands out of order and SD
    commands time out, the first CMD1 after a reset finds it still powering up, and transfers
    outside the card fail and land in `rejected`."""

    byte_addressed = False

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
        self.state = "idle"
        self.rca = 1
        self.ready_polls = 0
        self.rejected = []

    def ext_csd(self):
        data = bytearray(SECTOR)
        if not self.byte_addressed:
            struct.pack_into("<I", data, EXT_CSD_SECTOR_COUNT, self.disk.sector_count)
        data[EXT_CSD_CARD_TYPE] = self.card_type
        data[EXT_CSD_HS_TIMING] = int(self.high_speed_timing)
        return bytes(data)

    def cid(self):
        return (0x11223344, 0x5566A1B2, 0x778899AA, 0xBBCCDDEE)

    def csd(self):
        if self.byte_addressed:
            return response_words(3 << 126 | 4 << 122 | 0x32 << 96 | byte_mode_csd(self.disk.sector_count))
        return response_words(EMMC_CSD_SECTOR_MODE)

    def command(self, index, argument):
        self.commands.append((self.machine.cycles(), index, argument))
        if index == 0:
            self.starts += 1
            self.state = "idle"
            self.rca = 1
            self.ready_polls = 0
            self.high_speed_timing = False
            self.check_timing = False
            return ()
        if self.state in ("standby", "transfer"):
            return self.addressed_command(index, argument)
        if self.state == "idle" and index == 1:
            return self.operating_conditions(argument)
        if self.state == "ready" and index == 2:
            self.state = "identified"
            return self.cid()
        if self.state == "identified" and index == 3:
            self.state = "standby"
            self.rca = argument >> 16
            return (STANDBY_STATUS, 0, 0, 0)
        return None

    def operating_conditions(self, argument):
        if self.starts <= self.failed_starts:
            return (0, 0, 0, 0)
        self.ready_polls += 1
        if self.ready_polls <= OCR_BUSY_POLLS:
            return (OCR_POWERING_UP, 0, 0, 0)
        if self.byte_addressed:
            self.state = "ready"
            return (OCR_READY_BYTE_MODE, 0, 0, 0)
        if not argument & HIGH_CAPACITY_REQUEST:
            self.state = "inactive"
            return None
        self.state = "ready"
        return (OCR_READY_SECTOR_MODE, 0, 0, 0)

    def addressed_command(self, index, argument):
        addressed = argument >> 16 == self.rca
        if index == 7:
            status = STANDBY_STATUS if self.state == "standby" else READY_TRANSFER_STATUS
            self.state = "transfer" if addressed else "standby"
            return (status, 0, 0, 0) if addressed else None
        if index == 13:
            return self.send_status() if addressed else None
        if self.state == "standby":
            if not addressed or index not in (9, 10):
                return None
            return self.csd() if index == 9 else self.cid()
        if index == 6:
            return self.switch(argument)
        if index in DATA_COMMANDS:
            return (READY_TRANSFER_STATUS | self.address_status(argument), 0, 0, 0)
        return (READY_TRANSFER_STATUS, 0, 0, 0) if index in (8, 12, 16, 23) else None

    def address_status(self, argument):
        if self.byte_addressed and argument % SECTOR:
            return STATUS_ADDRESS_ERROR
        first = argument // SECTOR if self.byte_addressed else argument
        return 0 if first < self.disk.sector_count else STATUS_OUT_OF_RANGE

    def switch(self, argument):
        if argument == EMMC_SWITCH_HIGH_SPEED:
            if not self.card_type & 3 or self.reject_high_speed:
                return (READY_TRANSFER_STATUS | STATUS_SWITCH_ERROR, 0, 0, 0)
            self.high_speed_timing = True
            self.check_timing = True
        elif argument not in EMMC_SWITCH_BUS_WIDTHS:
            return (READY_TRANSFER_STATUS | STATUS_SWITCH_ERROR, 0, 0, 0)
        return (READY_TRANSFER_STATUS, 0, 0, 0)

    def send_status(self):
        if self.state == "standby":
            return (STANDBY_STATUS, 0, 0, 0)
        if self.check_timing:
            self.check_timing = False
            if self.reject_timing_status:
                return (READY_TRANSFER_STATUS | STATUS_SWITCH_ERROR, 0, 0, 0)
        return (READY_TRANSFER_STATUS, 0, 0, 0)

    def clock_limit_hz(self):
        if self.high_speed_timing and self.card_type & 2:
            return 52000000
        return 26000000

    def lba(self, address, count):
        """The first sector of a transfer, or None, noted in `rejected`, when the card has no
        such sectors."""
        first, remainder = divmod(address, SECTOR) if self.byte_addressed else (address, 0)
        if remainder or first + count > self.disk.sector_count:
            self.rejected.append((address, count))
            return None
        return first

    def read_blocks(self, index, argument, count):
        if index == 8:
            return self.ext_csd()
        first = self.lba(argument, count)
        if first is None:
            return None
        self.reads.append((self.machine.cycles(), first, count))
        self.read_log.append((self.machine.milliseconds(), first, count))
        self.accesses.append(("R", first, count))
        return self.disk.read(first, count)

    def write_blocks(self, argument, data):
        count = len(data) // SECTOR
        first = self.lba(argument, count)
        if first is None:
            return False
        self.writes.append((self.machine.stamp(), first, count))
        self.accesses.append(("W", first, count, struct.unpack_from("<I", data)[0]))
        self.disk.write(first, data)
        return True


class ByteEmmcCard(EmmcCard):
    """An eMMC of 2 GB or less: byte addresses, and its size only in the CSD."""

    byte_addressed = True


class SilentCard(EmmcCard):
    """Internal storage that never answers, as when the firmware speaks the wrong protocol."""

    def command(self, index, argument):
        self.commands.append((self.machine.cycles(), index, argument))
        return () if index == 0 else None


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
        if data is None:
            self.raise_status(INT_DATA_TIMEOUT)
            return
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
        if card.write_blocks(address, data) is False:
            self.raise_status(INT_DATA_TIMEOUT)
            return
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


def build_mbr(first, count):
    """The master boot record of a stock DAP Neo: one FAT32 partition, not marked active."""
    block = bytearray(SECTOR)
    block[:len(MBR_CODE)] = MBR_CODE
    struct.pack_into("<B3sB3sII", block, MBR_ENTRY, 0, MBR_FIRST_CHS, MBR_FAT32, MBR_LAST_CHS,
                     first, count)
    struct.pack_into("<H", block, 510, 0xAA55)
    return bytes(block)


def synthetic_storage(machine, image, volume, board, system_mib):
    """A card laid out like the board's flash, with `image` in both slots, and its layout.
    `user_area` is where the firmware's drive starts: the partition table on a board that has one,
    otherwise the file system at `volume_start`."""
    firmware_end = FIRMWARE_START + system_mib * SECTORS_PER_MIB
    slot_2_offset = board.slot_2_offset(system_mib)
    slot_2 = FIRMWARE_START + slot_2_offset
    user_area = board.user_area_start(system_mib)
    volume_start = user_area + board.partition_sectors
    available = board.volume_sectors(system_mib)
    if available is not None:
        volume.fit(available)
    capacity = (board.capacity_mib * SECTORS_PER_MIB if board.capacity_mib is not None
                else volume_start + volume.sector_count)
    image_sectors = (len(image) + SECTOR - 1) // SECTOR
    if (image_sectors > slot_2_offset or image_sectors > firmware_end - slot_2):
        raise ValueError("the image does not fit both emulated firmware slots")
    if volume_start + volume.sector_count > capacity:
        raise ValueError("the user volume does not fit the emulated storage profile")
    disk = SparseDisk(capacity)
    for copy in range(IDB_COPIES):
        disk.write(IDB_FIRST + copy * IDB_STRIDE, build_idb(system_mib))
    disk.write(FIRMWARE_START, image)
    disk.write(slot_2, image)
    if board.partition_sectors:
        disk.write(user_area, build_mbr(board.partition_sectors, volume.sector_count))
    volume.write_to(disk, volume_start)
    layout = {
        "slot_1": FIRMWARE_START,
        "slot_2": slot_2,
        "user_area": user_area,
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
            return response_words(csd)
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
    """A soldered SD card under 1 GiB: byte addresses, silent on CMD1 and on anything SD lacks."""

    high_speed = True
    byte_addressed = True
    app_command = False

    def command(self, index, argument):
        after_app, self.app_command = self.app_command, index == 55
        unknown = index not in SD_NAND_COMMANDS or index in (41, 42) and not after_app
        if not self.stuck and not unknown and index not in (2, 9, 41, *DATA_COMMANDS):
            return super().command(index, argument)
        self.commands.append((self.machine.cycles(), index, argument))
        if self.stuck or unknown:
            return None
        if index == 2:
            return self.cid()
        if index == 41:
            return (OCR_READY_SECTOR_MODE & ~HIGH_CAPACITY_REQUEST, 0, 0, 0)
        if index == 9:
            return response_words(int(self.high_speed) << 94 | byte_mode_csd(self.disk.sector_count))
        return (READY_TRANSFER_STATUS | self.address_status(argument), 0, 0, 0)


STORAGE_CARDS = {STORAGE_EMMC: EmmcCard, STORAGE_EMMC_BYTES: ByteEmmcCard,
                 STORAGE_SD_NAND: SdNandCard, STORAGE_SILENT: SilentCard}


def make_storage_card(board, disk, machine):
    return STORAGE_CARDS[board.storage](disk, machine)
