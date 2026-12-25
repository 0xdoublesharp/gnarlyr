import array
import ctypes
import struct
import sys

from . import native_accel

CASET = 0x2A
RASET = 0x2B
RAMWR = 0x2C
WIDTH = 480
HEIGHT = 222
FIRST_VISIBLE_ROW = 49
MINI_WIDTH = 320
MINI_HEIGHT = 170
MINI_VISIBLE_OFFSET = 35
MINI_PANEL_ID_A = 0x00E80000
MINI_PANEL_ID_B = 0x00850000
MINI_DATA_SHIFT = 16
MINI_DATA = 0xFF << MINI_DATA_SHIFT
MINI_RD = 1 << 12
MINI_CS = 1 << 15
MINI_WR = 1 << 24
MINI_DC = 1 << 25
MINI_PANEL_PINS = MINI_DATA | MINI_RD | MINI_CS | MINI_WR | MINI_DC
READ_ID = 0x04
MADCTL = 0x36
LANDSCAPE_BIT = 0x20


class Window:
    def __init__(self, columns, rows, cycles):
        self.columns = columns
        self.rows = rows
        self.cycles = cycles
        self.pixels = 0
        self.nonzero = 0

    @property
    def width(self):
        return self.columns[1] - self.columns[0] + 1

    @property
    def height(self):
        return self.rows[1] - self.rows[0] + 1

    @property
    def complete(self):
        return self.pixels == self.width * self.height


class Sweep:
    def __init__(self, cycles, windows, nonzero, groups):
        self.cycles = cycles
        self.windows = windows
        self.nonzero = nonzero
        self.groups = groups


