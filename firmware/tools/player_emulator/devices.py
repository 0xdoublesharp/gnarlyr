import struct

from .panel import MINI_PANEL_PINS

GPIO_DATA = 0x00
GPIO_DIRECTION = 0x04
GPIO_INPUT_LEVEL = 0x50

CRU_PLL_CON1 = 0x04
CRU_MODE = 0x10
CRU_CLOCK_SELECT = 0x14
CORE_DIVIDER_MASK = 0x0007
CRU_PCLK_SELECT = 0x18
CRU_RESETS_FIRST = 0xC0
CRU_RESETS_LAST = 0xCC
RESET_SD_CONTROLLER = 0x11
RESET_EMMC_CONTROLLER = 0x12
PLL_LOCKED = 0x400

GRF_VBUS = 0xE8
GRF_VBUS_PRESENT = 1 << 1

PWM_PERIOD = 0x04
PWM_DUTY = 0x08
PWM_CONTROL = 0x0C

ADC_RESULT = 0x00
ADC_CONTROL = 0x08

VOP_CONTROL = 0x00
VOP_STATUS = 0x24
VOP_COMMAND = 0x28
VOP_DATA = 0x2C
VOP_CONTROL_PIXELS = 0x2

MMC_CTRL = 0x00
MMC_CMDARG = 0x28
MMC_CMD = 0x2C
MMC_RESP0 = 0x30
MMC_RINTSTS = 0x44
MMC_STATUS = 0x48
MMC_FIFOTH = 0x4C
MMC_BYTCNT = 0x20
MMC_FIFO = 0x200

CMD_START = 1 << 31
CMD_UPDATE_CLOCK_ONLY = 1 << 21
CMD_DATA = 1 << 9
CMD_WRITE = 1 << 10

INT_COMMAND_DONE = 1 << 2
INT_DATA_OVER = 1 << 3
INT_RESPONSE_TIMEOUT = 1 << 8

STATUS_FIFO_EMPTY = 1 << 2
STATUS_FIFO_COUNT_SHIFT = 17

GINTSTS = 0x14
GRSTCTL = 0x10
GINT_GLOBAL_OUT_NAK = 1 << 7
GINT_USB_RESET = 1 << 12
USB_PHY_OFF = (0xB4, 0x00010001)
GRSTCTL_SOFT_RESET = 1
GRSTCTL_FLUSH_BITS = (1 << 4) | (1 << 5)
GRSTCTL_AHB_IDLE = 1 << 31
DCTL = 0x804
DCTL_SOFT_DISCONNECT = 1 << 1
DCTL_SET_GLOBAL_OUT_NAK = 1 << 9
DCTL_CLEAR_GLOBAL_OUT_NAK = 1 << 10

SYSTICK_CTRL = 0x10
SYSTICK_RELOAD = 0x14
SYSTICK_CURRENT = 0x18
SCB_ICSR = 0xD04
SCB_VTOR = 0xD08
SCB_AIRCR = 0xD0C
ICSR_PENDSTSET = 1 << 26
ICSR_PENDSTCLR = 1 << 25
AIRCR_VECTKEY = 0x05FA0000
AIRCR_SYSRESETREQ = 0x4
SYSTICK_TICKINT = 0x2

PMU_BOOT_FLAG = 0x4C
PMU_POWER = 0x0C
PMU_STATUS = 0x10

SYSTICK_POLL_JUMP_CYCLES = 240


class RegisterFile:
    def __init__(self, masked=False):
        self.regs = {}
        self.masked = masked

    def read(self, offset, size):
        if size == 4 and not offset & 3:
            return self.read_word(offset) & 0xFFFFFFFF
        word = self.read_word(offset & ~3)
        shift = (offset & 3) * 8
        return (word >> shift) & ((1 << (size * 8)) - 1)

    def write(self, offset, size, value):
        base = offset & ~3
        if size == 4:
            self.write_word(base, value & 0xFFFFFFFF)
            return
        shift = (offset & 3) * 8
        mask = ((1 << (size * 8)) - 1) << shift
        merged = (self.regs.get(base, 0) & ~mask) | ((value << shift) & mask)
        self.write_word(base, merged)

    def read_word(self, offset):
        return self.regs.get(offset, 0)

    def write_word(self, offset, value):
        if self.masked:
            mask = value >> 16
            old = self.regs.get(offset, 0)
            value = (old & ~mask & 0xFFFF) | (value & mask & 0xFFFF)
        self.regs[offset] = value


