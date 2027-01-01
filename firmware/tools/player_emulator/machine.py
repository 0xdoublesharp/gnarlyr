import array
import ctypes
from dataclasses import dataclass
import struct
import sys
from functools import lru_cache
from pathlib import Path

from unicorn import (
    UC_ARCH_ARM, UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_MEM_FETCH_UNMAPPED,
    UC_HOOK_MEM_READ_UNMAPPED, UC_HOOK_MEM_WRITE, UC_HOOK_MEM_WRITE_UNMAPPED, UC_MODE_MCLASS,
    UC_MODE_THUMB, Uc, UC_PROT_ALL, UcError)
from unicorn.arm_const import (
    UC_ARM_REG_LR, UC_ARM_REG_MSP, UC_ARM_REG_PC, UC_ARM_REG_PRIMASK, UC_ARM_REG_R0,
    UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_XPSR,
    UC_CPU_ARM_CORTEX_M3)

from . import devices, direct, native_accel
from .panel import MiniPanel, Panel
from .profiles import ECHO

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import make_image

RAM_BASE = 0x03000000
RAM_SIZE = 0x100000
HOOKED_CODE_BYTES = 32
TRAMPOLINE = 0x03FF0000
STUB_RETURN = TRAMPOLINE + 0x800
RETURN_INSTRUCTION = b"\x70\x47"
CORE1_RAM_BASE = 0x01000000
CORE1_RAM_SIZE = 0x60000
CORE1_SHARED_OFFSET = 0x20000
PAGE = 0x1000
SLICE_INSTRUCTIONS = 4000
WHEEL_STEPS_PER_CLICK = 2
STORAGE_SLICE_INSTRUCTIONS = 128
MASKED_SLICE_INSTRUCTIONS = 5
CRYSTAL_HZ = 24000000
CORE_REGISTERS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R12,
                  UC_ARM_REG_LR)
SYSTICK_VECTOR_INDEX = 15
SYSTICK_HANDLER_NAME = "device_systick_entry"
PERIPHERAL_FIRST = 0x40000000
PERIPHERAL_LAST = 0x80000000
POWER_KEY_PORT = 2
POWER_KEY_PIN = 5
CHARGE_PORT = 2
CHARGE_PIN = 3
CARD_DETECT_PORT = 0
CARD_DETECT_PIN = 11
BALANCED_PORT = 2
BALANCED_PIN = 8
ADC_NO_KEY = 1023
PLAY_KEY_ADC = 250
VOLUME_UP_KEY_ADC = 120
BACK_KEY_ADC = 500
USB_ANSWER_FILE_TRANSFER = 1
PROMPT_KEY_GAP_MS = 300
PROMPT_KEY_HOLD_MS = 120
FAILURE_SYMBOLS = ("board_panic_fault", "board_panic_stall", "device_default_handler",
                   "device_fault_entry", "hal_power_off", "board_power_cut")
IDLE_POLL_SYMBOLS = ("board_input_take_key_press",)
ADC_BATTERY_4000_MV = 819
HOST_GONE_MS = 40
DEBUG_PROBES_MAGIC = 0x50424447
DEBUG_PROBES_VERSION = 1
DEBUG_PROBES_STRUCT = struct.Struct("<IHHII9H")


@dataclass(frozen=True)
class DebugProbes:
    magic: int
    version: int
    size: int
    loaded_module: int
    power_snapshot: int
    audio_engine_state_off: int
    audio_engine_produced_off: int
    audio_engine_consumed_off: int
    audio_stats_underruns_off: int
    audio_stats_blocks_off: int
    tick_clock_ms_off: int
    debug_loop_player_state_off: int
    cover_slot_bytes: int
    cover_slot_header_bytes: int


def load_symbols(elf_path, first=0, last=0xFFFFFFFF):
    return _elf_symbols(Path(elf_path).read_bytes(), first, last).copy()


