"""Synthetic image only: no 8BitDo data is needed or included."""
import contextlib, io, struct, sys, tempfile, unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import fw_info
from fw_info import cryptdo8


def image(with_blob=True, code=b"80NF"):
    d = bytearray(fw_info.APP_ENTRY + b"\0" * 0x3FFC)
    for i, reg in enumerate(fw_info.RADIO_REGS):     # ldr r0,[pc,#0xfc]
        struct.pack_into("<H", d, 0x100 + 4 * i, 0x483F)
        struct.pack_into("<I", d, 0x200 + 4 * i, reg)
    d[0x800:0x805] = code + b"\0"
    if with_blob:
        b = b"\0\x02\xaa\x55" + struct.pack("<H", 512) + bytes(range(256)) * 2
        for i in range(10):
            b += b"\xaa\x55" + struct.pack("<HH", 2, 0x4000 + i) + b"\x01\x02"
        d[0x1000:0x1000 + len(b)] = b
    return bytes(d)


class T(unittest.TestCase):
    def run_on(self, payload, cipher="yichip", pid=0):
        with tempfile.TemporaryDirectory() as t:
            f = Path(t) / "x.dat"
            f.write_bytes(cryptdo8.build_section(payload, cryptdo8.CIPHERS[cipher], 101, pid=pid))
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                ok = fw_info.report(f, None)
            return ok, out.getvalue()

    def test_match(self):
        ok, out = self.run_on(image())
        self.assertTrue(ok, out)
        self.assertIn("80NF", out)
        self.assertIn("512 ucode + 10 RAM records", out)

    def test_3c_by_header_pid_only(self):
        for pid, code, want in ((0x2089, b"80GQ", "yes"), (0, b"80NF", "no"),
                                (0x2066, b"81HL", "no"), (0x600F, b"80ND", "no")):
            out = self.run_on(image(code=code), pid=pid)[1]
            self.assertIn(f"Ultimate 3C Bluetooth image: {want}", out)

    def test_no_blob(self):
        self.assertFalse(self.run_on(image(False))[0])

    def test_other_cipher(self):
        self.assertFalse(self.run_on(image(), "gd32")[0])

    def test_blob_address(self):
        _, _, recs, _ = fw_info.find_radio_blob(image())
        self.assertEqual(recs[0], (0xC4000, b"\x01\x02"))


if __name__ == "__main__":
    unittest.main()