class Panel:
    def __init__(self, machine, width=WIDTH, height=HEIGHT, visible_column=0,
                 visible_row=FIRST_VISIBLE_ROW):
        self.machine = machine
        self.width, self.height = width, height
        self.visible_column, self.visible_row = visible_column, visible_row
        self._native_lib = None
        self._native_ptr = None
        self._groups = []
        self._windows = []
        self._sweeps = []
        self._columns = (0, 0)
        self._rows = (0, 0)
        self._current = None
        self.window = None
        self.position = 0
        self._frame = [0] * (width * height)
        self._painted = bytearray(width * height)
        self._pixel_total = 0
        self._out_of_range = 0
        self.sweep_windows = 0
        self.sweep_nonzero = 0
        self.sweep_next_row = visible_row
        self._synced_param_len = 0
        self._frame_synced_total = -1
        self._painted_synced_total = -1
        self._window_buf = native_accel.EmuWindow()
        self._sweep_buf = native_accel.EmuSweep()

    def attach_native(self, lib, ptr):
        self._native_lib = lib
        self._native_ptr = ptr
        lib.emu_panel_configure(ptr, self.width, self.height, self.visible_column, self.visible_row)
        self._frame_synced_total = -1
        self._painted_synced_total = -1

    @property
    def current(self):
        if self._native_ptr is None:
            return self._current
        groups = self.groups
        return groups[-1] if groups else None

    @property
    def groups(self):
        if self._native_ptr is None:
            return self._groups
        lib, ptr = self._native_lib, self._native_ptr
        count = lib.emu_panel_group_count(ptr)
        param_len = lib.emu_panel_param_len(ptr)
        if count == len(self._groups) and param_len == self._synced_param_len:
            return self._groups
        params_ptr = lib.emu_panel_params_ptr(ptr)
        cmd = ctypes.c_uint8()
        offset = ctypes.c_uint32()
        plen = ctypes.c_uint32()
        if self._groups and param_len > self._synced_param_len:
            last_idx = len(self._groups) - 1
            lib.emu_panel_get_group(ptr, last_idx, ctypes.byref(cmd), ctypes.byref(offset),
                                    ctypes.byref(plen))
            existing = len(self._groups[last_idx][1])
            if plen.value > existing:
                raw = ctypes.string_at(
                    ctypes.addressof(params_ptr.contents) + offset.value + existing,
                    plen.value - existing)
                self._groups[last_idx][1].extend(raw)
        for index in range(len(self._groups), count):
            lib.emu_panel_get_group(ptr, index, ctypes.byref(cmd), ctypes.byref(offset),
                                    ctypes.byref(plen))
            if plen.value:
                raw = ctypes.string_at(ctypes.addressof(params_ptr.contents) + offset.value,
                                       plen.value)
                plist = list(raw)
            else:
                plist = []
            self._groups.append([cmd.value, plist])
        self._synced_param_len = param_len
        return self._groups

    @property
    def windows(self):
        if self._native_ptr is None:
            return self._windows
        lib, ptr = self._native_lib, self._native_ptr
        count = lib.emu_panel_window_count(ptr)
        buf = self._window_buf
        if self._windows:
            last = len(self._windows) - 1
            lib.emu_panel_get_window(ptr, last, ctypes.byref(buf))
            self._windows[last].pixels = buf.pixels
            self._windows[last].nonzero = buf.nonzero
        for index in range(len(self._windows), count):
            lib.emu_panel_get_window(ptr, index, ctypes.byref(buf))
            win = Window((buf.c0, buf.c1), (buf.r0, buf.r1), buf.cycles)
            win.pixels = buf.pixels
            win.nonzero = buf.nonzero
            self._windows.append(win)
        return self._windows

    @property
    def sweeps(self):
        if self._native_ptr is None:
            return self._sweeps
        lib, ptr = self._native_lib, self._native_ptr
        count = lib.emu_panel_sweep_count(ptr)
        if count == len(self._sweeps):
            return self._sweeps
        buf = self._sweep_buf
        for index in range(len(self._sweeps), count):
            lib.emu_panel_get_sweep(ptr, index, ctypes.byref(buf))
            self._sweeps.append(Sweep(buf.cycles, buf.windows, buf.nonzero, buf.groups))
        return self._sweeps

    def _turn(self, width):
        if width == self.width:
            return
        self.width, self.height = self.height, self.width
        self._frame = [0] * (self.width * self.height)
        self._painted = bytearray(self.width * self.height)
        self.sweep_windows = 0
        self.sweep_nonzero = 0
        self.sweep_next_row = self.visible_row

    @property
    def frame(self):
        if self._native_ptr is None:
            return self._frame
        lib, ptr = self._native_lib, self._native_ptr
        total = lib.emu_panel_pixel_total(ptr)
        self._turn(lib.emu_panel_width(ptr))
        if total != self._frame_synced_total:
            raw = ctypes.string_at(lib.emu_panel_frame_ptr(ptr), self.width * self.height * 2)
            values = array.array("H")
            values.frombytes(raw)
            self._frame = values.tolist()
            self._frame_synced_total = total
        return self._frame

    @property
    def painted(self):
        if self._native_ptr is None:
            return self._painted
        lib, ptr = self._native_lib, self._native_ptr
        total = lib.emu_panel_pixel_total(ptr)
        self._turn(lib.emu_panel_width(ptr))
        if total != self._painted_synced_total:
            raw = ctypes.string_at(lib.emu_panel_painted_ptr(ptr), self.width * self.height)
            self._painted = bytearray(raw)
            self._painted_synced_total = total
        return self._painted

    @property
    def pixel_total(self):
        if self._native_ptr is None:
            return self._pixel_total
        return self._native_lib.emu_panel_pixel_total(self._native_ptr)

    @property
    def out_of_range(self):
        if self._native_ptr is None:
            return self._out_of_range
        return self._native_lib.emu_panel_out_of_range(self._native_ptr)

    @property
    def columns(self):
        if self._native_ptr is None:
            return self._columns
        c0, c1, r0, r1 = ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32()
        self._native_lib.emu_panel_get_bounds(self._native_ptr, ctypes.byref(c0), ctypes.byref(c1),
                                              ctypes.byref(r0), ctypes.byref(r1))
        return (c0.value, c1.value)

    @property
    def rows(self):
        if self._native_ptr is None:
            return self._rows
        c0, c1, r0, r1 = ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32()
        self._native_lib.emu_panel_get_bounds(self._native_ptr, ctypes.byref(c0), ctypes.byref(c1),
                                              ctypes.byref(r0), ctypes.byref(r1))
        return (r0.value, r1.value)

    def command(self, value):
        if self._native_ptr is not None:
            self._native_lib.emu_panel_command(self._native_ptr, value & 0xFF)
            return
        self.window = None
        self._current = [value, []]
        self._groups.append(self._current)
        if value == RAMWR:
            self.window = Window(self._columns, self._rows, self.machine.cycles())
            self._windows.append(self.window)
            self.position = 0

    def parameter(self, value):
        if self._native_ptr is not None:
            self._native_lib.emu_panel_parameter(self._native_ptr, value & 0xFF)
            return
        if self.current is None:
            return
        self.current[1].append(value)
        command, params = self.current
        if command == MADCTL and len(params) == 1 and not (self.visible_column or self.visible_row):
            pick = max if value & LANDSCAPE_BIT else min
            self._turn(pick(self.width, self.height))
        if command in (CASET, RASET) and len(params) == 4:
            span = ((params[0] << 8) | params[1], (params[2] << 8) | params[3])
            if command == CASET:
                self._columns = span
            else:
                self._rows = span

    def pixel_bytes(self, data, count):
        if self._native_ptr is not None and sys.byteorder == "little":
            arr = (ctypes.c_uint16 * count).from_buffer_copy(data)
            self._native_lib.emu_panel_pixels(self._native_ptr, arr, count)
            return
        self.pixels(struct.unpack("<%dH" % count, data))

    def pixels(self, values):
        if self._native_ptr is not None:
            arr = (ctypes.c_uint16 * len(values))(*values)
            self._native_lib.emu_panel_pixels(self._native_ptr, arr, len(values))
            return
        window = self.window
        if window is None:
            return
        if window.width <= 0 or window.height <= 0:
            for value in values:
                self.pixel(value)
            return
        count = min(len(values), window.width * window.height - window.pixels)
        accepted = values[:count]
        window.pixels += count
        window.nonzero += count - accepted.count(0)
        self._pixel_total += count
        self.place_span(window, accepted)
        if window.complete:
            self.window = None
            self.track_sweep(window)

    def place_span(self, window, values):
        width, done = window.width, 0
        while done < len(values):
            row, column = divmod(self.position, width)
            length = min(len(values) - done, width - column)
            self.place_row(window.rows[0] + row - self.visible_row,
                           window.columns[0] + column - self.visible_column,
                           values[done:done + length])
            self.position += length
            done += length

    def place_row(self, y, x, values):
        first, last = max(x, 0), min(x + len(values), self.width)
        if not 0 <= y < self.height or first >= last:
            self._out_of_range += len(values)
            return
        start = y * self.width
        self._frame[start + first:start + last] = values[first - x:last - x]
        self._painted[start + first:start + last] = b"\x01" * (last - first)
        self._out_of_range += len(values) - (last - first)

    def pixel(self, value):
        if self._native_ptr is not None:
            self._native_lib.emu_panel_pixel(self._native_ptr, value & 0xFFFF)
            return
        window = self.window
        if window is None:
            return
        window.pixels += 1
        window.nonzero += 1 if value else 0
        self._pixel_total += 1
        x = window.columns[0] + self.position % window.width - self.visible_column
        y = window.rows[0] + self.position // window.width - self.visible_row
        self.position += 1
        if 0 <= x < self.width and 0 <= y < self.height:
            position = y * self.width + x
            self._frame[position] = value
            self._painted[position] = 1
        else:
            self._out_of_range += 1
        if window.complete:
            self.window = None
            self.track_sweep(window)

    def track_sweep(self, window):
        full_width = window.columns == (self.visible_column, self.visible_column + self.width - 1)
        if full_width and window.rows[0] == self.sweep_next_row:
            self.sweep_windows += 1
            self.sweep_nonzero += window.nonzero
            self.sweep_next_row = window.rows[1] + 1
        elif full_width and window.rows[0] == self.visible_row:
            self.sweep_windows = 1
            self.sweep_nonzero = window.nonzero
            self.sweep_next_row = window.rows[1] + 1
        else:
            self.sweep_windows = 0
            self.sweep_next_row = self.visible_row
            return
        if self.sweep_next_row == self.visible_row + self.height:
            self._sweeps.append(Sweep(self.machine.cycles(), self.sweep_windows, self.sweep_nonzero,
                                      len(self._groups)))
            self.sweep_windows = 0
            self.sweep_nonzero = 0
            self.sweep_next_row = self.visible_row

    def init_commands(self):
        commands = []
        for command, params in self.groups:
            commands.append((command, tuple(params)))
            if command == RAMWR:
                break
        return commands

    def painted_pixels(self):
        if self._native_ptr is not None:
            return self._native_lib.emu_panel_painted_count(self._native_ptr)
        return sum(self._painted)

    def colors(self):
        if self._native_ptr is not None:
            return self._native_lib.emu_panel_color_count(self._native_ptr)
        return len(set(self._frame))

    def lit_sweeps(self):
        if self._native_ptr is not None:
            if self._native_lib.emu_panel_lit_sweep_count(self._native_ptr) == 0:
                return []
        return [sweep for sweep in self.sweeps if sweep.nonzero > 0]