@lru_cache(maxsize=32)
def _elf_symbols(elf, first, last):
    header = make_image.ELF_HEADER.unpack_from(elf)
    table, count = header[6], header[12]
    sections = [make_image.ELF_SECTION.unpack_from(elf, table + index * make_image.ELF_SECTION.size)
                for index in range(count)]
    symbols = {}
    for section in sections:
        if section[1] != 2:
            continue
        names = sections[section[6]]
        for position in range(section[5] // 16):
            name, value, size, info, other, shndx = struct.unpack_from(
                "<IIIBBH", elf, section[4] + position * 16)
            start = names[4] + name
            label = elf[start:elf.index(b"\x00", start)].decode("ascii")
            kind = info & 0xF
            if label and kind in (0, 1, 2) and first <= value < last:
                symbols[label] = value if kind == 1 else value & ~1
    return symbols


class Overlay:
    """A separately linked program the firmware loads into high RAM on demand.

    Its addresses are shared with the other overlays and modules and with decoder data, so a
    name in it only counts while the memory holds exactly the copy stored in the image.
    """

    def __init__(self, image, elf_path, image_offset, base=make_image.OVERLAY_BASE,
                 capacity=make_image.OVERLAY_CAPACITY):
        elf = Path(elf_path).read_bytes()
        content = make_image.elf_sections(elf)[".overlay"].content
        header = make_image.OVERLAY_HEADER_SIZE
        self.base = base
        self.stored = image[image_offset:image_offset + len(content)]
        if len(content) <= header or self.stored[header:] != content[header:]:
            raise ValueError("the overlay ELF does not belong to the image")
        self.image_offset = image_offset
        self.elf_path = elf_path
        self.name = Path(elf_path).stem
        self.symbols = _elf_symbols(elf, base, base + capacity).copy()
        self.names = {}
        for name, address in self.symbols.items():
            self.names.setdefault(address, name)
        self.header = self.stored[:header]

    def loaded(self, machine):
        native = getattr(machine, "_native", None)
        if native is not None and RAM_BASE <= self.base and self.base + len(self.stored) <= RAM_BASE + RAM_SIZE:
            lib = machine._native_lib
            return bool(lib.emu_core0_memcmp(native, self.base, self.stored, len(self.stored)))
        return (machine.read_memory(self.base, len(self.header)) == self.header
                and machine.read_memory(self.base, len(self.stored)) == self.stored)


def module_overlay(image, offset, module_elfs):
    number = image[offset + 3]
    base, capacity = make_image.module_window(number)
    for elf_path in module_elfs:
        try:
            overlay = Overlay(image, elf_path, offset, base, capacity)
            overlay.number = number
            return overlay
        except ValueError:
            continue
    raise ValueError("none of the module ELFs belongs to the module at %#x of the image" % offset)


def module_overlays(image, module_elfs):
    """The image's modules in the order of their numbers, each with the ELF it was built from."""
    return [module_overlay(image, offset, module_elfs)
            for offset, size in make_image.modules_in(image) if size]


class Machine:
    def __init__(self, image, elf_path, card=None, usb_overlay_elf=None, rest_in_waits=True,
                 module_elfs=(), optional_hooks=(), *, board=ECHO, panel_id=None):
        self.optional_hooks = optional_hooks
        self.image = image
        self.elf_path = elf_path
        self.symbols = load_symbols(elf_path)
        self.overlays = []
        if usb_overlay_elf is not None:
            self.overlays.append(Overlay(image, usb_overlay_elf, make_image.USB_OVERLAY_OFFSET))
        self.modules = module_overlays(image, module_elfs)
        self.overlays += self.modules
        self.names = {}
        for name, address in self.symbols.items():
            self.names.setdefault(address, name)
        self.card = card
        self.board = board
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        self.read_register = direct.RegisterReader(self.uc)
        self.write_register = direct.RegisterWriter(self.uc)
        self._native_lib = native_accel.load_native()
        self._native = None
        self._native_header = None
        self._native_generic_pages = {}
        self._native_mmcs = []
        self._ram_view = None
        self._core1_ram_view = None
        self._ram_addr = 0
        self._core1_ram_addr = 0
        self._gpio_cb = None
        self._grf_cb = None
        self._base_cycles = 0
        self._jump_cycles = 0
        self._slice_insns = 0
        self._clock_hook = None
        self._core_hz = CRYSTAL_HZ
        self._rate_mark_cycles = 0
        self._rate_mark_us = 0
        self.clock_log = []
        self._vbus = False
        self._adc_key_value = ADC_NO_KEY
        self._adc_battery_value = ADC_BATTERY_4000_MV
        self._power_key_pressed_at_ms = 0
        self._power_key_released_at_ms = 300
        self._card_present = False
        self._balanced_plugged = False
        self._single_ended_plugged = False
        self._gpio_input = [0, 0, 0]
        self._wheel_phase = 0
        self._neo_select_pressed = False
        self.gpio_log = []
        self.grf_log = []
        self.pwm_log = []
        self.pmu_flag_writes = []
        self._unknown_mmio = set()
        self.faults = []
        self._watchdog_kicks = 0
        self._watchdog_running = False
        self.watchdog_resets = 0
        self.traces = {}
        self.reset_requested = None
        self.stop_reason = None
        self._exception_depth = 0
        self._pending_return = False
        if self.board.panel_bus == "gpio8":
            self.panel = MiniPanel(self, panel_id)
        else:
            self.panel = Panel(
                self,
                width=self.board.display_width,
                height=self.board.display_height,
                visible_column=self.board.visible_column,
                visible_row=self.board.visible_row,
            )
        self.generic_pages = {}
        self.usb_reset_ack = False
        self.scheduled = []
        self.stamps = 0
        self.panics = []
        self.reached = {}
        self.usb_connect_count = 0
        self.usb_log = []
        self.register_log = []
        self.coast_log = []
        self.host_stays = False
        self.host_absent = False
        self.usb_pulled_up = False
        self.host_ejected = False
        self.cable_bit_dies_with_usb = False
        self._cable_bit_dead = False
        self._charge_pin_low = False
        self.usb_answer = USB_ANSWER_FILE_TRANSFER
        self.entries = {}
        self.byte_callbacks = {}
        self._entered = None
        self._parked = None
        self._interrupted_parked = None
        self._resumed = None
        self._halting = False
        self._debug_probes = None
        self.build_memory()
        self.load_firmware()
        self.install_hooks()
        if self.board.has_wheel:
            self._sync_neo_gpio()
        self.watch_failures()
        if rest_in_waits:
            self.rest_at_idle_polls()

    @property
    def base_cycles(self):
        return self._native_header.base_cycles if self._native_header is not None else self._base_cycles

    @base_cycles.setter
    def base_cycles(self, value):
        if self._native_header is not None:
            self._native_header.base_cycles = value
        else:
            self._base_cycles = value

    @property
    def jump_cycles(self):
        return self._native_header.jump_cycles if self._native_header is not None else self._jump_cycles

    @jump_cycles.setter
    def jump_cycles(self, value):
        if self._native_header is not None:
            self._native_header.jump_cycles = value
        else:
            self._jump_cycles = value

    @property
    def slice_insns(self):
        return self._native_header.slice_insns if self._native_header is not None else self._slice_insns

    @property
    def core_hz(self):
        return self._native_header.core_hz if self._native_header is not None else self._core_hz

    @core_hz.setter
    def core_hz(self, value):
        if self._native_header is not None:
            self._native_header.core_hz = value
        else:
            self._core_hz = value

    @property
    def rate_mark_cycles(self):
        return self._native_header.rate_mark_cycles if self._native_header is not None else self._rate_mark_cycles

    @rate_mark_cycles.setter
    def rate_mark_cycles(self, value):
        if self._native_header is not None:
            self._native_header.rate_mark_cycles = value
        else:
            self._rate_mark_cycles = value

    @property
    def rate_mark_us(self):
        return self._native_header.rate_mark_us if self._native_header is not None else self._rate_mark_us

    @rate_mark_us.setter
    def rate_mark_us(self, value):
        if self._native_header is not None:
            self._native_header.rate_mark_us = value
        else:
            self._rate_mark_us = value

    @property
    def vbus(self):
        return bool(self._native_header.vbus) if self._native_header is not None else self._vbus

    @vbus.setter
    def vbus(self, value):
        if self._native_header is not None:
            self._native_header.vbus = 1 if value else 0
        else:
            self._vbus = bool(value)

    @property
    def charge_pin_low(self):
        return bool(self._native_header.charge_pin_low) if self._native_header is not None else self._charge_pin_low

    @charge_pin_low.setter
    def charge_pin_low(self, value):
        if self._native_header is not None:
            self._native_header.charge_pin_low = 1 if value else 0
        else:
            self._charge_pin_low = bool(value)

    @property
    def cable_bit_dead(self):
        return bool(self._native_header.cable_bit_dead) if self._native_header is not None else self._cable_bit_dead

    @cable_bit_dead.setter
    def cable_bit_dead(self, value):
        if self._native_header is not None:
            self._native_header.cable_bit_dead = 1 if value else 0
        else:
            self._cable_bit_dead = bool(value)

    @property
    def adc_key_value(self):
        return self._native_header.adc_key_value if self._native_header is not None else self._adc_key_value

    @adc_key_value.setter
    def adc_key_value(self, value):
        if self._native_header is not None:
            self._native_header.adc_key_value = value
        else:
            self._adc_key_value = value

    @property
    def adc_battery_value(self):
        return self._native_header.adc_battery_value if self._native_header is not None else self._adc_battery_value

    @adc_battery_value.setter
    def adc_battery_value(self, value):
        if self._native_header is not None:
            self._native_header.adc_battery_value = value
        else:
            self._adc_battery_value = value

    @property
    def power_key_pressed_at_ms(self):
        return self._native_header.power_key_pressed_at_ms if self._native_header is not None else self._power_key_pressed_at_ms

    @power_key_pressed_at_ms.setter
    def power_key_pressed_at_ms(self, value):
        if self._native_header is not None:
            self._native_header.power_key_pressed_at_ms = value
        else:
            self._power_key_pressed_at_ms = value

    @property
    def power_key_released_at_ms(self):
        return self._native_header.power_key_released_at_ms if self._native_header is not None else self._power_key_released_at_ms

    @power_key_released_at_ms.setter
    def power_key_released_at_ms(self, value):
        if self._native_header is not None:
            self._native_header.power_key_released_at_ms = value
        else:
            self._power_key_released_at_ms = value

    @property
    def card_present(self):
        return bool(self._native_header.card_present) if self._native_header is not None else self._card_present

    @card_present.setter
    def card_present(self, value):
        if self._native_header is not None:
            self._native_header.card_present = 1 if value else 0
        else:
            self._card_present = bool(value)

    @property
    def balanced_plugged(self):
        if not self.board.has_balanced:
            return False
        if self._native_header is not None:
            return bool(self._native_header.balanced_plugged) != self.board.balanced_active_low
        return self._balanced_plugged

    @balanced_plugged.setter
    def balanced_plugged(self, value):
        plugged = bool(value) and self.board.has_balanced
        if self._native_header is not None:
            self._native_header.balanced_plugged = int(plugged != self.board.balanced_active_low)
        else:
            self._balanced_plugged = plugged

    @property
    def single_ended_plugged(self):
        return self._single_ended_plugged

    @single_ended_plugged.setter
    def single_ended_plugged(self, value):
        self._single_ended_plugged = bool(value)
        levels = self._gpio_input[0] & ~(1 << 13)
        if self._single_ended_plugged:
            levels |= 1 << 13
        self.set_gpio_input(0, levels)

    def _sync_neo_gpio(self):
        phases = ((0, 1), (1, 1), (1, 0), (0, 0))
        pin_a, pin_b = phases[self._wheel_phase & 3]
        levels = self._gpio_input[2] & ~((1 << 12) | (1 << 13) | (1 << 14))
        if pin_a:
            levels |= 1 << 12
        if pin_b:
            levels |= 1 << 13
        if not self._neo_select_pressed:
            levels |= 1 << 14
        self.set_gpio_input(2, levels)

    def press_neo_select(self, delay_ms=20, hold_ms=150):
        start = self.milliseconds() + delay_ms

        def down():
            self._neo_select_pressed = True
            self._sync_neo_gpio()

        def up():
            self._neo_select_pressed = False
            self._sync_neo_gpio()

        self.at_ms(start, down)
        self.at_ms(start + hold_ms, up)
        return start + hold_ms

    def rotate_wheel(self, detents, delay_ms=10, step_ms=5):
        direction = 1 if detents > 0 else -1
        steps = abs(detents) * WHEEL_STEPS_PER_CLICK
        step_ms *= 2
        at = self.milliseconds() + delay_ms

        def advance():
            self._wheel_phase = (self._wheel_phase + direction) & 3
            self._sync_neo_gpio()

        for index in range(steps):
            self.at_ms(at + index * step_ms, advance)
        return at + steps * step_ms

    @property
    def watchdog_kicks(self):
        return self._native_header.wdog_kicks if self._native_header is not None else self._watchdog_kicks

    @watchdog_kicks.setter
    def watchdog_kicks(self, value):
        if self._native_header is not None:
            self._native_header.wdog_kicks = value
        else:
            self._watchdog_kicks = value

    @property
    def watchdog_running(self):
        return bool(self._native_header.wdog_running) if self._native_header is not None else self._watchdog_running

    @watchdog_running.setter
    def watchdog_running(self, value):
        if self._native_header is not None:
            self._native_header.wdog_running = 1 if value else 0
        else:
            self._watchdog_running = bool(value)

    @property
    def exception_depth(self):
        return self._native_header.exception_depth if self._native_header is not None else self._exception_depth

    @exception_depth.setter
    def exception_depth(self, value):
        if self._native_header is not None:
            self._native_header.exception_depth = value
        else:
            self._exception_depth = value

    @property
    def pending_return(self):
        return bool(self._native_header.pending_return) if self._native_header is not None else self._pending_return

    @pending_return.setter
    def pending_return(self, value):
        if self._native_header is not None:
            self._native_header.pending_return = 1 if value else 0
        else:
            self._pending_return = bool(value)

    @property
    def halting(self):
        return bool(self._native_header.halting) if self._native_header is not None else self._halting

    @halting.setter
    def halting(self, value):
        if self._native_header is not None:
            self._native_header.halting = 1 if value else 0
        else:
            self._halting = bool(value)

    @property
    def parked(self):
        if self._native_header is not None:
            val = self._native_header.parked
            return val if val else None
        return self._parked

    @parked.setter
    def parked(self, value):
        if self._native_header is not None:
            self._native_header.parked = value or 0
        else:
            self._parked = value

    @property
    def interrupted_parked(self):
        if self._native_header is not None:
            val = self._native_header.interrupted_parked
            return val if val else None
        return self._interrupted_parked

    @interrupted_parked.setter
    def interrupted_parked(self, value):
        if self._native_header is not None:
            self._native_header.interrupted_parked = value or 0
        else:
            self._interrupted_parked = value

    @property
    def entered(self):
        if self._native_header is not None:
            val = self._native_header.entered
            return val if val else None
        return self._entered

    @entered.setter
    def entered(self, value):
        if self._native_header is not None:
            self._native_header.entered = value or 0
        else:
            self._entered = value

    @property
    def resumed(self):
        if self._native_header is not None:
            val = self._native_header.resumed
            return val if val else None
        return self._resumed

    @resumed.setter
    def resumed(self, value):
        if self._native_header is not None:
            self._native_header.resumed = value or 0
        else:
            self._resumed = value

    @property
    def unknown_mmio(self):
        if self._native_generic_pages:
            lib = self._native_lib
            buf = (ctypes.c_uint32 * 1024)()
            for gp in self._native_generic_pages.values():
                count = lib.emu_generic_page_drain_touched(gp, buf, 1024)
                for index in range(count):
                    self._unknown_mmio.add(buf[index])
        return self._unknown_mmio

    def core1_ram_ptr(self):
        if self._native is not None:
            return self._native_lib.emu_core0_core1_ram(self._native)
        return None

    def core1_shared_ram_ptr(self):
        ptr = self.core1_ram_ptr()
        return ptr + CORE1_SHARED_OFFSET if ptr else None

    def cycles(self):
        hdr = self._native_header
        if hdr is not None:
            return hdr.base_cycles + hdr.jump_cycles
        return self._base_cycles + self._jump_cycles

    def stamp(self):
        self.stamps += 1
        return self.stamps

    def poll_jump(self, cycles):
        systick = self.systick
        if not (systick.tick_interrupt and systick.enabled and systick.pending()):
            self.jump_cycles += cycles

    def microseconds(self):
        hdr = self._native_header
        if hdr is not None:
            since = hdr.base_cycles + hdr.jump_cycles - hdr.rate_mark_cycles
            return hdr.rate_mark_us + since * 1000000 // hdr.core_hz
        since = self._base_cycles + self._jump_cycles - self._rate_mark_cycles
        return self._rate_mark_us + since * 1000000 // self._core_hz

    def milliseconds(self):
        return self.microseconds() // 1000

    def set_core_hz(self, hz):
        self.rate_mark_us = self.microseconds()
        self.rate_mark_cycles = self.cycles()
        self.core_hz = hz
        if self._native_header is not None:
            self._native_header.pclk_hz = self.pclk_hz()
            self._native_lib.emu_core0_recompute_budget(self._native)
        self.clock_log.append((self.rate_mark_us // 1000, hz))

    def external_pin_levels(self, port):
        levels = self._gpio_input[port]
        if port == CHARGE_PORT:
            levels |= 0 if self.charge_pin_low else 1 << CHARGE_PIN
            if self.power_key_pressed_at_ms <= self.milliseconds() < self.power_key_released_at_ms:
                levels |= 1 << POWER_KEY_PIN
        if port == CARD_DETECT_PORT and not self.card_present:
            levels |= 1 << CARD_DETECT_PIN
        if port == BALANCED_PORT and self.board.has_balanced and (
                self.balanced_plugged != self.board.balanced_active_low):
            levels |= 1 << BALANCED_PIN
        if port == 0 and self.board.panel_bus == "gpio8":
            levels |= self.panel.input_levels
        return levels

    def set_gpio_input(self, port, levels):
        self._gpio_input[port] = levels
        if self._native is not None:
            self._native_lib.emu_core0_set_gpio_input(self._native, port, levels)

    def clock_changed(self):
        cru = self.cru.regs
        mode = cru.get(devices.CRU_MODE, 0)
        if not mode & 1:
            hz = CRYSTAL_HZ
        else:
            con0, con1 = cru.get(0x00, 0), cru.get(0x04, 0)
            fbdiv, postdiv1 = con0 & 0xFFF, (con0 >> 12) & 7
            refdiv, postdiv2 = con1 & 0x3F, (con1 >> 6) & 7
            if 0 in (fbdiv, postdiv1, refdiv, postdiv2):
                return
            hz = CRYSTAL_HZ // refdiv * fbdiv // postdiv1 // postdiv2
            hz //= (cru.get(devices.CRU_CLOCK_SELECT, 0) & devices.CORE_DIVIDER_MASK) + 1
        self.set_core_hz(hz)
        self.systick.restart()

    def pll_hz(self):
        cru = self.cru.regs
        con0, con1 = cru.get(0x00, 0), cru.get(0x04, 0)
        fbdiv, postdiv1 = con0 & 0xFFF, (con0 >> 12) & 7
        refdiv, postdiv2 = con1 & 0x3F, (con1 >> 6) & 7
        if 0 in (fbdiv, postdiv1, refdiv, postdiv2) or not cru.get(devices.CRU_MODE, 0) & 1:
            return CRYSTAL_HZ
        return CRYSTAL_HZ // refdiv * fbdiv // postdiv1 // postdiv2

    def pclk_hz(self):
        shift = (self.cru.regs.get(devices.CRU_PCLK_SELECT, 0) >> 8) & 3
        return self.core_hz >> shift if self.cru.regs.get(devices.CRU_MODE, 0) & 1 else CRYSTAL_HZ

    def map_device(self, device, base, size):
        direct.map_device(self.uc, base, size, device)

    def _on_native_gpio_write(self, port, offset, value):
        try:
            self.gpio[port].write_word(offset, value)
        except BaseException as error:
            direct.callback_failed(self.uc, error)

    def _on_native_grf_write(self, offset, value):
        try:
            self.grf.write_word(offset, value)
        except BaseException as error:
            direct.callback_failed(self.uc, error)

    def _address_reached(self, where):
        header = self._native_header
        try:
            for entry in self.entries[where]:
                entry()
                if header.halting:
                    break
        except BaseException as error:
            direct.callback_failed(self.uc, error)

    def _byte_changed(self, address, value):
        try:
            for callback in self.byte_callbacks[address]:
                callback(value)
        except BaseException as error:
            direct.callback_failed(self.uc, error)

    def _mark_native_python_exit(self):
        if self._native_header is not None:
            self._native_header.python_exit = 1

    def pace_storage(self):
        """Enable the common wire-paced FIFO model before starting a storage workload."""
        for controller in (self.sd_controller, self.emmc_controller):
            controller.paced = True
        if self._native_header is not None:
            self._native_header.storage_slice = STORAGE_SLICE_INSTRUCTIONS

    def _map_native_mmc(self, controller, base):
        lib = self._native_lib
        mmc_ptr = [None]

        def sync_state():
            ptr = mmc_ptr[0]
            if ptr is not None:
                lib.emu_mmc_sync(ptr, controller.busy_until,
                                 controller.regs.get(devices.MMC_RINTSTS, 0))

        def slow_read(offset, size):
            try:
                value = controller.read(offset, size)
                controller.lend()
                return value
            except BaseException as error:
                direct.callback_failed(self.uc, error)
                return 0

        def on_write(offset, size, value):
            try:
                controller.write(offset, size, value)
                ptr = mmc_ptr[0]
                if ptr is not None and not controller.paced:
                    if ((offset == devices.MMC_CTRL and value & 0x2) or
                            (offset == devices.MMC_CMD and value & devices.CMD_START and
                             not value & devices.CMD_UPDATE_CLOCK_ONLY and (value & 0x3F) in (0, 12))):
                        lib.emu_mmc_clear_fifo(ptr)
                    if controller.read_queue:
                        words = array.array("I", controller.read_queue)
                        controller.read_queue.clear()
                        buf = (ctypes.c_uint32 * len(words)).from_buffer(words)
                        lib.emu_mmc_load_fifo(ptr, buf, len(words))
                    lib.emu_mmc_sync(ptr, controller.busy_until,
                                     controller.regs.get(devices.MMC_RINTSTS, 0))
                controller.lend()
            except BaseException as error:
                direct.callback_failed(self.uc, error)

        rcb = native_accel.MMC_READ_CB(slow_read)
        wcb = native_accel.MMC_WRITE_CB(on_write)
        ptr = lib.emu_mmc_map(self._native, base, rcb, wcb)
        if not ptr:
            self.map_device(controller, base, PAGE)
            return
        mmc_ptr[0] = ptr
        controller.attach(lib, ptr)
        self.uc._native_engine.mmcs[base] = ptr
        self.uc._native_engine.mmio.add((base, base + PAGE))
        self._native_mmcs.append((ptr, rcb, wcb))
        orig_reset = controller.hard_reset

        def wrapped_reset():
            orig_reset()
            lib.emu_mmc_clear_fifo(ptr)
            sync_state()

        inject = controller.inject_fifo_read_error

        def inject_error(words, status):
            inject(words, status)
            lib.emu_mmc_inject_fifo_read_error(ptr, words, status)

        controller.hard_reset = wrapped_reset
        controller.inject_fifo_read_error = inject_error

    def build_memory(self):
        self.gpio = [devices.Gpio(self, port) for port in range(3)]
        self.cru = devices.Cru(self)
        self.usb = devices.UsbCore(self)
        self.pmu = devices.Pmu(self)
        self.vop = devices.Vop(self)
        self.dmac = devices.Dmac(self)
        from .emmc import DwMmc
        from .native_storage import LeasedDwMmc
        controller = DwMmc if self._native_lib is None else LeasedDwMmc
        self.watchdog = devices.Watchdog(self)
        self.emmc_controller = controller(self, self.card, clock_shift=8)
        self.sd_controller = controller(self, None)
        self.grf = devices.Grf(self)
        self.rtc_bus = devices.RtcBus(self)
        from .bluetooth import UART_BASE, BluetoothModule
        self.bluetooth = BluetoothModule(self)
        if self._native_lib is not None:
            self._gpio_cb = native_accel.GPIO_WRITE_CB(self._on_native_gpio_write)
            self._grf_cb = native_accel.GRF_WRITE_CB(self._on_native_grf_write)
            native = self._native_lib.emu_core0_create(self.uc._uch, self._gpio_cb, self._grf_cb)
            if native:
                if any(m.number == make_image.BLUETOOTH_MODULE_NUMBER for m in self.modules):
                    self.uc.mem_protect(make_image.BLUETOOTH_MODULE_BASE,
                                        make_image.BLUETOOTH_MODULE_CAPACITY, UC_PROT_ALL)
                engine = native_accel.NativeEngine(self.uc, self._native_lib, "core0", native)
                engine.mmio.update((base, last + 1) for base, last, _ in self.uc.mem_regions()
                                   if base >= PERIPHERAL_FIRST)
                self._native_generic_pages = engine.pages
                self._native = native
                self._native_header = self._native_lib.emu_core0_header(native).contents
                self._address_cb = native_accel.ADDRESS_CB(self._address_reached)
                self._native_lib.emu_core0_on_address(native, self._address_cb)
                self._byte_cb = native_accel.BYTE_CB(self._byte_changed)
                self._native_lib.emu_core0_on_byte(native, self._byte_cb)
                self.uc._native_python_exit = self._mark_native_python_exit
                ram_ptr = self._native_lib.emu_core0_ram(native)
                core1_ptr = self._native_lib.emu_core0_core1_ram(native)
                self._ram_addr = ram_ptr
                self._core1_ram_addr = core1_ptr
                self._ram_view = memoryview(
                    (ctypes.c_uint8 * RAM_SIZE).from_address(ram_ptr)).cast("B")
                self._core1_ram_view = memoryview(
                    (ctypes.c_uint8 * CORE1_RAM_SIZE).from_address(core1_ptr)).cast("B")
                self.balanced_plugged = self._balanced_plugged
                self.panel.attach_native(self._native_lib,
                                         self._native_lib.emu_core0_panel(native))
        self.systick = devices.NativeSystick(self) if self._native is not None else devices.Systick(self)
        if self._native is None:
            self.uc.mem_map(RAM_BASE, RAM_SIZE)
            self.uc.mem_map(CORE1_RAM_BASE, CORE1_RAM_SIZE)
        self.uc.mem_map(TRAMPOLINE, PAGE)
        self.uc.mem_write(TRAMPOLINE, b"\x00\xbf" * (PAGE // 2))
        self.uc.mem_write(STUB_RETURN, RETURN_INSTRUCTION)
        if self._native is not None:
            self._map_native_mmc(self.emmc_controller, 0x60030000)
            self._map_native_mmc(self.sd_controller, 0x60020000)
            mapping = [
                (self.pmu, 0x50020000, PAGE), (self.cru, 0x40180000, PAGE),
                (devices.Pwm(self), 0x400F0000, PAGE),
                (self.usb, 0x60080000, 0x10000),
                (self.rtc_bus, 0x40050000, PAGE),
                (self.bluetooth, UART_BASE, PAGE),
            ]
        else:
            mapping = [
                (self.gpio[0], 0x40160000, PAGE), (self.gpio[1], 0x40170000, PAGE),
                (self.gpio[2], 0x50030000, PAGE), (self.grf, 0x50010000, PAGE),
                (self.pmu, 0x50020000, PAGE), (self.cru, 0x40180000, PAGE),
                (devices.Pwm(self), 0x400F0000, PAGE), (devices.SarAdc(self), 0x400D0000, PAGE),
                (self.watchdog, 0x40120000, PAGE), (self.systick, 0xE000E000, PAGE),
                (self.vop, 0x60070000, PAGE), (self.dmac, 0x60000000, PAGE),
                (self.usb, 0x60080000, 0x10000), (self.emmc_controller, 0x60030000, PAGE),
                (self.sd_controller, 0x60020000, PAGE), (self.rtc_bus, 0x40050000, PAGE),
                (self.bluetooth, UART_BASE, PAGE),
            ]
        for device, base, size in mapping:
            self.map_device(device, base, size)

    def load_firmware(self):
        image = self.image
        rows = make_image.split_image(image).rows
        base, offset = make_image.CODE_BASE, 0x200
        for first in range(0, len(rows) - 1, 2):
            code_load, code_exec, code_len, data_load = rows[first]
            data_exec, data_len, bss_exec, bss_len = rows[first + 1]
            if not any(rows[first]) and not any(rows[first + 1]):
                break
            if code_len:
                start = code_load - base + offset
                self.uc.mem_write(code_exec, image[start:start + code_len])
            if bss_len:
                self.uc.mem_write(bss_exec, bytes(bss_len))
            if data_len:
                start = data_load - base + offset
                self.uc.mem_write(data_exec, image[start:start + data_len])
        self.check_elf_matches()
        stack, reset = struct.unpack("<II", self.read_memory(make_image.DATA_BASE, 8))
        self.uc.reg_write(UC_ARM_REG_SP, stack)
        self.entry = reset & ~1

    def check_elf_matches(self):
        code = make_image.elf_sections(Path(self.elf_path).read_bytes())[".code"].content
        loaded = self.read_memory(make_image.CODE_BASE, len(code))
        if loaded != code:
            raise ValueError("the ELF does not belong to the image")

    def unmapped(self, uc, access, address, size, value, user):
        page = address & ~(PAGE - 1)
        if PERIPHERAL_FIRST <= address < PERIPHERAL_LAST and page not in self.generic_pages:
            if self._native is not None:
                gp = self._native_lib.emu_generic_page_map(self.uc._uch, page)
                if gp:
                    self._native_generic_pages[page] = gp
                    self.generic_pages[page] = gp
                    return True
            self.generic_pages[page] = devices.GenericPage(self, page)
            self.map_device(self.generic_pages[page], page, PAGE)
            return True
        self.faults.append((self.cycles(), "unmapped access", address, self.current_pc()))
        return False

    def install_hooks(self):
        # Unicorn sends every store to an address one of these hooks covers through its slow helper,
        # so leave out the RAM.
        for first, last in ((0, CORE1_RAM_BASE - 1), (CORE1_RAM_BASE + CORE1_RAM_SIZE, RAM_BASE - 1),
                            (RAM_BASE + RAM_SIZE, 0xFFFFFFFF)):
            self.uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED
                             | UC_HOOK_MEM_FETCH_UNMAPPED, self.unmapped, None, first, last)
        if self._native is None:
            self.add_address_hook(TRAMPOLINE, self.exception_return)
        self.hook_symbol("hal_system_set_usb_answer", self.override_usb_answer,
                         optional="hal_system_set_usb_answer" in self.optional_hooks)
        self._hook_overlay_flush()

    def _hook_overlay_flush(self):
        address = self.symbols.get("board_overlay_load")
        if address is None:
            return
        start = address & ~1
        body = self.read_memory(start, 256)
        isb = body.find(b"\xbf\xf3\x6f\x8f")
        target = start + isb + 4 if isb >= 0 else start
        self.add_address_hook(target, self._flush_overlay_cache)

    def _flush_overlay_cache(self):
        base = make_image.EXTENSION2_MODULE_BASE
        end = make_image.OVERLAY_BASE + make_image.OVERLAY_CAPACITY
        self.uc.ctl_remove_cache(base, end)

    def override_usb_answer(self):
        """Stand in for the owner's When plugged in setting; None keeps the firmware's own."""
        if self.usb_answer is not None:
            self.uc.reg_write(UC_ARM_REG_R0, self.usb_answer)

    def watch_failures(self):
        for name in FAILURE_SYMBOLS:
            self.hook_symbol(name, self.failure_hook(name))

    def _rest_idle_poll(self):
        if self._native_header is not None:
            self._native_header.rest_pending = 1
        self.uc.emu_stop()

    def rest_at_idle_polls(self):
        for name in IDLE_POLL_SYMBOLS:
            self.hook_symbol(name, self._rest_idle_poll)

    def failure_hook(self, name):
        def failed():
            self.panics.append(name)
            self.stop("firmware reached " + name)

        return failed

    def add_address_hook(self, address, callback):
        callbacks = self.entries.get(address)
        if callbacks is not None:
            callbacks.append(callback)
            return
        callbacks = self.entries[address] = [callback]
        if self._native is not None and self._native_lib.emu_core0_watch(self._native, address):
            return
        hdr = self._native_header

        def hook(uc, where, size, user):
            if hdr is not None:
                if hdr.budget_hit:
                    return
                if hdr.resumed == where:
                    hdr.resumed = 0
                    return
                hdr.entered = where
                for entry in callbacks:
                    entry()
                    if hdr.halting:
                        break
                return
            if self._resumed == where:
                self._resumed = None
                return
            self._entered = where
            for entry in callbacks:
                entry()
                if self._halting:
                    break

        direct.hook_add(self.uc, UC_HOOK_BLOCK, hook, None, address, address)
        self.uc.ctl_remove_cache(address, address + 2)

    def on_byte_change(self, address, callback):
        """Call `callback` with the new value when the firmware changes a byte of its RAM.

        This costs nothing between changes. With any memory hook installed Unicorn runs every load
        and store through its slow helpers.
        """
        if address in self.byte_callbacks:
            self.byte_callbacks[address].append(callback)
        elif self._native is not None and self._native_lib.emu_core0_watch_byte(self._native, address):
            self.byte_callbacks[address] = [callback]
        else:
            direct.hook_add(self.uc, UC_HOOK_MEM_WRITE,
                            lambda uc, access, where, size, value, user: callback(value & 0xFF),
                            None, address, address)

    def hook_symbol(self, name, callback, optional=False):
        if name in self.symbols:
            self.add_address_hook(self.symbols[name], callback)
            return
        overlays = [item for item in self.overlays if name in item.symbols]
        if not overlays and not optional:
            raise KeyError(f"{name} is not in the image: mark it CORE_SEAM so the emulator can reach it")
        for overlay in overlays:
            address = overlay.symbols[name]
            self.add_address_hook(address, self.while_loaded(overlay, address, callback))

    def while_loaded(self, overlay, address, callback):
        """Call back only while `overlay` is what runs at `address`.

        The USB loop reaches its hooks 100,000 times a second. The header carries the checksum of the
        whole overlay, and a module loaded over part of the window changes the function's own bytes,
        so these two compares answer what `loaded` answers from all 64 KB.
        """
        start = overlay.base - RAM_BASE
        if self._ram_view is None or start < 0 or start + len(overlay.stored) > RAM_SIZE:
            return lambda: callback() if overlay.loaded(self) else None
        header, header_end = overlay.header, start + len(overlay.header)
        first = address - RAM_BASE
        code = overlay.stored[address - overlay.base:][:HOOKED_CODE_BYTES]
        last = first + len(code)

        def called():
            ram = self._ram_view
            if ram[first:last] == code and ram[start:header_end] == header:
                callback()

        return called

    def stub_symbol(self, name, handler):
        hdr = self._native_header
        write_reg = self.write_register

        def replaced():
            if hdr is not None:
                hdr.pending_insns = 0
            result = handler(self)
            if result is not None:
                write_reg(UC_ARM_REG_R0, result & 0xFFFFFFFF)
            write_reg(UC_ARM_REG_PC, STUB_RETURN | 1)

        self.hook_symbol(name, replaced)

    def skip_at(self, address, size=2):
        hdr = self._native_header
        write_reg = self.write_register

        def skipped():
            if hdr is not None:
                hdr.pending_insns = 0
            write_reg(UC_ARM_REG_PC, (address + size) | 1)

        self.add_address_hook(address, skipped)

    def current_pc(self):
        return self.read_register(UC_ARM_REG_PC)

    def reg(self, register):
        return self.read_register(register)

    def read_memory(self, address, length):
        ram_addr = self._ram_addr
        if ram_addr:
            if RAM_BASE <= address and address + length <= RAM_BASE + RAM_SIZE:
                return ctypes.string_at(ram_addr + (address - RAM_BASE), length)
            if CORE1_RAM_BASE <= address and address + length <= CORE1_RAM_BASE + CORE1_RAM_SIZE:
                return ctypes.string_at(self._core1_ram_addr + (address - CORE1_RAM_BASE), length)
        return bytes(self.uc.mem_read(address, length))

    def read_cstring(self, address):
        data = b""
        while True:
            byte = self.read_memory(address + len(data), 1)
            if byte == b"\x00" or len(data) > 256:
                return data
            data += byte

    def debug_probes(self):
        if self._debug_probes is not None:
            return self._debug_probes
        address = self.symbols.get("board_debug_probes")
        if address is None:
            raise KeyError("board_debug_probes is not in the image (requires developer build)")
        raw = self.read_memory(address, DEBUG_PROBES_STRUCT.size)
        probes = DebugProbes(*DEBUG_PROBES_STRUCT.unpack(raw))
        if probes.magic != DEBUG_PROBES_MAGIC:
            raise ValueError(f"bad board_debug_probes magic {probes.magic:#010x}")
        if probes.version != DEBUG_PROBES_VERSION:
            raise ValueError(f"unsupported board_debug_probes version {probes.version}")
        if probes.size < DEBUG_PROBES_STRUCT.size:
            raise ValueError(f"truncated board_debug_probes size {probes.size}")
        self._debug_probes = probes
        return probes

    def stop(self, reason):
        self.stop_reason = reason
        self.halting = True
        if self._native_header is not None:
            self._native_header.python_exit = 1
        self.uc.emu_stop()

    def continue_past_stop(self):
        """Let the next run go on from a function whose hook stopped the last one on entry."""
        self.parked = self.uc.reg_read(UC_ARM_REG_PC)

    def system_reset_requested(self):
        self.reset_requested = self.cycles()
        self.stop("system reset requested")

    def host_ejects(self):
        """The host stays plugged in and ejects every drive, where it otherwise unplugs.

        No SCSI traffic is emulated, so the eject is given as the answer of `msc_finished`,
        the question the session asks on every pass.
        """
        self.host_stays = True
        self.stub_symbol("msc_finished", lambda machine: int(machine.host_ejected))

    def cable_bit(self):
        """What the firmware reads as the cable: on the player the bit stops reporting once
        the firmware has powered USB down, with the cable still in."""
        return self.vbus and not self.cable_bit_dead

    def usb_powered_down(self):
        if self.cable_bit_dies_with_usb:
            self.cable_bit_dead = True

    def host_leaves(self):
        if self.host_stays:
            self.host_ejected = True
            self.usb_log.append((self.milliseconds(), "host ejects"))
        else:
            self.vbus = False
            self.usb_log.append((self.milliseconds(), "cable pulled"))

    def usb_reset_acknowledged(self):
        self.usb_reset_ack = True
        self.usb_log.append((self.milliseconds(), "bus reset acknowledged"))
        self.at_ms(self.milliseconds() + HOST_GONE_MS, self.host_leaves)

    def host_answers(self):
        return self.vbus and not self.host_absent

    def usb_connected(self):
        self.usb_connect_count += 1
        self.usb_pulled_up = True
        self.host_ejected = False
        self.usb_log.append((self.milliseconds(), "pull-up on" + (", host resets the bus"
                                                                  if self.host_answers() else "")))
        if self.host_answers():
            self.usb.raise_reset()

    def host_arrives(self):
        """A host takes the place of a charger on a cable that is already in."""
        self.host_absent = False
        if self.usb_pulled_up and self.vbus:
            self.usb_log.append((self.milliseconds(), "host arrives and resets the bus"))
            self.usb.raise_reset()

    def usb_disconnected(self):
        self.usb_pulled_up = False
        self.usb_log.append((self.milliseconds(), "soft disconnect"))
        self.register_log.append(("usb", "soft disconnect", 0))

    def _sync_scheduled(self):
        if self._native_header is not None:
            if self.scheduled:
                self._native_header.has_sched = 1
                self._native_header.next_sched_ms = min(item[0] for item in self.scheduled)
            else:
                self._native_header.has_sched = 0
            self._native_lib.emu_core0_recompute_budget(self._native)

    def at_ms(self, milliseconds, action):
        self.scheduled.append((milliseconds, action))
        self._sync_scheduled()

    def run_scheduled(self):
        now = self.milliseconds()
        due = [item for item in self.scheduled if item[0] <= now]
        for item in due:
            self.scheduled.remove(item)
            item[1]()
        self._sync_scheduled()

    def stop_at(self, name):
        def reached():
            self.reached[name] = self.reached.get(name, 0) + 1
            self.stop("reached " + name)

        self.hook_symbol(name, reached)

    def hold_power(self, from_ms, hold_ms):
        self.power_key_pressed_at_ms = from_ms
        self.power_key_released_at_ms = from_ms + hold_ms

    def press_key(self, adc_value, delay_ms=20, hold_ms=300):
        start = self.milliseconds() + delay_ms
        self.at_ms(start, lambda: setattr(self, "adc_key_value", adc_value))
        self.at_ms(start + hold_ms, lambda: setattr(self, "adc_key_value", ADC_NO_KEY))

    def press_ladder(self, steps, delay_ms=20):
        """Hold ladder readings back to back, as one hand moving between keys, then let go."""
        at = self.milliseconds() + delay_ms
        for adc_value, hold_ms in steps:
            self.at_ms(at, lambda value=adc_value: setattr(self, "adc_key_value", value))
            at += hold_ms
        self.at_ms(at, lambda: setattr(self, "adc_key_value", ADC_NO_KEY))
        return at

    def answer_waits_for_key(self, presses):
        def waiting():
            self.reached["board_wait_for_key"] = self.reached.get("board_wait_for_key", 0) + 1
            if self.reached["board_wait_for_key"] > presses:
                self.stop("reached board_wait_for_key")
            elif self.board.has_wheel:
                self.press_neo_select()
            else:
                self.press_key(PLAY_KEY_ADC)

        self.hook_symbol("board_wait_for_key", waiting)

    def answer_usb_prompt(self, keys, times=1):
        """Press `keys` (ADC values) each time the plug-in prompt opens, up to `times` times."""
        def asked():
            self.reached["app_ask_usb_mode"] = self.reached.get("app_ask_usb_mode", 0) + 1
            if self.reached["app_ask_usb_mode"] > times:
                return
            for index, value in enumerate(keys):
                self.press_key(value, PROMPT_KEY_GAP_MS * (index + 1), PROMPT_KEY_HOLD_MS)

        self.hook_symbol("app_ask_usb_mode", asked)

    def trace(self, name):
        stamps = self.traces.setdefault(name, [])
        self.hook_symbol(name, lambda: stamps.append(self.milliseconds()))
        return stamps

    def note(self, name, optional=False):
        def reached():
            self.reached[name] = self.reached.get(name, 0) + 1

        self.hook_symbol(name, reached, optional=optional)

    def names_at(self, address):
        for overlay in self.overlays:
            if overlay.base <= address < overlay.base + len(overlay.stored) and overlay.loaded(self):
                return overlay.names
        return self.names

    def count_window_code(self, first=make_image.OVERLAY_BASE,
                          capacity=make_image.OVERLAY_CAPACITY):
        counter = [0]

        def hook(uc, where, size, user):
            counter[0] += 1

        direct.hook_add(self.uc, UC_HOOK_CODE, hook, None, first, first + capacity - 1)
        self.uc.ctl_remove_cache(first, first + capacity)
        return counter

    def collect_notices(self):
        notices = []

        def shown():
            title = self.read_cstring(self.reg(UC_ARM_REG_R0)).decode("utf-8", "replace")
            message = self.read_cstring(self.reg(UC_ARM_REG_R1)).decode("utf-8", "replace")
            notices.append((title, message))

        self.hook_symbol("app_show_notice", shown)
        self.hook_symbol("app_show_progress", shown, optional=True)
        return notices

    def symbol_at(self, address):
        best = None
        for candidate, name in self.names_at(address).items():
            if candidate <= address and (best is None or candidate > best[0]):
                best = (candidate, name)
        return "%s+%#x" % (best[1], address - best[0]) if best else "?"

    def interrupt_due(self):
        systick = self.systick
        return (systick.tick_interrupt and systick.enabled and systick.pending()
                and not self.read_register(UC_ARM_REG_PRIMASK) and self.exception_depth == 0)

    def enter_systick(self):
        vtor = self.systick.vtor
        handler = struct.unpack("<I", self.read_memory(vtor + 4 * SYSTICK_VECTOR_INDEX, 4))[0]
        sp = self.uc.reg_read(UC_ARM_REG_MSP) - 32
        pc = self.uc.reg_read(UC_ARM_REG_PC)
        frame = [self.uc.reg_read(register) for register in CORE_REGISTERS]
        frame += [pc | 1, self.uc.reg_read(UC_ARM_REG_XPSR)]
        self.uc.mem_write(sp, struct.pack("<8I", *frame))
        self.uc.reg_write(UC_ARM_REG_MSP, sp)
        self.uc.reg_write(UC_ARM_REG_LR, TRAMPOLINE | 1)
        self.uc.reg_write(UC_ARM_REG_PC, handler & ~1)
        self.systick.acknowledge()
        self.exception_depth = 1
        self.interrupted_parked = self.parked
        self.parked = None

    def exception_return(self):
        self.pending_return = True
        self.halting = True
        self.uc.emu_stop()

    def finish_exception(self):
        sp = self.uc.reg_read(UC_ARM_REG_MSP)
        frame = struct.unpack("<8I", self.read_memory(sp, 32))
        for register, value in zip(CORE_REGISTERS, frame[:6]):
            self.uc.reg_write(register, value)
        self.uc.reg_write(UC_ARM_REG_MSP, sp + 32)
        self.uc.reg_write(UC_ARM_REG_XPSR, frame[7])
        self.uc.reg_write(UC_ARM_REG_PC, frame[6] & ~1)
        self.exception_depth = 0
        self.pending_return = False
        self.parked = self.interrupted_parked
        self.interrupted_parked = None

    def idle_until_interrupt(self):
        systick = self.systick
        if systick.enabled and systick.tick_interrupt and systick.reload:
            if systick.pending():
                return
            period = systick.reload + 1
            remaining = period - (systick.elapsed() + 1) % period
            self.base_cycles += remaining
        else:
            self.base_cycles += self.core_hz // 1000

    def _run_native(self, until_ms, until, max_instructions):
        self.stop_reason = None
        executed = 0
        if not self.started:
            self.uc.reg_write(UC_ARM_REG_PC, self.entry)
            self.started = True
        step_limit = 20000 if until is not None else 0
        if step_limit and self.sd_controller.paced:
            step_limit = STORAGE_SLICE_INSTRUCTIONS
        has_until_ms = 1 if until_ms is not None else 0
        target_ms = int(until_ms) if until_ms is not None else 0
        lib, native, hdr = self._native_lib, self._native, self._native_header
        self._sync_scheduled()
        first = True
        rc = 0
        while self.stop_reason is None:
            if self.scheduled and (first or rc == native_accel.EXIT_SCHEDULED):
                self.run_scheduled()
            if first:
                if hdr.pending_return:
                    self.finish_exception()
                if hdr.exception_depth == 0 and self.interrupt_due():
                    self.enter_systick()
                first = False
            if (until_ms is not None and rc != native_accel.EXIT_STEP_LIMIT and
                    self.milliseconds() >= until_ms):
                self.stop_reason = "time limit"
                break
            if until is not None and until():
                self.stop_reason = "condition met"
                break
            if max_instructions is not None and executed >= max_instructions:
                self.stop_reason = "instruction limit"
                break
            rem_max = max(1, max_instructions - executed) if max_instructions is not None else 0
            rc = lib.emu_core0_run(native, target_ms, has_until_ms, step_limit, rem_max)
            executed += hdr.slice_insns
            if self.uc._hook_exception is not None:
                error = self.uc._hook_exception
                self.uc._hook_exception = None
                raise error
            if rc == native_accel.EXIT_UC_ERROR:
                error = UcError(hdr.last_err)
                self.faults.append((self.cycles(), str(error), 0, self.current_pc()))
                self.stop_reason = "fault: %s at %s" % (error, self.symbol_at(self.current_pc()))
                break
            if rc == native_accel.EXIT_RESET:
                hdr.reset_requested_flag = 0
                self.reset_requested = hdr.reset_cycle
                self.stop("system reset requested")
                break
            if rc == native_accel.EXIT_WATCHDOG:
                self.watchdog_resets += 1
                self.stop("watchdog reset")
                break
            if self.faults and self.stop_reason is None:
                self.stop_reason = "fault: %s" % (self.faults[-1],)
                break
            if rc == native_accel.EXIT_TIME_LIMIT:
                self.stop_reason = "time limit"
                break
            if rc == native_accel.EXIT_INSN_LIMIT:
                self.stop_reason = "instruction limit"
                break
        return self.stop_reason

    def run(self, until_ms=None, until=None, max_instructions=None):
        if self._native is not None and "step_slice" not in self.__dict__:
            return self._run_native(until_ms, until, max_instructions)
        self.stop_reason = None
        executed = 0
        while self.stop_reason is None:
            self.run_scheduled()
            if self.pending_return:
                self.finish_exception()
            if self.exception_depth == 0 and self.interrupt_due():
                self.enter_systick()
            if until_ms is not None and self.milliseconds() >= until_ms:
                self.stop_reason = "time limit"
                break
            if until is not None and until():
                self.stop_reason = "condition met"
                break
            if max_instructions is not None and executed >= max_instructions:
                self.stop_reason = "instruction limit"
                break
            self.step_slice()
            executed += self.slice_insns
            if self.watchdog.expired():
                self.watchdog_resets += 1
                self.stop("watchdog reset")
        return self.stop_reason

    started = False
    extra_cycles_percent = 0

    def price_instructions(self, cycles):
        """Charge core 0 `cycles` for every instruction instead of one."""
        self.extra_cycles_percent = round((cycles - 1) * 100)
        if self._native_header is not None:
            self._native_header.extra_cycles_percent = self.extra_cycles_percent

    def next_slice_length(self):
        systick = self.systick
        waiting = systick.tick_interrupt and systick.enabled and systick.pending()
        if waiting and self.exception_depth == 0:
            return MASKED_SLICE_INSTRUCTIONS
        return STORAGE_SLICE_INSTRUCTIONS if self.sd_controller.paced else SLICE_INSTRUCTIONS

    def _count_instruction(self, uc, where, size, user):
        self._base_cycles += 1
        self._slice_insns += 1

    def _select_clock(self):
        """Count each instruction as it runs once storage is paced, as the native core does."""
        if self.sd_controller.paced and self._clock_hook is None:
            self._clock_hook = direct.hook_add(self.uc, UC_HOOK_CODE, self._count_instruction)
            self.uc.ctl_flush_tb()

    def step_slice(self):
        if not self.started:
            self.uc.reg_write(UC_ARM_REG_PC, self.entry)
            self.started = True
        count = self.next_slice_length()
        if self._native is not None:
            rc = self._native_lib.emu_core0_step_once(self._native, count)
            if self.uc._hook_exception is not None:
                error = self.uc._hook_exception
                self.uc._hook_exception = None
                raise error
            if rc == native_accel.EXIT_UC_ERROR:
                error = UcError(self._native_header.last_err)
                self.faults.append((self.cycles(), str(error), 0, self.current_pc()))
                self.stop_reason = "fault: %s at %s" % (error, self.symbol_at(self.current_pc()))
                return
            if rc == native_accel.EXIT_RESET:
                self._native_header.reset_requested_flag = 0
                self.reset_requested = self._native_header.reset_cycle
                self.stop("system reset requested")
                return
            if self.faults and self.stop_reason is None:
                self.stop_reason = "fault: %s" % (self.faults[-1],)
            return
        start = self.read_register(UC_ARM_REG_PC)
        self.resumed = self.parked if self.parked == start else None
        self.parked = None
        self.entered = None
        self.halting = False
        self._slice_insns = 0
        self._select_clock()
        try:
            self.uc.emu_start(start | 1, 0xFFFFFFFE, count=count)
        except UcError as error:
            self.faults.append((self.cycles(), str(error), 0, self.current_pc()))
            self.stop_reason = "fault: %s at %s" % (error, self.symbol_at(self.current_pc()))
            return
        if self._clock_hook is None:
            self.base_cycles += count
            self.jump_cycles += count * self.extra_cycles_percent // 100
            self._slice_insns = count
        if self.entered is not None and not self.halting:
            if self.read_register(UC_ARM_REG_PC) == self.entered:
                self.parked = self.entered
        if self.faults and self.stop_reason is None:
            self.stop_reason = "fault: %s" % (self.faults[-1],)
