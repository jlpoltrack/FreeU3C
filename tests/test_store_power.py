"""Power cuts during tools/pad_store.py --write. A real one can come at any of the 53 flash commands: these are the kinds."""
import sys, unittest
from pathlib import Path
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_store_tool import A, B, READY, Tool, chip, pad_store


@unittest.skipUnless(READY, "needs unicorn and a target build in build/m0")
class T(Tool):
    def power_cut(self, step):
        """The power goes in the middle of a flash command. Afterwards --clear cleans up, or refuses if it can't be sure whose data it is."""
        flash = chip()
        outside = dict(flash)
        with mock.patch.object(pad_store.pc, "PORT_WAIT", 0.2):
            code, _, pads = self.run_tool(flash, "--write", power=step)
        self.assertTrue(pads[-1].cut and code, step)
        self.assertEqual({a: b for a, b in flash.items() if not A <= a < B + 0x1000}, outside)
        code, _, _ = self.run_tool(flash, "--clear")
        if code == 0:
            self.assertEqual({a: b for a, b in flash.items() if b != 0xFF}, outside, step)
        else:
            self.assertIn("nothing foreign", code)
        return code == 0

    def test_testing_the_sectors(self):
        self.assertEqual([self.power_cut(n) for n in (1, 2, 3, 5)], [True, True, False, True])  # byte, page, erase of A; page of B

    def test_saving(self):
        """First page of the first save, a later one, the erase before the third, and its first page."""
        self.assertEqual([self.power_cut(n) for n in (7, 12, 39, 40)], [False, True, False, False])


if __name__ == "__main__":
    unittest.main()
