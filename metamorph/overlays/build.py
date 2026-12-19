"""Build one model overlay package: python build.py <model> -> build/<model>.pkg

Needs the upstream sources in ../../third_party (python tools/fetch_third_party.py).
"""
from pathlib import Path
import struct, subprocess, zlib, sys
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MACRO = ROOT / 'metamorph' / 'firmware'
REF = ROOT / 'third_party' / 'eurorack'
sys.path.insert(0, str(ROOT / 'devkit'))
from build import tool
MODELS = {'plaits_va': (1, None), 'csaw': (2, 'CSawEngine'), 'vosim': (3, 'VosimEngine'), 'vowel': (4, 'VowelEngine'), 'glisson': (5, 'GlissonEngine'), 'raw_fm': (6, 'RawFmEngine'), 'ring_mod': (7, 'RingModEngine'), 'toy': (8, 'ToyEngine'), 'saw_square': (9, 'SawSquareEngine'), 'dual_sync': (10, 'DualSyncEngine'), 'fold': (11, 'FoldEngine'), 'sub_oscillator': (12, 'SubOscillatorEngine'), 'phase_weave': (13, 'PhaseWeaveEngine'), 'pulsar': (14, 'PulsarEngine'), 'harmonics': (15, 'HarmonicsEngine'), 'morph': (16, 'MorphEngine'), 'granular_cloud': (17, 'GranularCloudEngine'), 'particle_burst': (18, 'ParticleBurstEngine'), 'digital_modulation': (19, 'DigitalModulationEngine'), 'question_mark': (20, 'QuestionMarkEngine'), 'phase_flock': (21, 'PhaseFlockEngine'), 'spectral_spiral': (22, 'SpectralSpiralEngine'), 'reed_pipe': (23, 'ReedPipeEngine'), 'plucked': (24, 'PluckedEngine'), 'stock_fm': (25, 'FMEngine'), 'stock_waveshaping': (26, 'WaveshapingEngine'), 'stock_grain': (27, 'GrainEngine'), 'stock_additive': (28, 'AdditiveEngine'), 'stock_swarm': (29, 'SwarmEngine'), 'stock_noise': (30, 'NoiseEngine'), 'stock_particle': (31, 'ParticleEngine')}
MODELS.update({'stock_wavetable': (32, 'WavetableEngine'), 'stock_phase_distortion': (33, 'PhaseDistortionEngine'), 'stock_wave_terrain': (34, 'WaveTerrainEngine')})
MODEL = sys.argv[1] if len(sys.argv) > 1 else 'plaits_va'
if MODEL not in MODELS: raise SystemExit('unknown overlay model')
MODEL_ID, CLASS = MODELS[MODEL]
STOCK = MODEL.startswith('stock_')
PALETTE = CLASS is not None and not STOCK
OUT = HERE / 'build'
OUT.mkdir(exist_ok=True)
flags = ['-mcpu=cortex-m7','-mthumb','-mfpu=fpv5-d16','-mfloat-abi=hard','-Os','-fno-exceptions','-fno-rtti','-fno-threadsafe-statics','-fno-use-cxa-atexit','-ffunction-sections','-fdata-sections','-I'+str(REF),'-I'+str(MACRO)]
palette_ref = ROOT / 'third_party' / 'palette'
if MODEL == 'fold': flags[:0] = ['-DVICTOR_ARENA_SIZE=4096']
if STOCK or MODEL in ('reed_pipe','plucked'): flags[:0] = ['-DVICTOR_ARENA_SIZE=' + ('2048' if MODEL in ('stock_wavetable','stock_phase_distortion','stock_wave_terrain') else '16384')]
if MODEL == 'vowel': flags[:0] = ['-DVICTOR_VOWEL']
if MODEL == 'ring_mod': flags[:0] = ['-DVICTOR_RING']
limiters = {'vowel':'0.7f', 'vosim':'0.8f', 'raw_fm':'0.45f', 'ring_mod':'1.5f', 'toy':'0.85f', 'dual_sync':'0.9f', 'fold':'0.7f', 'sub_oscillator':'0.45f', 'morph':'0.45f', 'granular_cloud':'0.8f', 'particle_burst':'1.0f', 'digital_modulation':'0.55f', 'question_mark':'0.7f', 'reed_pipe':'1.0f', 'plucked':'1.0f', 'stock_swarm':'3.0f', 'stock_noise':'1.0f', 'stock_particle':'2.0f'}
gains = {'plaits_va':'0.8f', 'csaw':'0.73f', 'glisson':'0.9f', 'saw_square':'0.8f', 'phase_weave':'0.7f', 'pulsar':'0.9f', 'harmonics':'0.8f', 'phase_flock':'0.7f', 'spectral_spiral':'0.7f', 'stock_fm':'0.6f', 'stock_waveshaping':'0.7f', 'stock_grain':'0.7f', 'stock_additive':'0.8f', 'stock_bass_drum':'0.8f', 'stock_snare_drum':'0.8f', 'stock_hi_hat':'0.8f'}
if MODEL in limiters: flags[:0] = ['-DVICTOR_LIMITER', '-DVICTOR_GAIN='+limiters[MODEL]]
else: flags[:0] = ['-DVICTOR_GAIN='+gains.get(MODEL,'0.8f')]
if MODEL in ('csaw', 'vosim', 'raw_fm', 'ring_mod', 'toy', 'saw_square', 'dual_sync', 'fold', 'harmonics', 'morph', 'granular_cloud', 'particle_burst', 'question_mark', 'plucked'): flags[:0] = ['-DVICTOR_BRAIDS']
engine_dir = 'engine2' if MODEL in ('stock_phase_distortion', 'stock_wave_terrain') else 'engine'
if STOCK: flags[:0] = ['-DSTOCK_ENGINE='+CLASS, '-DSTOCK_HEADER=\"plaits/dsp/'+engine_dir+'/'+MODEL[6:]+'_engine.h\"']
if MODEL == 'stock_wavetable': flags[:0] = ['-DVICTOR_LOAD_WAVES']
if PALETTE: flags[:0] = ['-DPALETTE_ENGINE='+CLASS, '-DPALETTE_HEADER=\"plaits/dsp/engine2/'+MODEL+'_engine.h\"', '-I'+str(palette_ref)]
engine_source = REF/f'plaits/dsp/{engine_dir}/{MODEL[6:]}_engine.cc'
if MODEL == 'stock_wavetable':
    # Upstream allocates 64 pointers but populates all 4*64 entries.
    source = engine_source.read_text().replace('Allocate<const int16_t*>(kNumWavesPerBank)', 'Allocate<const int16_t*>(kNumBanks * kNumWavesPerBank)')
    engine_source = OUT/'wavetable_engine_safe.cc'
    engine_source.write_text(source, newline='\n')