class GenericPage(RegisterFile):
    def __init__(self, machine, base):
        super().__init__()
        self.machine = machine
        self.base = base

    def read_word(self, offset):
        self.machine.unknown_mmio.add(self.base + offset)
        return super().read_word(offset)

    def write_word(self, offset, value):
        self.machine.unknown_mmio.add(self.base + offset)
        super().write_word(offset, value)


class Gpio(RegisterFile):
    def __init__(self, machine, port):
        super().__init__()
        self.machine = machine
        self.port = port

    def read_word(self, offset):
        if offset == GPIO_INPUT_LEVEL:
            data = self.regs.get(GPIO_DATA, 0)
            direction = self.regs.get(GPIO_DIRECTION, 0)
            external = self.machine.external_pin_levels(self.port)
            return (data & direction) | (external & ~direction & 0xFFFFFFFF)
        return super().read_word(offset)

    def write_word(self, offset, value):
        before = self.regs.get(offset, 0)
        super().write_word(offset, value)
        if offset in (GPIO_DATA, GPIO_DIRECTION) and before != value:
            if self.port == 0 and offset == GPIO_DATA and self.machine.board.panel_bus == "gpio8":
                self.machine.panel.write_bus(before, value, self.regs.get(GPIO_DIRECTION, 0))
                if not (before ^ value) & ~MINI_PANEL_PINS:
                    return
            self.machine.gpio_log.append(
                (self.machine.cycles(), self.port, offset, value,
                 self.regs.get(GPIO_DATA, 0), self.regs.get(GPIO_DIRECTION, 0),
                 len(self.machine.panel.groups)))


