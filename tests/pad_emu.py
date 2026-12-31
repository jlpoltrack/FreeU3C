"""An emulated Ultimate 3C around a Cortex-M0: enough of the chip and pad to run the whole firmware.

It follows our notes on the hardware (docs/yc3121.md, docs/radio.md, docs/analysis), so it proves that the
firmware does what the notes ask for. It cannot prove that the notes are right."""
import os
import random
import sys
from collections import defaultdict, deque
from itertools import repeat
from pathlib import Path

import unicorn as uc
from unicorn import arm_const as arm

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import fast_uc
import radio_blob

BUILD = Path(os.environ.get("PAD_BUILD", ROOT / "build/m0"))
BASE, STOP, STORE = 0x01018000, 0x0000FF00, 0x01050000
ROM = {0x442C: "otp_on", 0x4480: "otp_off", 0x449C: "otp_read", 0x45D8: "chip_id", 0x468C: "flash_send", 0x4740: "flash_wait",
       0x47D0: "flash_write_enable", 0x47E4: "flash_command", 0x48B4: "flash_erase", 0x4D24: "power_read", 0x513C: "block_check"}
A, B, C = 0, 16, 32
LINES = {B + 5: ["PL", "UP", "X", None, "R4", "L3"], A + 6: ["PR", "LEFT", "Y", "MINUS", "R", "STAR"],
         A + 1: ["L4", "DOWN", "A", "PLUS", "R3", None], C + 4: ["L", "RIGHT", "B", "CAPTURE", "PAIR", None]}
SINGLE = {"HOME": B + 10, "ZL": C + 11, "ZR": C + 12}
LEDS = {"P1": B + 11, "P2": B + 6, "P3": A + 15, "P4": C + 3, "LINK": A + 5, "FUNCTION": A + 3, "BATTERY": C + 2}
# By port: the pin that a row needs low, its buttons as (name, bit), and the bits that are low when nothing is held (L3 and R3 are reversed)
ROWS = [(pin, [(name, 1 << (8 + i)) for i, name in enumerate(names) if name],
         sum(1 << (8 + i) for i, name in enumerate(names) if name in ("L3", "R3"))) for pin, names in LINES.items()]
SINGLES = [[(name, 1 << (pin & 15)) for name, pin in SINGLE.items() if pin >> 4 == port] for port in range(3)]
IRQ_REGS = (arm.UC_ARM_REG_R0, arm.UC_ARM_REG_R1, arm.UC_ARM_REG_R2, arm.UC_ARM_REG_R3, arm.UC_ARM_REG_R12, arm.UC_ARM_REG_LR,
            arm.UC_ARM_REG_XPSR, arm.UC_ARM_REG_SP)
RX, TX = 0x4FF0, 0x4FF8
WATCHDOG = 2700                                                 # ms; about 3000 were measured, with the way to boot mode


def image():
    elf = BUILD / "ultimate3c.elf"
    return elf if elf.exists() else None


class Reset(Exception):
    pass


