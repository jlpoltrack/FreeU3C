import sys, unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import fw_info, fw_pack
from fw_info import cryptdo8

APP = fw_info.APP_ENTRY + bytes(range(256)) * 5


class T(unittest.TestCase):
    def test_round_trip(self):
        raw = fw_pack.pack(APP, 7)
        s, = cryptdo8.parse_image(raw)
        self.assertEqual((s["id"], s["addr"], s["pid"], s["payload_len"]), (7, 0x01018000, 0x2089, 1536))
        plain = cryptdo8.decrypt_section(raw, s, cryptdo8.CIPHERS["yichip"])
        self.assertEqual(plain, APP.ljust(1536, b"\xff"))
        self.assertTrue(fw_pack.self_test(raw))

    def test_refusals(self):
        for app, version in ((b"\0" * 512, 1), (b"", 1), (APP, 0),
                             (fw_info.APP_ENTRY + b"\0" * fw_pack.STOCK_SIZE, 1)):
            with self.assertRaises(ValueError):
                fw_pack.pack(app, version)


if __name__ == "__main__":
    unittest.main()
