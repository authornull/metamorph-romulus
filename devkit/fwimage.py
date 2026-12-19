"""Firmware image for the boot loader: 32-byte header + app.bin.

Header (little endian): magic 'VMFW', version 1, length of app.bin, CRC-32
(zlib) of app.bin, load address 0x24040000, 3 reserved words.
The app must be linked for 0x24040000 (dev.ld), as for RAM runs over DFU.
"""
import struct
import zlib

MAGIC = 0x57464d56   # 'VMFW'
LOAD = 0x24040000
HEADER = 32
STAGING_MAX_APP = 0x2407F800 - 0x24050000 - HEADER  # keep result record separate
FLASH_MAX_APP = 0x1B1000 - 0x180000 - HEADER       # preserve LA sample bank
IMAGE_MAX_APP = 0x24070000 - LOAD                  # preserve overlay RAM
MAX_APP = min(STAGING_MAX_APP, FLASH_MAX_APP, IMAGE_MAX_APP)


def make(app: bytes) -> bytes:
    if len(app) < 8 or len(app) > MAX_APP:
        raise ValueError(f'app size {len(app)} outside 8..{MAX_APP}')
    sp, reset = struct.unpack_from('<II', app)
    if sp != LOAD or not reset & 1 or not LOAD <= (reset & ~1) < LOAD + len(app):
        raise ValueError(f'reset vector {reset:#x} not inside the image')
    header = struct.pack('<8I', MAGIC, 1, len(app), zlib.crc32(app), LOAD, 0, 0, 0)
    return header + app