class I2c:
    """A BMI160 at the pins."""
    def __init__(self):
        self.regs = {0: 0xD1}
        self.scl = self.sda = True
        self.drive = False                                      # the sensor pulls SDA low
        self.asleep = self.block_hangs = False                  # asleep: answers nothing
        self.address, self.other_bank = 0x68, False             # other_bank: every register reads 0 until 4 is written to 0x7F
        self.state, self.bits, self.byte, self.read, self.reg = "idle", 0, 0, False, 0
        self.latched, self.pattern, self.edges, self.resets = False, False, 0, 0     # latched: silent until two I3C reset patterns

    def pins(self, scl, sda):
        if scl and not self.scl:
            self.pattern, self.edges = self.edges >= 14, 0
        elif not scl:
            self.edges += sda != self.sda
        if scl and self.scl and sda and not self.sda and self.pattern:
            self.resets, self.pattern = self.resets + 1, False
            self.latched = self.latched and self.resets < 2
        if scl and self.scl and sda != self.sda:
            self.state, self.bits, self.byte, self.drive = ("address" if not sda else "idle"), 0, 0, False
            self.read = False
        elif self.state != "idle":
            if scl and not self.scl:
                self.rise(sda)
            elif self.scl and not scl:
                self.fall()
        self.scl, self.sda = scl, sda

    def rise(self, sda):
        self.bits += 1
        if self.bits <= 8 and not self.read:
            self.byte = self.byte << 1 | sda
        if self.bits == 9 and self.read and sda:
            self.state = "idle"

    def fall(self):
        if self.bits == 8:
            self.drive = False if self.read else self.accept()
        elif self.bits == 9:
            self.bits, self.byte, self.drive = 0, 0, False
            if self.state == "read":
                self.read = True
                self.out = 0 if self.other_bank else self.regs.get(self.reg, 0)
                self.reg += 1
        if self.read and self.bits < 8:
            self.drive = not self.out >> (7 - self.bits) & 1

    def block(self, sent, length):
        """The same transfer by the chip's I2C block. Without an answer it reads FF (a guess)."""
        if self.asleep or self.latched or sent[0] >> 1 != self.address or self.block_hangs:
            return b"\xFF" * length
        if not length:
            self.regs[sent[1]] = sent[2]
            self.other_bank = self.other_bank and sent[1:] != b"\x7F\4"
        return bytes(0 if self.other_bank else self.regs.get(sent[1] + i, 0) for i in range(length))

    def accept(self):
        if self.state == "address":
            if self.asleep or self.latched or self.byte >> 1 != self.address:
                self.state = "idle"
                return False
            self.read = False
            self.state = "read" if self.byte & 1 else "register"
        elif self.state == "register":
            self.reg, self.state = self.byte, "write"
        elif self.state == "write":
            self.regs[self.reg] = self.byte
            self.other_bank = self.other_bank and (self.reg, self.byte) != (0x7F, 4)
            self.reg += 1
        return True


