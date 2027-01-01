import ctypes

from unicorn import UcError
from unicorn.arm_const import UC_ARM_REG_XPSR
from unicorn.unicorn_py3 import unicorn as binding


class RegisterReader:
    """Reads plain core registers through `uc_reg_read` with one reused buffer.

    The binding picks a register class and builds a fresh buffer on every read; the run loop
    reads the program counter and PRIMASK on every slice. Other registers go to the binding.
    """

    def __init__(self, uc):
        self.uc = uc
        self.handle = uc._uch
        self.value = ctypes.c_uint64()
        self.pointer = ctypes.byref(self.value)
        self.plain = {}

    def __call__(self, register):
        plain = self.plain.get(register)
        if plain is None:
            plain = self.plain[register] = self.uc._select_reg_class(register) is ctypes.c_uint64
        if not plain:
            return self.uc.reg_read(register)
        self.value.value = 0
        status = binding.uclib.uc_reg_read(self.handle, register, self.pointer)
        if status != binding.uc.UC_ERR_OK:
            raise UcError(status, register)
        return self.value.value


class RegisterWriter:
    def __init__(self, uc):
        self.uc = uc
        self.handle = uc._uch
        self.value = ctypes.c_uint64()
        self.pointer = ctypes.byref(self.value)

    def __call__(self, register, value):
        self.value.value = value & 0xFFFFFFFFFFFFFFFF
        status = binding.uclib.uc_reg_write(self.handle, register, self.pointer)
        if status != binding.uc.UC_ERR_OK:
            raise UcError(status, register)


def callback_failed(uc, error):
    if uc._hook_exception is None:
        uc._hook_exception = error
    stop = getattr(uc, "_native_python_exit", None)
    if stop is not None:
        stop()
    uc.emu_stop()


def map_device(uc, base, size, device):
    """Map `device` straight onto the library's MMIO callbacks.

    The binding's own `mmio_map` passes every access through two wrapper frames before the
    device sees it; registers polled in tight loops make that the largest Python cost. Errors
    are kept for `emu_start` to raise, as the binding does.
    """

    def read(handle, offset, width, user):
        try:
            return device.read(offset, width)
        except BaseException as error:
            callback_failed(uc, error)
            return 0

    def write(handle, offset, width, value, user):
        try:
            device.write(offset, width, value)
        except BaseException as error:
            callback_failed(uc, error)

    callbacks = (binding.MMIO_READ_CFUNC(read), binding.MMIO_WRITE_CFUNC(write))
    status = binding.uclib.uc_mmio_map(uc._uch, base, size, callbacks[0], 0, callbacks[1], 0)
    if status != binding.uc.UC_ERR_OK:
        raise UcError(status)
    uc._mmio_callbacks[(base, base + size)] = callbacks


CODE_HOOKS = (binding.uc.UC_HOOK_CODE, binding.uc.UC_HOOK_BLOCK)
IT_STATE = 0x0600FC00
ACCESS_HOOKS = binding.uc.UC_HOOK_MEM_READ | binding.uc.UC_HOOK_MEM_WRITE | binding.uc.UC_HOOK_MEM_FETCH


class InstructionCounter(ctypes.Structure):
    _fields_ = [("count", ctypes.c_uint64), ("active", ctypes.c_uint8)]

    def _count(self, uc, address, size, user):
        if self.active:
            self.count += 1

    def watch(self, uc, begin=1, end=0, *, lib=None):
        if begin > end:
            uc.ctl_flush_tb()
        else:
            uc.ctl_remove_cache(begin, end + 1)
        if lib is None:
            engine = getattr(uc, "_native_engine", None)
            lib = engine.lib if engine is not None else None
        if lib is None:
            return uc.hook_add(binding.uc.UC_HOOK_CODE, self._count, None, begin, end)
        function = ctypes.cast(lib.emu_count_instruction, binding.HOOK_CODE_CFUNC)
        handle = binding.uc_hook_h()
        status = binding.uclib.uc_hook_add(uc._uch, ctypes.byref(handle), binding.uc.UC_HOOK_CODE,
                                           function, ctypes.byref(self), ctypes.c_uint64(begin),
                                           ctypes.c_uint64(end))
        if status != binding.uc.UC_ERR_OK:
            raise UcError(status)
        uc._callbacks[handle.value] = (function, self)
        return handle.value


