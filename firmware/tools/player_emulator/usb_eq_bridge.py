import struct

from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP

from .core1 import CONTROL, COMMAND_USB_EQ, RING, SLICE, Core1

CORE1_USB_EQ = 9
RING_BYTES = 0x8000
CONTROL_BYTES = 0x200
TICK_US = 500
TICK_VECTOR = 15 * 4
TICK_RETURN = 0x1FF00
TICK_STACK_BYTES = 0x400
WORST_FRAME_CYCLES = 835
MHZ = {0x70000000: 200, 0x70001000: 100, 0x70003000: 50}
SLOWEST_INSTRUCTIONS_PER_CYCLE = 3
FIELDS = ("rate", "epoch", "first", "written", "sequence", "reply", "planned", "adopted", "done")


class UsbEqBridge:
    def __init__(self, audio, program):
        self.audio = audio
        self.machine = audio.machine
        self.program = program
        self.core = None
        self.active = False
        self.starts = 0
        self.stopped_with = 0
        self.tick_us = 0
        self.stepped_us = 0
        self.observer = None
        audio.core1 = self
        self.machine.hook_symbol("usb_poll", self.step)

    def start(self, program, command):
        if program != CORE1_USB_EQ or command != COMMAND_USB_EQ:
            return 0
        loaded = self.machine.read_memory(0x01000000, len(self.program))
        if loaded != self.program:
            raise AssertionError("the image's core 1 program was not copied whole")
        self.machine.uc.mem_write(CONTROL, bytes(CONTROL_BYTES))
        self.core = Core1(loaded, RING_BYTES, shared_with=self.machine)
        self.pull()
        self.active = self.core.boot(command)
        self.starts += int(self.active)
        self.tick_us = self.stepped_us = self.machine.microseconds()
        return int(self.active)

    def pull(self):
        if not self.core._shared:
            self.core.uc.mem_write(CONTROL, self.machine.read_memory(CONTROL, CONTROL_BYTES))
            self.core.uc.mem_write(RING, self.machine.read_memory(RING, RING_BYTES))

    def push(self):
        if not self.core._shared:
            self.machine.uc.mem_write(CONTROL, bytes(self.core.uc.mem_read(CONTROL, CONTROL_BYTES)))
            self.machine.uc.mem_write(RING, bytes(self.core.uc.mem_read(RING, RING_BYTES)))

    def control(self):
        values = struct.unpack("<%dI" % len(FIELDS), self.machine.read_memory(CONTROL, 4 * len(FIELDS)))
        return dict(zip(FIELDS, values))

    def mhz(self):
        return MHZ[self.core.clock]

    def due_us(self):
        control = self.control()
        waiting = control["written"] - control["done"] & 0xFFFFFFFF
        waiting = waiting if waiting <= RING_BYTES // 8 else 0
        return self.tick_us + TICK_US + waiting * WORST_FRAME_CYCLES // self.mhz()

    def step(self):
        if self.active:
            now = self.machine.microseconds()
            spent = now - self.stepped_us
            self.stepped_us = now
            self.pull()
            budget = spent * self.mhz() // SLOWEST_INSTRUCTIONS_PER_CYCLE
            self.core.run_budget(max(1, budget // SLICE) * SLICE)
            if now >= self.due_us():
                self.tick()
                self.tick_us += (now - self.tick_us) // TICK_US * TICK_US
            self.push()
        if self.observer is not None:
            self.observer()

    def tick(self):
        uc = self.core.uc
        saved = uc.context_save()
        pc = self.core.pc
        handler, = struct.unpack("<I", uc.mem_read(TICK_VECTOR, 4))
        uc.reg_write(UC_ARM_REG_SP, uc.reg_read(UC_ARM_REG_SP) - TICK_STACK_BYTES & ~7)
        uc.reg_write(UC_ARM_REG_LR, TICK_RETURN | 1)
        uc.emu_start(handler | 1, TICK_RETURN)
        if uc.reg_read(UC_ARM_REG_PC) != TICK_RETURN:
            raise AssertionError("the core 1 timer handler did not return")
        uc.context_restore(saved)
        self.core.pc = pc
