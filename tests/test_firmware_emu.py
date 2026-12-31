"""Runs the complete firmware in an emulated pad. It proves the logic, not the hardware notes behind it."""
import hashlib
import re
import struct
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
try:
    import fast_uc
    import pad_emu
    from pad_emu import STOP, Pad, Reset
    IMAGE = pad_emu.image()
except ImportError:
    IMAGE = None
SETUP_MS = 60
SOFT_OFF_MS = 10000
SIMPLE_A = b"\2\0"                                         # A in the Switch's simple report
PAIRING = bytes(range(1, 29))


def text(descriptor):
    return descriptor[2:].decode("utf-16-le")


@unittest.skipUnless(IMAGE, "needs unicorn and the build/m0 build")
class T(unittest.TestCase):
    def tearDown(self):
        if hasattr(self, "pad"):
            self.assertLess(self.pad.stack_used(), 1024)                    # of 2 KB; interrupts included
            self.assertEqual(self.pad.word("assert_count"), 0)
            self.assertLessEqual(set(self.pad.power_writes), {1, 2})        # never the charger's

    def start(self, *held, **kw):
        """A new pad starts in Switch mode; tests that name no mode mean generic."""
        if "flash" not in kw and not set(held) & set("ABXY"):
            held = (*held, "B")
        self.pad = Pad(held, **kw)
        self.pad.held.clear()
        return self.pad

    def saved(self, pad, at, size):
        """Bytes from the first saved sector."""
        return bytes(pad.flash.get(0x01050000 + at + i, 0xFF) for i in range(size))

    def profile_block(self, p, command, profile, block, data=bytes(48)):
        """Sends a profile report, then reads one back."""
        p.control(0x21, 9, 0x0304, 0, 56, bytes([4, command, profile, block, 0, 0, 0, 0]) + data)
        return p.control(0xA1, 1, 0x0304, 0, 64)

    def connect(self, *held, **kw):
        p = self.start(*held, **kw)
        p.tick(SETUP_MS)
        p.event(0xB5, PAIRING)
        p.event(0xB0)
        p.tick(2)
        return p

    def test_start_and_idle(self):
        p = self.start()
        self.assertIn(p.ucode, pad_emu.radio_blob.stub())
        self.assertGreater(len(p.ucode), 3)
        self.assertEqual(p.pins[7], 0x3F)                                   # on battery the power is held at once
        p.tick(SETUP_MS)
        ops = [op for op, _ in p.commands]
        self.assertEqual(ops, [4, 1, 0, 0x0C, 0x15, 0xA0, 3, 0x26, 0x42, 0x39, 0x79, 2, 2])
        self.assertEqual(p.commands[-1], (2, b"\3"))                        # visible, as nothing is paired
        self.assertTrue(p.led("P1") and not p.led("P2") and not p.led("BATTERY"))
        self.assertEqual(p.pins[17], 0x3F)                                  # motors off
        states = set()
        for _ in range(260):
            p.tick()
            states.add(p.led("LINK"))
        self.assertEqual(states, {True, False})

    def test_modes_by_button(self):
        for buttons, name, led in (("B", b"FreeU3C", "P1"), ("XR", b"Xbox", "P2"), ("Y", b"Pro Controller", "P3"), ("A", b"Wireless", "P4")):
            p = self.start(*buttons)
            p.tick(SETUP_MS)
            names = [d for op, d in p.commands if op == 3]
            self.assertTrue(names[0].startswith(name), names)
            self.assertTrue(p.led(led))
            p.tick(1100)                                                    # saved: the next start uses it too
            q = self.start(flash=p.flash)
            q.tick(SETUP_MS)
            self.assertEqual([d for op, d in q.commands if op == 3], names)
            self.assertNotEqual([d for op, d in q.commands if op == 0][0][3:], bytes([0xD8, 0x17, 0xE4])[::-1])

    def test_elite_mode(self):
        p = self.start("X")
        p.tick(SETUP_MS)
        self.assertEqual([p.led(f"P{i}") for i in (1, 2, 3, 4)], [False, True, True, False])
        elite = [d for op, d in p.commands if op == 0]
        p.event(0xB5, PAIRING)
        p.event(0xB0)
        p.tick(1100)
        p.reports()
        p.held = {"PL", "B"}
        p.tick(12)
        got = p.reports()[-1]                                               # starts with the HIDP header
        self.assertEqual((len(got), got[1], got[15], got[18]), (40, 1, 1, 8))
        q = self.start(flash=p.flash)                                       # remembered, with its pairing
        q.tick(SETUP_MS)
        self.assertEqual(q.commands[-1][0], 0xB1)
        r = self.start("X", "R", flash=p.flash)                             # plain Xbox is another device
        r.tick(SETUP_MS)
        self.assertEqual(r.commands[-1], (2, b"\3"))
        self.assertNotEqual([d for op, d in r.commands if op == 0], elite)

    def test_devices(self):
        """Each D-pad direction is another host, with its own address, pairing and mode."""
        p = self.connect("UP", "X")
        p.tick(1100)
        addresses = {next(d for op, d in p.commands if op == 0)}
        flash, answers = p.flash, {}
        for held in (("RIGHT",), ("DOWN", "A"), ("LEFT",), ("UP",), (), ("DOWN",)):
            q = self.start(*held, flash=flash)
            lights = set()
            for _ in range(30):
                q.tick(20)
                lights.add(tuple(q.led(f"P{i}") for i in (1, 2, 3, 4)))
            q.tick(SETUP_MS)
            answers[held] = (next(d for op, d in q.commands if op == 3)[:8], q.commands[-1][0])
            addresses.add(next(d for op, d in q.commands if op == 0))
            if held == ("LEFT",):
                self.assertEqual(lights, {(0, 0, 0, 1), (0, 0, 0, 0)})
            q.tick(1100)
            flash = q.flash
        self.assertEqual(answers[("RIGHT",)], (b"Pro Cont", 2))             # new: Switch, waits to be paired
        self.assertEqual(answers[("UP",)], (b"Xbox Eli", 0xB1))             # calls the host it knows
        self.assertEqual(answers[()], answers[("UP",)])                     # the last one again
        self.assertEqual(answers[("DOWN",)], (b"Wireless", 2))
        self.assertEqual(len(addresses), 4)

    def test_vibration_strength(self):
        p = self.start(usb=True)
        p.tick(5)
        p.enumerate()
        p.tick(20)
        self.assertEqual(p.pins[17], 0x3F)
        p.control(0x21, 9, 0x0302, 0, 17, b"\2\4\x08\0\1\x32".ljust(17, b"\0"))
        p.tick(20)
        self.assertNotEqual(p.pins[17], 0x3F)                               # lets the user feel it
        p.tick(400)
        self.assertEqual((p.pins[17], p.pins[18]), (0x3F, 0x3F))
        p.control(0x21, 9, 0x0302, 0, 17, b"\2\4\x08\0\1\0".ljust(17, b"\0"))
        p.tick(20)
        self.assertEqual(p.pins[17], 0x3F)                                  # off is off

    def test_low_battery_buzz(self):
        p = self.start()
        p.battery = 3420                                                    # 2 %
        p.tick(500)
        buzzes, running = 0, False
        for _ in range(500):
            p.tick(20)
            now = p.pins[17] != 0x3F
            buzzes += now and not running
            running = now
        self.assertEqual((buzzes, running), (1, False))

    def test_bluetooth_input(self):
        p = self.connect()
        self.assertTrue(p.led("LINK"))
        p.reports()
        for number, name in enumerate(("B", "A", "Y", "X", "L", "R", "ZL", "ZR", "MINUS", "PLUS", "L3", "R3", "HOME", "CAPTURE",
                                       "L4", "R4", "PL", "PR")):
            p.held = {name}
            p.tick(12)
            got = p.reports()[-1]
            self.assertEqual(got[:2], b"\xA1\x01")
            self.assertEqual(int.from_bytes(got[2:5], "little") & 0x3FFFF, 1 << number, name)
        p.held.clear()
        p.tick(20)
        p.sticks[0] = 0xC80
        p.tick(12)
        self.assertGreater(int.from_bytes(p.reports()[-1][5:7], "little", signed=True), 32000)

    def test_pairing_is_kept(self):
        p = self.connect("Y")
        p.tick(1100)
        self.assertTrue(p.flash)
        q = self.start(flash=p.flash)
        q.tick(SETUP_MS)
        self.assertEqual(q.commands[-1], (0xB1, PAIRING[6:12] + b"\xC0\x12" + PAIRING[12:28]))
        q.event(0xB0)
        q.tick(1)
        self.assertTrue(q.led("LINK"))
        r = self.start("B", flash=p.flash)                                  # another mode has its own pairing
        r.tick(SETUP_MS)
        self.assertEqual(r.commands[-1], (2, b"\3"))

    def test_pair_button(self):
        p = self.connect()
        p.commands.clear()
        p.held = {"PAIR"}
        p.tick(3000 + SETUP_MS + 20)
        self.assertEqual(p.commands[-1], (2, b"\3"))
        self.assertIn(4, [op for op, _ in p.commands])                      # the radio was started afresh

    def test_first_start(self):
        for held, usb, name in (((), True, (0x057E, 0x2009)), (("B",), True, (0x1209, 0x0001)), ((), False, b"Pro Controller")):
            p = Pad(held, usb=usb)
            p.held.clear()
            if usb:
                p.tick(5)
                self.assertEqual(struct.unpack_from("<HH", p.enumerate()[0], 8), name)
            else:
                p.tick(SETUP_MS)
                self.assertTrue(next(d for op, d in p.commands if op == 3).startswith(name))
                self.assertTrue(p.led("P3") and not p.led("P1"))

    def test_motion_sensor_hard_to_find(self):
        """Wrong register bank, other address, or an ID that nobody knows: the last shows in the live report."""
        def search(change):
            p = self.start("A")
            p.i2c.regs.update({0x0C + i: 0x10 for i in range(12)})
            change(p.i2c)
            p.tick(SETUP_MS)
            p.event(0xB0)
            p.event(0xBC, bytes([0x43, 5]))
            p.tick(1200)
            return p.reports()[-1][15]

        def other_address(i2c):
            i2c.address = 0x69
            i2c.regs.update({0: 0, 0x72: 0x86} | {3 + i: 0x10 for i in range(9)})

        def other_bank(i2c):
            i2c.other_bank = True
        self.assertEqual((search(other_bank), search(other_address)), (0x20, 0x24))
        p = self.start(usb=True)
        p.i2c.regs.update({0: 0, 0x72: 0x55})
        p.tick(5)
        p.enumerate()
        for _ in range(30):
            p.control(0xA1, 1, 0x0305, 0, 64)
            p.tick(100)
        live = p.control(0xA1, 1, 0x0305, 0, 64)
        self.assertEqual((live[3], live[51], live[52]), (0, 0xD7, 0x55))    # both lines high; 0x68 answers all four, 0x6B and 0x69 not

    def test_silent_motion_sensor_is_reset_on_the_bus(self):
        """Nothing answers until two of I3C's reset patterns came: then it is found, and the live report says so."""
        p = self.start(usb=True)
        p.i2c.regs.update({0: 0, 0x72: 0x86, 0x08: 0x10})
        p.i2c.asleep = True
        p.tick(5)
        p.enumerate()

        def live():
            for _ in range(24):
                p.control(0xA1, 1, 0x0305, 0, 64)
                p.tick(100)
            return p.control(0xA1, 1, 0x0305, 0, 64)
        now = live()
        self.assertEqual((now[3], now[51], now[52]), (0, 0xC0, 0xFF))
        p.i2c.asleep, p.i2c.latched, p.i2c.resets = False, True, 0
        now = live()
        self.assertEqual((now[3], now[51], now[52]), (5, 0xF7, 0x86))

    def test_unknown_part_at_another_address(self):
        """Nothing at the known ones: the live report names the address."""
        p = self.start(usb=True)
        p.i2c.regs.update({0: 0x12})
        p.i2c.address = 0x1C
        p.tick(5)
        p.enumerate()
        for _ in range(24):
            p.control(0xA1, 1, 0x0305, 0, 64)
            p.tick(100)
        now = p.control(0xA1, 1, 0x0305, 0, 64)
        self.assertEqual((now[3], now[51], now[52]), (0, 0xC0, 0x1C))

    def test_i2c_block_that_fails(self):
        """It never ends, then the sensor doesn't answer it: no motion, no hang, and all is well again afterwards."""
        p = self.start("A")
        p.i2c.regs.update({0x0C + i: 0x10 for i in range(12)})
        p.tick(SETUP_MS)
        p.event(0xB0)
        p.event(0xBC, bytes([0x43, 5]))
        p.tick(600)
        gyro = p.reports()[-1][18:20]
        self.assertNotEqual(gyro, bytes(2))
        for name in ("block_hangs", "asleep"):
            setattr(p.i2c, name, True)
            p.i2c.regs.update({0x0C + i: 0x20 for i in range(12)})
            p.tick(200)
            self.assertEqual(p.reports()[-1][18:20], gyro, name)
            setattr(p.i2c, name, False)
            p.tick(1200)
            gyro, before = p.reports()[-1][18:20], gyro
            self.assertNotEqual(gyro, before, name)
            p.i2c.regs.update({0x0C + i: 0x10 for i in range(12)})
            p.tick(100)
            gyro = p.reports()[-1][18:20]

    def test_motion_sensor_late_or_silent(self):
        p = self.start("A")
        p.i2c.regs.update({0x0C + i: v for i, v in enumerate([0, 0, 0, 0, 0, 0, 0, 0x80] + [0, 0x80] * 2)})   # as before a sensor's first sample
        p.i2c.asleep = True
        p.tick(SETUP_MS)
        p.event(0xB0)
        p.event(0xBC, bytes([0x43, 5]))                                     # the host asks for full reports
        p.tick(300)
        self.assertEqual((p.reports()[-1][15] >> 4, p.i2c.regs.get(0x41)), (0, None))
        p.i2c.asleep = False
        p.tick(1200)                                                        # it also tried every other address meanwhile
        report = p.reports()[-1]
        self.assertEqual((report[15], p.i2c.regs[0x41]), (0x20, 8))             # ready, but no sample: motion stays 0
        self.assertEqual(report[16:28], bytes(12))
        for low, high in ((0, 0x80), (0, 0)):                               # no sample, in both ways: it is set up again
            p.i2c.regs.update({0x12 + i: (low, high)[i & 1] for i in range(6)})
            p.i2c.regs[0x41] = 0
            p.tick(2600)
            self.assertEqual(p.i2c.regs[0x41], 8)
        p.i2c.regs.update({0x12 + i: v for i, v in enumerate([0, 0, 0, 0, 0, 0x10])})
        p.tick(100)
        self.assertEqual(int.from_bytes(p.reports()[-1][24:26], "little", signed=True), 0x1000)

    def test_switch_rumble_lights_motion(self):
        p = self.start("Y")
        p.i2c.regs.update({0x0C + i: v for i, v in enumerate([0x10, 0, 0, 0, 0, 0, 0, 0x10, 0, 0, 0, 0])})
        p.tick(SETUP_MS)
        p.event(0xB0)
        p.tick(500)
        self.assertEqual(p.i2c.regs[0x41], 8)                               # sensor was set up
        quiet = bytes([0, 1, 0x40, 0x40])
        p.event(0xB2, bytes([0xA2, 1, 0]) + quiet * 2 + bytes([0x40, 1]))
        p.event(0xB2, bytes([0xA2, 1, 1]) + quiet * 2 + bytes([0x03, 0x30]))
        p.event(0xB2, bytes([0xA2, 1, 2]) + quiet * 2 + bytes([0x30, 2]))
        p.event(0xB2, bytes([0xA2, 1, 3]) + quiet * 2 + bytes([0x48, 1]))
        p.tick(50)
        self.assertTrue(p.led("P2") and not p.led("P3"))
        report = p.reports()[-1]
        self.assertEqual(report[1], 0x30)
        self.assertEqual(int.from_bytes(report[14:16], "little", signed=True), 0x1000)
        p.event(0xB2, bytes([0xA2, 0x10, 3]) + bytes([0, 0x90, 0x40, 0x62]) * 2)
        p.tick(3)
        self.assertNotEqual(p.pins[17], 0x3F)                               # a motor runs
        p.tick(10100)                                                       # the host went silent
        self.assertEqual((p.pins[17], p.pins[18]), (0x3F, 0x3F))

    def test_usb_generic(self):
        p = self.start(usb=True)
        p.tick(5)
        device, config = p.enumerate()
        self.assertEqual(device[8:12], bytes([0x09, 0x12, 0x01, 0x00]))
        self.assertEqual(text(p.descriptor(3, 3, lang=0x409)), "E417D85D0707")
        self.assertIsNone(p.descriptor(3, 9))                               # stalled, and works again after
        hid = p.control(0x81, 6, 0x2200, 0, config[25] | config[26] << 8)
        self.assertEqual(len(hid), config[25] | config[26] << 8)
        p.held = {"A"}
        p.tick(8)
        got = p.usb_in(1)
        self.assertEqual((got[0], len(got)), (1, 12))
        p.tick(3)
        self.assertEqual(p.usb_in(1)[1], 2)                                 # A is on the right: button 2
        self.assertNotIn(0xB0, [op for op, _ in p.commands])
        self.assertFalse(p.commands, "Bluetooth should be off")
        settings = p.control(0xA1, 1, 0x0302, 0, 64)
        self.assertEqual((settings[:2], settings[6:]), (b"\2\4", bytes([0, 1, 1]) + bytes(8)))   # version 0.1.1
        new = settings[:2] + bytes([20]) + settings[3:]
        self.assertEqual(p.control(0x21, 9, 0x0302, 0, len(new), new), b"")
        self.assertEqual(p.control(0xA1, 1, 0x0302, 0, 64), new)
        profile = b"".join(self.profile_block(p, 1, 0, i)[8:] for i in range(17))
        self.assertEqual(profile[:8], bytes([3, 8, 8, 0, 0, 0, 0, 0]))
        profile = profile[:64] + b"\2" + profile[65:]                         # L4 acts as B
        for i in range(17):
            self.profile_block(p, 2, 0, i, profile[48 * i:48 * i + 48])
        self.assertEqual(self.profile_block(p, 3, 0, 0)[1], 1)
        p.held = {"L4"}
        p.tick(20)
        p.usb_in(1)
        p.tick(3)
        self.assertEqual(p.usb_in(1)[1:4], b"\1\0\x80")                     # B, and no L4
        p.held = set()
        p.tick(1100)
        self.assertTrue(p.flash)
        self.assertEqual(self.saved(p, 256, 816), profile)
        self.assertEqual(self.saved(p, 9, 17)[6:], bytes(11))               # the version is not saved

    def test_saved_mappings_mean_the_printed_buttons(self):
        """A back button that was mapped before 0.1.0 still does what the button with that letter does."""
        p = self.start(usb=True)
        p.tick(5)
        p.enumerate()
        profile = bytearray(b"".join(self.profile_block(p, 1, 0, i)[8:] for i in range(17)))
        for bit, back in enumerate((14, 15, 16, 17)):                       # L4, R4, PL, PR do A, B, X, Y
            profile[8 + 4 * back] = 1 << bit
        for i in range(17):
            self.profile_block(p, 2, 0, i, bytes(profile[48 * i:48 * i + 48]))
        self.assertEqual(self.profile_block(p, 3, 0, 0)[1], 1)
        p.tick(1500)
        p = self.start(usb=True, flash=dict(p.flash))
        p.tick(5)
        p.enumerate()

        def sent(name):
            for p.held in (set(), {name}):
                p.tick(20)
                while (got := p.usb_in(1, 3)):
                    last = got
            return last[1:4]
        for printed, back, want in (("A", "L4", 2), ("B", "R4", 1), ("X", "PL", 8), ("Y", "PR", 4)):
            self.assertEqual((sent(printed), sent(back)), (bytes([want, 0, 0x80]),) * 2)

    def test_gyro_aim(self):
        p = self.start(usb=True)
        p.i2c.regs.update({0x0C + i: v for i, v in enumerate([0] * 11 + [0x10])})
        p.tick(5)
        p.enumerate()
        profile = bytearray(b"".join(self.profile_block(p, 1, 0, i)[8:] for i in range(17)))
        profile[626], profile[630] = 1, 1                                           # while PL is held
        for i in range(17):
            self.profile_block(p, 2, 0, i, bytes(profile[48 * i:48 * i + 48]))
        self.assertEqual(self.profile_block(p, 3, 0, 0)[1], 1)
        p.tick(1500)                                                                # finds the sensor and its zero
        p.i2c.regs[0x11] = 0xFC                                                     # 1024 counts of turning right: 62 degrees/s
        p.tick(20)
        while p.usb_in(1, 3):
            pass
        p.held = {"PL"}
        reports = [r for r in (p.usb_in(1, 3) for _ in range(10)) if r]
        self.assertTrue(12000 < int.from_bytes(reports[-1][8:10], "little", signed=True) < 15000, reports[-1])
        self.assertEqual(reports[-1][10:12], b"\0\0")

    def test_off_after_disconnect(self):
        p = self.connect()
        p.tick(100)
        p.event(0xB6)
        p.tick(9900)
        self.assertEqual(p.pins[7], 0x3F)
        p.held = {"A"}                                                              # used again: a minute more
        p.tick(10)
        p.held = set()
        p.tick(10500)
        self.assertEqual(p.pins[7], 0x3F)
        q = self.connect()
        q.event(0xB6)
        q.tick(10200 + SOFT_OFF_MS)
        self.assertEqual(q.pins[7], 0x3E)

    def test_live_values(self):
        p = self.start(usb=True)
        p.i2c.regs.update({0x0C + i: v for i, v in enumerate([0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10])})
        p.i2c.regs.update({0x20: 0, 0x21: 2})                                       # 24 degrees
        p.tick(5)
        p.enumerate()
        self.assertEqual(p.control(0xA1, 1, 0x0305, 0, 64)[:2], b"\5\0")                # nothing before a request
        self.assertIsNone(p.control(0x21, 9, 0x0305, 0, 61, bytes([5]) + bytes(60)))    # over 56 bytes: refused
        for _ in range(7):
            p.tick(100)
            p.control(0xA1, 1, 0x0305, 0, 64)
        p.held = {"A"}
        p.tick(800)
        v = struct.unpack("<x4B3I4H4h3h3h3hhHHBBBB", p.control(0xA1, 1, 0x0305, 0, 64))
        self.assertEqual((v[0], v[1], v[2]), (1, 5, 1))
        self.assertEqual(v[5:7], (1, 1))
        self.assertEqual(v[7:11], (0xB00,) * 4)
        self.assertEqual(v[17], 4096)
        self.assertEqual(v[18], 256 - v[21])
        self.assertEqual(v[24], 512)
        self.assertLessEqual(v[29], 3)
        p.tick(2100)
        self.assertEqual(p.control(0xA1, 1, 0x0305, 0, 64)[1], 0)                   # stops by itself

    def test_profile_switch(self):
        p = self.connect("Y")
        for held in ({"RIGHT"}, {"RIGHT", "STAR"}, set()):
            p.held = held
            p.tick(20)
        lights = set()
        for _ in range(15):
            p.tick(20)
            lights.add(tuple(p.led(n) for n in ("P1", "P2", "P3", "P4")))
        self.assertEqual(lights, {(0, 1, 0, 0), (0, 0, 0, 0)})
        p.tick(1500)
        self.assertEqual(self.saved(p, 9, 5), b"\2\4\x08\1\1")
        in_use = lambda pad: pad.control(0xA1, 1, 0x0302, 0, 64)[3]

        def restart(button, flash):
            q = self.start(button, usb=True, flash=flash)
            q.tick(5)
            q.enumerate()
            return q
        q = restart("B", p.flash)                                           # generic has not used it
        self.assertEqual(in_use(q), 0)
        q.control(0x21, 9, 0x0302, 0, 17, b"\2\4\x08\2\0\x64".ljust(17, b"\0"))              # one profile for all modes
        q.tick(1500)
        q = restart("A", q.flash)
        q.tick(1500)
        q = restart("B", q.flash)
        self.assertEqual(in_use(q), 2)
        q.control(0x21, 9, 0x0302, 0, 17, b"\2\4\x08\1\1\x64".ljust(17, b"\0"))              # per mode again: all start with this one
        q.tick(1500)
        q.control(0x21, 9, 0x0302, 0, 17, b"\2\4\x08\2\1\x64".ljust(17, b"\0"))
        q.tick(1500)
        page = 0x01050000 if q.flash[0x01050004] > q.flash.get(0x01051004, 0) or q.flash.get(0x01051004) == 0xFF else 0x01051000
        self.assertEqual(bytes(q.flash[page + 31 + i] for i in range(4)), b"\2\1\1\1")

    def test_usb_without_frame_counter(self):
        p = self.start(usb=True)
        p.frames = False
        p.tick(5)
        p.enumerate()
        p.tick(50)
        p.held = {"A"}
        p.tick(20)
        self.assertTrue(p.usb_in(1))

    def test_vendor_request_to_bootloader(self):
        for button in "BXYA":
            p = self.start(button, usb=True)
            p.tick(5)
            p.enumerate()
            p.control(0x40, 0xB0, 0x4F42, 0, 0)
            p.tick(5)
            with self.assertRaisesRegex(Reset, "bootloader"):
                p.control(0x40, 0xB0, 0x4F42, 0x544F, 0)
                p.tick(5)

    def test_factory_calibration(self):
        centres = bytes([0x68, 0x8A, 0x34, 1] + [0, 0x0B, 0, 0] * 4).ljust(32, b"\0")
        ranges = bytes([0x68, 0x8A, 0x34, 1] + [0, 9, 0, 0x0D] * 4).ljust(32, b"\0")
        p = self.connect(stock_cal=centres + ranges)
        p.sticks[0] = 0xC00
        p.tick(20)
        self.assertTrue(14000 < int.from_bytes(p.reports()[-1][5:7], "little", signed=True) < 18000)

    def test_trial_image(self):
        """The whole firmware, but no flash write and no sleep."""
        p = Pad({"X"}, "trial", usb=True)
        p.go(p.sym["soc_sleep"])
        p.tick(1500)
        self.assertEqual((p.flash, p.erased), ({}, []))
        p.enumerate()
        self.assertGreater(p.word("assert_count"), 0)                               # the save that was refused

    def test_profile_over_bluetooth(self):
        """The page's way to write a profile, as a Mac's SET_REPORT arrives: event B2, no answer from us."""
        p = self.start("B")
        p.tick(SETUP_MS)
        p.event(0xB0)
        p.tick(500)

        def write(command, profile, block, data=bytes(48)):
            p.event(0xB2, bytes([0x53, 4, command, profile, block]) + bytes(4) + data)
            p.tick(3)

        def get():
            p.commands.clear()
            p.event(0xBC, bytes([0x43, 4]))
            p.tick(3)
            (answer,) = [d for op, d in p.commands if op == 0xB2]
            self.assertEqual(answer[:2], b"\xA3\x04")
            return answer[2:]

        blocks = []
        for block in range(17):
            write(1, 0, block)
            answer = get()
            self.assertEqual(tuple(answer[1:4]), (0, block, 4))
            blocks.append(bytes(answer[7:]))
        for block, data in enumerate(blocks):
            write(2, 3, block, data)
        write(3, 3, 0)
        self.assertEqual(get()[0], 1)                                               # taken
        write(3, 3, 0)
        self.assertEqual(get()[0], 2)                                               # refused: nothing was sent before it

    def test_usb_to_bootloader(self):
        p = self.start(usb=True)
        p.tick(5)
        p.enumerate()
        p.control(0x21, 9, 0x0303, 0, 8, b"\3BOOX\0\0\0")
        p.tick(5)
        with self.assertRaisesRegex(Reset, "bootloader"):
            p.control(0x21, 9, 0x0303, 0, 8, b"\3BOOT\0\0\0")
            p.tick(5)
        self.assertEqual(p.m.mem_read(0x2FFF0, 8), bytes.fromhex("a5a55a5a24062120"))
        self.assertEqual((p.regs[0xF8564], p.regs[0xF6000]), (2, 0))

    def test_usb_xbox(self):
        p = self.start("X", usb=True)
        p.tick(5)
        device, config = p.enumerate()
        self.assertEqual((device[4], len(config)), (0xFF, 49))
        self.assertTrue(text(p.descriptor(3, 0xEE)).startswith("MSFT100"))
        self.assertIn(b"XUSB10", p.control(0xC0, 0x20, 0, 4, 40))
        p.held = {"A"}
        p.tick(10)
        p.usb_in(1)
        p.tick(2)
        got = p.usb_in(1)
        self.assertEqual((got[:2], len(got)), (b"\0\x14", 20))
        p.usb_out(2, bytes([0, 8, 0, 255, 0, 0, 0, 0]))
        p.tick(2)
        self.assertNotEqual(p.pins[17], p.pins[18])                         # one motor
        p.usb_out(2, bytes(8 * [0])[:1] + bytes([8, 0, 0, 0, 0, 0, 0]))
        p.tick(2)
        self.assertEqual(p.pins[17], p.pins[18])

    def test_usb_switch_and_ds4(self):
        p = self.start("Y", usb=True)
        p.tick(5)
        p.enumerate()
        p.usb_out(2, b"\x80\x01")
        self.assertEqual(p.usb_in(1)[:2], b"\x81\x01")
        for command in (2, 3, 4):
            p.usb_out(2, bytes([0x80, command]))
            p.tick(3)
        self.assertIn(p.usb_in(1)[0], (0x81, 0x30))
        p = self.start("A", usb=True)
        p.tick(5)
        p.enumerate()
        self.assertEqual(len(p.control(0xA1, 1, 0x0302, 0, 64)), 37)
        got = p.usb_in(1)
        self.assertEqual((got[0], len(got)), (1, 64))

    def test_usb_with_interrupts_anywhere(self):
        for seed in range(25):
            p = self.start(usb=True, seed=seed)
            p.tick(5)
            p.enumerate()
            p.usb_in(1)
            for _ in range(10):
                p.held ^= {"A"}
                p.tick(6)
                self.assertEqual(p.usb_in(1)[1], 2 * len(p.held))
            self.assertEqual(p.word("assert_count"), 0)

    def test_usb_suspend_and_wake(self):
        p = self.start(usb=True)
        p.tick(5)
        p.enumerate()
        self.assertEqual(p.control(0, 3, 1, 0, 0), b"")                     # allow waking the host
        p.usb_on = False
        p.tick(30)
        p.held = {"HOME"}
        p.tick(8)
        self.assertEqual(p.regs[0xF6000] & 0x40, 0x40)
        p.tick(15)
        self.assertEqual(p.regs[0xF6000], 0x3C)

    def test_cable_in_and_out(self):
        p = self.connect()
        p.usb_power = True
        p.tick(5)
        p.enumerate()
        p.tick(5)
        self.assertEqual(p.commands[-1][0], 0x11)                           # disconnected from Bluetooth
        p.usb_power, p.usb_on = False, False
        p.commands.clear()
        p.tick(SETUP_MS + 5)
        self.assertEqual(p.commands[-1][0], 0xB1)                           # calls the paired host
        self.assertEqual(p.pins[7], 0x3F)                                   # and stays on

    def test_charger_only(self):
        p = self.start(usb=True)
        p.tick(100)
        self.assertTrue(p.led("BATTERY"))
        self.assertEqual(p.commands, [])
        p.tick(2000)
        self.assertEqual(p.commands[-1], (2, b"\3"))
        self.assertEqual(p.pins[7], 0x3E)                                   # until then unplugging ends any hang
        p.tick(3000)
        self.assertEqual(p.pins[7], 0x3F)
        p.charged = True
        p.tick(2)
        self.assertFalse(p.led("BATTERY"))

    def test_off(self):
        p = self.connect()
        p.held = {"HOME"}
        p.tick(2990)
        self.assertEqual(p.pins[7], 0x3F)
        p.tick(30 + SOFT_OFF_MS)
        self.assertEqual(p.pins[7], 0x3E)
        p.tick(50)
        self.assertFalse(any(p.led(x) for x in pad_emu.LEDS))
        p.held.clear()
        p.tick(5)
        p.held = {"HOME"}
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(105)

    def off_with_sensor(self, **sensor):
        p = self.start()
        p.i2c.regs.update({0: 0, 0x72: 0x86, 0x08: 0x10} | sensor.get("regs", {}))
        p.i2c.address = sensor.get("address", p.i2c.address)
        p.tick(1500)
        p.held = {"HOME"}
        p.tick(3100)
        p.held = set()
        p.tick(5)
        return p

    def dark(self, p, ms, hold):
        """The power pin stays as it is, and no light comes on."""
        for _ in range(ms):
            p.tick()
            self.assertEqual((p.pins[7], [x for x in pad_emu.LEDS if p.led(x)]), (hold, []))

    def test_soft_off_keeps_the_sensor_powered(self):
        p = self.off_with_sensor()
        set_up = dict(p.i2c.regs)
        self.dark(p, 9700, 0x3F)
        self.assertEqual(p.i2c.regs, set_up)
        p.tick(300)
        self.dark(p, 200, 0x3E)

    def test_home_during_soft_off(self):
        p = self.off_with_sensor()
        self.dark(p, 2000, 0x3F)
        p.held = {"HOME"}                                                   # a touch does nothing
        self.dark(p, 80, 0x3F)
        p.held = set()
        self.dark(p, 100, 0x3F)
        q = self.on_again(p, {"HOME"})
        self.assertEqual((p.pins[7], q.pins[7]), (0x3F, 0x3F))

    def on_again(self, p, *steps, **kw):
        """Holds each set of keys for 40 ms, the last until the chip resets, and starts it with those."""
        for keys in steps[:-1]:
            p.held = keys
            p.tick(40)
        p.held = steps[-1]
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(105)
        q = Pad(steps[-1], flash=p.flash, **kw)
        q.go(q.sym["soc_sleep"])
        return q

    def test_tap_too_short_to_start(self):
        """Home let go before the restarted pad looks: off again, but the motion sensor keeps its power for the next try."""
        p = self.off_with_sensor()
        self.dark(p, 2000, 0x3F)
        p.held = {"HOME"}
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(105)
        q = Pad((), home=False, flash=p.flash)
        self.dark(q, 9500, 0x3F)
        self.assertFalse(q.commands)
        r = self.on_again(q, {"HOME"})
        self.assertEqual(r.pins[7], 0x3F)
        r.tick(SETUP_MS)
        self.assertTrue(r.commands)

    def test_reset_pauses_the_watchdog(self):
        """Else it would run on into the bootloader, which doesn't feed it. The next start turns it on again."""
        p = self.off_with_sensor()
        self.assertTrue(p.watchdog_runs("enable") and p.watchdog_runs("clock"))
        p.usb_power = True
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(5)
        self.assertFalse(p.watchdog_runs("enable") or p.watchdog_runs("clock"))
        q = Pad((), usb=True, flash=p.flash)
        q.tick(5)
        self.assertTrue(q.watchdog_runs("enable") and q.watchdog_runs("clock"))

    def test_reset_that_never_comes(self):
        """Then the watchdog runs again, or on battery the pad would hang with its power held."""
        class Deaf(Pad):
            asked = 0

            def write(self, a, v, n):
                if a == 0xF857C:
                    self.asked += 1
                    return
                super().write(a, v, n)
                if a == 0xF0008 and self.asked:                             # fed once more: from here on it bites
                    self.events.append("watchdog")
                    self.m.emu_stop()

        p = Deaf(home=False)
        p.tick(5)
        p.usb_power = True
        with self.assertRaisesRegex(Reset, "watchdog"):
            p.tick(5)
        self.assertGreater(p.asked, 1)
        self.assertTrue(p.watchdog_runs("enable") and p.watchdog_runs("clock"))

    def test_ring_pointer_changes_between_its_two_bytes(self):
        """The radio core moves its pointer from 4EF5 to 4F0A just then: 4FF5 would lie outside the ring, and the report would come late."""
        def passes(torn):
            p, at, seen = self.connect("B"), 0xC0000 + pad_emu.TX + 4, []
            p.tick(50)
            p.reports()

            def moves(m, _access, address, *_):
                if torn and address == at + 1 and address not in seen:
                    m.mem_write(at, (0x4F0A).to_bytes(2, "little"))
                seen.append(address)
            p.m.hook_add(pad_emu.uc.UC_HOOK_MEM_READ, moves, None, at, at + 1)
            p.m.ctl_flush_tb()                                              # else code that has run already isn't watched
            p.held = {"B"}
            for n in range(1, 50):
                p.m.mem_write(at, (0x4EF5 if torn else 0x4F0A).to_bytes(2, "little"))
                p.m.mem_write(at + 2, (0x4F0A).to_bytes(2, "little"))
                seen.clear()
                p.tick()
                self.assertTrue(seen)
                if p.reports():
                    return n
        self.assertEqual(passes(True), passes(False))

    def test_code_in_ram_stays_there(self):
        """While the flash is busy nothing may run from it. Only taking and giving back the interrupts, before and after, is there."""
        elf = pad_emu.image()
        text = subprocess.run(["arm-none-eabi-objdump", "-d", "--section=.data", "--section=.ramcode", str(elf)], capture_output=True, text=True, check=True).stdout
        self.assertIn("<rom_flash_erase>", text)
        calls = {re.sub(r"^__(\w+)_veneer$", r"\1", c) for c in re.findall(r"\tblx?\t.*<(\w+)>", text)}  # some linkers go by a veneer
        self.assertEqual({c for c in calls if not c.startswith("rom_")}, {"soc_irq_off", "soc_irq_restore"})

    def test_buzz_goes_on_when_the_power_is_taken_over(self):
        """The pad starts to hold its own power some seconds after a start on USB: the motors don't stop for it."""
        p = self.start(usb=True)
        p.tick(300)
        self.assertEqual(p.pins[7], 0x3E)
        p.pins[17] = p.pins[18] = 0x55                                      # as if they ran
        for _ in range(60000):
            p.tick()
            if p.pins[7] == 0x3F:
                break
        self.assertEqual((p.pins[7], p.pins[17], p.pins[18]), (0x3F, 0x55, 0x55))

    def test_mode_keys_during_soft_off(self):
        """A start then is a whole one: any mode, whether its key comes before Home or a little after."""
        lights = {"B": {"P1"}, "Y": {"P3"}, "A": {"P4"}}
        for key, light in lights.items():
            for steps in (({key}, {key, "HOME"}), ({key, "HOME"},), ({"HOME"}, {key, "HOME"})):
                with self.subTest(key, steps=steps):
                    q = self.on_again(self.off_with_sensor(), *steps)
                    q.held = set()
                    q.tick(SETUP_MS)
                    self.assertEqual({x for x in ("P1", "P2", "P3", "P4") if q.led(x)}, light)
        p = self.off_with_sensor()
        p.held = {"L", "R", "HOME"}
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(105)
        self.assertEqual(self.recover("L", "R", "HOME"), self.recover("L", "R")) # to the bootloader, as from off

    def test_profile_changed_just_before_soft_off(self):
        p = self.start("B")
        p.i2c.regs.update({0: 0, 0x72: 0x86, 0x08: 0x10})
        p.held = set()
        p.tick(1500)
        for keys, ms in (({"RIGHT"}, 20), ({"RIGHT", "STAR"}, 20), ({"HOME"}, 3100)):
            p.held = keys
            p.tick(ms)
        p.held = set()
        self.dark(p, 100, 0x3F)
        q = self.on_again(p, {"HOME"}, usb=True)                            # with the cable, to ask it
        q.tick(5)
        q.enumerate()
        self.assertEqual(q.control(0xA1, 1, 0x0302, 0, 64)[3], 1)

    def test_no_soft_off(self):
        """With a silent sensor (only a real off cures it), and with an empty battery."""
        self.dark(self.off_with_sensor(address=0x33), 100, 0x3E)
        p = self.start()
        p.i2c.regs.update({0: 0, 0x72: 0x86, 0x08: 0x10})
        p.battery = 3200
        p.tick(12000)
        self.dark(p, 100, 0x3E)

    def test_cable_after_switching_off(self):
        """During soft off a cable does what it does later, from a real off: a whole start, with the keys that are held then."""
        lights = lambda p: {x for x in ("P1", "P2", "P3", "P4") if p.led(x)}
        for ms in (2000, 9000, 12000):
            for held in ((), ("B",), ("Y",), ("L", "R")):
                with self.subTest(ms=ms, held=held):
                    p = self.off_with_sensor()
                    p.tick(ms)
                    self.assertEqual(p.pins[7], 0x3F if ms < SOFT_OFF_MS else 0x3E)
                    p.held = set(held)
                    p.usb_power = True
                    with self.assertRaisesRegex(Reset, "reset"):
                        p.tick(5)
                    if "L" in held:
                        with self.assertRaisesRegex(Reset, "bootloader"):
                            Pad(held, usb=True, flash=p.flash)
                        continue
                    q = Pad(held, usb=True, flash=p.flash)
                    q.held = set()
                    q.tick(SETUP_MS)
                    q.enumerate()
                    self.assertEqual(lights(q), {"P3"} if "Y" in held else {"P1"})

    def test_off_with_the_cable_in(self):
        """It only charges, however long: no loop of restarts. The next start comes from Home, or from the cable put in again."""
        for battery in (3800, 3200):
            p = self.start(usb=True)
            p.battery = battery
            p.tick(500)
            p.held = {"HOME"}
            p.tick(3100)
            p.held = set()
            p.tick(20000)
            self.assertEqual((p.pins[7], p.led("BATTERY"), p.led("P1")), (0x3E, True, False))
        p.usb_power = False
        p.tick(5)                                                           # a plug that bounces while it is pulled, and the chip still has charge
        p.usb_power = True
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(5)
        q = Pad((), home=False, flash=p.flash)                              # neither USB nor Home: off again, with no light and no radio link
        self.dark(q, 9500, 0x3F)
        q.tick(500)
        self.dark(q, 100, 0x3E)
        self.assertFalse(q.commands)

    def test_cable_with_an_empty_battery(self):
        p = self.start()
        p.battery = 3200
        p.tick(12000)
        self.assertEqual(p.pins[7], 0x3E)
        p.usb_power = True
        with self.assertRaisesRegex(Reset, "reset"):
            p.tick(5)
        q = Pad((), usb=True, flash=p.flash)
        q.battery = 3200
        q.tick(20000)                                                       # on USB an empty battery doesn't switch it off
        self.assertTrue(q.led("BATTERY"))

    def test_short_tap_of_home(self):
        p = self.start(home=False)
        self.dark(p, 9500, 0x3F)                                            # the sensor has got power by now, so not at once
        p.tick(500)
        self.dark(p, 100, 0x3E)
        self.assertFalse(p.commands)
        p = self.start(home=False, usb=True)
        p.tick(10)
        self.assertEqual((p.pins[7], p.led("BATTERY")), (0x3E, True))

    def test_back_button_and_turbo(self):
        p = self.connect("Y")
        for held in ({"L4"}, {"L4", "A"}, {"STAR", "L4", "A"}, set(), {"L4"}):
            p.held = held
            p.tick(20)
        self.assertEqual(p.reports()[-1][2:4], SIMPLE_A)
        p.held = set()
        p.tick(1100)
        q = self.start(flash=p.flash)                                       # kept after switching off
        q.tick(SETUP_MS)
        q.event(0xB0)
        q.held = {"L4"}
        q.tick(20)
        self.assertEqual(q.reports()[-1][2:4], SIMPLE_A)
        q.held = set()
        q.tick(20)
        for held in ({"A"}, {"STAR", "A"}, set()):
            q.held = held
            q.tick(20)
        q.reports()
        q.held = {"A"}
        q.tick(600)
        self.assertIn(len(q.reports()), range(18, 23))                      # 10 presses in 0.6 s

    def test_empty_battery(self):
        p = self.start()
        p.battery = 3200
        p.tick(12000)
        self.assertEqual(p.pins[7], 0x3E)

    def test_idle_off(self):
        p = self.start()
        p.tick(1000)
        p.m.mem_write(p.sym["millis"], (60900).to_bytes(4, "little"))
        p.tick(400)
        self.assertEqual((p.pins[7], any(p.led(x) for x in pad_emu.LEDS)), (0x3F, False))
        p.tick(SOFT_OFF_MS)
        self.assertEqual(p.pins[7], 0x3E)

    def recover(self, *held, **kw):
        """Starts a pad that must end in the bootloader; returns power hold and the "radio runs" marker."""
        pads = []

        class Watched(Pad):
            def setup_cpu(self):
                pads.append(self)
                super().setup_cpu()
        with self.assertRaisesRegex(Reset, "bootloader"):
            Watched(held, **kw)
        self.assertEqual(pads[0].regs[0xE000ED04], 1 << 25)
        return pads[0].pins[7], bytes(pads[0].m.mem_read(0x2FFF4, 4))

    def test_recovery(self):
        running, no_radio = bytes.fromhex("24062120"), bytes(4)
        self.assertEqual(self.recover("L", "R"), (0x3F, running))
        self.assertEqual(self.recover("L", "R", dead_radio=True), (0x3F, no_radio))
        self.assertEqual(self.recover("L", "R", usb=True), (0x3E, running))  # on USB unplugging must switch it off
        self.assertEqual(self.recover(usb=True, reset_cause=3), (0x3E, running))
        self.assertEqual(self.recover(reset_cause=3), (0x3E, running))      # on battery: lets the power go
        self.assertEqual(self.recover(usb=True, dead_radio=True), (0x3E, no_radio))
        self.assertEqual(self.recover(dead_radio=True), (0x3E, no_radio))

    def test_bootloader_that_does_not_feed(self):
        """As on the owner's pad: a watchdog left running resets the bootloader. Whatever stops it, boot mode must then stay."""
        def by_usb():
            p = self.start(usb=True)
            p.tick(5)
            p.enumerate()
            with self.assertRaisesRegex(Reset, "bootloader"):
                p.control(0x21, 9, 0x0303, 0, 8, b"\3BOOT\0\0\0")
                p.tick(5)
            return p

        def by_home():
            pads = []
            with self.assertRaisesRegex(Reset, "bootloader"):
                pads.append(self.bringup("HOME", home=False))
                self.pass_ms(pads[0], 1100)
                pads[0].go(STOP, 3000000)
            return pads[0]

        def after_reset(name):
            pads = []

            class Watched(Pad):
                def setup_cpu(self):
                    pads.append(self)
                    super().setup_cpu()
            with self.assertRaisesRegex(Reset, "bootloader"):
                Watched((), name, usb=True, reset_cause=2).go(STOP, 3000000)
            return pads[0]
        for enter, name in ((by_usb, None), (by_home, "bringup")):
            for pause, resets in (("enable", 0), ("clock", 0), ("nothing", 1)):
                p, n = enter(), 0
                self.assertTrue(p.watchdog_started)
                while p.watchdog_runs(pause) and n < 5:
                    p, n = after_reset(name), n + 1
                self.assertEqual(n, resets, (name, pause))

    def racing_pad(self):
        class Racing(Pad):
            each = None

            def setup_cpu(self):
                super().setup_cpu()
                fast_uc.on_every_instruction(self.m, self)
        self.p = p = Racing((), "trial", usb=True)
        p.go(p.sym["soc_sleep"])
        p.tick(5)
        p.enumerate()
        return p

    def bus(self, setup, data, at=0, late=0, rate=10, reply_done=False, stray=False, patience=99):
        """The host sends a request and its data as fast as it can, a byte every `rate` instructions. Returns the tries for the data.
        at: instructions of an interrupt for something else before it starts. late: bytes on the bus before the interrupt can start.
        As measured on the pad: the length counts unread bytes while they come in, a request has to share the 64 with its data, b0 comes
        when a packet is complete. What doesn't fit is lost, and the host sends the packet again.
        stray: a try that didn't fit sets b0 too, as one trace from the pad suggests. While stalled, data gets an error, not stored."""
        p, seen, fifo = self.p, [0], self.p.rx[0]
        todo = [(setup, 0x11), (data, 1)] if data else [(setup, 0x11)]
        self.accepted = False                                                # the chip took the data
        self.tries, state = 0, {"at": -4, "lost": False}

        def byte():
            """One byte time on the bus."""
            if not todo:
                return
            packet, flags = todo[0]
            n = state["at"]
            state["at"] += 1
            if n == 0:
                state["lost"] = False
                self.tries += flags == 1
                state["error"] = flags == 1 and p.regs[0xF6011] & 1
            if 0 <= n < len(packet):
                if state["error"]:
                    pass
                elif len(fifo) < 64:
                    fifo.append(packet[n])
                else:
                    state["lost"] = True
            elif n == len(packet) + 2:                                       # after the check bytes
                state["at"] = -4                                             # the gap before the next packet, or the repeat
                if flags == 1 and p.regs[0xF6011] & 1:                       # stalled: the host stops
                    todo.clear()
                elif state["lost"]:
                    p.regs[0xF6026] |= 1 if stray else 0
                    if self.tries >= patience:                               # the host gives up
                        todo.clear()
                else:
                    p.regs[0xF6026] |= flags
                    todo.pop(0)
                    self.accepted = flags == 1

        def code(*_):
            seen[0] += 1
            if seen[0] >= at and seen[0] % rate == 0:
                byte()
        if reply_done:                                                       # the last reply has gone out: an interrupt of its own
            p.regs[0xF6027] |= 1
            p.each = code
            p.usb_irq()
        for _ in range(late):
            byte()
        for _ in range(3000):
            if p.regs[0xF6026] & 1:                                          # b0 interrupts, b4 alone doesn't
                p.each = code
                p.usb_irq()
            elif not todo:
                break
            p.each = None
            byte()
        p.each = None
        self.assertEqual((todo, p.regs[0xF6026] & 0x11), ([], 0), (at, late, rate))
        return self.tries

    def test_data_right_behind_a_request(self):
        """Seen on the pad: reports ignored, and endpoint 0 dead. Data may come at any moment, and too much of it before we read."""
        p, calls = self.racing_pad(), []

        def called(m, *_):
            n = int.from_bytes(m.mem_read(m.reg_read(pad_emu.arm.UC_ARM_REG_SP), 2), "little")
            calls.append(bytes(m.mem_read(m.reg_read(pad_emu.arm.UC_ARM_REG_R3), n)))
        at = p.sym["tud_hid_set_report_cb"] & ~1
        p.m.hook_add(pad_emu.uc.UC_HOOK_CODE, called, None, at, at)
        for size in (8, 40, 56, 57, 61, 64):
            for rate in (8, 10, 13, 16) if size == 56 else (8, 13):
                late = [*range(0, 180, 3 if rate == 10 else 7), 2000]                    # 2000: over a millisecond, as behind a flash write
                for case in [{"late": n} for n in late] + [{"at": n, "reply_done": True} for n in range(0, 900, 13)]:
                    data = bytes([5]) + bytes((sum(case.values()) + 3 * i) & 0xFF for i in range(size - 1))
                    calls.clear()
                    tries = self.bus(bytes([0x21, 9, 5, 3, 0, 0, size, 0]), data, rate=rate, stray=rate == 8, patience=3, **case)
                    if size <= 56:                                                   # always fits, however late we are
                        self.assertEqual((tries, p.usb_in(0), calls), (1, b"", [data[1:]]), (size, rate, case))
                    else:
                        self.assertEqual((p.usb_in(0), calls), (None, []), (size, rate, case))
                    self.assertEqual(len(p.descriptor(1, 0, 18) or b""), 18, (size, rate, case, tries))      # alive, whatever happened

    def test_leftovers_never_become_a_request(self):
        p = self.racing_pad()
        for junk in (b"\1", bytes(range(40, 47)), bytes([0x77] * 56), bytes([0x21] * 56), bytes([0x80, 6, 0, 1, 0, 0, 18, 0])):
            p.usb_out(0, junk + bytes([0x21, 9, 5, 3, 0, 0, 8, 0]), True)
            p.tick(3)
            self.assertEqual(len(p.descriptor(1, 0, 18) or b""), 18, junk)

    def test_a_reply_that_is_too_late(self):
        """The host gives up a request while the main program works on it, and sends another one: that one must get its own reply."""
        for start, kind in (("tud_descriptor_configuration_cb", 2), ("dcd_edpt_stall", 9)):
            p = self.racing_pad()
            p.usb_out(0, bytes([0x80, 6, 0, kind, 0, 0, 9, 0]), True)
            p.pc = p.m.reg_read(pad_emu.arm.UC_ARM_REG_LR)
            p.irq(0x16)
            at = p.sym[start] & ~1                                           # by the hook: go() doesn't stop in code already seen
            p.each = lambda p=p, at=at: p.m.emu_stop() if p.m.reg_read(pad_emu.arm.UC_ARM_REG_PC) == at else None
            p.go(p.sym["soc_sleep"])
            p.each = None
            self.assertEqual(p.pc, at)
            p.usb_out(0, bytes([0x80, 6, 0, 1, 0, 0, 18, 0]), True)
            self.assertIsNone(p.ready[0])
            self.assertEqual((p.usb_in(0) or b"")[:2], b"\x12\x01", start)

    def test_request_right_behind_a_reply(self):
        p = self.racing_pad()
        for rate in (8, 16):
            for step in range(0, 900, 2):
                p.usb_out(0, bytes([0x80, 6, 0, 1, 0, 0, 18, 0]), True)
                for _ in range(20):
                    if p.ready[0]:
                        break
                    p.tick()
                self.assertEqual(len(p.ready[0]), 18)
                p.ready[0] = None
                self.bus(bytes([0x80, 6, 0, 2, 0, 0, 9, 0]), None, at=step, rate=rate, reply_done=True)
                self.assertEqual((p.usb_in(0) or b"")[:2], b"\x09\x02", (rate, step))
                p.tick(2)

    def test_the_watchdog_ends_it_first(self):
        """From a running image the way to boot mode is a reset by the watchdog, after leaving USB."""
        for name in ("trial", "ultimate3c"):
            p = Pad(("B",), name, usb=True, bites=True)
            p.go(p.sym["soc_sleep"])
            p.tick(5)
            p.enumerate()
            with self.assertRaisesRegex(Reset, "watchdog"):
                p.control(0x21, 9, 0x0303, 0, 8, b"\3BOOT\0\0\0")
                p.tick(5)
            self.assertEqual((p.regs[0xF6000], p.pins[17], p.pins[18]), (0, 0x3F, 0x3F))         # off the bus, motors off
        for dead, end in ((True, "watchdog"), (False, None)):                                   # no step of the start is too long
            pads, gave_up = [], []

            class Watched(Pad):
                def setup_cpu(self):
                    pads.append(self)
                    super().setup_cpu()
                    at = self.sym["recovery_enter"] & ~1
                    self.m.hook_add(pad_emu.uc.UC_HOOK_CODE, lambda *_: gave_up.append(1), None, at, at)
            try:
                Watched((), "trial", usb=True, bites=True, dead_radio=dead).go(pads[0].sym["soc_sleep"])
                got = None
            except Reset as e:
                got = str(e)
            self.assertEqual((got, bool(gave_up)), (end, dead))

    def later(self, p, ms):
        p.m.mem_write(p.sym["millis"], (p.word("millis") + ms).to_bytes(4, "little"))
        p.tick(3)

    def test_on_battery(self):
        """From Home to a paired pad and off again. The press that starts the pad must not switch it off, however long it is."""
        for name in ("trial", "ultimate3c"):
            p = Pad({"B"}, name)                                                    # and Home
            p.go(p.sym["soc_sleep"])
            p.tick(6000)
            self.assertEqual((p.pins[7], p.led("LINK") or p.commands != []), (0x3F, True), name)
            p.held = set()
            p.tick(100)
            p.event(0xB5, PAIRING)
            p.event(0xB0)
            p.tick(300)
            self.assertTrue(p.led("LINK"))
            p.held = {"HOME"}
            p.tick(3100 + SOFT_OFF_MS)
            self.assertNotEqual(p.pins[7], 0x3F, name)
        p = Pad((), "trial", usb=True)                                              # and with the cable pulled out of a computer
        p.go(p.sym["soc_sleep"])
        p.tick(5)
        p.enumerate()
        p.tick(100)
        p.usb_power, p.usb_on, p.frames = False, False, False
        p.tick(SETUP_MS + 1500)
        self.assertEqual((p.pins[7], (2, b"\3") in p.commands), (0x3F, True))

    def test_trial_comes_back_by_itself(self):
        def run(name, *steps, host=False):
            p = Pad((), name, usb=True)
            p.go(p.sym["soc_sleep"])
            p.tick(5)
            if host:
                p.enumerate()
            for ms in steps:
                self.later(p, ms)
            return p
        run("trial", 61000, 61000, 170000)                                      # no host: "off" after a minute, but still there
        with self.assertRaisesRegex(Reset, "bootloader"):
            run("trial", 61000, 240000)
        run("trial", 300000, 1400000, host=True)
        with self.assertRaisesRegex(Reset, "bootloader"):
            run("trial", 300000, 1500000, host=True)
        run("ultimate3c", 61000, 4000000)                                       # the real firmware has no such limit

    def stages(self, hang_at=None, held=(), then=(), ticks=0, rings=None, **kw):
        """Runs the staged image; returns the pad, what ended it, and every lamp pattern with the time it stayed."""
        shown, pads = [], []
        names = {"P1": "1", "P2": "2", "P4": "4", "LINK": "S", "FUNCTION": "M", "BATTERY": "B"}

        class Watched(Pad):
            def setup_cpu(self):
                pads.append(self)
                super().setup_cpu()
                if hang_at:
                    self.m.hook_add(pad_emu.uc.UC_HOOK_CODE, lambda m, *_: (self.events.append("hang"), m.emu_stop()), None,
                                    self.sym[hang_at] & ~1, self.sym[hang_at] & ~1)

            def delay(self, m, *a):
                if rings and self.ucode:
                    m.mem_write(0xC4FF0, struct.pack("<8H", *rings))
                now = "".join(c for n, c in names.items() if self.led(n))
                ms = m.reg_read(pad_emu.arm.UC_ARM_REG_R0)
                if shown and shown[-1][0] == now:
                    shown[-1][1] += ms
                else:
                    shown.append([now, ms])
                super().delay(m, *a)

            def write(self, a, v, n):
                super().write(a, v, n)
                assert self.pins[7] != 0x3F, "the staged image holds the power"
        end = None
        try:
            p = Watched(held, "stages", usb=True, **kw)
            p.go(p.sym["soc_sleep"])
            p.tick(min(ticks, 20))
            p.held = {*held, *then}
            p.tick(max(ticks - 20, 0))
        except Reset as e:
            end = str(e)
        return pads[0], end, [n for n, ms in shown if ms >= 900]

    def test_stages(self):
        start = ["B", "1B", "12B", "", "124SB", "", "124MB", "", "124B", "124SB"]
        p, end, shown = self.stages(ticks=20)
        self.assertEqual((end, shown), (None, start))
        self.assertTrue(p.led("BATTERY") and not p.led("P1") and not p.led("P4"))             # the normal lights: Switch mode has 3, which stays dark here
        p.enumerate()
        for where, last in (("flash_read_page", "B"), ("identity_address", "1B"), ("radio_start", "12B"), ("adc_init", "124B"),
                            ("dcd_init", "124SB")):
            p, end, shown = self.stages(where)
            self.assertEqual((end, shown[-1], [n for n, c in zip(("P1", "P2", "P4", "LINK", "FUNCTION"), "124SM") if p.led(n)]),
                             ("hang", last, [n for n, c in zip(("P1", "P2", "P4", "LINK", "FUNCTION"), "124SM") if c in last]))

    def test_stages_radio(self):
        self.assertEqual(self.stages(dead_radio=True)[1:], ("bootloader", ["B", "1B", "12B", "1SMB", ""]))
        self.assertEqual(self.stages(blob_at=None)[1:], ("bootloader", ["B", "1B", "12B", "SMB", ""]))
        rx, tx = (0x1C00, 0x1FFF, 0x1C00, 0x1C00), (0x4C80, 0x4FE0, 0x4C80, 0x4C80)
        for rings, want in ((rx[:3] + (0x1C08,) + tx, ["12SB", "", "124MB"]), ((0xFFFF,) * 4 + tx, ["4SB", "", "124MB"]),
                            (rx + (0x4C80, 0x4FE0, 0, 0x4C80), ["124SB", "", "1MB"])):
            self.assertEqual(self.stages(rings=rings)[2][4:7], want)

    def test_stages_off(self):
        self.assertEqual(self.stages(then=("HOME",), ticks=3100)[2][-2:], ["2SM", ""])

    def test_radio_failure_restarts(self):
        p = self.connect()
        p.ucode = None
        p.confirm = False
        p.held = {"A"}
        p.tick(3200)
        self.assertIsNotNone(p.ucode)
        self.assertEqual(p.pins[7], 0x3F)
        p.confirm = True
        p.tick(SETUP_MS)
        self.assertEqual(p.commands[-1][0], 0xB1)

    def test_stick_calibration(self):
        p = self.connect()
        p.tick(50)
        p.held = {"L", "R", "MINUS", "PLUS"}
        p.tick(8050)
        p.held.clear()
        p.tick(50)
        for value in (0x900, 0xD00):
            p.sticks = [value] * 4
            p.tick(20)
        p.sticks = [0xB00] * 4
        p.held = {"L", "R", "MINUS", "PLUS"}
        p.tick(100)
        p.held.clear()
        p.tick(1100)
        self.assertFalse(p.led("FUNCTION"))
        q = self.start(flash=p.flash)
        q.tick(SETUP_MS)
        q.event(0xB0)
        q.sticks[0] = 0xC00
        q.tick(20)
        x = int.from_bytes(q.reports()[-1][5:7], "little", signed=True)
        self.assertTrue(14000 < x < 18000, x)

    def test_blob_in_place(self):
        """The microcode comes from the stock app's remains, at either address, and only if every byte is right."""
        ucode = pad_emu.radio_blob.stub()[6:]
        for at in (*pad_emu.radio_blob.PLACES, 0x01030BC8, 0x0102A000, 0x01038000 - 7988):  # the last three: found by the scan
            self.assertTrue(ucode.startswith(self.start(blob_at=at).ucode))
        damaged = bytearray(b"\xFF" * (0x01030BC4 - pad_emu.BASE)) + pad_emu.radio_blob.stub()
        damaged[-1] ^= 1
        for kw in ({"blob_at": None}, {"blob_at": 0x01030BCA}, {"stock_app": damaged}):
            self.assertEqual(self.recover(usb=True, **kw), (0x3E, bytes(4)))        # to the bootloader, radio not running
            self.assertEqual(self.recover(**kw), (0x3E, bytes(4)))                  # on battery it lets the power go

    def test_complete_image(self):
        """With the microcode inside: every mode runs with the rest of the app area blank, and nothing there is read, not even a stock copy."""
        class Alone(Pad):
            def setup_cpu(self):
                super().setup_cpu()
                end = pad_emu.BASE + len(self.app)
                self.m.hook_add(pad_emu.uc.UC_HOOK_MEM_READ, self.touched, None, end, pad_emu.BASE + 0x1CFFF)

            def touched(self, *_):
                raise AssertionError("read beyond our image")
        inside = (pad_emu.BUILD / "ultimate3c-stub.bin").read_bytes().index(pad_emu.radio_blob.stub())
        self.assertLess(inside, 0x10000)
        for blob_at in (None, *pad_emu.radio_blob.PLACES):
            for held in ("B", "XR", "X", "Y", "A"):
                normal = self.connect(*held)
                p = self.pad = Alone(held, "ultimate3c-stub", blob_at=blob_at)
                p.go(p.sym["soc_sleep"])
                p.held.clear()
                p.tick(SETUP_MS)
                p.event(0xB5, PAIRING)
                p.event(0xB0)
                p.tick(2)
                self.assertEqual((p.ucode, p.commands), (normal.ucode, normal.commands))
                for q in (p, normal):
                    q.reports()
                    q.held = {"A"}
                    q.tick(20)
                got = p.reports()
                self.assertTrue(got)
                self.assertEqual(got[-1], normal.reports()[-1])
        for image, built_in in (("ultimate3c-stub", 32), ("ultimate3c", 0)):        # the live view tells which one is in use
            p = self.pad = Pad(("B",), image, usb=True)
            p.go(p.sym["soc_sleep"])
            p.tick(5)
            p.enumerate()
            for _ in range(3):
                p.control(0xA1, 1, 0x0305, 0, 64)
                p.tick(100)
            self.assertEqual(p.control(0xA1, 1, 0x0305, 0, 64)[2] & 32, built_in)

    def test_erased_blob_is_not_read(self):
        class Erased(Pad):
            def setup_cpu(self):
                super().setup_cpu()
                self.bad_blocks.add(0x01032000)
                self.m.hook_add(pad_emu.uc.UC_HOOK_MEM_READ, self.touched, None, 0x01032000, 0x0103201F)

            def touched(self, *_):
                raise AssertionError("read flash that may fault")
        with self.assertRaisesRegex(Reset, "bootloader"):
            Erased(usb=True)

    @unittest.skipUnless(list((ROOT / "build/firmware").glob("3c_v1.0[01].dat")), "needs the owner's stock files")
    def test_over_real_stock(self):
        """Our image over the real stock app, in whole 4 KB blocks, for both versions."""
        rb = pad_emu.radio_blob
        for file in (ROOT / "build/firmware").glob("3c_v1.0[01].dat"):
            raw = file.read_bytes()
            app = bytearray(rb.cryptdo8.decrypt_section(raw, rb.cryptdo8.parse_image(raw)[0], rb.cryptdo8.CIPHERS["yichip"]))
            blob = rb.extract(raw)
            erased = -(-IMAGE.with_suffix(".bin").stat().st_size // 4096) * 4096
            app[:erased] = b"\xFF" * erased
            p = self.start(stock_app=app)
            p.tick(SETUP_MS)
            self.assertEqual(p.ucode, blob[6:6 + len(p.ucode)])
            self.assertEqual(len(p.ucode), 6378)
            self.assertTrue(rb.report(bytes(app)))

    def bringup(self, *held, **kw):
        """Runs the first test image, which has no sleep to stop at, for a number of passes."""
        p = Pad(held, "bringup", **kw)
        p.go(STOP, 3000000)                                     # start-up has delays
        return p

    def pass_ms(self, p, ms):
        for _ in range(ms):
            p.irq(0x16)
            p.go(STOP, 4000)

    def test_bringup(self):
        for held in (("L", "R"), ("HOME",)):
            with self.assertRaisesRegex(Reset, "bootloader"):
                p = self.bringup(*held)
                self.pass_ms(p, 1100)
                p.go(STOP, 3000000)
        with self.assertRaisesRegex(Reset, "bootloader"):
            self.bringup(reset_cause=3)
        p = self.bringup(home=False)
        self.assertEqual(p.pins[7], 0x3E)                       # never holds the power
        kicks = p.kicks
        self.pass_ms(p, 100)
        self.assertGreater(p.kicks, kicks)
        p = self.bringup("X", home=False)
        self.pass_ms(p, 1100)
        p.go(STOP, 3000000)
        self.pass_ms(p, 5)
        self.assertTrue(p.led("LINK") and p.led("FUNCTION") and p.ucode)
        self.assertEqual((p.pins[14], p.pins[15]), (0, 0))
        for button in ("A", "B"):
            p = self.bringup(button, home=False)
            self.pass_ms(p, 1100)
            kicks = p.kicks
            self.pass_ms(p, 20)
            self.assertEqual(p.kicks, kicks, "must hang")
            self.assertEqual(p.pins[7], 0x3E)


if __name__ == "__main__":
    unittest.main()
