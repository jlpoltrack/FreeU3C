"""An emulated Ultimate 3C+, or its adapter, around a RISC-V core: enough of the CH585 and the pad to run the whole firmware.

It follows docs/3c-plus.md and WCH's datasheet, so it proves that the firmware does what the notes ask for. It cannot
prove that the notes are right. WCH's Bluetooth library is only a stand-in here: the core lacks some of its instructions."""
import functools
import os
import shutil
import struct
import sys
from collections import defaultdict
from pathlib import Path

import unicorn as uc
from unicorn import riscv_const as rv

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
import fast_uc
BUILD = Path(os.environ.get("PLUS_BUILD", ROOT / "build/plus"))
NM = shutil.which("riscv-none-elf-nm")
BASE, RAM, RAM_SIZE, STOP = 0x6000, 0x20000000, 0x20000, 0x5F00
A, B = 0, 32
LINES = {B + 15: ["UP", "DOWN", "L3", "R4", "PAIR", "PL"], B + 16: ["LEFT", "RIGHT", "MINUS", "L", "STAR", "PR"],
         B + 17: ["X", "A", "PLUS", "R3", None, None], B + 23: ["Y", "B", None, "R", None, None],
         B + 4: ["USB", None, None, "L4", None, "CHARGING"]}   # by the printed letters
COLUMNS = [B + 8, A + 11, A + 10, B + 12, B + 13, B + 7]
SINGLE = {"HOME": B + 9, "ZL": A + 9, "ZR": A + 13, "24G": A + 15}
LEDS = {"WHITE": (B + 14, 1), "RED": (A + 8, 1), "OTHER": (A + 12, 0)}
POWER, MOTORS = B + 20, (B + 5, B + 6)
CHANNELS = {7: 0, 6: 1, 8: 2, 9: 3, 1: "left", 10: "right", 0: "battery"}
STORE = range(0x5000, 0x7000)
PROTECTED = {0x08, 0x09, 0x0A, 0x0F, 0x11, 0x12, 0x13, 0x2F, 0x46, 0x48, 0x49, 0x4A, 0x4B, 0x4E}   # of 0x400010xx
LIBRARY = ("BLE_LibInit TMOS_TimerInit GAPRole_PeripheralInit TMOS_ProcessEventRegister GAP_SetParamValue GAPRole_SetParameter "
           "GAPBondMgr_SetParameter GGS_AddService GATTServApp_AddService GATTServApp_RegisterService GGS_SetParameter "
           "GAPRole_PeripheralStartDevice GAP_ConfigDeviceAddr GATTServApp_InitCharCfg TMOS_SystemProcess BLE_RegInit tmos_memcmp "
           "RFRole_BasicInit RFRole_SetParam RFRole_Stop RFIP_SetTxStart RFIP_SetTxParm RFIP_SetRx BB_IRQLibHandler").split()
CSRS = {0x300, 0x305, 0x341, 0x342, 0x343, 0x800, 0x804, 0xBC0, 0xBC1}   # the others are data that looks like code
STARTED, ADVERTISING, WAITING = 1, 2, 3
GPR = [getattr(rv, f"UC_RISCV_REG_X{i}") for i in range(1, 32)]
IRQ_TICK, IRQ_RADIO, IRQ_USB = 12, 20, 22
PORTS = (0x400010A0, 0x400010C0)                                # direction of 32 pins; inputs, outputs and pull-ups follow
HEARD, TIMEOUT, SENT = 1, 4, 16   # what the 2.4 GHz library reports


def image(name="ultimate3c_plus"):
    elf = BUILD / f"{name}.elf"
    return elf if elf.exists() and NM else None


class Reset(Exception):
    pass


@functools.lru_cache(maxsize=16)
def system_code(app, ram_code):
    """address -> instruction: what the emulator lacks, WCH's registers, mret and wfi. In flash, and where the start-up code copies it."""
    found = {}
    for at in range(0, len(app) - 4, 2):
        word = struct.unpack_from("<I", app, at)[0]
        if word & 0x7F == 0x73 and (word >> 20 in CSRS or word in (0x30200073, 0x10500073)):
            found.update({address: word for address in (BASE + at, RAM + at - ram_code) if address >= BASE})
    return found


