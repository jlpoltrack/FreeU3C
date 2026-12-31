#!/usr/bin/env python3
"""Checks an image for the Ultimate 3C+ or its adapter and puts the checksum behind it that the bootloader wants (docs/3c-plus.md).

Usage: tools/seal_3c_plus.py IMAGE.bin   (changes the file; the build does this. Sealing twice is refused)
"""
import pathlib
import struct
import sys

APP_BASE = 0x6000
MAX_SIZE = 0x6A000
VENDOR = 0x2DC8
PRODUCTS = {0x2066: "Ultimate 3C+", 0x2069: "adapter of the Ultimate 3C+"}  # each bootloader refuses all others


def seal(image):
    """The image with its checksum. ValueError if the header does not fit."""
    if len(image) < 0xA4 or len(image) % 4:
        raise ValueError("not an image")
    ids, product, size = struct.unpack_from("<II8xI", image, 4)
    if product not in PRODUCTS or ids != VENDOR << 16 | product:
        raise ValueError("not for the Ultimate 3C+ or its adapter")
    if size != len(image) or size + 4 > MAX_SIZE:
        raise ValueError(f"the header says {size} bytes, the file has {len(image)}")
    return image + struct.pack("<I", sum(image) & 0xFFFFFFFF)


def main(name):
    path = pathlib.Path(name)
    try:
        path.write_bytes(seal(path.read_bytes()))
    except ValueError as e:
        sys.exit(f"{name}: {e}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