class Cru(RegisterFile):
    def __init__(self, machine):
        super().__init__(masked=True)
        self.machine = machine

    def read_word(self, offset):
        value = super().read_word(offset)
        if offset == CRU_PLL_CON1:
            value |= PLL_LOCKED
        return value

    def write_word(self, offset, value):
        held_before = self.regs.get(offset, 0)
        super().write_word(offset, value)
        if CRU_RESETS_FIRST <= offset <= CRU_RESETS_LAST:
            self.follow_resets(offset, held_before)
        if offset == CRU_CLOCK_SELECT and value >> 16 == CORE_DIVIDER_MASK:
            self.machine.coast_log.append((self.machine.milliseconds(), (value & 7) + 1))
            self.machine.clock_changed()
            return
        self.machine.register_log.append(("cru", offset, value))
        if offset in (CRU_MODE, CRU_PCLK_SELECT, CRU_CLOCK_SELECT, 0x00, CRU_PLL_CON1):
            self.machine.clock_changed()


    def follow_resets(self, offset, held_before):
        asserted = self.regs[offset] & ~held_before & 0xFFFF
        controllers = {RESET_EMMC_CONTROLLER: "emmc_controller", RESET_SD_CONTROLLER: "sd_controller"}
        for bit in range(16):
            name = controllers.get((offset - CRU_RESETS_FIRST) // 4 * 16 + bit)
            if asserted >> bit & 1 and name is not None:
                getattr(self.machine, name).hard_reset()


class Grf(RegisterFile):
    def __init__(self, machine):
        super().__init__(masked=True)
        self.machine = machine

    def read_word(self, offset):
        if offset == GRF_VBUS:
            return GRF_VBUS_PRESENT if self.machine.cable_bit() else 0
        return super().read_word(offset)

    def write_word(self, offset, value):
        super().write_word(offset, value)
        self.machine.grf_log.append((self.machine.stamp(), offset, value))
        self.machine.register_log.append(("grf", offset, value))
        if (offset, value) == USB_PHY_OFF:
            self.machine.usb_powered_down()


class RtcBus(RegisterFile):
    CON = 0x00
    MRXADDR = 0x08
    MTXCNT = 0x10
    MRXCNT = 0x14
    IPD = 0x1C
    TXDATA = 0x100
    RXDATA = 0x200
    START = 0x08
    STOP = 0x10
    TX_DONE = 0x04
    RX_DONE = 0x08
    START_DONE = 0x10
    STOP_DONE = 0x20
    NAK = 0x40
    ADDRESS = 0xA2
    REGISTERS = 16

    def __init__(self, machine):
        super().__init__()
        self.machine = machine
        self.present = True
        self.registers = bytearray([0x00, 0x00, 0x05, 0x00, 0x12, 0x03, 0x06, 0x01, 0x26,
                                    0x80, 0x80, 0x80, 0x80, 0x00, 0x00, 0x00])
        self.pointer = 0
        self.frames = []

    def pend(self, bits):
        self.regs[self.IPD] = self.regs.get(self.IPD, 0) | bits

    def sent_bytes(self, count):
        words = range((count + 3) // 4)
        return b"".join(self.regs.get(self.TXDATA + 4 * word, 0).to_bytes(4, "little")
                        for word in words)[:count]

    def transmit(self, count):
        frame = self.sent_bytes(count)
        self.frames.append(("write", frame))
        if not self.present or frame[:1] != bytes([self.ADDRESS]):
            self.pend(self.NAK)
            return
        if count > 1:
            self.pointer = frame[1] % self.REGISTERS
        for offset, byte in enumerate(frame[2:]):
            self.registers[(self.pointer + offset) % self.REGISTERS] = byte
        self.pend(self.TX_DONE)

    def receive(self, count):
        address = self.regs.get(self.MRXADDR, 0) & 0xFF
        self.frames.append(("read", address, count))
        if not self.present or address != self.ADDRESS + 1:
            self.pend(self.NAK)
            return
        data = bytes(self.registers[(self.pointer + index) % self.REGISTERS] for index in range(count))
        for word in range((count + 3) // 4):
            self.regs[self.RXDATA + 4 * word] = int.from_bytes(data[4 * word:4 * word + 4], "little")
        self.pend(self.RX_DONE)

    def write_word(self, offset, value):
        if offset == self.IPD:
            self.regs[self.IPD] = self.regs.get(self.IPD, 0) & ~value
            return
        super().write_word(offset, value)
        if offset == self.CON and value & self.START:
            self.pend(self.START_DONE)
        elif offset == self.CON and value & self.STOP:
            self.pend(self.STOP_DONE)
        elif offset == self.MTXCNT:
            self.transmit(value)
        elif offset == self.MRXCNT:
            self.receive(value)


class Pmu(RegisterFile):
    def __init__(self, machine):
        super().__init__(masked=True)
        self.machine = machine

    def read_word(self, offset):
        if offset == PMU_STATUS:
            return self.regs.get(PMU_POWER, 0)
        return super().read_word(offset)

    def write_word(self, offset, value):
        if offset == PMU_POWER:
            self.regs[offset] = value
            return
        super().write_word(offset, value)
        if offset == PMU_BOOT_FLAG:
            self.machine.pmu_flag_writes.append((self.machine.stamp(), value))


class Pwm(RegisterFile):
    def __init__(self, machine):
        super().__init__()
        self.machine = machine

    def write_word(self, offset, value):
        super().write_word(offset, value)
        self.machine.pwm_log.append((self.machine.cycles(), offset, value, self.machine.pclk_hz(),
                                     len(self.machine.panel.groups)))


class SarAdc(RegisterFile):
    KEY_CHANNEL = 1
    BATTERY_CHANNEL = 0

    def __init__(self, machine):
        super().__init__()
        self.machine = machine

    def read_word(self, offset):
        if offset == ADC_RESULT:
            channel = self.regs.get(ADC_CONTROL, 0) & 7
            if channel == self.KEY_CHANNEL:
                return self.machine.adc_key_value
            return self.machine.adc_battery_value
        return super().read_word(offset)


class Watchdog(RegisterFile):
    def __init__(self, machine):
        super().__init__()
        self.machine = machine
        self._top = 0
        self._last_kick = 0

    @property
    def top(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.wdog_top if hdr is not None else self._top

    @top.setter
    def top(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.wdog_top = value
        else:
            self._top = value

    @property
    def last_kick(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.wdog_last_kick if hdr is not None else self._last_kick

    @last_kick.setter
    def last_kick(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.wdog_last_kick = value
        else:
            self._last_kick = value

    def timeout_cycles(self):
        clocks = 1 << (16 + self.top)
        return clocks * self.machine.core_hz // self.machine.pclk_hz()

    def expired(self):
        if not self.machine.watchdog_running:
            return False
        return self.machine.cycles() - self.last_kick > self.timeout_cycles()

    def write_word(self, offset, value):
        super().write_word(offset, value)
        if offset == 0x0C and value == 0x76:
            self.machine.watchdog_kicks += 1
            self.last_kick = self.machine.cycles()
        elif offset == 0x04:
            self.top = value & 0xF
        elif offset == 0x00:
            self.machine.watchdog_running = bool(value & 1)


class Vop(RegisterFile):
    def __init__(self, machine):
        super().__init__()
        self.machine = machine
        self._pixel_mode = False

    @property
    def pixel_mode(self):
        panel = getattr(self.machine, "panel", None)
        if panel is not None and panel._native_ptr is not None:
            return bool(panel._native_lib.emu_panel_vop_pixel_mode(panel._native_ptr))
        return self._pixel_mode

    @pixel_mode.setter
    def pixel_mode(self, value):
        self._pixel_mode = bool(value)

    def read_word(self, offset):
        if offset == VOP_STATUS:
            return 0
        return super().read_word(offset)

    def write(self, offset, size, value):
        if offset == VOP_DATA and self.pixel_mode:
            self.machine.panel.pixel(value & 0xFFFF)
            return
        super().write(offset, size, value)

    def write_word(self, offset, value):
        super().write_word(offset, value)
        if offset == VOP_CONTROL:
            self.pixel_mode = value == VOP_CONTROL_PIXELS
        elif offset == VOP_COMMAND:
            self.machine.panel.command(value & 0xFF)
        elif offset == VOP_DATA:
            self.machine.panel.parameter(value & 0xFF)


class Dmac(RegisterFile):
    COMP_TYPE = 0x3F8
    CHANNEL_ENABLE = 0x3A0
    PUSH_BIT = 0x01

    def __init__(self, machine=None):
        super().__init__()
        self.machine = machine
        self._pushed_pixels = 0
        self.push_ns_per_pixel = 0
        self.busy_until = 0

    WAIT_FOR_EVENT = b"\x20\xbf"
    PUSH_WAIT_SEARCH_BYTES = 0x400

    def model_push_time(self, ns_per_pixel):
        machine = self.machine
        if ns_per_pixel and not self.push_ns_per_pixel:
            start = machine.symbols["hal_display_write"]
            code = machine.read_memory(start, self.PUSH_WAIT_SEARCH_BYTES)
            for offset in range(0, len(code) - 1, 2):
                if code[offset:offset + 2] == self.WAIT_FOR_EVENT:
                    machine.skip_at(start + offset)
        self.push_ns_per_pixel = ns_per_pixel
        self.busy_until = 0
        panel = getattr(self.machine, "panel", None)
        if panel is not None and panel._native_ptr is not None:
            panel._native_lib.emu_panel_set_push_ns(panel._native_ptr, ns_per_pixel)

    @property
    def pushed_pixels(self):
        panel = getattr(self.machine, "panel", None)
        if panel is not None and panel._native_ptr is not None:
            return panel._native_lib.emu_panel_dmac_pushed(panel._native_ptr)
        return self._pushed_pixels

    @pushed_pixels.setter
    def pushed_pixels(self, value):
        self._pushed_pixels = value

    def read_word(self, offset):
        if offset == self.COMP_TYPE:
            return 0x44571110
        if offset == self.CHANNEL_ENABLE and self.machine.cycles() < self.busy_until:
            return super().read_word(offset) | self.PUSH_BIT
        return super().read_word(offset)

    def write_word(self, offset, value):
        super().write_word(offset, value)
        if offset == self.CHANNEL_ENABLE and value & (self.PUSH_BIT << 8) and value & self.PUSH_BIT:
            super().write_word(offset, value & ~self.PUSH_BIT)
            before = self._pushed_pixels
            self.push()
            pixels = self._pushed_pixels - before
            self.busy_until = (self.machine.cycles() +
                               pixels * self.push_ns_per_pixel * self.machine.core_hz // 10 ** 9)

    def push(self):
        item = super().read_word(0x10)
        blocks = [] if item else [(super().read_word(0x00), super().read_word(0x1C))]
        while item:
            source, _, item, _, words = struct.unpack("<5I", self.machine.read_memory(item, 20))
            blocks.append((source, words))
        for source, words in blocks:
            self.machine.panel.pixel_bytes(self.machine.read_memory(source, 4 * words), 2 * words)
            self._pushed_pixels += 2 * words


class Systick(RegisterFile):
    def __init__(self, machine):
        super().__init__()
        self.machine = machine
        self._base_cycle = 0
        self._enabled = False
        self._tick_interrupt = False
        self._reload = 0
        self._delivered_wraps = 0
        self._vtor = 0

    @property
    def base_cycle(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.systick_base_cycle if hdr is not None else self._base_cycle

    @base_cycle.setter
    def base_cycle(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_base_cycle = value
        else:
            self._base_cycle = value

    @property
    def enabled(self):
        hdr = getattr(self.machine, "_native_header", None)
        return bool(hdr.systick_enabled) if hdr is not None else self._enabled

    @enabled.setter
    def enabled(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_enabled = 1 if value else 0
        else:
            self._enabled = bool(value)

    @property
    def tick_interrupt(self):
        hdr = getattr(self.machine, "_native_header", None)
        return bool(hdr.systick_tick_interrupt) if hdr is not None else self._tick_interrupt

    @tick_interrupt.setter
    def tick_interrupt(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_tick_interrupt = 1 if value else 0
        else:
            self._tick_interrupt = bool(value)

    @property
    def reload(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.systick_reload if hdr is not None else self._reload

    @reload.setter
    def reload(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_reload = value
        else:
            self._reload = value

    @property
    def delivered_wraps(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.systick_delivered_wraps if hdr is not None else self._delivered_wraps

    @delivered_wraps.setter
    def delivered_wraps(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_delivered_wraps = value
        else:
            self._delivered_wraps = value

    @property
    def vtor(self):
        hdr = getattr(self.machine, "_native_header", None)
        return hdr.systick_vtor if hdr is not None else self._vtor

    @vtor.setter
    def vtor(self, value):
        hdr = getattr(self.machine, "_native_header", None)
        if hdr is not None:
            hdr.systick_vtor = value
        else:
            self._vtor = value

    def elapsed(self):
        return self.machine.cycles() - self.base_cycle

    def wraps(self):
        if not self.enabled or self.reload == 0:
            return 0
        return (self.elapsed() + 1) // (self.reload + 1)

    def pending(self):
        return self.wraps() > self.delivered_wraps

    def current(self):
        if not self.enabled:
            return 0
        return self.reload - self.elapsed() % (self.reload + 1)

    def acknowledge(self):
        native = getattr(self.machine, "_native", None)
        if native is not None:
            self.machine._native_lib.emu_core0_systick_acknowledge(native)
        else:
            self._delivered_wraps = self.wraps()

    def read_word(self, offset):
        if offset == SYSTICK_CURRENT:
            self.machine.poll_jump(SYSTICK_POLL_JUMP_CYCLES)
            return self.current()
        if offset == SCB_ICSR:
            self.machine.poll_jump(SYSTICK_POLL_JUMP_CYCLES)
            return ICSR_PENDSTSET if self.pending() else 0
        if offset == SYSTICK_CTRL:
            return (1 if self.enabled else 0) | (2 if self.tick_interrupt else 0)
        if offset == SCB_VTOR:
            return self.vtor
        return super().read_word(offset)

    def restart(self):
        native = getattr(self.machine, "_native", None)
        if native is not None:
            self.machine._native_lib.emu_core0_systick_restart(native)
        else:
            self._base_cycle = self.machine.cycles()
            self._delivered_wraps = 0

    def write_word(self, offset, value):
        if offset == SYSTICK_CTRL:
            was = self.enabled
            self.enabled = bool(value & 1)
            self.tick_interrupt = bool(value & SYSTICK_TICKINT)
            if self.enabled and not was:
                self.restart()
        elif offset == SYSTICK_RELOAD:
            self.reload = value & 0xFFFFFF
            self.restart()
        elif offset == SYSTICK_CURRENT:
            self.restart()
        elif offset == SCB_ICSR:
            if value & ICSR_PENDSTCLR:
                self.acknowledge()
        elif offset == SCB_VTOR:
            self.vtor = value
        elif offset == SCB_AIRCR:
            if (value & 0xFFFF0000) == AIRCR_VECTKEY and value & AIRCR_SYSRESETREQ:
                self.machine.system_reset_requested()
        else:
            super().write_word(offset, value)


class UsbCore(RegisterFile):
    """The player's DWC2 core: GHWCFG2 0x0820cc42, GHWCFG3 0x01340480 (308 words of FIFO RAM),
    GHWCFG4 0x09e04061 (one shared FIFO), reset FIFO sizes of 0x93 receive words and 0x80
    non-periodic transmit words at 0x93. GNPTXSTS reports an empty non-periodic FIFO with both
    request-queue entries free. A FIFO region the firmware programs past the FIFO RAM is
    recorded in `fifo_faults`.
    """

    GOTGCTL = 0x000
    GOTGCTL_B_DEVICE = 1 << 16
    GOTGCTL_B_SESSION_VALID = 1 << 19
    GRXFSIZ = 0x024
    GNPTXFSIZ = 0x028
    GNPTXSTS = 0x02C
    GSNPSID = 0x040
    GHWCFG2 = 0x048
    GHWCFG3 = 0x04C
    GHWCFG4 = 0x050
    DIEPTXF1 = 0x104
    DIEPTXF2 = 0x108
    HARDWARE_2 = 0x0820CC42
    HARDWARE_3 = 0x01340480
    HARDWARE_4 = 0x09E04061
    RESET_RX = 0x93
    RESET_NPTX = 0x00800093
    QUEUE_ENTRIES = 2
    DSTS = 0x808
    FRAME_MASK = 0x3FFF
    FRAME_SHIFT = 8
    MICROFRAME_US = 125
    FRAME_US = 1000

    def __init__(self, machine):
        super().__init__()
        self.machine = machine
        self.interrupts = 0
        self.frame = 0
        self.fifo_faults = []
        self.host = None
        self.reset_fifo_sizes()

    def reset_fifo_sizes(self):
        self.regs[self.GRXFSIZ] = self.RESET_RX
        self.regs[self.GNPTXFSIZ] = self.RESET_NPTX

    def frame_bits(self, live, high_speed):
        """DSTS bits 8 to 21: the last start-of-frame number the host sent."""
        if live and self.machine.host_answers() and not self.regs.get(DCTL, 0) & DCTL_SOFT_DISCONNECT:
            period_us = self.MICROFRAME_US if high_speed else self.FRAME_US
            self.frame = int(self.machine.microseconds() // period_us) & self.FRAME_MASK
        return self.frame << self.FRAME_SHIFT

    def check_fifo_ram(self, offset):
        ends = [self.regs.get(self.GRXFSIZ, 0) & 0xFFFF]
        for register in (self.GNPTXFSIZ, self.DIEPTXF1, self.DIEPTXF2):
            value = self.regs.get(register, 0)
            if value:
                ends.append((value & 0xFFFF) + (value >> 16))
        if max(ends) > self.HARDWARE_3 >> 16:
            self.fifo_faults.append((offset, self.regs[offset]))

    def read_word(self, offset):
        host = self.host
        if offset == GINTSTS:
            return self.interrupts if host is None else self.interrupts | host.interrupts()
        if host is not None and host.claims(offset):
            return host.read_word(offset)
        if offset == self.GOTGCTL:
            valid = self.GOTGCTL_B_SESSION_VALID if self.machine.vbus else 0
            return self.GOTGCTL_B_DEVICE | valid
        if offset == self.GSNPSID:
            return 0x4F54294A
        if offset == self.GHWCFG2:
            return self.HARDWARE_2
        if offset == self.GHWCFG3:
            return self.HARDWARE_3
        if offset == self.GHWCFG4:
            return self.HARDWARE_4
        if offset == self.GNPTXSTS:
            return self.QUEUE_ENTRIES << 16 | self.regs.get(self.GNPTXFSIZ, 0) >> 16
        if offset == self.DSTS:
            return self.frame_bits(True, high_speed=True)
        if offset == GRSTCTL:
            return super().read_word(offset) | GRSTCTL_AHB_IDLE
        return super().read_word(offset)

    def write_word(self, offset, value):
        if self.host is not None and self.host.claims(offset):
            self.host.write_word(offset, value)
            return
        if offset == GINTSTS:
            if self.host is not None:
                self.host.clear(value)
            cleared = self.interrupts & value
            self.interrupts &= ~value
            if cleared & GINT_USB_RESET:
                self.machine.usb_reset_acknowledged()
            return
        if offset == DCTL:
            was_disconnected = self.regs.get(DCTL, 0) & DCTL_SOFT_DISCONNECT
            super().write_word(offset, value & ~(DCTL_SET_GLOBAL_OUT_NAK | DCTL_CLEAR_GLOBAL_OUT_NAK))
            if value & DCTL_SET_GLOBAL_OUT_NAK:
                self.interrupts |= GINT_GLOBAL_OUT_NAK
            if value & DCTL_CLEAR_GLOBAL_OUT_NAK:
                self.interrupts &= ~GINT_GLOBAL_OUT_NAK
            if self.host is not None and hasattr(self.host, "observe_core_write"):
                self.host.observe_core_write(offset, value)
            if was_disconnected and not value & DCTL_SOFT_DISCONNECT:
                self.machine.usb_connected()
            elif not was_disconnected and value & DCTL_SOFT_DISCONNECT:
                self.machine.usb_disconnected()
            return
        if offset == GRSTCTL:
            if value & GRSTCTL_SOFT_RESET:
                self.interrupts = 0
                self.reset_fifo_sizes()
            self.regs[offset] = value & ~(GRSTCTL_SOFT_RESET | GRSTCTL_FLUSH_BITS)
            if self.host is not None and hasattr(self.host, "observe_core_write"):
                self.host.observe_core_write(offset, value)
            return
        super().write_word(offset, value)
        if offset in (self.GRXFSIZ, self.GNPTXFSIZ, self.DIEPTXF1, self.DIEPTXF2):
            self.check_fifo_ram(offset)
            if self.host is not None and hasattr(self.host, "observe_core_write"):
                self.host.observe_core_write(offset, value)

    def raise_reset(self):
        self.interrupts |= GINT_USB_RESET
