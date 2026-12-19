"""Build the boot selector: python selector/build.py

Writes selector/build/selector-patch.bin and selector-nostock.bin.

The selector program record is Behringer's V1.06 application with its first
two vectors replaced and the selector code appended (selector.S). This
repository never contains the V1.06 bytes, so the build writes only what
replaces or follows them:

  selector-patch.bin = new vectors (8 bytes) + everything from offset 0x12c48

The flasher (docs/flasher.js) splices that around the V1.06 application it
decrypts from the user's own Behringer update file, then re-encodes the
record for the Behringer loader.

selector-nostock.bin is the whole record payload built with NO_STOCK: the
placeholder stays 0xFF and SAVE / a missing app enter ROM DFU. It contains
no Behringer code and is used for Romulus installs without the V1.06 files.
"""
from pathlib import Path
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT / 'devkit'))
from build import tool

STOCK_LEN = 0x12c48          # V1.06 application length
RECORD_MAX = 0x40000 - 16    # program record payload after its 16-byte header


def compile_selector(out, stem, defines=()):
    elf, raw = out / f'{stem}.elf', out / f'{stem}.bin'
    subprocess.run([tool('arm-none-eabi-gcc'), '-mcpu=cortex-m7', '-mthumb', '-nostdlib',
                    '-nostartfiles', '-Os', '-ffreestanding', '-ffunction-sections', '-fdata-sections',
                    '-Wl,--gc-sections', '-Wl,--build-id=none', '-T', str(HERE / 'selector.ld'),
                    *defines, '-I', str(ROOT / 'devkit'), '-I', str(ROOT / 'devkit/drivers'),
                    str(HERE / 'selector.S'), str(HERE / 'selector_slot.c'),
                    str(ROOT / 'devkit/drivers/qspi.c'), '-o', str(elf)], check=True)
    subprocess.run([tool('arm-none-eabi-objcopy'), '-O', 'binary', str(elf), str(raw)], check=True)
    binary = raw.read_bytes()
    if len(binary) > RECORD_MAX or binary[STOCK_LEN:STOCK_LEN + 8] != struct.pack('<II', 0x32534d56, 1):
        raise SystemExit('selector layout check failed (VMS2 marker must follow the V1.06 bytes)')
    return binary


def main():
    out = HERE / 'build'
    out.mkdir(exist_ok=True)
    binary = compile_selector(out, 'selector')
    patch = binary[:8] + binary[STOCK_LEN:]
    (out / 'selector-patch.bin').write_bytes(patch)
    print(f'Built {out / "selector-patch.bin"} ({len(patch)} bytes; record {len(binary)} of {RECORD_MAX})')
    nostock = compile_selector(out, 'selector-nostock', ['-DNO_STOCK'])
    if set(nostock[8:STOCK_LEN]) != {0xff}:
        raise SystemExit('no-stock selector placeholder is not empty')
    print(f'Built {out / "selector-nostock.bin"} ({len(nostock)} bytes)')


if __name__ == '__main__':
    main()
