# Romulus

General MIDI ROMpler firmware for the Behringer Victor, forked from Metamorph
(`../metamorph`). Everything outside the synthesis models comes
from Metamorph unchanged: the pages, modulation matrix, LFO and ENV, SEQ/ARP,
filter, FX, DYN, patches, MIDI learn and MIDI firmware update.
`docs/ARCHITECTURE.md`, `docs/PROTOCOL.md` and `docs/UI_STYLE.md`
still apply. Instead of wavetables, Romulus plays a General MIDI SoundFont
from the external flash.

## Models

| Model | WAVE A-D | TIMBRE | COLOR | X | Y |
|---|---|---|---|---|---|
| MONOROM | INSTRUMENT (WAVE A) | START | TONE | ATTACK | RELEASE |
| MULTIROM | PART A-D, with COARSE / FINE | START | TONE | VECTOR X | VECTOR Y |
| VARIROM | INSTRUMENT (WAVE A) | SMOOTH | TONE | POSITION | LENGTH |
| MULTIVARI | PART A-D, with COARSE / FINE | POSITION | TONE | VECTOR X | VECTOR Y |
| BENT | INSTRUMENT (WAVE A) | ROUTE | TONE | CLOCK (right half) | DATA (upper half) |

Experimental sample engines (all with WAVE A = INSTRUMENT, the zone for
the played key):

