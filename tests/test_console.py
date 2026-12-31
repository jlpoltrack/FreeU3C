"""The console image in the emulated pad, with the real tools/pad_console.py on the other end of its serial port."""
import io, struct, sys, unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    import fast_uc
    import pad_emu
    from pad_emu import Pad, Reset, STOP
    READY = (pad_emu.BUILD / "console.elf").exists()
except ImportError:
    READY = False
import pad_console as pc
import test_firmware_emu as firmware
import pad_ep0

SLICE = 60000                                    # instructions per emulated millisecond, at most


class PadTime:
    """The tools' clock. Every look at it is 8 ms, as long as a read takes in the pad: a limit then depends on the pad, not on how busy
    this computer is."""
    now = 0.0

    def monotonic(self):
        self.now += 0.008
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class Port:
    """The emulated pad as a serial port. Time in the pad goes on while the tool reads."""
    def __init__(self, pad):
        self.pad = pad
        pad.go(pad.sym["console_key"] & ~1)
        self.device, self.config = pad.enumerate()
        assert pad.control(0x21, 0x22, 3, 0, 0) == b""                # DTR and RTS: a program opened the port

    def read(self, _n):
        got = b""
        try:
            for _ in range(8):
                self.pad.tick()
                if self.pad.ready[1]:
                    got += self.pad.usb_in(1)
        except Reset as e:
            raise OSError(str(e)) from e
        return got

    def write(self, data):
        self.pad.usb_out(2, data)


class ConsolePad(Pad):
    """Every pass of console_poll is a millisecond. It is inlined, so the watchdog kick in it is what we stop at."""
    def __init__(self, held=(), radio_answers=False, image="console", **kw):
        self.passing, self.radio_answers = False, radio_answers
        super().__init__(held, image, usb=True, **kw)

    def setup_cpu(self):
        super().setup_cpu()
        kick = self.sym["soc_watchdog_kick"] & ~1
        fast_uc.on_code(self.m, self.at_kick, (kick, kick))

    def at_kick(self, _address):
        """Stops before the kick, and lets it pass the next time. Until the USB is on nothing stops."""
        if self.usb_on and not self.passing:
            self.m.emu_stop()
        self.passing = not self.passing

    def usb_irq(self):
        for _ in range(10000):                                        # it stays pending while the firmware has it masked
            if self.regs[0xE000E100] & 1 and not self.primask():
                break
            self.go(STOP, 20)
        super().usb_irq()

    def tick(self, n=1):
        for _ in range(n):
            self.now += 1
            self.regs[0xF6029], self.regs[0xF602A] = self.now & 0xFF, self.now >> 8 & 7
            if self.regs[0xE000E010] == 7 and not self.primask():
                self.irq(0x16)
            self.go(STOP, SLICE)
            if self.radio_answers:
                self.radio()
            assert self.pins[7] != 0x3F, "the console holds the power"


