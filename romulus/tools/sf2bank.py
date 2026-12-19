"""Build a Romulus sample bank from a General MIDI SoundFont (.sf2).

    python romulus/tools/sf2bank.py my.sf2 [-o bank.bin]

The bank holds GM bank 0 (programs 0-127; drum kits are omitted). Each
program's preset and instrument zones are flattened into self-contained zones
(key / velocity range, sample, loop, root key, tuning, attenuation and the
SF2 volume envelope). Samples are stored as 16-bit mono PCM; right channels of
stereo pairs are dropped (the Victor's output is mono). Filter, modulator,
pan, LFO and modulation-envelope generators are ignored.

Flash placement (see ../README.md): the bank header and zone table start at
QSPI 0x040000 and sample data fills 0x040000-0x17FFFF (segment A) then
0x1B1000-0x1BEFFF (segment B). The output is one image covering
0x040000-0x1BF000 with the firmware slot (0x180000-0x1B0FFF) left as 0xFF;
The flasher (docs/images.js) lays the firmware slot over it.

--decimate halves the sample rate of every sample (for SoundFonts that do not
otherwise fit), with a windowed-sinc low-pass first.
"""
from pathlib import Path
import argparse
import json
import math
import struct
import zlib

BANK_START = 0x040000
SEG_A = (BANK_START, 0x180000)
SEG_B = (0x1B1000, 0x1BF000)
IMAGE_END = SEG_B[1]
MAGIC = 0x31424D52            # 'RMB1'
VERSION = 1
HEADER = 48
PROGRAM_SIZE = 32
ZONE_SIZE = 48
PROGRAMS = 128
NAME_LEN = 20
CHUNK_ALIGN = 64              # device reads samples in 64-byte chunks

# SF2 generator numbers.
G_START, G_END, G_LOOP_START, G_LOOP_END = 0, 1, 2, 3
G_START_COARSE, G_END_COARSE, G_LOOP_START_COARSE, G_LOOP_END_COARSE = 4, 12, 45, 50
G_DELAY, G_ATTACK, G_HOLD, G_DECAY, G_SUSTAIN, G_RELEASE = 33, 34, 35, 36, 37, 38
G_INSTRUMENT, G_KEYS, G_VELS, G_ATTEN = 41, 43, 44, 48
G_COARSE, G_FINE, G_SAMPLE, G_MODES, G_SCALE, G_ROOT = 51, 52, 53, 54, 56, 58
RANGE_GENS = (G_KEYS, G_VELS)
# Generators that a preset zone may add to an instrument's value.
ADDITIVE = (G_DELAY, G_ATTACK, G_HOLD, G_DECAY, G_SUSTAIN, G_RELEASE, G_ATTEN, G_COARSE, G_FINE, G_SCALE)
DEFAULTS = {G_DELAY: -12000, G_ATTACK: -12000, G_HOLD: -12000, G_DECAY: -12000, G_SUSTAIN: 0,
            G_RELEASE: -12000, G_ATTEN: 0, G_COARSE: 0, G_FINE: 0, G_SCALE: 100, G_ROOT: -1, G_MODES: 0,
            G_START: 0, G_END: 0, G_LOOP_START: 0, G_LOOP_END: 0, G_START_COARSE: 0, G_END_COARSE: 0,
            G_LOOP_START_COARSE: 0, G_LOOP_END_COARSE: 0}


def riff_chunks(data, offset, end):
    while offset + 8 <= end:
        cid = data[offset:offset + 4]
        size = struct.unpack_from('<I', data, offset + 4)[0]
        yield cid, offset + 8, size
        offset += 8 + size + (size & 1)


