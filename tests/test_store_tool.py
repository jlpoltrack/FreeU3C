"""The image storetest in the emulated pad, with the real tools/pad_store.py: a good run, and every fault it is there for."""
import io, random, sys, unittest, zlib
from pathlib import Path
from types import SimpleNamespace
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    import fast_uc
    import pad_emu
    from test_console import ConsolePad, PadTime, Port
    READY = (pad_emu.BUILD / "storetest.elf").exists()
except ImportError:
    READY, ConsolePad = False, object
import pad_store

A, B = 0x01050000, 0x01051000


def chip():
    """Raw flash as in a used pad: our app, and stock's settings."""
    r = random.Random(1)
    flash = {a: r.randrange(255) for a in range(0x0101C000, 0x0101D000)}
    flash.update({a: 0xF7 for start in (0x0107D000, 0x0107E000, 0x01003000) for a in range(start, start + 100)})
    return flash


class StorePad(ConsolePad):
    """power: how many flash commands (a page or an erase) still work before the power goes; the last one is half done."""
    def __init__(self, flash, power=None, moved=0, always_ff=False, masks=False):
        self.power, self.moved, self.always_ff, self.masks, self.cut = power, moved, always_ff, masks, False
        super().__init__(flash=flash, image="storetest")

    def setup_cpu(self):
        super().setup_cpu()
        crc = self.sym["crc32_update"] & ~1
        fast_uc.on_code(self.m, self.fast_crc, (crc, crc))

    def fast_crc(self, _address):
        """The megabyte is read many times: the firmware's own CRC is tested elsewhere."""
        c, data, n = self.arguments.read()
        self.put_r0(zlib.crc32(self.m.mem_read(data, n), c ^ 0xFFFFFFFF) ^ 0xFFFFFFFF)
        self.put_pc(self.get_lr())

    def dma(self, channel):
        super().dma(channel)
        dest, length = self.regs[0xF8804], self.regs[0xF8808] & 0xFFFF
        if channel == 0 and self.always_ff:
            self.m.mem_write(dest, b"\xFF" * length)
        if channel == 0 and self.masks:                                     # the CPU's view in place of the raw one
            at = 0x01000000 | int.from_bytes(self.m.mem_read(self.regs[0xF8800], 4)[1:4], "big")
            self.m.mem_write(dest, bytes(self.m.mem_read(at, length)))

    def spend(self):
        if self.power is not None:
            self.power -= 1
            self.cut = self.power <= 0
        return self.cut

    def rom_flash_send(self, command, n, _):
        if self.cut:
            return 0
        data = self.m.mem_read(command, n)
        at = 0x01000000 | int.from_bytes(data[1:4], "big")
        self.check_flash(at)
        half = self.spend()
        for i, b in enumerate(data[4:]):
            old = self.flash.get(at + self.moved + i, 0xFF)
            self.flash[at + self.moved + i] = old & (b | (0xF0 if half else 0))
        if half:
            self.m.emu_stop()
        return 1

    def rom_flash_erase(self, address, *_):
        if self.cut:
            return 0
        if self.spend():
            self.check_flash(address)
            for i in range(0x1000):
                self.flash[address + i] = 0                                  # flash clears a sector before it erases it
            self.m.emu_stop()
            return 1
        return super().rom_flash_erase(address)


class StorePort(Port):
    def read(self, n):
        got = super().read(n)
        if self.pad.cut:
            raise OSError("power gone")
        return got


class Tool(unittest.TestCase):
    def setUp(self):
        p = mock.patch.object(pad_store.pc, "time", PadTime())
        p.start()
        self.addCleanup(p.stop)

    def run_tool(self, flash, *argv, answer="WRITE", **faults):
        pads, out = [], io.StringIO()

        def connect(_):
            if pads and pads[-1].cut:
                raise OSError("no power")
            pads.append(StorePad(flash, **faults))
            return StorePort(pads[-1])
        with mock.patch("sys.stdout", out), mock.patch.object(pad_store, "open_log", lambda _: io.StringIO()), \
                mock.patch.object(pad_store.pc, "GONE_WAIT", 2):
            code = pad_store.main(argv, lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], connect, lambda _: answer)
        return code, out.getvalue(), pads


@unittest.skipUnless(READY, "needs unicorn and a target build in build/m0")
class T(Tool):
    def test_reads_only(self):
        flash = chip()
        before = dict(flash)
        code, out, _ = self.run_tool(flash)
        self.assertEqual((code, flash), (0, before), out)
        self.assertIn("PASS: raw reads are right", out)

    def test_second_run_without_a_restart(self):
        """The port still holds the end of the last run's output, and no menu comes by itself."""
        pad = StorePad(chip())
        port = StorePort(pad)
        port.write(b"?")
        for _ in range(100):
            port.read(0)
        old = [b"done, ms: 5\n> "]
        port.read = lambda n: old.pop() if old else StorePort.read(port, n)
        s = pad_store.Store(lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], lambda _: port, io.StringIO(), io.StringIO())
        s.begin()
        self.assertTrue(s.check())

    def test_write(self):
        flash = chip()
        before = dict(flash)
        code, out, pads = self.run_tool(flash, "--write")
        self.assertEqual(code, 0, out)
        self.assertEqual(({a: b for a, b in flash.items() if b != 0xFF}, len(pads)), (before, 2))
        self.assertIn("SAVED DATA CAME BACK", out)
        self.assertEqual(pads[0].erased, [A, B, A])

    def test_bad_reads(self):
        for fault in ({"always_ff": True}, {"masks": True}):
            flash = chip()
            before = dict(flash)
            code, _, _ = self.run_tool(flash, "--write", **fault)
            self.assertIn("raw reads", code)
            self.assertEqual(flash, before)

    def test_write_lands_elsewhere(self):
        for moved in (0x1000, -0x1000, 0x80000, -0x4D000):                  # the last into used data
            flash = chip()
            before = dict(flash)
            code, out, pads = self.run_tool(flash, "--write", moved=moved)
            self.assertIn("one byte written", code)
            self.assertIn(f"changed: {A + moved:08x}", out)
            self.assertEqual(pads[0].erased, [])
            self.assertLessEqual(sum(flash.get(a, 255) != before.get(a, 255) for a in {*flash, *before}), 1)

    def test_foreign_data(self):
        for at, value in ((A, 0), (A + 0xFFF, 0xFE), (B, 0x12)):
            flash = chip() | {at: value}
            for option in ("--write", "--clear"):
                code, _, pads = self.run_tool(flash, option)
                self.assertIn("nothing foreign", code)
                self.assertEqual((pads[0].erased, flash[at]), ([], value))

    def test_not_confirmed(self):
        flash = chip()
        self.assertEqual(self.run_tool(flash, "--write", answer="yes")[0], "nothing done")
        with mock.patch.object(pad_store, "WORD", "WRITe"):
            code, out, pads = self.run_tool(flash, "--write", answer="WRITe")
        self.assertIn("nothing written", out)
        self.assertEqual((flash, pads[0].erased), (chip(), []))


if __name__ == "__main__":
    unittest.main()