class Pad:
    def __init__(self, held=(), image_name=None, usb=False, flash=None, reset_cause=0, dead_radio=False, seed=None, home=True, stock_cal=None,
                 blob_at=0x01030BC4, stock_app=None, bites=False):
        self.stock_cal, self.frames = stock_cal, True
        self.stock_app = stock_app or bytearray(b"\xFF" * (blob_at - BASE)) + radio_blob.stub() if blob_at else b""
        self.scale = (1450, 1876)
        self.bites, self.unfed = bites, 0                       # bites: the watchdog resets after WATCHDOG ms of waiting without a kick
        self.bad_blocks = set()                                 # CPU addresses of erased flash
        elf = BUILD / f"{image_name}.elf" if image_name else image()
        self.app = elf.with_suffix(".bin").read_bytes()
        self.sym = fast_uc.symbols("arm-none-eabi-nm", elf)
        self.held, self.usb_power, self.charged = set(held), usb, False
        if home and not usb:
            self.held.add("HOME")                               # that is how a pad on battery is started
        self.flash = flash if flash is not None else {}         # raw flash: address -> byte
        self.dead_radio, self.sticks, self.battery = dead_radio, [0xB00] * 4, 3800
        self.regs = defaultdict(int, {0xF8560: 0x103, 0xF8574: 1, 0xF8578: reset_cause, 0xF856C: 0x6268, 0xE000ED10: 4,
                                      0xF881C: 0x030000 | 0x80})
        self.pins, self.events, self.power_writes, self.ucode = defaultdict(int), [], [], None
        self.i2c, self.erased, self.kicks, self.random = I2c(), [], 0, random.Random(seed) if seed is not None else None
        self.tx, self.rx = [deque() for _ in range(4)], [deque() for _ in range(4)]
        self.ready, self.usb_length, self.usb_on = [None] * 4, [0] * 4, False
        self.commands, self.confirm, self.radio_dma = [], True, 0
        self.watchdog_started = False
        self.now, self.in_irq = 0, False
        self.setup_cpu()
        self.pc = BASE | 1
        if not image_name:
            self.go(self.sym["soc_sleep"])

    # ---- the machine
    def setup_cpu(self):
        m = self.m = uc.Uc(uc.UC_ARCH_ARM, uc.UC_MODE_THUMB | uc.UC_MODE_MCLASS)
        m.ctl_set_cpu_model(arm.UC_CPU_ARM_CORTEX_M0)
        m.mem_map(0, 0x10000)
        m.mem_write(0, b"\x70\x47" * 0x8000)                    # "bx lr" everywhere in ROM
        m.mem_map(0x01000000, 0x100000, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
        m.mem_write(0x01000000, b"\xFF" * 0x100000)
        m.mem_write(BASE, bytes(self.stock_app))                # what was flashed before ours
        m.mem_write(BASE, self.app)
        if self.stock_cal:
            m.mem_write(0x01017060, self.stock_cal)
        m.mem_map(0x20000, 0x10000)
        m.mem_write(0x20000, b"\xA5" * 0x10000)
        m.mem_map(0xC0000, 0x8000)
        for base, size in ((0xC8000, 0x1000), (0xF0000, 0x10000), (0xE000E000, 0x1000)):
            fast_uc.mmio(m, base, size, self.read, self.write)
        self.functions = {address: getattr(self, "rom_" + name) for address, name in ROM.items()}
        fast_uc.on_code(m, self.rom, (min(ROM), max(ROM)))
        self.sleep, self.millis = self.sym.get("soc_sleep"), self.sym["millis"]
        # Images that never sleep run by a number of instructions, and then always: unicorn throws away all that it has translated
        # whenever a run without a limit follows one with a limit.
        self.no_limit = 0 if self.sleep else 1 << 40
        fast_uc.on_code(m, lambda _: self.delay(m), (self.sym["soc_delay_ms"],) * 2)
        fast_uc.on_code(m, self.bootloader, (0x01000200, 0x01000200))
        self.irq_regs, self.arguments = fast_uc.Registers(m, *IRQ_REGS), fast_uc.Registers(m, *IRQ_REGS[:3])
        self.get_r0, self.put_r0 = fast_uc.register(m, arm.UC_ARM_REG_R0)
        self.get_pc, self.put_pc = fast_uc.register(m, arm.UC_ARM_REG_PC)
        self.get_lr, self.put_lr = fast_uc.register(m, arm.UC_ARM_REG_LR)
        self.put_sp = fast_uc.register(m, arm.UC_ARM_REG_SP)[1]
        self.primask = fast_uc.register(m, arm.UC_ARM_REG_PRIMASK)[0]

    def delay(self, m, *_):
        """Time goes on while the firmware waits, if the tick can interrupt it."""
        ms = self.get_r0()
        if self.regs[0xE000E010] == 7 and not self.primask():
            m.mem_write(self.millis, (self.word("millis") + ms & 0xFFFFFFFF).to_bytes(4, "little"))
        self.unfed += ms
        if self.bites and self.watchdog_runs("enable") and self.unfed >= WATCHDOG:
            self.events.append("watchdog")
            m.emu_stop()
            return
        self.put_pc(self.get_lr())                              # no need to count through it

    def watchdog_runs(self, pause):
        """What can stop it once it was started: clearing its "enable" bit, closing its "clock", or nothing. We don't know which."""
        stopped = {"enable": not self.regs[0xF0000] & 0x40, "clock": self.regs[0xF856C] & 0x20, "nothing": False}[pause]
        return self.watchdog_started and not stopped

    def bootloader(self, *_):
        self.events.append("bootloader")
        self.m.emu_stop()

    def rom(self, address):
        function = self.functions.get(address)
        if function:
            result = function(*self.arguments.read())
            if result is not None:
                self.put_r0(result)

    def go(self, until, count=0):
        self.m.emu_start(self.pc | 1, until, 0, count or self.no_limit)
        self.pc = self.get_pc()
        if self.events:
            raise Reset(self.events[-1])

    def irq(self, offset):
        saved, pc = self.irq_regs.read(), self.pc
        self.put_sp(saved[-1] - 32)
        self.put_lr(STOP | 1)
        self.pc = BASE + offset
        if offset == 0x16:                                      # stop at the "bx r0" that ends the tick
            self.go(self.sym["tick_exit"] + 2)
            assert self.get_r0() == 0xFFFFFFF9
        else:
            self.go(STOP)
        self.irq_regs.write(saved)
        self.pc = pc

    def usb_irq(self):
        """A pending USB interrupt: at once, or with a seed, after a random number of instructions."""
        if self.random:
            self.go(self.sym["soc_sleep"], self.random.randrange(1, 3000))
            for _ in range(10000):                              # wait while interrupts are off
                if self.regs[0xE000E100] & 1 and not self.primask():
                    break
                self.go(self.sym["soc_sleep"], 20)
        assert self.regs[0xE000E100] & 1, "USB interrupt is off"
        self.irq(0x1C)

    def tick(self, n=1):
        """Main-loop passes, one per millisecond."""
        for _ in range(n):
            if self.pc != self.sleep:
                self.go(self.sleep)
            self.pc = self.get_lr()                             # as if soc_sleep had returned
            self.now += 1
            if self.usb_on:
                self.regs[0xF6029] = self.now & 0xFF if self.frames else 0
                self.regs[0xF602A] = self.now >> 8 & 7 if self.frames else 0
            self.irq(0x16)
            kicks = self.kicks
            self.go(self.sleep)
            assert self.kicks > kicks, "watchdog not kicked"
            self.radio()

    def word(self, name):
        return int.from_bytes(self.m.mem_read(self.sym[name], 4), "little")

    def stack_used(self):
        return 0xFF00 - next(i for i, b in enumerate(self.m.mem_read(0x2E000, 0x1F00)) if b != 0xA5) - 0xE000

    def led(self, name):
        return self.pins[LEDS[name]] == 0x3F

    # ---- registers
    def read(self, a, _n):
        if a == 0xC8043:
            return 0 if self.dead_radio else 0x80
        if a in (0xF873C, 0xF873E, 0xF8740):
            return self.port((a - 0xF873C) // 2)
        if a == 0xF850E:
            return self.adc()
        if a in (0xF8810, 0xF8E10):
            return 1
        if a == 0xF8D10:
            return int(not self.i2c.block_hangs)
        if 0xF6018 <= a < 0xF601C:
            return self.rx[a - 0xF6018].popleft() if self.rx[a - 0xF6018] else 0xEE     # nothing there: rubbish
        if 0xF6020 <= a < 0xF6024:
            return len(self.rx[a - 0xF6020])                    # measured: the bytes not read yet
        if a == 0xF6026:
            v = self.regs[a]
            self.regs[a] |= 0x40                                # the host keeps asking
            return v
        return self.regs[a]

    def write(self, a, v, n):
        if 0xC8970 <= a < 0xC8974:                              # the converter's: the most frequent ones
            self.regs[a] = v
        elif a == 0xF0000:
            self.watchdog_started |= bool(v & 0x40)
            self.regs[a] = v
        elif a == 0xF0008:
            self.kicks += v == 0x5937
            self.unfed = 0
        elif a == 0xF857C:
            self.events.append("reset")
            self.m.emu_stop()
        elif 0xF8700 <= a < 0xF8730:
            self.pins[a - 0xF8700] = v
            if a - 0xF8700 in (C + 0, B + 15):
                self.i2c.pins(self.pins[B + 15] != 0x3E, self.pins[C + 0] != 0x3E)
        elif a == 0xC8005:
            self.power_writes.append(v)
        elif 0xC8128 <= a < 0xC8130:
            raise AssertionError("charger power domain written")
        elif a in (0xF880F, 0xF8D0F, 0xF8E0F):
            if v & 0x80:
                self.dma((a - 0xF880F) >> 8)
        elif 0xF6000 <= a < 0xF6100:
            self.write_usb(a, v)
        elif a == 0xE000E100:
            self.regs[a] |= v
        elif a == 0xE000E180:
            self.regs[0xE000E100] &= ~v
        else:
            self.regs[a] = v
        assert n in (1, 2, 4)

    def port(self, port):
        value, held = 0xFFFF, self.held
        if port == 0:
            for pin, names, low in ROWS:
                if self.pins[pin] == 0x3E:
                    if held:
                        for name, bit in names:
                            if name in held:
                                low ^= bit
                    value &= ~low
        for name, bit in SINGLES[port]:
            if name in held:
                value &= ~bit
        if port == 0 and not self.usb_power:
            value &= ~(1 << 14)
        if port == 1 and not self.charged:
            value &= ~(1 << 12)
        if port == 2 and (self.i2c.drive or self.pins[C] == 0x3E):
            value &= ~1
        return value

    def adc(self):
        code = self.regs[0xC8973] & 0xF
        if self.regs[0xC8971] == 0xEE:                          # the chip's temperature
            return 0x600
        assert self.regs[0xC8971] == 0x8E, "ADC not set up"
        if code == 3:
            return (0x800 + self.battery * 2046 * 100 // (1200 * 370)) // 2
        return self.sticks[[4, 5, 1, 0].index(code)] // 2

    def dma(self, channel):
        src, dest, length = (self.regs[0xF8800 + 0x100 * channel + 4 * i] for i in range(3))
        if channel == 5:
            assert (self.pins[C], self.pins[B + 15]) == (0x3B, 0x3A), "the I2C block has no pins"
            reads = bool(self.regs[0xF8D20] >> 24 & 1)
            assert reads == bool(length & 0xFFFF)
            back = self.i2c.block(bytes(self.m.mem_read(src, length >> 16)), length & 0xFFFF)
            if back:
                self.m.mem_write(dest, back)
            return
        if channel == 6:
            data = bytes(self.m.mem_read(src, length & 0xFFFF))
            if dest == 0xC8025:
                assert self.regs[0xF8E0C] == 8
                self.ucode = data
            else:
                assert self.regs[0xF8E0C] == 0 and 0xC0000 <= dest and dest + len(data) <= 0xC8000
                self.m.mem_write(dest, data)
            return
        command = self.m.mem_read(src, 4)
        address = 0x01000000 | int.from_bytes(command[1:4], "big")
        self.m.mem_write(dest, self.flash_bytes(address, length & 0xFFFF))

    def flash_bytes(self, address, length):
        places = range(address, address + length)
        if self.flash.keys().isdisjoint(places):                # nearly always, and much faster
            return b"\xFF" * length
        return bytes(map(self.flash.get, places, repeat(0xFF)))

    # ---- ROM
    def rom_otp_on(self, *_): pass
    def rom_otp_off(self, *_): pass
    def rom_otp_read(self, a, out, n):                          # address, buffer, length, as stock v1.00 calls it at 0x0101EBF0
        assert (a, n) in ((2, 6), (300, 16)) and 0x20000 <= out < 0x2FF00, "bad OTP read"
        if a == 300:                                            # the ADC's scale: codes for 500 and 1000 mV
            low, high = self.scale
            self.m.mem_write(out, bytes(2) + low.to_bytes(2, "little") + bytes(4) + high.to_bytes(2, "little") + bytes(6))
            return
        self.m.mem_write(out, bytes(range(1, n + 1)))
    def rom_chip_id(self, *_): return 0
    def rom_flash_wait(self, *_): return 1
    def rom_flash_write_enable(self, *_): return 1
    def rom_power_read(self, *_): return 0x00020000
    def rom_block_check(self, start, end, _):
        if start < BASE:
            return 0 if self.stock_cal else 1
        assert start % 32 == end % 32 == 0
        return 1 if self.bad_blocks & set(range(start, end, 32)) else 0

    def rom_flash_command(self, out, opcode, address):
        self.m.mem_write(out, bytes([opcode, address >> 16 & 0xFF, address >> 8 & 0xFF, address & 0xFF]))

    def check_flash(self, address):
        assert STORE <= address < STORE + 0x2000, f"flash write at {address:#x}"
        assert self.m.reg_read(arm.UC_ARM_REG_PRIMASK) & 1, "interrupts on during a flash write"
        assert self.m.reg_read(arm.UC_ARM_REG_LR) < 0x30000, "flash write called from flash"

    def rom_flash_send(self, command, n, _):
        data = self.m.mem_read(command, n)
        address = 0x01000000 | int.from_bytes(data[1:4], "big")
        self.check_flash(address)
        for i, b in enumerate(data[4:]):
            self.flash[address + i] = self.flash.get(address + i, 0xFF) & b
        return 1

    def rom_flash_erase(self, address, *_):
        self.check_flash(address)
        self.erased.append(address)
        for i in range(0x1000):
            self.flash.pop(address + i, None)
        return 1

    # ---- radio core
    def ring(self, block):
        d = self.m.mem_read(0xC0000 + block, 8)
        return [d[i] | d[i + 1] << 8 for i in range(0, 8, 2)]

    def radio(self):
        while self.confirm:
            start, end, at, stop = self.ring(TX)
            if at == stop:
                return
            data = bytearray()
            while at != stop:
                data += self.m.mem_read(0xC0000 + at, 1)
                at = start if at == end else at + 1
                if len(data) >= 4 and len(data) == 4 + (data[2] | data[3] << 8):
                    break
            assert data[0] == 1, "not a command"
            self.m.mem_write(0xC0000 + TX + 4, at.to_bytes(2, "little"))
            self.commands.append((data[1], bytes(data[4:])))
            if data[1] not in (0xB0, 0xB1, 0xB2):
                self.event(6, [data[1], 0])

    def event(self, code, data=b""):
        start, end, _, at = self.ring(RX)
        for b in [2, code, len(data) & 0xFF, len(data) >> 8, *data]:
            self.m.mem_write(0xC0000 + at, bytes([b]))
            at = start if at == end else at + 1
        self.m.mem_write(0xC0000 + RX + 6, at.to_bytes(2, "little"))

    def reports(self):
        """Input reports sent over Bluetooth since the last call."""
        got = [d for op, d in self.commands if op == 0xB0]
        self.commands.clear()
        return got

    # ---- USB block and host
    def write_usb(self, a, v):
        if a in (0xF6026, 0xF6027):
            self.regs[a] &= ~v
        elif 0xF6018 <= a < 0xF601C:
            self.tx[a - 0xF6018].append(v)
        elif a == 0xF6010:
            for ep in range(4):
                if v >> ep & 1:
                    self.ready[ep] = bytes(self.tx[ep]) if self.tx[ep] else self.ready[ep]
                    self.tx[ep].clear()
                if v >> ep & 0x10:
                    self.ready[ep] = b""
        else:
            self.regs[a] = v

    def usb_reset(self):
        self.usb_on, self.ready = True, [None] * 4
        for q in self.tx + self.rx:
            q.clear()
        self.regs[0xF6026] |= 0x80
        self.usb_irq()

    def usb_out(self, ep, data, setup=False):
        self.rx[ep] = deque(data)
        if setup:
            self.ready[0] = None
        self.regs[0xF6026] |= 0x11 if setup else 1 << ep
        self.usb_irq()

    def usb_in(self, ep, ticks=50):
        """The next packet on an IN endpoint, or None (stalled, or nothing in that time)."""
        for _ in range(ticks):
            stall = self.regs[0xF6011] & (1 if ep == 0 else 1 << (2 * ep - 1))
            if stall:
                return None
            if self.ready[ep] is not None:
                data, self.ready[ep] = self.ready[ep], None
                if data:                                        # empty packets: the chip may not tell
                    self.regs[0xF6027] |= 1 << ep
                    self.usb_irq()
                return data
            self.tick()
        return None

    def control(self, kind, request, value, index, length, data=b""):
        self.usb_out(0, bytes([kind, request, value & 0xFF, value >> 8, index & 0xFF, index >> 8, length & 0xFF, length >> 8]), True)
        if kind & 0x80:
            got = b""
            while True:
                packet = self.usb_in(0)
                if packet is None:
                    return None
                got += packet
                if len(packet) < 64 or len(got) >= length:
                    break
            self.tick(2)                                        # the host's empty packet raises no flag (seen on the pad)
            return got
        for i in range(0, length, 64):
            self.tick(2)
            self.usb_out(0, data[i:i + 64])
        return self.usb_in(0)

    def descriptor(self, kind, index=0, length=255, lang=0):
        return self.control(0x80, 6, kind << 8 | index, lang, length)

    def enumerate(self):
        self.usb_reset()
        self.tick(5)
        device = self.descriptor(1, 0, 64)
        assert self.control(0, 5, 7, 0, 0) == b""
        self.tick(2)
        assert self.descriptor(1, 0, 18) == device
        assert self.regs[0xF6004] == 0x87, "address not set"
        config = self.descriptor(2, 0, 9)
        config = self.descriptor(2, 0, config[2] | config[3] << 8)
        assert self.control(0, 9, 1, 0, 0) == b""
        self.tick(5)
        return device, config