class SoundFont:
    def __init__(self, data):
        if data[:4] != b'RIFF' or data[8:12] != b'sfbk':
            raise ValueError('not a SoundFont 2 file')
        lists = {}
        for cid, offset, size in riff_chunks(data, 12, len(data)):
            if cid == b'LIST':
                for sub, o2, s2 in riff_chunks(data, offset + 4, offset + size):
                    lists[sub] = (o2, s2)
        if b'smpl' not in lists or b'shdr' not in lists:
            raise ValueError('SoundFont has no sample data')
        o, s = lists[b'smpl']
        self.smpl = memoryview(data)[o:o + s - (s & 1)].cast('h')

        def records(tag, fmt):
            o, s = lists[tag]
            n = struct.calcsize(fmt)
            return [struct.unpack_from(fmt, data, o + i * n) for i in range(s // n)]
        self.phdr = records(b'phdr', '<20sHHHIII')
        self.pbag = records(b'pbag', '<HH')
        self.pgen = records(b'pgen', '<HH')
        self.inst = records(b'inst', '<20sH')
        self.ibag = records(b'ibag', '<HH')
        self.igen = records(b'igen', '<HH')
        self.shdr = records(b'shdr', '<20sIIIIIBbHH')

    @staticmethod
    def name(raw):
        return raw.split(b'\0')[0].decode('latin-1').strip()

    @staticmethod
    def zones(bags, gens, first, last):
        """Zones of one preset / instrument as dicts {gen: raw u16}."""
        out = []
        for b in range(first, last):
            zone = {}
            for g in range(bags[b][0], bags[b + 1][0]):
                op, amount = gens[g]
                zone[op] = amount
            out.append(zone)
        return out


def s16(v):
    return v - 0x10000 if v >= 0x8000 else v


def range_of(zone, gen):
    v = zone.get(gen)
    return (0, 127) if v is None else (v & 0xff, v >> 8)


def flatten(sf, program):
    """Merged zones of GM bank 0 'program', or (name, []) if absent."""
    for i, p in enumerate(sf.phdr[:-1]):
        if p[1] == program and p[2] == 0:
            break
    else:
        return None, []
    pzones = sf.zones(sf.pbag, sf.pgen, sf.phdr[i][3], sf.phdr[i + 1][3])
    pglobal = pzones.pop(0) if pzones and G_INSTRUMENT not in pzones[0] else {}
    merged = []
    for pz in pzones:
        if G_INSTRUMENT not in pz:
            continue
        pz = {**pglobal, **pz}
        ii = pz[G_INSTRUMENT]
        izones = sf.zones(sf.ibag, sf.igen, sf.inst[ii][1], sf.inst[ii + 1][1])
        iglobal = izones.pop(0) if izones and G_SAMPLE not in izones[0] else {}
        for iz in izones:
            if G_SAMPLE not in iz:
                continue
            iz = {**iglobal, **iz}
            pk, ik = range_of(pz, G_KEYS), range_of(iz, G_KEYS)
            pv, iv = range_of(pz, G_VELS), range_of(iz, G_VELS)
            keys = (max(pk[0], ik[0]), min(pk[1], ik[1]))
            vels = (max(pv[0], iv[0]), min(pv[1], iv[1]))
            if keys[0] > keys[1] or vels[0] > vels[1]:
                continue
            sample = iz[G_SAMPLE]
            stype = sf.shdr[sample][9]
            if stype & 0x8000 or stype & 0x7fff == 2:       # ROM or right channel
                continue
            gen = {}
            for g, default in DEFAULTS.items():
                v = s16(iz[g]) if g in iz else default
                if g in ADDITIVE and g in pz:
                    v += s16(pz[g])
                gen[g] = v
            merged.append({'keys': keys, 'vels': vels, 'sample': sample, 'gen': gen})
    return sf.name(sf.phdr[i][0]), merged


def decimate(pcm):
    """Halve the rate: 31-tap windowed-sinc low-pass at 0.45 x new Nyquist."""
    taps = 31
    h = []
    for n in range(taps):
        m = n - taps // 2
        x = 0.45 * m
        sinc = 1.0 if m == 0 else math.sin(math.pi * x) / (math.pi * x)
        h.append(0.45 * sinc * (0.54 - 0.46 * math.cos(2 * math.pi * n / (taps - 1))))
    out = []
    n = len(pcm)
    for i in range(0, n, 2):
        acc = 0.0
        for k in range(taps):
            j = i + k - taps // 2
            if 0 <= j < n:
                acc += h[k] * pcm[j]
        out.append(max(-32768, min(32767, int(round(acc)))))
    return out


def build(sf, decimate_rate=False):
    programs, zones, samples = [], [], {}
    for prog in range(PROGRAMS):
        name, merged = flatten(sf, prog)
        programs.append({'name': (name or '---').upper()[:NAME_LEN], 'first': len(zones), 'count': 0})
        for z in merged:
            sh = sf.shdr[z['sample']]
            g = z['gen']
            start = sh[1] + g[G_START] + 32768 * g[G_START_COARSE]
            end = sh[2] + g[G_END] + 32768 * g[G_END_COARSE]
            loop_start = sh[3] + g[G_LOOP_START] + 32768 * g[G_LOOP_START_COARSE]
            loop_end = sh[4] + g[G_LOOP_END] + 32768 * g[G_LOOP_END_COARSE]
            if not 0 <= start < end <= len(sf.smpl):
                continue
            mode = g[G_MODES] & 3
            if mode == 2:
                mode = 0
            if mode and not start <= loop_start < loop_end <= end:
                mode = 0
            if not mode:
                loop_start, loop_end = start, end
            key = (start, end)
            if key not in samples:
                pcm = list(sf.smpl[start:end])
                rate = sh[5]
                if decimate_rate:
                    pcm, rate = decimate(pcm), rate // 2
                samples[key] = {'pcm': pcm, 'rate': rate, 'flash': None, 'decimated': decimate_rate}
            smp = samples[key]
            div = 2 if smp['decimated'] else 1
            root = g[G_ROOT] if 0 <= g[G_ROOT] <= 127 else sh[6]
            if not 0 <= root <= 127:
                root = 60
            zones.append({
                'sample': key, 'length': len(smp['pcm']),
                'loop_start': (loop_start - start) // div, 'loop_end': (loop_end - start) // div,
                'keys': z['keys'], 'vels': z['vels'], 'root': root, 'mode': mode,
                'scale': max(0, min(255, g[G_SCALE])),
                'tune': g[G_COARSE] * 100 + g[G_FINE] + sh[7],
                'atten': max(0, min(1440, g[G_ATTEN])),
                'env': [max(-12000, min(8000, g[x])) for x in (G_DELAY, G_ATTACK, G_HOLD, G_DECAY)] +
                       [max(0, min(1440, g[G_SUSTAIN])), max(-12000, min(8000, g[G_RELEASE]))],
                'rate': smp['rate'],
            })
            programs[-1]['count'] += 1
    return programs, zones, samples


def place(samples, table_end):
    """First-fit (largest first) into segment A after the table, then B."""
    free = [[(table_end + CHUNK_ALIGN - 1) // CHUNK_ALIGN * CHUNK_ALIGN, SEG_A[1]], [SEG_B[0], SEG_B[1]]]
    for key in sorted(samples, key=lambda k: -len(samples[k]['pcm'])):
        size = 2 * len(samples[key]['pcm'])
        for seg in free:
            if seg[1] - seg[0] >= size:
                samples[key]['flash'] = seg[0]
                seg[0] = (seg[0] + size + 3) // 4 * 4
                break
        else:
            need = sum(2 * len(s['pcm']) for s in samples.values())
            raise SystemExit(f'samples do not fit: {need} bytes for about '
                             f'{SEG_A[1] - table_end + SEG_B[1] - SEG_B[0]} free; try --decimate')
    return [(table_end, free[0][0]), (SEG_B[0], free[1][0])]


def pack(programs, zones, samples):
    table_len = PROGRAMS * PROGRAM_SIZE + len(zones) * ZONE_SIZE
    used = place(samples, BANK_START + HEADER + table_len)
    image = bytearray(b'\xff' * (IMAGE_END - BANK_START))
    table = bytearray()
    for p in programs:
        table += struct.pack('<20sHHII', p['name'].encode('ascii', 'replace'), p['first'], p['count'], 0, 0)
    for z in zones:
        s = samples[z['sample']]
        table += struct.pack('<IIII4B4BhHhhhhHhII', s['flash'], z['length'], z['loop_start'], z['loop_end'],
                             *z['keys'], *z['vels'], z['root'], z['mode'], z['scale'], 0,
                             z['tune'], z['atten'], *z['env'], z['rate'], 0)
    assert len(table) == table_len
    for s in samples.values():
        raw = struct.pack(f'<{len(s["pcm"])}h', *s['pcm'])
        image[s['flash'] - BANK_START:s['flash'] - BANK_START + len(raw)] = raw
    image[HEADER:HEADER + table_len] = table
    data = b''.join(bytes(image[a - BANK_START:b - BANK_START]) for a, b in used)
    header = struct.pack('<11I', MAGIC, VERSION, PROGRAMS, len(zones), table_len, zlib.crc32(table),
                         used[0][0], used[0][1], used[1][0], used[1][1], zlib.crc32(data))
    header += struct.pack('<I', zlib.crc32(header))
    image[:HEADER] = header
    return bytes(image), used


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('sf2')
    parser.add_argument('-o', '--output', default='bank.bin')
    parser.add_argument('--decimate', action='store_true', help='halve every sample rate to save space')
    args = parser.parse_args()
    sf = SoundFont(Path(args.sf2).read_bytes())
    programs, zones, samples = build(sf, args.decimate)
    image, used = pack(programs, zones, samples)
    out = Path(args.output)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(image)
    free = (SEG_A[1] - used[0][1]) + (SEG_B[1] - used[1][1])
    report = {'file': str(out), 'flash_start': hex(BANK_START), 'flash_end': hex(IMAGE_END),
              'programs': sum(1 for p in programs if p['count']), 'zones': len(zones), 'samples': len(samples),
              'sample_bytes': sum(2 * len(s['pcm']) for s in samples.values()),
              'segment_a_used': [hex(a) for a in used[0]], 'segment_b_used': [hex(b) for b in used[1]],
              'free_bytes': free, 'missing_programs': [i for i, p in enumerate(programs) if not p['count']]}
    out.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n', newline='\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
