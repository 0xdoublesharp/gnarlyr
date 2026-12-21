import array
import ctypes
from collections import deque

from .devices import MMC_RINTSTS
from .emmc import SECTOR, DwMmc

WORD_METHODS = frozenset(("accept_word", "advance_transfer", "busy", "raise_status", "read",
                          "read_fifo", "read_word", "write", "write_word"))
LOW_WORD = (1 << 64) - 1
WORD = ctypes.c_uint32


def split(value):
    return (value & LOW_WORD, value >> 64)


def words_at(address, count):
    return array.array("I", ctypes.string_at(address, count * 4)) if count else array.array("I")


def buffer_of(words):
    return (WORD * len(words)).from_buffer(words) if words else None


def leased_property(name):
    slot = "_" + name

    def read(self):
        self.settle()
        return self.__dict__[slot]

    def write(self, value):
        self.settle()
        self.__dict__[slot] = value

    return property(read, write)


class LeasedDwMmc(DwMmc):
    """A storage controller that lends its word stream to the native core.

    Commands, commits and errors stay in Python. Between them the native core moves FIFO words
    and answers the status registers with the arithmetic of `DwMmc` and `CardTransfer`. Any
    Python access to the lent state takes it back first, so no caller sees a stale value.
    """

    stream = None
    regs = leased_property("regs")
    card = leased_property("card")
    transfer = leased_property("transfer")
    read_queue = leased_property("read_queue")
    write_words = leased_property("write_words")
    write_target = leased_property("write_target")
    busy_until = leased_property("busy_until")
    read_error_after = leased_property("read_error_after")
    paced = leased_property("paced")

    def attach(self, lib, pointer):
        self.lib = lib
        self.pointer = pointer
        self.stream = lib.emu_mmc_stream(pointer).contents

    def lendable(self):
        if self._read_error_after > 0:
            return False
        if not self.__dict__.keys().isdisjoint(WORD_METHODS):
            return False
        transfer, target = self._transfer, self._write_target
        if transfer is not None and transfer.card is not self._card:
            return False
        if not self._paced:
            return target is not None and target[0] is self._card
        return target is None or transfer is not None

    def lend(self):
        """Lend the state after a Python access, unless something here needs Python per word."""
        stream = self.stream
        if stream.leased or not self.lendable():
            return
        transfer, target = self._transfer, self._write_target
        stream.target_words = target[2] * SECTOR // 4 if target is not None else 0
        sent = array.array("I", self._write_words)
        if not self.lib.emu_mmc_load_sent(self.pointer, buffer_of(sent), len(sent),
                                          max(stream.target_words, len(sent))):
            return
        if self._paced:
            queue = array.array("I", self._read_queue)
            self.lib.emu_mmc_load_fifo(self.pointer, buffer_of(queue), len(queue))
        stream.paced = self._paced
        stream.busy_until = self._busy_until
        stream.rintsts = self._regs.get(MMC_RINTSTS, 0)
        stream.transfer = transfer is not None
        if transfer is not None:
            stream.writing = transfer.writing
            stream.level = transfer.level
            stream.last = transfer.last
            stream.fraction[:] = split(transfer.fraction)
            stream.rate[:] = split(transfer.rate)
            stream.period[:] = split(transfer.period)
        stream.leased = 1

    def settle(self):
        if self.stream is not None and self.stream.leased:
            self.recall()

    def __setattr__(self, name, value):
        if name in WORD_METHODS:
            self.settle()
        super().__setattr__(name, value)

    def recall(self):
        stream, count = self.stream, WORD()
        stream.leased = 0
        sent = self.lib.emu_mmc_sent(self.pointer, count)
        if count.value != len(self._write_words):
            self._write_words = words_at(sent, count.value).tolist()
        if not self._paced:
            return
        queue = self.lib.emu_mmc_queue(self.pointer, count)
        if count.value != len(self._read_queue):
            self._read_queue = deque(words_at(queue, count.value))
        self.lib.emu_mmc_clear_fifo(self.pointer)
        if stream.rintsts != self._regs.get(MMC_RINTSTS, 0):
            self._regs[MMC_RINTSTS] = stream.rintsts
        transfer = self._transfer
        if transfer is None:
            return
        transfer.level, transfer.last = stream.level, stream.last
        transfer.fraction = stream.fraction[0] | stream.fraction[1] << 64
        if not stream.transfer:
            self._transfer = None
