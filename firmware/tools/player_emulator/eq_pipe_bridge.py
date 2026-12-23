import struct

from .core1 import COMMAND_EQ_PIPE, CONTROL, RING, SLICE, Core1

CORE1_EQ_PIPE = 10
RING_BYTES = 0x8000
CONTROL_BYTES = 0x300
STREAM_BYTES = 0xF00
MHZ = 200


class EqPipeBridge:
    """Core 1 running the equalizer for music that core 0 decodes.

    Core 1 gets the time that passed since the last step at the clock it runs at, paying
    cycles_per_instruction, and rests once it has equalized everything core 0 sent. Any other
    program goes to the bridge that was there before, with the stream area cleared as
    core1_prepare would clear it.
    """

    def __init__(self, audio, program, cycles_per_instruction=1):
        self.machine = audio.machine
        self.program = program
        self.instructions_per_us = MHZ / cycles_per_instruction
        self.other = audio.core1
        self.core = None
        self.running = False
        self.starts = 0
        self.stepped_us = 0
        self.owed = 0
        self.instructions = 0
        audio.core1 = self
        self.machine.hook_symbol("eq_pipe_finished", self.step)

    @property
    def active(self):
        return self.running or bool(self.other is not None and self.other.active)

    @active.setter
    def active(self, value):
        self.running = value
        if self.other is not None:
            self.other.active = value

    def start(self, program, command):
        if program != CORE1_EQ_PIPE:
            self.running = False
            self.machine.uc.mem_write(CONTROL, bytes(STREAM_BYTES))
            return self.other.start(program, command) if self.other is not None else 0
        self.active = False
        loaded = self.machine.read_memory(0x01000000, len(self.program))
        if loaded != self.program:
            raise AssertionError("the image's core 1 program was not copied whole")
        self.machine.uc.mem_write(CONTROL, bytes(CONTROL_BYTES))
        self.core = Core1(loaded, RING_BYTES, shared_with=self.machine)
        self.pull()
        self.running = self.core.boot(COMMAND_EQ_PIPE) and command == COMMAND_EQ_PIPE
        self.starts += int(self.running)
        self.stepped_us, self.owed = self.machine.microseconds(), 0
        return int(self.running)

    def pull(self):
        if not self.core._shared:
            self.core.uc.mem_write(CONTROL, self.machine.read_memory(CONTROL, CONTROL_BYTES))
            self.core.uc.mem_write(RING, self.machine.read_memory(RING, RING_BYTES))

    def push(self):
        if not self.core._shared:
            self.machine.uc.mem_write(CONTROL, bytes(self.core.uc.mem_read(CONTROL, CONTROL_BYTES)))
            self.machine.uc.mem_write(RING, bytes(self.core.uc.mem_read(RING, RING_BYTES)))

    def waiting(self):
        written, done = struct.unpack("<2I", self.core.uc.mem_read(CONTROL, 8))
        return written - done & 0xFFFFFFFF

    def step(self):
        if not self.running:
            return
        now = self.machine.microseconds()
        self.owed += (now - self.stepped_us) * self.instructions_per_us
        self.stepped_us = now
        self.pull()
        while self.owed >= SLICE and self.waiting():
            self.core.run_budget(SLICE)
            self.owed -= SLICE
            self.instructions += SLICE
        if not self.waiting():
            self.owed = min(self.owed, 0)
        self.push()
