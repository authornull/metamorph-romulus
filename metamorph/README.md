# Metamorph

A macro-oscillator firmware for the Behringer Victor: 41 synthesis models,
a modulation matrix, four LFOs and envelopes with motion recording, a
step sequencer and arpeggiator, a filter, chorus, reverb and dynamics, and
64 patch slots. The user manual is in `../docs/manual`.

Its 126 single-cycle waves (VECTOR, SCAN and the other wave models) are a
bank built from the AKWF library (CC0, `waves/`), laid out like the
Victor's factory waves. Installing needs no Behringer files; with
Behringer's V1.06 program file, the flasher also keeps Behringer's firmware
on the module (hold SAVE at power-on).

The LA model can play PCM attacks from your own Roland D-50 PCM ROM dumps;
the flasher adds them if you choose the two files. Without them, LA plays
its synthesized partials only.

## Layout

| Path | Content |
|---|---|
| `firmware/` | The firmware (C). `main.c` starts it; `engine.c` is the audio path; `synth/` holds the models; `ui/` the panel |
| `overlays/` | Builds the add-on models (Plaits, Braids and Palette engines) as packages loaded from flash |
| `editor/` | Builds the browser editor's engine: the firmware's C code as WebAssembly |
| `waves/` | The wave bank (AKWF, CC0), its slot names and how it was built |
| `tools/` | Font converter and the Plaits wave-bank compressor |
| `docs/` | `ARCHITECTURE.md` (structure and controls), `MODELS.md` (adding models), `PROTOCOL.md` (USB MIDI), `PRESETS.md`, `UI_STYLE.md`, `LA.md`, `TWIN_GUIDE.md`, `MODEL_LIST.md` |

## Build

From the repository root, with `arm-none-eabi-gcc` on PATH (or
`ARM_GCC_BIN` set to its `bin` directory):

```
python devkit/build.py metamorph/firmware         # -> metamorph/firmware/build/app.bin
```

Send it with the flasher's "Use my own build" (section 1). Raise
`VICTOR_CFW_VERSION` in `firmware/version.h` for every build you install.

The model packages and the editor engine need the upstream sources:

```
python tools/fetch_third_party.py                 # Mutable Instruments eurorack + Palette, pinned
python metamorph/overlays/build.py stock_fm       # one package -> metamorph/overlays/build/stock_fm.pkg
python metamorph/editor/build.py                  # -> docs/victor_engine.js (needs Zig)
python metamorph/editor/build_overlays.py         # -> docs/victor_overlays.js (needs Zig)
```

`tools/build_release.py` builds everything the flasher serves.
