"""Runs the complete Ultimate 3C+ firmware in an emulated pad. It proves the logic, not the hardware notes behind it."""
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import seal_3c_plus

try:
    import plus_emu
    from plus_emu import MOTORS, POWER, Pad, Reset
    IMAGE = plus_emu.image()
except ImportError:
    IMAGE = None


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def record(at, *values):
    """A calibration record of the stock app."""
    data = struct.pack(f"<{len(values)}H", *values)
    return {at + i: b for i, b in enumerate(data + struct.pack("<H", crc16(data)))}


@unittest.skipUnless(IMAGE, "needs unicorn, the RISC-V tools and the build/plus build")
class T(unittest.TestCase):
    def tearDown(self):
        if hasattr(self, "pad"):
            self.assertLess(self.pad.stack_used(), 2048)                    # of 4 KB; interrupts included
            self.assertEqual(self.pad.word("assert_count"), 0)

    def start(self, *held, **kw):
        self.pad = Pad(held, **kw)
        self.pad.held.clear()
        return self.pad

    def plug(self, *held, **kw):
        """Starts on a computer. Returns the pad and its first input report."""
        p = self.start(*held, usb=True, **kw)
        p.tick(5)
        self.ids = struct.unpack_from("<HH", p.enumerate()[0], 8)
        p.tick(20)
        return p

    def report(self, p, ticks=12):
        """The newest input report. A host asks for one every millisecond."""
        got = None
        for _ in range(ticks):
            got = p.usb_in(1, 1) or got
            p.tick()
        return got

    def test_image(self):
        app = self.start().app
        self.assertEqual(struct.unpack_from("<IIxxxxxxxxI", app, 4), (0x2DC82066, 0x2066, len(app) - 4))
        self.assertEqual(struct.unpack("<I", app[-4:])[0], sum(app[:-4]))
        for bad in (app, app[:-4] + b"\0" * 4, app[:8] + b"\x05" + app[9:-4], b""):
            with self.assertRaises(ValueError):
                seal_3c_plus.seal(bad)

    def test_start_on_battery(self):
        p = self.start()
        self.assertEqual((p.pin(POWER), *map(p.pin, MOTORS)), (1, 0, 0))
        self.assertEqual(p.regs[0x40001005] << 8 | p.regs[0x40001004], 0x60F9)  # watchdog: 2 s
        self.assertEqual(p.reg32(0x40001008) & 0xFFFF, 0x344)
        lights = set()
        for _ in range(1100):
            p.tick()
            lights.add(p.led("WHITE"))
        self.assertEqual(lights, {True, False})                             # looks for a host
        self.assertFalse(p.led("RED") or p.led("OTHER"))
        p.held = {"HOME"}
        p.tick(2900)
        self.assertEqual(p.pin(POWER), 1)
        p.tick(200)
        self.assertEqual(p.pin(POWER), 0)                                   # held for 3 s: off

    def test_bluetooth(self):
        p = self.start()
        p.tick(100)
        config, = p.ble["BLE_LibInit"]
        memory, size, storage = struct.unpack_from("<III", config)
        self.assertTrue(p.sym["data_end"] <= memory and memory + size <= p.sym["bss_end"] and memory % 4 == 0 and storage)
        self.assertEqual(p.role, plus_emu.ADVERTISING)
        (kind, address), = p.ble["GAP_ConfigDeviceAddr"]
        self.assertEqual((kind, address[5], address[3]), (1, 0xE4 | 0xC0, 0xD8))
        self.assertEqual(p.regs[0xE000E415], 0xF0)                          # lowest priority for the long interrupt
        self.assertEqual((p.csr[0xBC0], p.csr[0x804], p.csr[0xBC1]), (0x25, 3, 1))
        vectors = struct.unpack("<23I", p.m.mem_read(plus_emu.RAM, 92))
        names = {5: "Ecall_M_Mode_Handler", 8: "Ecall_U_Mode_Handler", 20: "ble_irq_handler", 21: "LLE_IRQHandler"}
        self.assertEqual({n: vectors[n] for n in names}, {n: p.sym[name] for n, name in names.items()})
        self.assertEqual(p.word("g_LLE_IRQLibHandlerLocation"), p.sym["LLE_IRQLibHandler"])
        self.assertEqual(p.ble["BLE_RegInit"], [])
        p.usb_power = p.charging = True                                     # a computer: Bluetooth ends
        p.tick(30)
        p.enumerate()
        p.tick(50)
        self.assertEqual((p.role, len(p.ble["BLE_LibInit"])), (plus_emu.WAITING, 1))

    def test_short_touch_does_not_start(self):
        p = self.start(home=False)
        self.assertEqual(p.pin(POWER), 0)

    def test_generic(self):
        p = self.plug("B")
        self.assertEqual(self.ids, (0x1209, 1))
        name = p.descriptor(3, 2, 255, 0x409)[2:].decode("utf-16-le")
        self.assertEqual(name, "FreeU3C+")
        first = self.report(p)
        self.assertEqual(len(first), 14)
        self.assertEqual(first[4:], bytes(10))                              # centred, released
        for button, bit in (("A", 0), ("B", 1), ("X", 2), ("Y", 3), ("L", 4), ("R", 5), ("MINUS", 8), ("PLUS", 9),
                            ("L3", 10), ("R3", 11), ("HOME", 12)):
            p.held = {button}                                               # printed letters; bits go by position
            got = self.report(p)
            self.assertEqual(int.from_bytes(got[1:4], "little") & 0x3FFFF, 1 << bit, button)
        p.held.clear()

    def test_sticks(self):
        p = self.plug("B")
        p.sticks = [0x4000 - 0x1800, 0x4000, 0x4000, 0x4000 + 0x1800]
        x, y, rx, ry = struct.unpack_from("<4h", self.report(p), 4)
        self.assertTrue(x > 32000 and y == 0 and rx == 0 and ry < -32000, (x, y, rx, ry))

    def test_factory_calibration(self):
        flash = record(0x200, *[0x2000, 0x4200, 0x6400] * 4) | record(0x220, 0x3000, 0x5000, 0x3000, 0x5000)
        p = self.start("B", usb=True, flash=dict(flash))
        p.sticks, p.triggers = [0x4200] * 4, {"left": 0x5000, "right": 0x4000}
        p.tick(5)
        p.enumerate()
        got = self.report(p, 30)
        self.assertEqual((got[4:12], got[12]), (bytes(8), 0))
        self.assertAlmostEqual(got[13], 122, delta=3)
        p.sticks[0] = 0x3100                                                # half way
        self.assertAlmostEqual(struct.unpack_from("<h", self.report(p), 4)[0], 16384, delta=1500)
        self.assertEqual({a: p.flash[a] for a in flash}, flash)

    def test_triggers(self):
        p = self.plug("X", "R")
        self.assertEqual(self.ids, (0x2DC8, 0x310B))
        self.assertEqual(self.report(p)[4:6], b"\0\0")
        p.triggers = {"left": 0x4000, "right": 0x3000}
        left, right = self.report(p)[4:6]
        self.assertTrue(80 < left < 130 and right == 255, (left, right))
        p.triggers["right"] = 0x4900
        self.assertEqual(self.report(p)[5], 0)
        p.held = {"ZR"}                                                     # its switch alone: the trigger stop is on
        self.assertEqual(self.report(p)[5], 255)

    def test_modes_by_button(self):
        for button, ids in (("X", (0x2DC8, 0x310B)), ("Y", (0x057E, 0x2009)), ("A", (0x054C, 0x05C4)), ("B", (0x1209, 1))):
            p = self.plug(button)
            self.assertEqual(self.ids, ids)
            p.tick(1100)                                                    # saved: the next start uses it too
            q = self.plug(flash=p.flash)
            self.assertEqual(self.ids, ids)
            self.assertLessEqual(set(q.flash), set(range(0x5000, 0x7000)))

    def test_rumble(self):
        p = self.plug("X")
        self.assertEqual([p.pin(m) for m in MOTORS], [0, 0])
        p.usb_out(2, bytes([0, 8, 0, 255, 0, 0, 0, 0]))
        p.tick(3)
        self.assertEqual([p.pin(m) for m in MOTORS], [1, 1])
        self.assertEqual((p.regs[0x40005000], p.read(0x4000500A, 2), p.read(0x40005008, 2)), (8, 5000, 0))
        p.usb_out(2, bytes([0, 8, 0, 0, 0, 0, 0, 0]))
        p.tick(3)
        self.assertEqual((p.regs[0x40005000], p.pin(MOTORS[0])), (0, 0))

    def test_settings_and_bootloader(self):
        p = self.plug("B")
        got = p.control(0xA1, 1, 0x0302, 0, 64)
        self.assertEqual(got[:2], b"\2\4")
        self.assertEqual(p.control(0x21, 9, 0x0303, 0, 8, b"\3BOOT\0\0\0"), b"")
        with self.assertRaisesRegex(Reset, "bootloader"):
            p.tick(100)
        self.assertEqual(bytes(p.m.mem_read(0x20017F84, 4)), b"\xA5\xA5\x5A\x5A")
        self.assertEqual((p.regs[0x40008000], p.regs[0x40008001], p.regs[0x4000101A], p.enabled), (0, 0, 0, 0))
        self.assertEqual((p.pin(POWER), p.csr[0x800] & 0x88), (0, 0x80))      # unplugging must switch it off

    def test_power_on_usb_is_held_late(self):
        """Until then unplugging ends any hang."""
        p = self.plug("B")
        self.assertEqual(p.pin(POWER), 0)
        p.tick(5000)
        self.assertEqual(p.pin(POWER), 1)

    def test_trial_comes_back_by_itself(self):
        p = Pad(("B",), image_name="trial", usb=True)
        p.held.clear()
        p.tick(5)
        p.m.mem_write(p.sym["millis"], (299900).to_bytes(4, "little"))
        with self.assertRaisesRegex(Reset, "bootloader"):
            p.tick(200)

    def test_bringup_started_with_home(self):
        p = Pad(image_name="bringup")

        def run(kicks, tick=True):
            for _ in range(kicks):                                          # it feeds the watchdog once a millisecond
                if tick:
                    p.irq(plus_emu.IRQ_TICK)
                p.go(p.sym["soc_watchdog_kick"])
                p.pc = p.reg(1)
        run(11, tick=False)                                                 # shows the reset cause
        p.go(p.sym["soc_millis"])
        run(1500)                                                           # Home is still down from the start
        self.assertEqual(p.pin(POWER), 1)
        p.held = set()
        run(10)
        p.held = {"HOME"}
        with self.assertRaisesRegex(Reset, "bootloader"):
            run(1100)

    def test_boot_request_in_xbox_mode(self):
        p = self.plug("X")
        self.assertEqual(p.control(0x40, 0xB0, 0x4F42, 0x544F, 0), b"")
        with self.assertRaisesRegex(Reset, "bootloader"):
            p.tick(100)

    def test_ways_to_the_bootloader(self):
        for kw in ({"held": ("L", "R")}, {"cause": 2}):
            for image in ("ultimate3c_plus", "trial", "bringup"):
                with self.assertRaisesRegex(Reset, "bootloader"):
                    Pad(image_name=image, **kw).go(0x5F00)

    def test_marks_a_hang(self):
        """After the watchdog the chip may look freshly powered: then only the marks in RAM tell."""
        p = self.start()
        p.tick(20)
        ram = bytearray(p.m.mem_read(plus_emu.RAM, plus_emu.RAM_SIZE))
        for lost in ((), (0x17F90,), (0x12000,)):                           # either copy will do
            left = bytearray(ram)
            for at in lost:
                left[at:at + 8] = bytes(8)
            with self.assertRaisesRegex(Reset, "bootloader"):
                Pad(ram=bytes(left)).go(0x5F00)
        p.held = {"HOME"}
        p.tick(3100)                                                        # switched off: no hang
        self.assertEqual(p.pin(POWER), 0)
        self.pad = Pad(ram=bytes(p.m.mem_read(plus_emu.RAM, plus_emu.RAM_SIZE)))
        self.assertEqual(self.pad.pin(POWER), 1)

    def link(self, *held, **kw):
        """A pad and an adapter on a computer, paired. Returns both."""
        p = self.start("24G", *held)
        d = Pad(image_name="dongle", usb=True, **kw)
        d.tick(5)
        d.enumerate()
        plus_emu.air(p, d, 60)
        p.held = {"24G", "PAIR"}
        plus_emu.air(p, d, 3000)
        p.held = {"24G"}
        plus_emu.air(p, d, 700)                                             # the adapter comes back as the pad
        self.ids = struct.unpack_from("<HH", d.enumerate()[0], 8)
        plus_emu.air(p, d, 40)
        return p, d

    def test_adapter(self):
        p, d = self.link("X", "R")
        self.assertEqual(self.ids, (0x2DC8, 0x310B))
        self.assertEqual(p.ble["GAPRole_PeripheralInit"], [])
        self.assertTrue(p.led("WHITE") and d.pin(12))                       # both say: connected
        p.held = {"24G", "A"}
        p.triggers["right"] = 0x3000
        for _ in range(12):
            plus_emu.air(p, d)
            got = d.usb_in(1, 1) or got if _ else d.usb_in(1, 1)
        self.assertEqual((got[2:4], got[5]), (b"\0\x10", 255))
        d.usb_out(2, bytes([0, 8, 0, 255, 0, 0, 0, 0]))
        plus_emu.air(p, d, 10)
        self.assertEqual([p.pin(m) for m in MOTORS], [1, 1])
        d.usb_out(2, bytes([0, 8, 0, 0, 0, 0, 0, 0]))
        plus_emu.air(p, d, 10)
        self.assertEqual([p.pin(m) for m in MOTORS], [0, 0])
        d.tick(200)                                                         # out of range: let go of everything
        for _ in range(5):
            got = d.usb_in(1, 5) or got
        self.assertEqual((got[2:4], got[5]), (b"\0\0", 0))
        d.tick(3500)
        d.enumerate()
        self.assertEqual(d.descriptor(1)[8:12], b"\x09\x12\x02\0")          # no pad
        plus_emu.air(p, d, 1100)                                            # the pad saves
        self.assertTrue(set(p.flash) | set(d.flash) <= set(range(0x5000, 0x7000)))
        self.assertEqual((d.word("assert_count"), p.word("assert_count")), (0, 0))
        q, e = Pad({"24G"}, flash=p.flash), Pad(image_name="dongle", usb=True, flash=d.flash)
        plus_emu.air(q, e, 2060)                                            # no computer: the radio starts after 2 s
        for _ in range(10):                                                 # steady: they know each other
            plus_emu.air(q, e, 30)
            self.assertTrue(e.pin(12))
        self.assertLess(max(d.stack_used(), e.stack_used()), 2048)

    def test_adapter_leads_to_its_bootloader(self):
        d = Pad(image_name="dongle", usb=True)
        self.assertEqual(struct.unpack_from("<II", d.app, 4), (0x2DC82069, 0x2069))
        d.tick(5)
        device, config = d.enumerate()
        self.assertEqual(device[8:12], b"\x09\x12\x02\0")
        self.assertIsNone(d.control(0xA1, 1, 0x0302, 0, 64))                # it has no settings
        with self.assertRaisesRegex(Reset, "bootloader"):
            d.control(0x21, 9, 0x0303, 0, 8, b"\3BOOT\0\0\0")
            d.tick(100)
        d = Pad(image_name="dongle", usb=True)                              # a computer that cannot set it up
        d.tick(5)
        d.usb_reset()
        d.tick(5)
        d.m.mem_write(d.sym["millis"], struct.pack("<I", 59990))
        with self.assertRaisesRegex(Reset, "bootloader"):
            d.tick(30)
        ram = bytes(Pad(image_name="dongle").m.mem_read(plus_emu.RAM, plus_emu.RAM_SIZE))
        for kw in ({"cause": 2}, {"ram": ram}):
            with self.assertRaisesRegex(Reset, "bootloader"):
                Pad(image_name="dongle", **kw)

    def test_adapter_first_image(self):
        d = Pad(image_name="dongle_bringup")
        with self.assertRaisesRegex(AssertionError, "stuck"):
            d.go(0x5F00, 2_000_000)
        self.assertEqual(d.word("millis") // 1000, 4)                       # showed for 4 s, then hung as planned
        self.assertTrue(d.flash)
        for kw in ({"ram": bytes(d.m.mem_read(plus_emu.RAM, plus_emu.RAM_SIZE))}, {}, {"cause": 2}):
            with self.assertRaisesRegex(Reset, "bootloader"):               # whether the hang was noticed or not
                Pad(image_name="dongle_bringup", flash=dict(d.flash), **kw).go(0x5F00)

    def test_switch_needs_a_restart(self):
        p = self.start()
        p.tick(50)
        p.held = {"24G"}
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(300)

    def test_dead_crystal(self):
        """The way to the bootloader must not need the crystal."""
        for kw in ({"held": ("L", "R")}, {"cause": 2}):
            for image in ("ultimate3c_plus", "bringup"):
                try:
                    Pad(image_name=image, **kw).go(0x5F00)
                except Reset as reset:
                    pad = reset.pad
                self.assertEqual(pad.events, ["bootloader"])
                self.assertFalse(pad.crystal)

    def test_unplug_and_plug(self):
        p = self.plug("B")
        p.usb_power = p.charging = False
        p.tick(30)
        self.assertEqual(p.regs[0x40008000], 0)
        p.usb_power = p.charging = True
        p.tick(30)
        p.enumerate()
        self.assertEqual(len(self.report(p, 30)), 14)

    def test_charging_light(self):
        p = self.plug("B")
        self.assertTrue(p.led("RED"))
        p.charging = False
        p.tick(20)
        self.assertFalse(p.led("RED"))

    def test_wakes_the_host(self):
        p = self.plug("B")
        p.control(0, 3, 1, 0, 0)                                            # the host allows it
        p.usb_suspend(True)
        p.tick(20)
        p.held = {"A"}
        seen = 0
        for _ in range(40):
            p.tick()
            seen += p.regs[0x40008001] >> 2 & 1
        self.assertAlmostEqual(seen, 8, delta=1)                            # ms of the wake-up signal
        p.usb_suspend(False)
        p.held.clear()

    def test_trial_writes_nothing(self):
        p = self.plug("X", image_name="trial")
        p.tick(1500)
        self.assertEqual((p.flash, p.erased, p.word("assert_count")), ({}, [], 1))    # it says that saving failed
        del self.pad


if __name__ == "__main__":
    unittest.main()
