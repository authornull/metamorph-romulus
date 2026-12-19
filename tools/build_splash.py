"""Render each firmware's boot splash for the website: python tools/build_splash.py

Compiles the firmware's own ui/splash.c and ui/gfx.c for the host (needs zig, or
a C compiler as cc/gcc/clang), runs the boot animation and writes
docs/img/splash-<firmware>.bin: 64 frames of the 128 x 64 framebuffer
(1024 bytes each, page-major: byte = x + 128 * (y / 8), bit = y % 8). The pages
draw them with docs/lcd.js, at the module's real speed (Metamorph 1.6 s,
Romulus 3.2 s). It also writes the finished splash as docs/manual/img/boot-<firmware>.png
for the manual covers.
"""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
FRAMES = 64


def compiler():
    zig = shutil.which('zig')
    if zig:
        return [zig, 'cc']
    for name in ('cc', 'gcc', 'clang'):
        found = shutil.which(name)
        if found:
            return [found]
    raise SystemExit('need zig or a C compiler')


def render(firmware, work):
    fw = ROOT / firmware / 'firmware'
    exe, raw = work / f'{firmware}.exe', work / f'{firmware}.raw'
    subprocess.run([*compiler(), '-O2', '-I', str(fw), '-I', str(ROOT / 'devkit'), str(ROOT / 'tools' / 'splash_host.c'),
                    str(fw / 'ui' / 'splash.c'), str(fw / 'ui' / 'gfx.c'), str(fw / 'ui' / 'fonts' / 'font_body.c'),
                    str(fw / 'ui' / 'fonts' / 'font_large.c'), str(fw / 'ui' / 'fonts' / 'font_small.c'), '-lm', '-o', str(exe)], check=True)
    subprocess.run([str(exe), str(raw), str(FRAMES)], check=True)
    data = raw.read_bytes()
    stride = 1024 + 16                      # framebuffer + page-LED levels
    assert len(data) == FRAMES * stride
    return b''.join(data[i * stride:i * stride + 1024] for i in range(FRAMES))


def boot_png(frame, path):
    """The finished splash as a 512 x 256 dot-matrix capture, like the other manual screens."""
    palette = [(0, 0, 0), (2, 6, 9), (77, 188, 242), (8, 20, 28)]   # background, gap, lit, unlit (blue OLED)
    zero = bytes([0])                                                        # PNG filter type: none
    rows = []
    for y in range(64):
        lit = bytes(v for x in range(128) for v in ((2, 2, 2, 1) if (frame[(y >> 3) * 128 + x] >> (y & 7)) & 1 else (3, 3, 3, 1)))
        rows += [zero + lit] * 3 + [zero + bytes([1]) * 512]

    def chunk(tag, body):
        return struct.pack('>I', len(body)) + tag + body + struct.pack('>I', zlib.crc32(tag + body))
    signature = bytes([0x89]) + b'PNG' + bytes([13, 10, 26, 10])
    path.write_bytes(signature + chunk(b'IHDR', struct.pack('>IIBBBBB', 512, 256, 8, 3, 0, 0, 0)) +
                     chunk(b'PLTE', bytes(c for rgb in palette for c in rgb)) + chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) +
                     chunk(b'IEND', b''))


def main():
    out = ROOT / 'docs' / 'img'
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for firmware in ('metamorph', 'romulus'):
            dest = out / f'splash-{firmware}.bin'
            frames = render(firmware, Path(tmp))
            dest.write_bytes(frames)
            boot_png(frames[-1024:], ROOT / 'docs' / 'manual' / 'img' / f'boot-{firmware}.png')
            print(f'{dest.relative_to(ROOT)}: {dest.stat().st_size // 1024} KB, manual/img/boot-{firmware}.png')


if __name__ == '__main__':
    main()
