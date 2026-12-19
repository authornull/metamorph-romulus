"""Build everything the web flasher serves: python tools/build_release.py

Builds the Metamorph and Romulus apps, the boot selector and the Metamorph
model overlays, adds Metamorph's wave bank and its slot-name table, and
copies them to docs/firmware/ with a manifest.json the flasher reads. Needs arm-none-eabi-gcc (PATH or
ARM_GCC_BIN) and the third_party sources (tools/fetch_third_party.py).
"""
from pathlib import Path
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'docs' / 'firmware'
sys.path.insert(0, str(ROOT / 'devkit'))
import build as devkit
import fwimage

# Model overlay packages: name, QSPI start, end (exclusive). The firmware
# finds each package by its model ID at a fixed slot (synth/overlay.c).
OVERLAYS = [
    ('plaits_va', 0x1c0000, 0x1c2000), ('vosim', 0x1c4000, 0x1c6000), ('vowel', 0x1c6000, 0x1c8000),
    ('glisson', 0x1c8000, 0x1ca000), ('raw_fm', 0x1ca000, 0x1cc000), ('ring_mod', 0x1cc000, 0x1ce000),
    ('toy', 0x1ce000, 0x1d0000), ('saw_square', 0x1d0000, 0x1d2000), ('dual_sync', 0x1d2000, 0x1d4000),
    ('fold', 0x1d4000, 0x1d7000), ('sub_oscillator', 0x1d7000, 0x1d9000), ('phase_weave', 0x1d9000, 0x1db000),
    ('pulsar', 0x1db000, 0x1dd000), ('harmonics', 0x1dd000, 0x1df000), ('morph', 0x1df000, 0x1e2000),
    ('granular_cloud', 0x1e2000, 0x1e4000), ('particle_burst', 0x1e4000, 0x1e5000),
    ('phase_flock', 0x1e5000, 0x1e7000), ('reed_pipe', 0x1e7000, 0x1e9000), ('plucked', 0x1e9000, 0x1eb000),
    ('stock_fm', 0x1eb000, 0x1ed000), ('stock_grain', 0x1ed000, 0x1ef000), ('stock_additive', 0x1ef000, 0x1f1000),
    ('stock_swarm', 0x1f1000, 0x1f3000), ('stock_noise', 0x1f3000, 0x1f5000),
    ('stock_particle', 0x1f5000, 0x1f7000), ('stock_wavetable', 0x1f7000, 0x1fa000),
    ('stock_phase_distortion', 0x1fa000, 0x1fd000), ('stock_wave_terrain', 0x1fd000, 0x1ff000),
]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def version(firmware):
    text = (firmware / 'version.h').read_text()
    return re.search(r'VICTOR_CFW_VERSION\s+"([^"]+)"', text).group(1)


def app(name):
    firmware = ROOT / name / 'firmware'
    data = devkit.build(firmware).read_bytes()
    fwimage.make(data)                         # size and vector checks
    (OUT / f'{name}.bin').write_bytes(data)
    return {'file': f'{name}.bin', 'version': version(firmware), 'bytes': len(data), 'sha256': sha(data)}


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    (OUT / 'overlays').mkdir(parents=True)
    manifest = {'metamorph': app('metamorph'), 'romulus': app('romulus')}

    subprocess.run([sys.executable, str(ROOT / 'selector' / 'build.py')], check=True)
    patch = (ROOT / 'selector' / 'build' / 'selector-patch.bin').read_bytes()
    (OUT / 'selector-patch.bin').write_bytes(patch)
    manifest['selector'] = {'file': 'selector-patch.bin', 'bytes': len(patch), 'sha256': sha(patch)}
    nostock = (ROOT / 'selector' / 'build' / 'selector-nostock.bin').read_bytes()
    (OUT / 'selector-nostock.bin').write_bytes(nostock)
    manifest['selector_nostock'] = {'file': 'selector-nostock.bin', 'bytes': len(nostock), 'sha256': sha(nostock)}

    overlays = []
    for name, start, end in OVERLAYS:
        subprocess.run([sys.executable, str(ROOT / 'metamorph' / 'overlays' / 'build.py'), name],
                       check=True, stdout=subprocess.DEVNULL)
        data = (ROOT / 'metamorph' / 'overlays' / 'build' / f'{name}.pkg').read_bytes()
        if struct.unpack_from('<I', data)[0] != 0x314b504d or len(data) > end - start:
            raise SystemExit(f'{name}: bad package or too large for its slot')
        (OUT / 'overlays' / f'{name}.pkg').write_bytes(data)
        overlays.append({'name': name, 'file': f'overlays/{name}.pkg', 'start': start, 'end': end,
                         'bytes': len(data), 'sha256': sha(data)})
        print(f'{name:24s} {len(data):6d} bytes at {start:#x}')
    manifest['metamorph']['overlays'] = overlays

    # Wave bank (AKWF, CC0) for QSPI 0x40808 and the slot-name table for 0x1178C.
    waves = (ROOT / 'metamorph' / 'waves' / 'akwf_bank.bin').read_bytes()
    if len(waves) != 126 * 4 * 128 * 4:
        raise SystemExit('wave bank has the wrong size')
    slots = json.loads((ROOT / 'metamorph' / 'waves' / 'akwf_bank.json').read_text(encoding='utf-8'))
    names = b''.join(e['name'].encode('ascii').ljust(10)[:10] + bytes(1) for e in sorted(slots, key=lambda e: e['n']))
    if len(names) != 126 * 11 or names[32 * 11:32 * 11 + 5] != b'SINE ':
        raise SystemExit('wave name table is malformed')
    (OUT / 'waves.bin').write_bytes(waves)
    (OUT / 'wave-names.bin').write_bytes(names)
    manifest['metamorph']['waves'] = {'file': 'waves.bin', 'at': 0x40808, 'bytes': len(waves), 'sha256': sha(waves)}
    manifest['metamorph']['wave_names'] = {'file': 'wave-names.bin', 'at': 0x1178c, 'bytes': len(names), 'sha256': sha(names)}

    (OUT / 'manifest.json').write_text(json.dumps(manifest, indent=1) + '\n', newline='\n')
    print(f"Metamorph {manifest['metamorph']['version']}, Romulus {manifest['romulus']['version']} -> {OUT}")


if __name__ == '__main__':
    main()
