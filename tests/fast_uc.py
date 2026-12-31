"""What the emulated pads do all the time, straight on unicorn's C library: its Python binding (2.1.4) spends most of the time on wrappers."""
import ctypes
import functools
import subprocess
import threading
from time import process_time, sleep                              # not by way of the module: tests replace its functions

from unicorn import UC_HOOK_CODE, UcError
from unicorn.unicorn_py3.unicorn import HOOK_CODE_CFUNC, MMIO_READ_CFUNC, MMIO_WRITE_CFUNC, uc_hook_h, uclib


def check(status):
    if status:
        raise UcError(status)


def failed(m, error):
    """As in the binding: the first exception in a callback ends the run and comes out of emu_start."""
    if m._hook_exception is None:
        m._hook_exception = error
    m.emu_stop()
    return 0


def keep(m, *callbacks):
    """C holds only their addresses."""
    m.__dict__.setdefault("fast_callbacks", []).extend(callbacks)


def mmio(m, base, size, read, write):
    """Registers: read(address, bytes) and write(address, value, bytes)."""
    def on_read(_uc, offset, n, _data):
        try:
            return read(base + offset, n)
        except BaseException as e:
            return failed(m, e)

    def on_write(_uc, offset, n, value, _data):
        try:
            write(base + offset, value, n)
        except BaseException as e:
            failed(m, e)
    callbacks = MMIO_READ_CFUNC(on_read), MMIO_WRITE_CFUNC(on_write)
    keep(m, *callbacks)
    check(uclib.uc_mmio_map(m._uch, base, size, callbacks[0], None, callbacks[1], None))


def on_code(m, function, *ranges):
    """function(address) before each instruction in the ranges (first, last)."""
    def run(_uc, address, _size, _data):
        try:
            function(address)
        except BaseException as e:
            failed(m, e)
    callback = HOOK_CODE_CFUNC(run)
    keep(m, callback)
    for first, last in ranges:
        check(uclib.uc_hook_add(m._uch, ctypes.byref(uc_hook_h()), UC_HOOK_CODE, callback, None, first, last))


def on_every_instruction(m, owner):
    """Calls owner.each() before every instruction while it is set. Needed from the start: hooks don't reach code already seen."""
    def run(_uc, _address, _size, _data):
        if owner.each:
            try:
                owner.each()
            except BaseException as e:
                failed(m, e)
    callback = HOOK_CODE_CFUNC(run)
    keep(m, callback)
    check(uclib.uc_hook_add(m._uch, ctypes.byref(uc_hook_h()), UC_HOOK_CODE, callback, None, 1, 0))


class Registers:
    """Some CPU registers, read or written with one call."""
    def __init__(self, m, *ids):
        self.values = (ctypes.c_uint64 * len(ids))()
        at = [ctypes.addressof(self.values) + 8 * i for i in range(len(ids))]
        self.args = m._uch, (ctypes.c_int * len(ids))(*ids), (ctypes.c_void_p * len(ids))(*at), len(ids)
        check(uclib.uc_reg_read_batch(*self.args))

    def read(self):
        uclib.uc_reg_read_batch(*self.args)
        return self.values[:]

    def write(self, values):
        self.values[:] = values
        uclib.uc_reg_write_batch(*self.args)


def register(m, number):
    """Functions that read and write one 32-bit register."""
    value, read, write, uc = ctypes.c_uint64(), uclib.uc_reg_read, uclib.uc_reg_write, m._uch
    at = ctypes.byref(value)
    check(read(uc, number, at))

    def get():
        read(uc, number, at)
        return value.value

    def put(new):
        value.value = new
        write(uc, number, at)
    return get, put


@functools.lru_cache(maxsize=32)
def _symbols(nm, elf, _changed):
    text = subprocess.run([nm, elf], capture_output=True, text=True, check=True).stdout
    return {p[2]: int(p[0], 16) for p in map(str.split, text.splitlines()) if len(p) == 3}


def symbols(nm, elf):
    """name -> address. nm runs once per process and file."""
    at = elf.stat()
    return dict(_symbols(nm, str(elf), (at.st_mtime_ns, at.st_size)))


class Guard(threading.Thread):
    """Stops a run of the emulator that takes over LIMIT seconds of this process's CPU time. Unicorn's own limit, a number of instructions,
    makes every instruction several times slower."""
    LIMIT = 5

    def __init__(self):
        super().__init__(daemon=True)
        self.current = None                                     # a new tuple with the Uc for every run
        self.start()

    def run(self):
        seen, since = None, 0
        while True:
            sleep(0.5)
            now, spent = self.current, process_time()
            if now is not seen:
                seen, since = now, spent
            elif now and spent - since > self.LIMIT:
                now[0].emu_stop()


@functools.cache
def guard():
    return Guard()
