# Writing a synthesis model

This guide is for adding a model (CHOIR, Braids or Plaits engines, …) to
the macro firmware. Read `ARCHITECTURE.md` first for the overall design.

## Interface (`synth/model.h`)

A model is a `model_desc`:

```c
typedef struct {
    const char *name;                                   /* shown on screen, <= 10 chars */
    void (*reset)(void);                                /* called at silence before first use */
    void (*render)(const model_frame *f, float *out, unsigned frames);
    const char *names[4];       /* on-screen names of TIMBRE, COLOR, X, Y */
    const char *wave_names[4];  /* names for WAVE A-D, or 0 = this model ignores that wave */
} model_desc;
```

`render` runs **inside the audio DMA interrupt**, once per block of 64
frames (0.48 ms at 134.375 kHz). It writes `frames` samples of mono output
in the range −1…1. The engine then applies LEVEL and fades. `model_frame`
gives, per block:

| Field | Meaning |
|---|---|
| `freq_hz`, `sample_rate` | Pitch after tuning and modulation; the sample rate is 134375 Hz (do not hard-code it) |
| `timbre`, `color` | 0…1 |
| `x`, `y` | −1…1 (joystick-driven by default) |
| `gate_rising` | A gate rising edge this block (excitation events, e.g. STRING pluck) |
| `table_lo/hi[4]`, `blend[4]` | VECTOR: the two family members around TIMBRE per source |
| `ratio[4]` (appended) | VECTOR: each wave's tuning (WAVE A-D COARSE / FINE) as a frequency ratio; 1 for other models, and 0 from older callers means 1 |
| `seq[]`, `seq_count` | Every member of the families selected by WAVE A–D, in order (SCAN; FM uses `seq[0]`) |

Band-limited wave tables are `WAVE_LEN + 1` floats (one cycle plus a
wrap-around sample) built by the engine for the current pitch. Never read
the QSPI flash from a model.

## Adding a model

1. Write `synth/<name>.c` with static state, `reset` and `render`, and
   export `const model_desc model_<name>`.
2. Register it in `synth/models.c` (`models[]`) and `synth/model.h`
   (`extern`, `MODEL_COUNT`).
3. Add its label to `model_labels` in `params.c` and raise `P_MODEL`'s
   `max`. Patches store the model number as a value, so append new models
   at the end; never reorder.
4. Optionally add an icon in `ui/page_play.c` (`model_icons`, 9×7).
5. Build (`python devkit/build.py metamorph/firmware`) and send it with the
   flasher's "Use my own build". The MODEL page title shows
   `CPU now/peak %` for benchmarking.

## Rules

- **No dynamic allocation, no blocking, no libm.** Use `mathx.h`
  (`exp2f_fast`, `log2f_fast`, `sin2pi`, `clampf`, …). There is no C
  library; `memset`/`memcpy` are provided.
- **CPU:** the whole engine has 2977 cycles per sample. With the heaviest
  current models the measured peak is 24%. Keep a new model's peak well
  under 50%, and measure on the hardware.
- **Anti-aliasing at 134 kHz:** use band-limited steps (polyBLEP, see
  `analog.c`), the engine's band-limited tables, or reduce brightness,
  index or fold depth with pitch (see `fm.c`, `fold.c`). The Nyquist
  frequency is 67 kHz, so moderate aliasing above 20 kHz is often inaudible,
  but intermodulation is not.
- **State reset:** `reset()` must leave the model silent-safe (no NaN, no
  stale delay lines); it is called at zero gain on model change and patch
  load.
- **Excitation vs amplitude:** excitation events come from `gate_rising`;
  output amplitude is shaped by LEVEL routes (e.g. ENV → LEVEL), not by
  the model.
- **Data tables:** large constant tables live in the image (RAM). The
  image limit is about 250 KiB (`dev.ld`). Larger engines will need data
  in QSPI (see "Braids and Plaits" below).
- **Licensing:** if code is adapted from another project, keep its
  licence notice in the file and record it in `../README.md`.

## Plaits Palette overlays

The model library uses external QSPI at 0x1c0000 and up. Each engine is
loaded into a reusable RAM area when selected. The loader verifies a CRC and
stays silent on a missing or corrupt package. Packages
are built by `../overlays/build.py` from the upstream sources
(`tools/fetch_third_party.py`); slots are listed in `tools/build_release.py`.
The original source notices are preserved in those sources.