class MiniPanel(Panel):
    def __init__(self, machine, panel_id):
        super().__init__(machine)
        self.id = (MINI_PANEL_ID_A if panel_id is None else panel_id).to_bytes(4, "big")
        self._id_position = 0
        self._pixel_high = None
        self.input_levels = 0
        self._set_geometry(portrait=False)

    def attach_native(self, lib, ptr):
        super().attach_native(lib, ptr)
        lib.emu_panel_attach_bus(ptr, self.id)

    def _turn(self, width):
        if width != self.width:
            self._set_geometry(portrait=width == MINI_HEIGHT)

    def _set_geometry(self, portrait):
        self.width, self.height = ((MINI_HEIGHT, MINI_WIDTH) if portrait
                                   else (MINI_WIDTH, MINI_HEIGHT))
        self.visible_column = MINI_VISIBLE_OFFSET if portrait else 0
        self.visible_row = 0 if portrait else MINI_VISIBLE_OFFSET
        self._frame = [0] * (self.width * self.height)
        self._painted = bytearray(self.width * self.height)
        self.sweep_windows = 0
        self.sweep_nonzero = 0
        self.sweep_next_row = self.visible_row

    def write_bus(self, before, value, direction):
        if value & MINI_CS or self._native_ptr is not None:
            return
        if direction & MINI_DATA == MINI_DATA and ~before & value & MINI_WR:
            self._write_byte((value & MINI_DATA) >> MINI_DATA_SHIFT, bool(value & MINI_DC))
        elif not direction & MINI_DATA and (before ^ value) & MINI_RD:
            self._read_strobe(bool(value & MINI_RD))

    def _read_strobe(self, released):
        byte = 0
        if not released and self._current and self._current[0] == READ_ID:
            if self._id_position < len(self.id):
                byte = self.id[self._id_position]
                self._id_position += 1
        self.input_levels = byte << MINI_DATA_SHIFT
        self.machine.set_gpio_input(0, self.input_levels)

    def _write_byte(self, byte, data):
        if not data:
            self._pixel_high = None
            if byte == READ_ID:
                self._id_position = 0
            self.command(byte)
        elif self.window is not None:
            if self._pixel_high is None:
                self._pixel_high = byte
            else:
                self.pixel(self._pixel_high << 8 | byte)
                self._pixel_high = None
        elif self._current and self._current[0] != RAMWR:
            self.parameter(byte)
            if self._current[0] == MADCTL:
                portrait = not byte & LANDSCAPE_BIT
                if portrait != (self.width == MINI_HEIGHT):
                    self._set_geometry(portrait)