sources = [HERE/'plaits_va.cpp', (palette_ref/f'plaits/dsp/engine2/{MODEL}_engine.cc') if PALETTE else engine_source if STOCK else (REF/'plaits/dsp/engine/virtual_analog_engine.cc'), REF/'stmlib/dsp/units.cc']
if PALETTE: sources.extend([palette_ref/'plaits/resources.cc', REF/'stmlib/utils/random.cc'])
if STOCK:
    resources = REF/'plaits/resources.cc'
    if MODEL in ('stock_wavetable','stock_wave_terrain'):
        # Bank is supplied in shared overlay RAM by the main application.
        import re
        data=resources.read_text()
        data,count=re.subn(r'const int16_t wav_integrated_waves\[\] = \{.*?\};', '', data, count=1, flags=re.S)
        if count != 1: raise ValueError('wave resource not found')
        resources=OUT/f'{MODEL}_resources_no_waves.cc'
        resources.write_text(data, newline='\n')
    sources.extend([resources, REF/'stmlib/utils/random.cc'])
if MODEL == 'plucked': sources.append(palette_ref/'plaits/dsp/chords/chord_bank.cc')
objects = []
for i, src in enumerate(sources):
    obj = OUT / f'{MODEL}_{i}.o'
    subprocess.run([tool('arm-none-eabi-g++'), *flags, '-c', str(src), '-o', str(obj)], check=True)
    objects.append(str(obj))
runtime = OUT/f'{MODEL}_minilib.o'
subprocess.run([tool('arm-none-eabi-gcc'),'-mcpu=cortex-m7','-mthumb','-mfpu=fpv5-d16','-mfloat-abi=hard','-Os','-ffreestanding','-ffunction-sections','-fdata-sections','-c',str(ROOT/'devkit/minilib.c'),'-o',str(runtime)],check=True)
objects.append(str(runtime))
elf = OUT/f'{MODEL}.elf'; binary = OUT/f'{MODEL}.bin'
wave_symbol = ['-Wl,--defsym=_ZN6plaits20wav_integrated_wavesE=0x24073000'] if MODEL in ('stock_wavetable','stock_wave_terrain') else []
subprocess.run([tool('arm-none-eabi-g++'), *flags, '-nostdlib','-nostartfiles','-Wl,--gc-sections','-Wl,--build-id=none',*wave_symbol,'-T',str(HERE/'overlay.ld'),*objects,'-lgcc','-o',str(elf)],check=True)
subprocess.run([tool('arm-none-eabi-objcopy'),'-O','binary','-R','.bss',str(elf),str(binary)],check=True)
data = binary.read_bytes()
symbols = subprocess.check_output([tool('arm-none-eabi-nm'),str(elf)],text=True)
syms = {parts[2]: int(parts[0],16) for line in symbols.splitlines() if len(parts := line.split()) == 3}
used = syms['__bss_end'] - 0x24070000
if not 12 <= len(data) <= used <= 0xfc00: raise ValueError('overlay size out of range')
if MODEL in ('stock_wavetable','stock_wave_terrain') and used > 0x3000: raise ValueError('overlay overlaps shared wave bank')
print(f'Built {binary}: {len(data)} bytes stored, {used} bytes RAM, CRC {zlib.crc32(data):08x}')

# Package header is read by synth/overlay.c; payload CRC is checked before copy.
package = struct.pack('<8I', 0x314b504d, 1, MODEL_ID, len(data), used, zlib.crc32(data), 0, 0) + data
(OUT/f'{MODEL}.pkg').write_bytes(package)
print(f'Packed {MODEL}: {len(package)} bytes')
