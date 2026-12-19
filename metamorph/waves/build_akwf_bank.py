"""Build a drop-in replacement wave bank from AKWF-FREE (CC0).

usage: python -I build_akwf_bank.py QSPI_DUMP AKWF_DIR OUT_DIR

The output bank uses the stock layout read by ../firmware/waves.c: 126 groups x 4
variants x 128 float32 (little endian), to be placed at QSPI 0x40808.
Variant v keeps harmonics 1..(64 >> v), matching the stock mipmaps (the
firmware only reads variant 0 today).

Each stock slot gets a distinct AKWF wave chosen by a global optimal
assignment on spectral similarity, so every family keeps the character of
the stock family it replaces and existing patches (which store slot
numbers) still land on a similar sound. Each wave is rotated and its
polarity set to best line up with the stock wave, so VECTOR/SCAN crossfades
behave like the originals.

The stock dump is used only to measure the slots; no stock samples are
written to the output.
"""
import json, sys, wave
from pathlib import Path
import numpy as np
from scipy.optimize import linear_sum_assignment

G, V, N, H = 126, 4, 128, 64
dump, akdir, out = Path(sys.argv[1]).read_bytes(), Path(sys.argv[2]), Path(sys.argv[3])
stock = np.frombuffer(dump, '<f4', G * V * N, 0x40808).reshape(G, V, N)[:, 0].astype(float)
# Slot names are this project's own (akwf_bank.json "name"); kept when rebuilding.
old = Path(__file__).with_name('akwf_bank.json')
names = [e['name'] for e in sorted(json.loads(old.read_text(encoding='utf-8')), key=lambda e: e['n'])]


def read_wav(p):
    with wave.open(str(p)) as w:
        if w.getsampwidth() != 2:
            return None
        x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float)
        return x.reshape(-1, w.getnchannels())[:, 0]


def harmonics(x):
    return np.fft.rfft(x)[1:H + 1] / len(x)


def feature(c):
    m = np.sqrt(np.abs(c))
    return m / (np.linalg.norm(m) + 1e-12)


def synth(c, limit):
    full = np.zeros(N // 2 + 1, complex)
    full[1:limit + 1] = c[:limit]
    return np.fft.irfft(full, N) * N


sc = np.array([harmonics(w) for w in stock])
sf = np.array([feature(c) for c in sc])

files, ac = [], []
for p in sorted(akdir.rglob('*.wav')):
    x = read_wav(p)
    if x is None or len(x) < N or np.ptp(x) == 0:
        continue
    files.append(p.relative_to(akdir).as_posix())
    ac.append(harmonics(x))
ac = np.array(ac)
af = np.array([feature(c) for c in ac])

spec = sf @ af.T
rows, cols = linear_sum_assignment(-spec)
assert list(rows) == list(range(G))

bank = np.zeros((G, V, N), np.float32)
report = []
for g, i in zip(rows, cols):
    c = ac[i].copy()
    # Align: best circular shift and polarity against the stock wave.
    ref = synth(sc[g], H)
    w0 = synth(c, H)
    xc = np.fft.irfft(np.fft.rfft(ref) * np.conj(np.fft.rfft(w0)), N)
    k = int(np.argmax(np.abs(xc)))
    sign = 1.0 if xc[k] >= 0 else -1.0
    c *= sign * np.exp(-2j * np.pi * np.arange(1, H + 1) * k / N)
    scale = None
    for v in range(V):
        w = synth(c, H >> v)
        if scale is None:
            scale = 0.999 / np.abs(w).max()
        w *= scale
        peak = np.abs(w).max()
        if peak > 0.999:            # Gibbs overshoot in a narrower mipmap
            w *= 0.999 / peak
        bank[g, v] = w
    a, b = ref / np.linalg.norm(ref), bank[g, 0] / np.linalg.norm(bank[g, 0])
    report.append({'n': int(g), 'name': names[g], 'akwf': files[i],
                   'spec': round(float(spec[g, i]), 4), 'shape': round(float(a @ b), 4)})

out.mkdir(parents=True, exist_ok=True)
(out / 'akwf_bank.bin').write_bytes(bank.astype('<f4').tobytes())
(out / 'akwf_bank.json').write_text(json.dumps(report, indent=1) + '\n', newline='\n')
sp = np.array([r['spec'] for r in report])
print(f'{len(files)} AKWF waves; bank {bank.nbytes} bytes; '
      f'spec mean {sp.mean():.3f}, min {sp.min():.3f}; '
      f'close {(sp >= .95).sum()}, similar {((sp >= .85) & (sp < .95)).sum()}, weak {(sp < .85).sum()}')
