"""tools/pack_3c_plus.py: what goes in comes out again, and only sealed images for the 3C+ get in."""
import struct
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent.parent / "tools")]
import pack_3c_plus as pack
import seal_3c_plus
from pack_3c_plus import cryptdo8


def image(size, product=0x2066):
    data = bytearray(i * 7 & 0xFF for i in range(size))
    struct.pack_into("<IIIIIIII", data, 4, 0x2DC80000 | product, product, 0, 0, size, 0, 0x50, 1)
    return seal_3c_plus.seal(bytes(data))


class T(unittest.TestCase):
    def test_round_trip(self):
        for size in (0x100, 4088, 4092, 0x9000 * 4):                        # 4092: no room for the second checksum
            source = image(size)
            packed = pack.pack(source, 7)
            section, = cryptdo8.parse_image(packed)
            self.assertEqual((section["id"], section["addr"], section["pid"]), (7, 0x6000, 0x2066))
            self.assertEqual((packed[16:20], section["payload_len"] % 4096), (b"OPEN", 0))
            plain = cryptdo8.decrypt_section(packed, section, pack.Ch585())
            self.assertEqual(plain[:len(source)], source)
            self.assertEqual(set(plain[len(source):-4]) | {0xFF}, {0xFF})
            self.assertEqual(struct.unpack("<I", plain[-4:])[0], sum(plain[:-4]))

    def test_adapter(self):
        self.assertEqual(cryptdo8.parse_image(pack.pack(image(0x100, 0x2069), 1))[0]["pid"], 0x2069)
        self.assertNotEqual(pack.pack(image(0x100, 0x2069), 1), pack.pack(image(0x100), 1))
        with self.assertRaises(ValueError):
            image(0x100, 0x2068)

    def test_refuses(self):
        good = image(0x100)
        for bad in (b"", good[:-4], good[:-1] + b"\x01", b"\0" * 8 + good[8:], image(63 * 4096)):
            with self.assertRaises(ValueError):
                pack.pack(bad, 1)


if __name__ == "__main__":
    unittest.main()