| Model | TIMBRE | COLOR | X | Y | Notes |
|---|---|---|---|---|---|
| GRAIN | POSITION | SIZE 5-320 ms | DENSITY 4-512/s | SCATTER (below centre: reverse grains) | 8 Hann grains, stereo; free-running |
| TIME | STRETCH (0 = as recorded, 100 % = frozen) | SIZE 10-200 ms | START (right half) | JITTER | pitch (V/OCT) and time apart; gate restarts |
| GM WAVES | SCAN (4 programs from each part's) | TONE | VECTOR X | VECTOR Y | each program's SF2 loop as a wavetable; WAVES A-D with COARSE / FINE |
| RESONATOR | DAMPING 0.05-25 s | BRIGHTNESS | EXCITER 2-512 ms (right end: bowed) | INHARMONIC (upper half) | the sample excites a Karplus-Strong string |
| ROMFM | INDEX | RATIO | MOD WAVE (sine to WAVE B sample) | FEEDBACK | through-zero modulation of the read position |
| VINTAGE | MACHINE (MPC60, SP-1200, EMULATOR II, FAIRLIGHT, MIRAGE, PC 11K, PHONE 8K) | DRIVE | RATE x0.5-2 | AGE (hiss, wow) | approximated converter chains |
| ENSEMBLE | DETUNE | MIX | SPREAD (stereo) | CHORD (upper half) | 6 copies, one SF2 envelope |
| VOCODER | SHIFT (formants, up to 1.5 oct) | SIBILANCE | CARRIER (saw to WAVE B) | RELEASE | 14 bands at 33.6 kHz; MODULATOR = WAVE A at its own pitch |

GM WAVES builds its tables in the main loop. Short SF2 loops are used as
they are; long loops and one-shots give two cycles cut at the best-matching
point, with the seam crossfaded. Every table plays in tune (checked
by autocorrelation); the organs keep their real sub-octave stop.

Also included, from Metamorph's built-in models (no factory waves needed):
ANALOG, SUPERSAW, NOTCHED SAW, FOLD, COMPLEX OSC, FM, STRING, TWIN GUIDE and
CHOIR. FM's CARRIER and TWIN GUIDE's EXCITE A-D pick from eight generated
waves (`synth/basic_waves.c`) instead of the factory waves. Metamorph's
add-on (overlay) models are not included.

Programs are chosen like VECTOR's waves: a list scrolled with DATA
(INSTRUMENT or PART A-D, shown as "NN NAME"), or by MIDI Program Change
(WAVE A). No knob is assigned to the program.

- **MONOROM** plays one GM program. Each note uses the SoundFont's own zones:
  key splits, velocity layers, and stacked layers (up to 3 per note), each
  with its SF2 volume envelope. A gate (GATE IN, joystick press or MIDI
  note-on) starts a note and gate low releases it; every MIDI note-on
  retriggers. Nothing sounds without a gate.
  - START jumps into the sample: 0 to 100 % of the way to the loop start.
  - ATTACK and RELEASE scale the SF2 attack and release times from ×1/8 to
    ×8; the centre is as authored.
- **MULTIROM** plays four programs on every note, mixed by X/Y as on VECTOR
  (A west, B north, C east, D south). Each part has its own COARSE / FINE.
- **VARIROM** uses the samples as an oscillator core. There is no SF2
  envelope; it runs freely, and the patch's ENV and LEVEL shape it. It plays
  from the sample start once, then loops a window:
  - POSITION: centre is the SF2 loop, left moves towards the attack, right
    towards the end.
  - LENGTH: centre is the SF2 loop; it goes down to 1/256 of that, or up to
    the whole sample.
  - Loop seams are crossfaded over SMOOTH (10 to 50 % of the window).
  - Window changes apply at the next seam, and only once they exceed about
    1.5 % of the window. X and Y have a 4 % dead zone at the centre, where
    the window is exactly the SF2 loop. Joystick noise therefore doesn't
    restart the loop, which caused crackle on the short GM loops.
  - A new program or key zone crossfades over 10 ms; a gate restarts from the
    sample start.
- **MULTIVARI** is VARIROM with four parts mixed by X/Y. POSITION moves every
  part's window from the SF2 loop towards the end, at native length.

- **BENT** is MONOROM read through an emulated, circuit-bent mask-ROM bus.
  - The bus: a 15-bit address counter (A0-A14), 16-bit words with the top
    byte as data lines D0-D7, and a clock toggling once per bus cycle. Bus
    cycles run at the sample's rate times the pitch, and each word is held
    until the next cycle, with no interpolation.
  - ROUTE: 901 fixed positions. A0, D0 or CLK is patched onto an address bit
    through 10 logic transforms; the second half adds data-to-address bleed,
    and the top bits shrink the address window.
  - CLOCK: 451 positions of clock hold and stutter.
  - DATA: 481 positions of data-bit patches, address-to-data bleed and bit
    crushing.
  - Position 0 of each (a 4 % dead zone) is unbent; any bend makes samples
    loop.
  - ROUTE and DATA are swept in order of measured intensity, mildest first
    (`firmware/synth/bent_order.h`): every position was run on eight
    reference GM samples with the firmware's own bus code and scored as
    distance from the unbent sample plus the rise in spectral flatness
    (tonal to noisy), with positions that silence the sound last. CLOCK
    positions keep their table order.
  - A block reads at most 24 new chunks from flash; past that the data bus
    keeps its last word.

TONE is a tilt EQ around 1 kHz: 50 % is flat, 0 % cuts the highs by about
15 dB and 100 % boosts them by about 15 dB.


Not used from the SoundFont: drum kits (bank 128), filter, modulators,
LFOs, the modulation envelope, pan, and the right channels of stereo pairs.
The Victor's output is mono.

## Quantizer scales and GATE IN

TUNE > QUANTIZE has 32 scales: SEMITONE, the seven modes, blues, pentatonic,
FOLK, JAPANESE, GAMELAN, GYPSY, ARABIAN, FLAMENCO, WHOLE TONE, PYTHAGORAS,
EB/4, E /4, EA/4, BHAIRAV, MARWA, YAMAN, KAFI, BHIMPALASI, BAIRAGI,
HIRAJOSHI, BAGPIPES and THAI RANAT.
- Degrees are in Braids' 1/128-semitone units (`firmware/scales.c`), so the
  microtonal scales are exact. HIRAJOSHI, BAGPIPES and THAI RANAT are
  textbook values.
- A held note moves on only once the pitch is 0.1 semitone nearer another
  degree, so nothing chatters.
- The scale is stored as a new parameter (P_SCALE); patches with the old
  7-scale QUANTIZE are translated when loaded, and new patches still write
  the nearest old value for older firmware.
- Metamorph has the same scales.

SYSTEM > GATE IN = TRIGGER is for short trigger pulses:
- A rising edge starts (and retriggers) a note.
- Sample models with SF2 envelopes hold each layer until its attack, hold
  and decay are done, then release.
- Other models get a gate as long as ENV 1's attack + decay.
- MIDI and the joystick press stay gates.

## Flash layout (the whole chip)

| QSPI | Content |
|---|---|
| `0x000000-0x03FFFF` | Boot selector: the program record Behringer's bootloader starts (`../selector`). Holding X/MOD at power-on enters ROM DFU. Holding SAVE starts Behringer's app (without its factory waves) if Romulus was installed with the V1.06 program file, otherwise ROM DFU. |
| `0x040000-0x17FFFF` | Bank header, zone table, sample data segment A |
| `0x180000-0x1B0FFF` | Romulus firmware slot (the same slot as Metamorph's, so MIDI firmware updates work) |
| `0x1B1000-0x1BEFFF` | Sample data segment B |
| `0x1BF000-0x1FEFFF` | 32 patch slots, two copies each |

A 2 MB General MIDI SoundFont (for example E-mu's 2MBGMGS.SF2) fills it:
all 128 bank 0 programs, 819 zones and 323 samples, 1,315,858 bytes of
16-bit 44.1 kHz audio, with 8 KB free. For a SoundFont that doesn't fit,
halve the sample rates (the flasher's checkbox, or `sf2bank.py --decimate`).

QSPI writes stop the memory-mapped reads, so the models are silent while a
patch is saved (about 0.4 s) or a firmware update writes (`flashguard.h`).

## Install

Use the flasher (`../docs`, section 2, Romulus). It builds the sample bank
from your SoundFont in the browser. Behringer's V1.06 program file is
optional: with it, holding SAVE at power-on still starts Behringer's
firmware. Installing erases the whole external flash (Metamorph, its
patches and samples). Later firmware updates go over USB MIDI (section 1)
and keep the bank and patches; a new SoundFont needs Install again.

## Build

```
python devkit/build.py romulus/firmware                 # -> romulus/firmware/build/app.bin
python romulus/tools/sf2bank.py my.sf2 -o bank.bin      # the same bank the flasher builds
```

Send your build with the flasher's "Use my own build". The USB device and
the HELLO reply identify as "VICTOR METAMORPH" with a version starting with
`R`, which is how the flasher tells Romulus from Metamorph.
