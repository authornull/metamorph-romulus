"""Build a firmware image: python devkit/build.py <firmware dir>.

Compiles every .c/.S under the app directory (except build/ and host/) with the devkit startup and helpers
and writes <app dir>/build/app.bin, linked at 0x24040000 (see dev.ld).
"""
from pathlib import Path
import argparse
import os
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
TOOLCHAIN = os.environ.get('ARM_GCC_BIN', '')   # optional: the toolchain's bin directory
BASE, LIMIT = 0x24040000, 0x40000


def tool(name):
    found = (TOOLCHAIN and shutil.which(name, path=TOOLCHAIN)) or shutil.which(name)
    if not found:
        raise SystemExit(f'{name} not found: put arm-none-eabi-gcc on PATH or set ARM_GCC_BIN')
    return found


def build(app, includes=()):
    app = Path(app).resolve()
    out = app / 'build'
    out.mkdir(exist_ok=True)
    elf, binary = out / 'app.elf', out / 'app.bin'
    elf.unlink(missing_ok=True)
    binary.unlink(missing_ok=True)
    sources = sorted(p for p in app.rglob('*') if p.suffix in ('.c', '.S') and 'build' not in p.relative_to(app).parts
                     and 'host' not in p.relative_to(app).parts)
    if not sources:
        raise SystemExit(f'no .c or .S sources in {app}')
    subprocess.run([tool('arm-none-eabi-gcc'), '-mcpu=cortex-m7', '-mthumb', '-mfpu=fpv5-d16',
                    '-mfloat-abi=hard', '-O2', '-g', '-Wall', '-ffreestanding', '-fno-stack-protector',
                    '-nostdlib', '-nostartfiles', '-Wl,--build-id=none', '-Wl,--no-warn-rwx-segments', f'-Wl,-Map={out / "app.map"}',
                    '-I', str(HERE), '-I', str(HERE / 'drivers'), '-I', str(app), *[a for inc in includes for a in ('-I', str(Path(inc).resolve()))], '-T', str(HERE / 'dev.ld'), str(HERE / 'dev_start.S'),
                    str(HERE / 'victor_dev.c'), str(HERE / 'irq.c'), str(HERE / 'minilib.c'), *map(str, sorted((HERE / 'drivers').glob('*.c'))), *map(str, sources), '-lgcc', '-o', str(elf)], check=True)
    subprocess.run([tool('arm-none-eabi-objcopy'), '-O', 'binary', '-R', '.bss', str(elf), str(binary)], check=True)
    image = binary.read_bytes()
    sp, reset = struct.unpack_from('<II', image)
    if len(image) > LIMIT or sp != 0x24040000 or not BASE < reset < BASE + len(image):
        binary.unlink()
        raise SystemExit(f'image failed layout checks: {len(image)} bytes, sp={sp:#x}, reset={reset:#x}')
    print(f'Built {binary} ({len(image)} bytes)')
    return binary


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app')
    parser.add_argument('--include', action='append', default=[], help='extra include directory')
    args = parser.parse_args()
    build(args.app, args.include)
