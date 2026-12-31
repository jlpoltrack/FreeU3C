"""Runs build/m0/boot_test in an emulated Cortex-M0. It proves the start-up code, not the hardware."""
import subprocess, sys, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import fw_info, fw_pack

try:
    import unicorn as uc
    from unicorn import arm_const as arm
except ImportError:
    uc = None
BIN, ELF = ROOT / "build/m0/boot_test.bin", ROOT / "build/m0/boot_test.elf"
BASE, STOP = 0x01018000, 0x01000000


@unittest.skipUnless(uc and BIN.exists(), "needs unicorn and the build/m0 build")
class T(unittest.TestCase):
    def setUp(self):
        self.app = BIN.read_bytes()
        nm = subprocess.run(["arm-none-eabi-nm", str(ELF)], capture_output=True, text=True, check=True).stdout
        self.sym = {p[2]: int(p[0], 16) for p in map(str.split, nm.splitlines()) if len(p) == 3}
        m = self.m = uc.Uc(uc.UC_ARCH_ARM, uc.UC_MODE_THUMB | uc.UC_MODE_MCLASS)
        m.ctl_set_cpu_model(arm.UC_CPU_ARM_CORTEX_M0)
        m.mem_map(0x01000000, 0x100000)
        m.mem_write(BASE, self.app)
        m.mem_map(0x20000, 0x10000)
        m.mem_write(0x20000, b"\xA5" * 0x10000)     # RAM is not zero at power-on
        self.regs, self.writes = {0xF8560: 0x103, 0xF8574: 1, 0xF856C: 0x4268, 0xE000ED10: 4}, []
        for base in (0xF0000, 0xE000E000):
            m.mmio_map(base, 0x10000 if base == 0xF0000 else 0x1000,
                       lambda _m, off, _s, b: self.regs.get(b + off, 0), base, self.on_write, base)

    def on_write(self, _m, off, _size, value, base):
        self.regs[base + off] = value
        self.writes.append((base + off, value))

    def word(self, name):
        return int.from_bytes(self.m.mem_read(self.sym[name], 4), "little")

    def interrupt(self, offset):
        """Enter as the ROM's vector would, and return the address the handler ends at."""
        self.m.reg_write(arm.UC_ARM_REG_LR, STOP | 1)
        self.m.emu_start((BASE + offset) | 1, self.sym["tick_exit"] + 2 if offset == 0x16 else STOP, count=50)
        return self.m.reg_read(arm.UC_ARM_REG_PC)

    def test_boot(self):
        self.m.emu_start(BASE | 1, 0, count=5000)
        self.assertEqual(self.word("test_data"), 0x3C3C3C3C)
        self.assertEqual((self.word("assert_count"), self.word("millis")), (0, 0))
        self.assertLessEqual(self.m.reg_read(arm.UC_ARM_REG_SP), 0x2FF00)
        self.assertEqual(self.writes, [
            (0xF856C, 0x4248), (0xF8574, 3), (0xF0000, 0x5B), (0xF0008, 0x5937),    # watchdog first
            (0xE000E010, 0), (0xE000E180, 0xFFFFFFFF), (0xE000E280, 0xFFFFFFFF), (0xE000ED04, 1 << 25),
            (0xF8564, 1), (0xF8578, 0), (0xE000ED10, 0), (0xF8560, 0x106),
            (0xE000E014, 23999), (0xE000E018, 0), (0xE000E010, 7),
            (0xF8707, 0x3F)])                                                     # what boot_test itself does
        self.assertEqual(self.interrupt(0x16), self.sym["tick_exit"] + 2)
        self.assertEqual(self.m.reg_read(arm.UC_ARM_REG_R0), 0xFFFFFFF9)                  # SysTick counts and returns
        self.assertEqual(self.word("millis"), 1)

    def test_kick_follows_tick(self):
        self.m.emu_start(BASE | 1, 0, count=5000)
        pc, n = self.m.reg_read(arm.UC_ARM_REG_PC), len(self.writes)
        self.m.emu_start(pc | 1, 0, count=1000)
        self.assertEqual(len(self.writes), n)                   # no tick, no kick
        self.m.mem_write(self.sym["millis"], b"\1\0\0\0")
        self.m.emu_start(self.m.reg_read(arm.UC_ARM_REG_PC) | 1, 0, count=1000)
        self.assertEqual(self.writes[n:], [(0xF0008, 0x5937)])

    def sleeps(self, at_ms, reset_cause=0):
        """Boot, jump the clock to at_ms, and say whether the main loop ends up in wfi."""
        ran = []
        self.regs[0xF8578] = reset_cause
        self.m.emu_start(BASE | 1, 0, count=5000)
        self.m.mem_write(self.sym["millis"], at_ms.to_bytes(4, "little"))
        self.m.hook_add(uc.UC_HOOK_CODE, lambda m, a, _s, _d: ran.append(bytes(m.mem_read(a, 2))))
        self.m.emu_start(self.m.reg_read(arm.UC_ARM_REG_PC) | 1, 0, count=1000)
        return ran[-1] == b"\x30\xbf"

    def test_sleeps_between_ticks(self):
        self.assertTrue(self.sleeps(10000))
        kicks = self.writes.count((0xF0008, 0x5937))
        for _ in range(5):                                      # woken with no tick: must not kick
            self.m.emu_start((self.m.reg_read(arm.UC_ARM_REG_PC)) | 1, 0, count=1000)
        self.assertEqual(self.writes.count((0xF0008, 0x5937)), kicks)

    def test_awake_just_after_start(self):
        self.assertFalse(self.sleeps(9999))

    def test_no_sleep_after_watchdog_reset(self):
        self.assertFalse(self.sleeps(10000, reset_cause=3))
        self.assertIn((0xF8578, 1), self.writes)                # only the watchdog flag is cleared

    def test_unused_interrupts_wait_for_watchdog(self):
        for offset in [4, 0x0A, 0x10] + [0x1C + 4 * i for i in range(32)]:
            self.writes.clear()
            self.assertEqual((self.interrupt(offset), self.writes), (self.sym["fault_handler"], []), hex(offset))

    def test_common_irq_entry(self):
        """Some Yichip bootloaders skip the per-IRQ entries and jump to +0x9C with r0 = 4n."""
        for i in range(32):
            self.writes.clear()
            self.m.reg_write(arm.UC_ARM_REG_R0, 4 * i)
            self.assertEqual((self.interrupt(0x9C), self.writes), (self.sym["fault_handler"], []), i)
        self.assertEqual(self.sym["irq_dispatch"], BASE + 0x9C)

    def test_looks_like_an_app(self):
        self.assertEqual(self.app[:4], fw_info.APP_ENTRY)
        self.assertEqual(int.from_bytes(self.app[0x168:0x16C], "little"), self.sym["reset_handler"] | 1)
        self.assertTrue(fw_pack.self_test(fw_pack.pack(self.app, 1)))


if __name__ == "__main__":
    unittest.main()