class Pad:
    def __init__(self, held=(), image_name="ultimate3c_plus", usb=False, flash=None, ram=None, cause=1, keep=0, home=True):
        elf = image(image_name)
        self.app = elf.with_suffix(".bin").read_bytes()
        self.sym = fast_uc.symbols(NM, elf)
        self.held, self.usb_power, self.charging = set(held), usb, usb
        if home and not usb:
            self.held.add("HOME")                               # that is how a pad on battery is started
        self.flash = flash if flash is not None else {}         # data flash: address -> byte
        self.sticks, self.triggers, self.battery = [0x4000] * 4, {"left": 0x4900, "right": 0x4900}, 3800
        self.regs = defaultdict(int, {0x40001007: 0x4F, 0x40001006: 0xFF, 0x40001004: 0xFF, 0x40001005: 0x0F,
                                      0x40001044: cause, 0x40001047: keep, 0xE000ED10: 0x0C})   # by byte
        self.out, self.unlock, self.events, self.kicks, self.erased = [0, 0], 0, [], 0, []
        self.csr, self.enabled, self.returned, self.in_irq = defaultdict(int), 0, False, False
        self.ble, self.role, self.advertise, self.on_role = defaultdict(list), 0, 0, None
        self.on_radio, self.radio_state, self.sending, self.listening = None, 0, None, None
        self.toggle, self.usb_on, self.now = defaultdict(int), False, 0
        self.csr[0x800] = 0
        self.setup_cpu()
        if ram:
            self.m.mem_write(RAM, ram)
        self.pc = BASE
        if "bringup" not in image_name:
            self.go(self.sym["soc_sleep"])

    # ---- the machine
    def setup_cpu(self):
        m = self.m = uc.Uc(uc.UC_ARCH_RISCV, uc.UC_MODE_RISCV32)
        m.mem_map(0, 0x80000, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
        m.mem_write(0, b"\xFF" * 0x80000)
        m.mem_write(BASE, self.app)
        m.mem_map(RAM, RAM_SIZE)
        m.mem_write(RAM, b"\xA5" * RAM_SIZE)
        for base in (0x40001000, 0x40005000, 0x40008000, 0xE000E000, 0xE000F000):
            fast_uc.mmio(m, base, 0x1000, self.read, self.write)
        self.gpr = [fast_uc.register(m, number) for number in GPR]
        self.all_gpr = fast_uc.Registers(m, *GPR)
        self.get_pc, self.put_pc = fast_uc.register(m, rv.UC_RISCV_REG_PC)
        for name in ("soc_delay_ms", "FLASH_EEPROM_CMD"):
            if name in self.sym:
                fast_uc.on_code(m, getattr(self, "on_" + name), (self.sym[name],) * 2)
        self.calls = {self.sym[name]: name for name in LIBRARY if name in self.sym}
        fast_uc.on_code(m, self.library, *((at, at) for at in self.calls))
        fast_uc.on_code(m, lambda _: self.stop("bootloader"), (0, 0))
        self.words = system_code(self.app, self.sym["data_load"] - BASE)
        fast_uc.on_code(m, self.system, *((at, at) for at in self.words))

    def reg(self, n, value=None):
        if value is None:
            return self.gpr[n - 1][0]() if n else 0
        if n:
            self.gpr[n - 1][1](value & 0xFFFFFFFF)

    def system(self, address):
        m, word = self.m, self.words[address]
        kind, csr, rs, rd = word >> 12 & 7, word >> 20, word >> 15 & 31, word >> 7 & 31
        if kind == 0:
            assert word in (0x30200073, 0x10500073), hex(word)  # mret, wfi
            if word == 0x30200073 and not self.in_irq:           # the start-up code, on its way to main
                assert self.csr[0x300] == 0x88
                self.put_pc(self.csr[0x341])
                return
            if word == 0x30200073:
                self.returned = True
                m.emu_stop()
                return
        else:
            value, old = (rs if kind & 4 else self.reg(rs)), self.csr[csr]
            self.csr[csr] = {1: value, 2: old | value, 3: old & ~value}[kind & 3]
            self.reg(rd, old)
        self.put_pc(address + 4)

    def stop(self, event):
        self.events.append(event)
        self.m.emu_stop()

    def leave(self):
        self.put_pc(self.reg(1))

    def on_soc_delay_ms(self, *_):
        """Time goes on while the firmware waits."""
        if self.csr[0x800] & 0x88 and self.enabled >> IRQ_TICK & 1:
            self.m.mem_write(self.sym["millis"], struct.pack("<I", self.word("millis") + self.reg(10) & 0xFFFFFFFF))
        self.leave()

    def on_FLASH_EEPROM_CMD(self, *_):
        cmd, address, buffer, size = (self.reg(i) for i in range(10, 14))
        cmd &= 0xFF
        assert not self.csr[0x800] & 0x88, "interrupts on during a flash command"
        assert address % 4 == buffer % 4 == 0 and self.sym["FLASH_EEPROM_CMD"] >= RAM
        if cmd == 0x04:
            pass                                                # before a reset
        elif cmd == 0x06:
            assert address == 0x7F018
            self.m.mem_write(buffer, bytes([1, 2, 3, 4, 5, 6]))
        elif cmd == 0x0B:
            assert address + size <= 0x8000 and buffer >= RAM
            self.m.mem_write(buffer, bytes(self.flash.get(address + i, 0xFF) for i in range(size)))
        else:
            assert cmd in (0x09, 0x0A) and size and address in STORE and address + size - 1 in STORE, hex(address)
            if cmd == 0x09:
                assert address % 256 == size % 256 == 0
                self.erased.append(address)
            data = self.m.mem_read(buffer, size) if cmd == 0x0A else None
            for i in range(size):
                self.flash[address + i] = self.flash.get(address + i, 0xFF) & data[i] if data else 0xFF
        self.reg(10, 0)
        self.leave()

    def library(self, address):
        """Notes the calls of WCH's Bluetooth library, and answers that all went well."""
        name = self.calls[address]
        if name == "TMOS_SystemProcess":
            role = STARTED if not self.role else ADVERTISING if self.advertise else WAITING if self.role == ADVERTISING else self.role
            if self.on_role and role != self.role:                               # goes to the callback, which returns to the caller
                self.role = role
                self.reg(10, role)
                self.reg(11, 0)
                self.put_pc(self.on_role)
            else:
                self.leave()
            return
        if name == "BB_IRQLibHandler":                                          # likewise
            self.reg(10, self.radio_state)
            self.reg(11, 0)
            self.put_pc(self.on_radio)
            return
        args = [self.reg(i) for i in range(10, 14)]
        if name == "RFRole_BasicInit":
            self.on_radio = struct.unpack("<I", self.m.mem_read(args[0] + 12, 4))[0]
        elif name == "RFRole_Stop":
            self.sending = self.listening = None
        elif name == "RFIP_SetTxParm":
            number, _, channel, _, buffer = struct.unpack("<5I", self.m.mem_read(args[0], 20))
            size = self.m.mem_read(buffer, 2)[1]
            self.sending, self.listening = (number, channel, bytes(self.m.mem_read(buffer, 2 + size))), None
        elif name == "RFIP_SetRx":
            number, _, channel, _, buffer, _, limit, half_us = struct.unpack("<5IHHH", self.m.mem_read(args[0], 26))
            self.sending, self.listening = None, (number, channel, buffer, limit, self.now + half_us / 2000)
        if name == "BLE_LibInit":
            args = bytes(self.m.mem_read(args[0], 56))
            self.enabled |= 3 << 20
        elif name == "GAPRole_PeripheralStartDevice":
            self.on_role = struct.unpack("<I", self.m.mem_read(args[2], 4))[0]
        elif name == "GAPRole_SetParameter":
            args = args[0], bytes(self.m.mem_read(args[2], args[1]))
            if args[0] == 0x305:
                self.advertise = args[1][0]
        elif name == "GAP_ConfigDeviceAddr":
            args = args[0], bytes(self.m.mem_read(args[1], 6))
        result = 0
        if name == "tmos_memcmp":
            result = self.m.mem_read(args[0], args[2]) == self.m.mem_read(args[1], args[2])
        if name == "GAPBondMgr_SetParameter" and args[0] == 0x421 and self.m.mem_read(args[2], 1)[0]:
            result = 0x15                                       # secure connections without GAPBondMgr_EccInit, as in the real library
        self.ble[name].append(args)
        self.reg(10, int(result))
        self.leave()

    def go(self, until, count=0):
        """count: the most instructions, where a hang is expected. It makes every instruction slower, so elsewhere the guard ends a hang."""
        fast_uc.guard().current = (self.m,)
        try:
            self.m.emu_start(self.pc, until, 0, count)
        finally:
            fast_uc.guard().current = None
        self.pc = self.get_pc()
        if self.events:
            reset = Reset(self.events[-1])
            reset.pad = self
            raise reset
        assert self.pc == until or self.returned, f"stuck at {self.pc:#x}"

    def irq(self, number):
        """Runs an interrupt handler: it must leave every register as it was."""
        assert self.csr[0x800] & 0x88 and self.enabled >> number & 1, f"interrupt {number} is off"
        assert self.csr[0x305] == RAM | 3
        saved, pc = self.all_gpr.read(), self.pc
        self.pc = struct.unpack("<I", self.m.mem_read(RAM + 4 * number, 4))[0]
        self.returned, self.in_irq = False, True
        self.go(STOP)
        self.in_irq = False
        assert saved == self.all_gpr.read(), "registers changed"
        self.pc, self.returned = pc, False

    def tick(self, n=1):
        """Main-loop passes, one per millisecond."""
        for _ in range(n):
            if self.pc != self.sym["soc_sleep"]:
                self.go(self.sym["soc_sleep"])
            self.pc = self.reg(1)                               # as if soc_sleep had returned
            self.now += 1
            self.irq(IRQ_TICK)
            kicks = self.kicks
            self.go(self.sym["soc_sleep"])
            assert self.kicks > kicks, "watchdog not kicked"

    def radio(self, state):
        self.radio_state = state
        self.irq(IRQ_RADIO)

    def word(self, name):
        return struct.unpack("<I", self.m.mem_read(self.sym[name], 4))[0]

    def stack_used(self):
        top, low = self.sym["stack_top"], self.sym["bss_end"]
        memory = self.m.mem_read(low, top - low)
        memory[0x20012000 - low:0x20012008 - low] = b"\xA5" * 8   # a mark of soc.c
        return top - low - next(i for i, b in enumerate(memory) if b != 0xA5)

    @property
    def crystal(self):
        return bool(self.regs[0x4000100A] & 4)

    # ---- pins
    def pin(self, number):
        port, number = number >> 5, number & 31
        return self.out[port] >> number & 1 if self.regs[PORTS[port] + (number >> 3)] >> (number & 7) & 1 else None

    def led(self, name):
        number, on = LEDS[name]
        return self.pin(number) == on

    def low_pins(self):
        """Those that something pulls low."""
        low, down = set(), self.held | ({"USB"} if self.usb_power else set()) | ({"CHARGING"} if self.charging else set())
        if not down:
            return low
        for line, names in LINES.items():
            if self.pin(line) == 0:
                low |= {COLUMNS[i] for i, name in enumerate(names) if name in down}
        return low | {pin for name, pin in SINGLE.items() if name in down}

    def adc(self):
        assert self.regs[0x40001059] == 0x63, "converter not set up"
        source = CHANNELS[self.regs[0x40001058]]
        if source == "battery":
            return self.battery * 10 * 4096 // (37 * 2100)
        return (self.triggers[source] if source in self.triggers else self.sticks[source]) // 8

    # ---- registers, by byte
    def reg32(self, a):
        r = self.regs
        return r[a] | r[a + 1] << 8 | r[a + 2] << 16 | r[a + 3] << 24

    def read(self, a, n):
        if a == 0x4000105A:
            return self.regs[a] if n == 1 else self.reg32(a) & (1 << 8 * n) - 1
        if a == 0x4000105C:
            return self.adc()
        if a in (0x400010A4, 0x400010C4):
            assert n == 4
            port, high = (a - 0x400010A4) // 0x20, self.reg32(a + 12)       # what is pulled up, and not held low
            for p in self.low_pins():
                if p >> 5 == port:
                    high &= ~(1 << (p & 31))
            return high
        if a in (0x400010A8, 0x400010C8):
            return self.out[(a - 0x400010A8) // 0x20]
        if a in (0xE000E100, 0xE000E000):
            return self.enabled
        return sum(self.regs[a + i] << (8 * i) for i in range(n))

    def write(self, a, v, n):
        if a == 0x4000105A:
            self.regs[a] = v & ~1                               # a conversion ends at once
        elif a == 0x40001040:
            self.unlock = 1 if v == 0x57 else 2 if v == 0xA8 and self.unlock == 1 else 0
        elif a == 0x40001000:
            self.kicks += v == 0xAAAA
            self.regs[0x40001007] = 0 if v == 0x5555 else self.regs[0x40001007]
        elif a in (0x400010AC, 0x400010CC):
            self.out[(a - 0x400010AC) // 0x20] &= ~v
        elif a in (0x400010B8, 0x400010D8):
            self.out[(a - 0x400010B8) // 0x20] |= v
        elif a == 0xE000E100:
            self.enabled |= v
        elif a == 0xE000E180:
            self.enabled &= ~v
        elif a == 0x40008006:
            self.regs[a] &= ~v
        else:
            for i in range(n):
                address, byte = a + i, v >> (8 * i) & 0xFF
                if address >> 8 == 0x400010 and address & 0xFF in PROTECTED and self.unlock != 2:
                    assert n == 4 and a == 0x40001010, f"write to locked register {address:#x}"
                    continue
                self.regs[address] = byte
            if a == 0x40001046 and v & 1:
                self.stop("reset")

    # ---- USB block and host
    def buffer(self, ep, tx):
        low = self.read(0x40008010 + 4 * ep, 2)
        return RAM + low + (64 if tx and ep else 0)

    def transaction(self, token, ep, good=True):
        self.regs[0x40008007] = token << 4 | ep | (0x40 if good else 0)
        self.regs[0x40008006] |= 2
        self.irq(IRQ_USB)
        assert not self.regs[0x40008006] & 2

    def usb_reset(self):
        assert self.regs[0x40008000] & 0x29 == 0x29 and self.regs[0x40008001] & 1, "not connected"
        assert self.regs[0x4000101A] & 0xC0 == 0x80
        self.toggle.clear()
        self.regs[0x40008006] |= 1
        self.irq(IRQ_USB)

    def usb_suspend(self, asleep):
        self.regs[0x40008005] = 4 if asleep else 0
        self.regs[0x40008006] |= 4
        self.irq(IRQ_USB)

    def usb_in(self, ep, ticks=50):
        """The next packet on an IN endpoint, or None (stalled, or nothing in that time)."""
        control = 0x40008022 + 4 * ep
        for _ in range(ticks):
            answer = self.regs[control] & 3
            if answer == 3:
                return None
            if answer == 0:
                assert self.regs[control] >> 6 & 1 == self.toggle["in", ep], "wrong data toggle"
                self.toggle["in", ep] ^= 1
                data = bytes(self.m.mem_read(self.buffer(ep, True), self.regs[0x40008020 + 4 * ep]))
                if self.regs[control] & 0x10 and ep:
                    self.regs[control] ^= 0x40
                self.transaction(2, ep)
                return data
            self.tick()
        return None

    def usb_out(self, ep, data, ticks=50):
        """False if the pad refuses it."""
        control = 0x40008022 + 4 * ep
        for _ in range(ticks):
            answer = self.regs[control] >> 2 & 3
            if answer == 3:
                return False
            if answer == 0:
                good = self.regs[control] >> 7 == self.toggle["out", ep]
                assert good, "wrong data toggle"
                self.toggle["out", ep] ^= 1
                self.m.mem_write(self.buffer(ep, False), bytes(data))
                self.regs[0x40008008] = len(data)
                if self.regs[control] & 0x10 and ep:
                    self.regs[control] ^= 0x80
                self.transaction(0, ep)
                return True
            self.tick()
        raise AssertionError("endpoint not ready")

    def control(self, kind, request, value, index, length, data=b""):
        self.m.mem_write(self.buffer(0, False), struct.pack("<BBHHH", kind, request, value, index, length))
        self.regs[0x40008008] = 8
        self.toggle["in", 0] = self.toggle["out", 0] = 1
        self.transaction(3, 0)
        if kind & 0x80 and length:
            got = b""
            while True:
                packet = self.usb_in(0)
                if packet is None:
                    return None
                got += packet
                if len(packet) < 64 or len(got) >= length:
                    break
            self.toggle["out", 0] = 1
            assert self.usb_out(0, b"")
            self.tick(2)
            return got
        for i in range(0, length, 64):
            if not self.usb_out(0, data[i:i + 64]):
                return None
        self.toggle["in", 0] = 1
        return self.usb_in(0)

    def descriptor(self, kind, index=0, length=255, lang=0):
        return self.control(0x80, 6, kind << 8 | index, lang, length)

    def enumerate(self):
        self.usb_reset()
        self.tick(5)
        device = self.descriptor(1, 0, 64)
        assert self.control(0, 5, 7, 0, 0) == b""
        self.tick(2)
        assert self.regs[0x40008003] == 7, "address not set"
        assert self.descriptor(1, 0, 18) == device
        config = self.descriptor(2, 0, 9)
        config = self.descriptor(2, 0, config[2] | config[3] << 8)
        assert self.control(0, 9, 1, 0, 0) == b""
        self.tick(5)
        return device, config


def air(a, b, n=1):
    """Both run for n milliseconds, and hear each other if they are on the same channel."""
    for _ in range(n):
        a.tick()
        b.tick()
        for _ in range(4):
            for one, other in ((a, b), (b, a)):
                if not one.sending:
                    continue
                (number, channel, data), one.sending = one.sending, None
                ear = other.listening
                if ear and ear[:2] == (number, channel):
                    assert len(data) - 2 <= ear[3]
                    other.listening = None
                    other.m.mem_write(ear[2], data)
                    other.radio(HEARD)
                one.radio(SENT)
        for one in (a, b):
            if one.listening and one.now >= one.listening[4]:
                one.listening = None
                one.radio(TIMEOUT)