@unittest.skipUnless(READY, "needs unicorn and build/m0")
class T(unittest.TestCase):
    def setUp(self):
        clock = PadTime()
        for tool in (pc, pad_ep0):
            p = mock.patch.object(tool, "time", clock)
            p.start()
            self.addCleanup(p.stop)

    def run_tool(self, pad, keys):
        port, log, out = Port(pad), io.StringIO(), io.StringIO()
        c = pc.Console(lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], lambda _: port, log, out)
        with mock.patch.object(pc, "STEP_WAIT", 25):
            return pc.run_steps(c, keys), out.getvalue(), log.getvalue(), port

    def test_all_steps(self):
        p = ConsolePad()
        p.i2c.regs.update({0x12 + i: v for i, v in enumerate([0, 0x10, 0, 0, 0, 0x20])})         # after the gyro: 1 g and 2 g
        code, out, log, port = self.run_tool(p, "ifocam")
        self.assertEqual(code, 0, out)
        self.assertEqual(struct.unpack_from("<HH", port.device, 8), (0x1209, 2))
        for text in ("from radio 1c00 1fff 1c00 1c00 empty", "to radio   4c80 4fe0 4c80 4c80 empty",
                     "microcode at: 01030bc4", "radio started: 1", "pages that failed: 0", "bytes not FF in 8192: 0", "not FF of 6: 6", "of these zero: 0",
                     "no valid stock calibration", "left X 2816", "battery mV 379", "state (2 = ready): 2", "00: d1 00", "registers after it", "1000 0000 2000 0000 0000 0000", "asserts: 0"):
            self.assertIn(text, out)
        self.assertEqual(out.count("about to: "), 6)
        self.assertEqual(out.count("done, ms: "), 6)
        self.assertIn("[key o]", log)
        self.assertEqual((p.flash, p.erased), ({}, []))
        self.assertEqual([p.led(x) for x in ("BATTERY", "P1", "P2", "P4", "LINK", "FUNCTION")], [True] * 5 + [False])

    def test_battery(self):
        p = ConsolePad()
        code, out, _, _ = self.run_tool(p, "p")
        self.assertEqual(code, 0)
        self.assertIn("1000 us apart:\n 1899 1899", out.replace("1898", "1899"))
        self.assertIn("factory scale: counts per 500 mV 426, code at 0 V by it 1024", out)
        self.assertRegex(out, r"battery mV by it: 379\d, by ours: 379\d\n")
        self.assertIn("\n0 0 1 ", out)
        p.charged = True
        self.assertIn("\n0 1 1 ", self.run_tool_again(p, "p"))

    def test_battery_scale(self):
        for scale, mv in (((1392, 1767), 408), ((1450, 1876), 356), ((0xFFFF, 0xFFFF), 356), ((1392, 1400), 356)):    # the owner's pad; nominal; blank; nonsense
            p = ConsolePad()
            p.scale, p.battery = scale, 3576
            self.assertRegex(self.run_tool(p, "a")[1], rf"battery mV {mv}\d\n")

    def run_tool_again(self, pad, key):
        port = Port.__new__(Port)
        port.pad = pad
        out = io.StringIO()
        c = pc.Console(None, None, io.StringIO(), out)
        c.port = port
        c.send(key)
        self.assertTrue(c.until_prompt(25))
        return out.getvalue()

    def test_bluetooth(self):
        for key in "rv":
            p = ConsolePad(radio_answers=True)
            if key == "v":                                              # skips most of the minute, once the pad is visible
                p.m.hook_add(pad_emu.uc.UC_HOOK_CODE, self.skip_minute(p), None, p.sym["bt_task"] & ~1, p.sym["bt_task"] & ~1)
            code, out, _, _ = self.run_tool(p, key)
            self.assertEqual(code, 0, out)
            for op in ("04", "01", "00", "0c", "15", "a0", "03", "26", "42", "39", "79", "02"):
                self.assertIn(f" < 06 done, bytes 2: {op} 00\n", out)
            self.assertRegex(out, r"at the end ms \d+ state: visible\ndone")
            self.assertEqual([c[1] for c in p.commands if c[0] == 2], [b"\0", b"\3", b"\0"])
            self.assertNotIn("e417d8", out.replace(" ", ""))
            self.assertGreater(int(out.split("done, ms: ")[1].split()[0]), {"r": 10, "v": 60000}[key])
            self.assertIn("only once per start", self.run_tool_again(p, "r"))

    def test_pair_and_play(self):
        pairing = bytes(range(0x61, 0x61 + 28))
        p, port = ConsolePad(radio_answers=True), None
        port = Port(p)
        out = io.StringIO()
        c = pc.Console(None, None, io.StringIO(), out)
        c.port = port
        self.assertTrue(c.until_prompt(25))
        c.send("w")
        steps = [("state: visible", lambda: (p.event(3, b"\x13"), p.event(0xB9), p.event(0x0E, bytes(range(0x51, 0x57))))),
                 ("> 28, bytes 1: 00", lambda: (p.event(0xB5, pairing), p.event(0xB0), p.event(0xB8, b"\x12\0"))),
                 ("state: connected", lambda: (setattr(p, "held", {"A"}), p.sticks.__setitem__(0, 3300), p.event(0xBC, bytes([0x43, 2])))),
                 ("buttons 000001", lambda: p.event(0xB6, b"\x08")),
                 ("state: calls the host", lambda: port.write(b" "))]
        for text, act in steps:
            for _ in range(200):
                if text in out.getvalue():
                    break
                c.read()
            self.assertIn(text, out.getvalue())
            self.assertEqual(p.led("LINK"), "connected" in text or "buttons" in text)
            act()
        self.assertTrue(c.until_prompt(25))
        text = out.getvalue()
        for line in ("< 03 link down, bytes 1: 13", "< b9 link up, no HID yet, bytes 0", "< 0e asks to confirm the pairing, bytes 6\n", "< b5 new pairing, bytes 28\n",
                     "< b8 sniff interval, bytes 2: 12 00", "< bc control, bytes 2: 43 02", "> b2, bytes 18: a3 02", "< b6 HID disconnected, bytes 1: 08",
                     "> b1, bytes 24\n", "> 02, bytes 1: 03"):
            self.assertIn(line, text)
        for secret in (pairing, bytes(range(0x51, 0x57))):
            for form in (secret[:3].hex(), secret[:3].hex(" ")):
                self.assertNotIn(form, text)
        reports = [d for op, d in p.commands if op == 0xB0]
        self.assertTrue(any(d[:2] == b"\xA1\1" and d[2] & 2 for d in reports), reports)

    def skip_minute(self, p):
        def hook(m, *_):
            if (2, b"\3") in p.commands and not p.passed:
                p.passed = True
                m.mem_write(p.sym["millis"], (p.word("millis") + 59500).to_bytes(4, "little"))
        p.passed = False
        return hook

    def test_alone(self):
        p = ConsolePad()
        p.go(p.sym["console_key"] & ~1)
        p.m.mem_write(p.sym["millis"], (59990).to_bytes(4, "little"))
        p.usb_on = True
        with self.assertRaisesRegex(Reset, "bootloader"):
            p.tick(30)

    def ep0(self, spoil=None, stages=pad_ep0.STAGES, args=("--batches", "1")):
        """tools/pad_ep0.py against the pad, which is a new one after each restart. spoil(data) can change what the pad gets, or raise
        OSError as a dead endpoint does."""
        pads, out = [], io.StringIO()

        def connect(_):
            pads.append(ConsolePad())
            return Port(pads[-1])

        class Dev:
            def open_path(self, path):
                assert path == b"x"

            def close(self):
                pass

            def send_feature_report(self, data):
                data = spoil(data) if spoil else data
                if pads[-1].control(0x21, 9, 0x0300 | data[0], 2, len(data), data) is None:
                    raise OSError("stall")
                return len(data)

            def get_feature_report(self, report, size):
                got = pads[-1].control(0xA1, 1, 0x0300 | report, 2, size)
                if got is None:
                    raise OSError("stall")
                return got
        hid = SimpleNamespace(device=Dev, enumerate=lambda v, i: [{"path": b"x", "usage_page": 0xFF00}])
        log = io.StringIO()
        log.close = lambda: None
        with mock.patch.object(pad_ep0, "open_log", lambda _: log), mock.patch.object(pad_ep0, "PAUSE", 0), \
                mock.patch.object(pc, "STEP_WAIT", 25), mock.patch.object(sys, "stdout", out), mock.patch.object(pad_ep0, "STAGES", stages):
            code = pad_ep0.main(list(args), hid, lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], connect)
        return code, out.getvalue(), log.getvalue(), pads

    def test_control_data(self):
        code, out, log, pads = self.ep0()
        self.assertEqual((code, len(pads)), (0, 6), log[-2000:])
        self.assertEqual(out.count("failed on the host 0\n"), 5 * 10, out)
        self.assertEqual(out.count("get set8 set56: set: right 20, wrong 0, lost 0; get: right 10, wrong 0; "), 5, out)
        for text in ("input reports: on", "trace: off", "interrupt late by us: 100"):
            self.assertIn(text, log)
        self.assertEqual(out.count("refused 10, but reported as sent 0; "), 15, out)
        self.assertRegex(log, r"t \d+ 11[0-9a-f]{4}08 0000[0-9a-f]{2}ff 21093800")      # a request of 56 bytes
        self.assertRegex(log, r"t \d+ [04]1[0-9a-f]{4}38 3800[0-9a-f]{2}38 00000000")    # and its data

    def test_ways_to_refuse(self):
        code, out, log, pads = self.ep0(args=("--refusals", "--batches", "1"))
        self.assertEqual((code, len(pads)), (0, 5), out)
        self.assertEqual(out.count("refused 10, but reported as sent 0; "), 4 * 6, out)
        self.assertNotIn("never reached", out)
        for text in ("refuse: empty the FIFO, stall, no trigger", "refuse: stall, empty the FIFO, trigger", "refuse: stall, empty the FIFO, no trigger"):
            self.assertIn(text, log)

    def test_no_way_to_refuse_harms(self):
        """Over 56 bytes at any moment, refused in each way: never delivered, and endpoint 0 lives. With the stall first, the chip hardly
        ever takes a repeat of the data."""
        class Racing(ConsolePad):
            each = None

            def setup_cpu(self):
                super().setup_cpu()
                fast_uc.on_every_instruction(self.m, self)
        self.p, taken = Racing(), []
        c = pad_ep0.Console(None, None, io.StringIO(), io.StringIO())
        c.port = Port(self.p)
        ask = lambda key: pad_ep0.ask(c, key)
        self.assertTrue(c.until_prompt(25))
        for way in range(4):
            count = 0
            for size in (57, 64):
                for late in (*range(0, 170, 5), 2000):
                    firmware.T.bus(self, bytes([0x21, 9, 3, 3, 2, 0, size, 0]), b"\3" + bytes(size - 1), late=late, rate=8, patience=3)
                    count += self.accepted
                    self.assertIsNone(self.p.usb_in(0), (way, size, late))
                    self.assertEqual(len(self.p.descriptor(1, 0, 18) or b""), 18, (way, size, late))
            taken.append(count)
            self.assertIn("report 3 right 0 wrong 0", ask("u") or "")
            ask("s")
        self.assertLess(max(taken[2:]), min(taken[:2]) / 4, taken)

    def test_refused_but_reported_as_sent(self):
        with mock.patch.object(pad_ep0, "refused", lambda step, *_: step != 3):
            code, out, _, _ = self.ep0(stages=pad_ep0.STAGES[:1])
        self.assertEqual(code, "DATA RIGHT, but refusals reported as sent: trace, set64 (10); trace, get set64 (10)")
        self.assertIn("trace, bad-get: refused 10, but reported as sent 0; never reached the pad 10; ", out)

    def test_control_data_gone_wrong(self):
        sent = []

        def spoil(data):
            sent.append(data)
            if len(sent) == 3:
                return data[:4] + b"\xEE" + data[5:]
            if len(sent) == 16:
                raise OSError("timeout")
            return data
        code, out, log, pads = self.ep0(spoil, pad_ep0.STAGES[:1])
        self.assertEqual((code, len(pads)), ("NOT RIGHT: trace, set8; trace, set56", 3))
        self.assertIn("trace, set8: set: right 9, wrong 1, lost 0; failed on the host 0", out)
        self.assertIn("trace, set56: set: right 5, wrong 0, lost 0; failed on the host 1", out)
        self.assertIn("trace, get set8 set56: set: right 20,", out)                   # goes on after a restart
        self.assertIn("wrong: report 1, bytes 7, starts ", log)
        self.assertIsNone(pad_ep0.right_answer(b"\2" + bytes(60)))
        self.assertIsNone(pad_ep0.right_answer(b""))

    def test_rescue(self):
        ports = [SimpleNamespace(device="/dev/x", vid=0x1209, pid=2)]
        with mock.patch.object(pc.os, "open", return_value=7) as opened, mock.patch.object(pc.os, "write") as write, \
                mock.patch.object(pc.os, "close") as close, mock.patch.object(sys, "stdout", io.StringIO()):
            self.assertEqual(pc.main(["--rescue"], lambda: ports, None), 0)
            self.assertIn("found 0", pc.main(["--rescue"], lambda: [], None))
        self.assertEqual((opened.call_count, write.call_args.args, close.call_args.args), (1, (7, b"g"), (7,)))

    def test_input_reports(self):
        p = ConsolePad()
        self.assertEqual(self.run_tool(p, "e")[0], 0)
        got = [r for r in (p.usb_in(2, 200) for _ in range(5)) if r]
        self.assertEqual([(r[0], len(r)) for r in got], [(4, 21)] * 5)

    def test_dead_radio_feeds_the_watchdog(self):
        p = ConsolePad(dead_radio=True, bites=True)
        p.go(p.sym["console_key"] & ~1)
        self.assertEqual((p.events, p.led("P1")), ([], False))                      # three tries, each fed

    def test_boot_mode_by_a_clean_restart(self):
        p = ConsolePad(bites=True)
        c = pc.Console(lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], lambda _: Port(p), io.StringIO(), io.StringIO())
        self.assertEqual(pc.run_steps(c, "ij"), 0)
        self.assertEqual((p.events, p.regs[0xF6000]), (["watchdog"], 0))            # off the bus first
        with self.assertRaisesRegex(Reset, "bootloader"):
            ConsolePad(reset_cause=2, bites=True).go(STOP)

    def test_restart(self):
        first, pads = ConsolePad(), []

        def connect(_):
            pads.append(first if not pads else ConsolePad())
            return Port(pads[-1])
        out = io.StringIO()
        c = pc.Console(lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], connect, io.StringIO(), out)
        self.assertEqual(pc.run_steps(c, "gij"), 0)
        self.assertEqual(out.getvalue().count("--- start ---"), 2)
        self.assertEqual((first.events, pads[1].events), (["reset"], ["bootloader"]))

    def test_waiting_event(self):
        p = ConsolePad()
        port = Port(p)
        p.m.mem_write(0xC1C00, b"\x02\x05\0\0")
        p.m.mem_write(0xC4FF6, b"\x04\x1c")
        c = pc.Console(lambda: [SimpleNamespace(device="p", vid=0x1209, pid=2)], lambda _: port, io.StringIO(), io.StringIO())
        self.assertEqual(pc.run_steps(c, "i"), 0)
        self.assertIn("1c00 1c04 holds 02 05 00 00\n", c.show.getvalue())

    def test_sensor_without_a_sample(self):
        p = ConsolePad()
        p.i2c.regs.update({0x0C + i: 0x80 * (i & 1) for i in range(12)})
        code, out, _, _ = self.run_tool(p, "m")
        self.assertEqual((code, out.count("0000 0000 0000 0000 0000 0000\n")), (0, 10))

    def sensor_rounds(self, change=lambda i2c: None):
        p = ConsolePad()
        p.i2c.regs = {0x72: 0x86} | {3 + i: 0x10 + i for i in range(12)}
        change(p.i2c)
        code, out, _, _ = self.run_tool(p, "y")
        self.assertEqual(code, 0)
        return out

    def test_sensor_rounds(self):
        out = self.sensor_rounds()
        self.assertEqual(out.count("no answer 0, wrong ID 0, write failed 0, no sample 0, good 25; first sample after ms, at most 0\n"), 3, out)
        self.assertEqual(out.count("500 long reads, wrong: 0\n"), 2)
        self.assertIn("the board pulls both up: 3\naddresses that answer, of 08 to 77: 68\n", out)

    def test_sensor_rounds_that_fail(self):
        def bank(i2c):
            """Any write of 4 to 7F makes it answer 0, until 0 is written there."""
            accept, block = i2c.accept, i2c.block

            def slow(*a):
                ok = accept(*a)
                i2c.other_bank = i2c.regs.get(0x7F) == 4
                return ok

            def fast(*a):
                back = block(*a)
                i2c.other_bank = i2c.regs.get(0x7F) == 4
                return back
            i2c.accept, i2c.block = slow, fast
        out = self.sensor_rounds(bank)
        self.assertEqual(out.count("in round 1, wrong ID ; detail 0\n  ID read: 00\n  lines, 3 = both high: 3\n  68 register 00: 00\n"), 3, out)
        self.assertEqual(out.count("  69 register 72: ff\n  6b register 00: ff\n  not found after nothing\n"
                                   "  not found after i2c_init\n  FOUND after 7F = 00\n"), 3, out)
        out = self.sensor_rounds(lambda i2c: setattr(i2c, "asleep", True))
        self.assertEqual(out.count(" no answer 25, wrong ID 0,"), 3, out)
        self.assertIn("08 to 77: none\n", out)
        self.assertIn("not found after 1 s of rest\n  did a write end: 1\n", out)
        out = self.sensor_rounds(lambda i2c: setattr(i2c, "latched", True))
        self.assertEqual((out.count("FOUND after I3C's reset pattern\n"), out.count("good 24;")), (1, 1), out)
        out = self.sensor_rounds(lambda i2c: setattr(i2c, "block_hangs", True))
        self.assertEqual((out.count("no answer 25"), out.count("  ID read: a5\n")), (3, 3), out)

    def test_crash(self):
        p = ConsolePad()
        crash = p.sym["identity_address"] & ~1
        p.m.hook_add(pad_emu.uc.UC_HOOK_CODE, lambda m, *_: (p.events.append("crash"), m.emu_stop()), None, crash, crash)
        code, out, _, _ = self.run_tool(p, "fo")
        self.assertIn("no prompt after step o", code)
        self.assertTrue(out.rstrip().endswith("waiting for it]") and "about to: read the chip's number" in out)

    def test_fault_key(self):
        p = ConsolePad()
        with self.assertRaisesRegex(pad_emu.uc.UcError, "[Ee]xception|[Ii]nvalid"):      # this emulator doesn't take the fault itself
            self.run_tool(p, "k")

    def test_other_keys(self):
        p = ConsolePad()
        code, out, _, port = self.run_tool(p, "l")
        self.assertEqual(code, 0)
        self.assertIn("player 4\nStatus\nMapping\nbattery\n", out)
        port.write(b"j")
        with self.assertRaisesRegex(OSError, "bootloader"):
            for _ in range(200):
                port.read(0)
        with mock.patch("sys.stdout", io.StringIO()):
            self.assertIn("only the keys", pc.main(["--run", "hi"], None, None))

    def test_dead_radio(self):
        p = ConsolePad(dead_radio=True)
        p.tick(50)
        self.assertEqual([p.led(x) for x in ("BATTERY", "P1", "P2", "P4")], [True, False, False, False])