def code_function(uc, callback, user_data):
    def code(handle, address, size, key):
        try:
            callback(uc, address, size, user_data)
        except BaseException as error:
            callback_failed(uc, error)

    return binding.HOOK_CODE_CFUNC(code)


def it_state_clearer(uc):
    """What every memory access hook runs last.

    For the hook Unicorn restores the IF-THEN state of the access and leaves it set. The block
    being run has its conditions compiled in, but the next one would take its first instruction
    for part of the finished IF-THEN and could skip it.
    """
    read, write = RegisterReader(uc), RegisterWriter(uc)

    def clear():
        status = read(UC_ARM_REG_XPSR)
        if status & IT_STATE:
            write(UC_ARM_REG_XPSR, status & ~IT_STATE)

    return clear


def access_function(uc, callback, user_data):
    clear_it_state = it_state_clearer(uc)

    def access(handle, kind, address, size, value, key):
        try:
            callback(uc, kind, address, size, value, user_data)
        except BaseException as error:
            callback_failed(uc, error)
        clear_it_state()

    return binding.HOOK_MEM_ACCESS_CFUNC(access)


def _install_ring_write_gate(uc, callback, begin, end):
    audio = getattr(callback, "__self__", None)
    machine = getattr(audio, "machine", None)
    if (getattr(callback, "__name__", None) != "ring_write"
            or not hasattr(audio, "plays")
            or not hasattr(audio, "audible")
            or getattr(machine, "_native", None) is None):
        return None
    active = [None]
    clear_it_state = it_state_clearer(uc)

    def on_write(handle, kind, address, size, value, key):
        try:
            if not value:
                return
            callback(uc, kind, address, size, value, None)
            if audio.audible and audio.plays and audio.audible[-1] >= audio.plays[-1]:
                current = active[0]
                if current is not None:
                    active[0] = None
                    uc.hook_del(current)
                    uc._native_engine.translate_again()
        except BaseException as error:
            callback_failed(uc, error)
        finally:
            clear_it_state()

    cfunc = binding.HOOK_MEM_ACCESS_CFUNC(on_write)

    def arm():
        if active[0] is not None:
            return
        handle = binding.uc_hook_h()
        status = binding.uclib.uc_hook_add(uc._uch, ctypes.byref(handle),
                                           binding.uc.UC_HOOK_MEM_WRITE, cfunc,
                                           ctypes.c_void_p(0), ctypes.c_uint64(begin),
                                           ctypes.c_uint64(end))
        if status != binding.uc.UC_ERR_OK:
            raise UcError(status)
        uc._callbacks[handle.value] = cfunc
        active[0] = handle.value
        uc._native_engine.watch_writes(binding.uc.UC_HOOK_MEM_WRITE, begin, end)

    machine.hook_symbol("hal_audio_play", arm)
    if audio.plays and not (audio.audible and audio.audible[-1] >= audio.plays[-1]):
        arm()
    return 0


def hook_add(uc, kind, callback, user_data=None, begin=1, end=0):
    """`Uc.hook_add` for code, block and memory access hooks, one wrapper frame shorter.

    The callback gets the binding's arguments, and the handle works with `Uc.hook_del`. Other
    hook kinds go to the binding.
    """
    if kind == binding.uc.UC_HOOK_MEM_WRITE and user_data is None:
        gated = _install_ring_write_gate(uc, callback, begin, end)
        if gated is not None:
            return gated
    if kind in CODE_HOOKS:
        function = code_function(uc, callback, user_data)
    elif kind and not kind & ~ACCESS_HOOKS:
        function = access_function(uc, callback, user_data)
    else:
        return uc.hook_add(kind, callback, user_data, begin, end)
    handle = binding.uc_hook_h()
    status = binding.uclib.uc_hook_add(uc._uch, ctypes.byref(handle), kind, function,
                                       ctypes.c_void_p(0), ctypes.c_uint64(begin),
                                       ctypes.c_uint64(end))
    if status != binding.uc.UC_ERR_OK:
        raise UcError(status)
    uc._callbacks[handle.value] = function
    engine = getattr(uc, "_native_engine", None)
    if engine is not None:
        engine.watch_writes(kind, begin, end)
    return handle.value