Plaits engines run at 48 kHz and are converted to the Victor audio rate.
The Palette Braids ports run at the rate for which their Plaits renderer was
written (some internally oversample to reproduce Braids). Pitch-related
parameters that originally used joystick X are swapped with TIMBRE. In
PLUCKED, STRETCH is also swapped from Y to COLOR. Other parameters retain
their original mappings; the labels below describe the actual controls.

| Model | TIMBRE | COLOR | X | Y |
|---|---|---|---|---|
| VIRTUAL ANALOG | DETUNE | SAW | SQUARE | AUX MIX |
| NOTCHED SAW | WIDTH | DEPTH | BEND | TILT |
| VOSIM | FORMANT 1 | FORMANT 2 | ATTACK | BALANCE |
| VOWEL | SPREAD | SHIFT | VOWEL | GRAIN |
| GLISSON | SCATTER | GLIDE | GRAINS | DURATION |
| RAW FM | INDEX | RATIO | MODE | FEEDBACK |
| RING MOD | MOD 1 | MOD 2 | DEPTH | DRIVE |
| TOY OSC | TRACK | MANGLE | CLOCK | BIAS |
| SAW SQUARE | SHAPE | BLEND | PHASE | SQ LEVEL |
| DUAL SYNC | INTERVAL | BALANCE | SHAPE | RESET |
| WAVEFOLDER | FOLD | BLEND | SYMMETRY | DRIVE |
| SUB OSC | WIDTH | SUB | WAVE | SUB WIDTH |
| PHASE WEAVE | SPREAD | CANCEL | PATTERN | ROTATE |
| PULSAR | FORMANT | CLUSTER | DUTY | SKEW |
| HARMONICS | PEAK | COLOR | SPREAD | WIDTH |
| WAVE MORPH | SHAPE | FUZZ | TONE | DRIVE |
| GRAIN CLOUD | GRAIN | SCATTER | SHAPE | DENSITY |
| PARTICLE BURST | CHORD | JITTER | DENSITY | DECAY |
| PHASE FLOCK | SPREAD | CLUSTER | COUPLE | TEMP |
| REED PIPE | BREATH | STIFFNESS | PICKUP | BRIGHT |
| PLUCKED | CHORD | STRETCH | DAMPING | WIDTH |
| TWO OP FM | RATIO | FEEDBACK | INDEX | AUX MIX |
| GRAIN FORMANT | RATIO | SHAPE | FORMANT | AUX MIX |
| HARMONIC OSC | CENTROID | SLOPE | BUMPS | AUX MIX |
| SWARM | SPREAD | SIZE | DENSITY | AUX MIX |
| FILTER NOISE | FILTER | RESONANCE | RATE | AUX MIX |
| PARTICLES | SPREAD | RESONANCE | DENSITY | AUX MIX |
| WAVETABLE | WAVE X | WAVE Y | BANK | AUX MIX |
| PHASE DISTORT | RATIO | SHAPE | AMOUNT | AUX MIX |
| WAVE TERRAIN | RADIUS | OFFSET | TERRAIN | AUX MIX |

The first five overlays have been auditioned on the Victor. Other overlays
are emulator-tested and need on-device listening and CPU measurements. The
upstream Palette offers additional models that have not been ported yet.
WAVETABLE, PHASE DISTORT, and WAVE TERRAIN replace the three Plaits drum
models at model indices 34–36. User patches that referred to those drum models
will select the corresponding replacement instead. The existing TWO OP FM
and HARMONIC OSC models are the original Plaits FM and additive engines.

## CHOIR (first listening test)

Goal: a rich, Orchestron/Mellotron-style choir (Kraftwerk, "Trans-Europe
Express"). The current synthetic model uses:

- several detuned glottal-pulse voices with individual slow pitch drift;
- one shared bank of vowel formant filters (TIMBRE morphs OO→OH→AH→EH→EE);
- breath noise;
- a wobbly BBD-style chorus for the "optical disc" smear.

Controls: TIMBRE = VOWEL, COLOR = AIR, X = SPREAD, Y = SMEAR.
Its ensemble delay is in SRAM1 and explicitly cleared on reset.

