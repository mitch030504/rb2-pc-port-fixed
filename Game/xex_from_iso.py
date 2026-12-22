#!/usr/bin/env python3
"""xex_from_iso.py ISO OUT: takes default.xex out of an Xbox 360 disc image."""
import struct, sys

SECTOR = 2048
with open(sys.argv[1], "rb") as image:
    def read(position, size):
        image.seek(position)
        return image.read(size)

    for start in 0, 0xFD90000, 0x2080000, 0x18300000:  # where the game's part begins in the known kinds of image
        header = read(start + 32 * SECTOR, 28)
        if header[:20] == b"MICROSOFT*XBOX*MEDIA": break
    else: sys.exit("not an Xbox 360 disc image")
    sector, size = struct.unpack("<II", header[20:])
    folder = read(start + sector * SECTOR, min(size, 1 << 24))
    at = folder.lower().find(b"\x0bdefault.xex")  # the length of the name, then the name
    if at < 13: sys.exit("no default.xex in the disc image")
    sector, size = struct.unpack("<II", folder[at - 9 : at - 1])
    open(sys.argv[2], "wb").write(read(start + sector * SECTOR, min(size, 1 << 26)))
