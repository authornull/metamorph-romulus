# Victor Metamorph — models

All 41 synthesis models in browse order (MODEL page: DATA steps through them;
hold SAVE + turn DATA to jump between groups). Control names are as shown on
screen. Source: **Native** = written for this firmware; **Plaits** = Mutable
Instruments Plaits engines; **Palette** = Plaits-format ports of Braids
oscillators (both MIT licensed).

| # | Model | Group | Source | What it is | TIMBRE | COLOR | X | Y |
|---|---|---|---|---|---|---|---|---|
| 1 | VECTOR | Wavetable | Native | Prophet VS-style vector mix of four factory wave families | SCAN | TONE | VECTOR X | VECTOR Y |
| 2 | SCAN | Wavetable | Native | Scans through the members of wave families, with a detuned voice and sub | SPREAD | TONE | POSITION | SUB |
| 3 | WAVETABLE | Wavetable | Plaits | 2-D wavetable banks | WAVE X | WAVE Y | BANK | AUX MIX |
| 4 | WAVE TERRAIN | Wavetable | Plaits | An orbit over a 2-D terrain surface | RADIUS | OFFSET | TERRAIN | AUX MIX |
| 5 | WAVE MORPH | Wavetable | Palette | Morphing waveshapes with fuzz and tone | SHAPE | FUZZ | TONE | DRIVE |
| 6 | ANALOG | Analog | Native | Saw → square → pulse, second oscillator, sub, resonant low-pass | DETUNE | CUTOFF | SHAPE | SUB |
| 7 | VIRTUAL ANALOG | Analog | Plaits | Two detuned VA oscillators, saw and square | DETUNE | SAW | SQUARE | AUX MIX |
| 8 | SUPERSAW | Analog | Native | Seven-saw JP-8000-style stack with stereo spread and sub | DETUNE | MIX | SPREAD | SUB |
| 9 | SAW SQUARE | Analog | Palette | Saw and square blended, with phase offset | SHAPE | BLEND | PHASE | SQ LEVEL |
| 10 | NOTCHED SAW | Analog | Native | A saw with a wide notch (after Braids' CSAW, much wider ranges), bend and tilt | WIDTH | DEPTH | BEND | TILT |
| 11 | SUB OSC | Analog | Palette | Pulse with a variable sub-oscillator | WIDTH | SUB | WAVE | SUB WIDTH |
| 12 | DUAL SYNC | Analog | Palette | Two hard-synced oscillators | INTERVAL | BALANCE | SHAPE | RESET |
| 13 | FM | FM / phase | Native | 2-op FM, the carrier a factory wave, with feedback | INDEX | RATIO | FEEDBACK | WAVE |
| 14 | TWO OP FM | FM / phase | Plaits | Plaits 2-op FM with feedback | RATIO | FEEDBACK | INDEX | AUX MIX |
| 15 | RAW FM | FM / phase | Palette | Harsh, unfiltered FM with several modes | INDEX | RATIO | MODE | FEEDBACK |
| 16 | PHASE DISTORT | FM / phase | Plaits | Casio CZ-style phase distortion | RATIO | SHAPE | AMOUNT | AUX MIX |
| 17 | PHASE WEAVE | FM / phase | Palette | Interleaved phase patterns with cancellation | SPREAD | CANCEL | PATTERN | ROTATE |
| 18 | RING MOD | FM / phase | Palette | A carrier ring-modulated by two modulators | MOD 1 | MOD 2 | DEPTH | DRIVE |
| 19 | FOLD | Shaping | Native | Sine/triangle wavefolder with bias and warp | FOLD | BIAS | SINE/TRI | WARP |
| 20 | WAVEFOLDER | Shaping | Palette | Braids-style folder with symmetry and drive | FOLD | BLEND | SYMMETRY | DRIVE |
| 21 | COMPLEX OSC | Shaping | Native | Buchla 259-style: modulator → through-zero FM carrier → wavefolder | FOLD | FM INDEX | MOD RATIO | AM |
| 22 | TOY OSC | Shaping | Palette | Lo-fi, bit-mangled toy-keyboard tones | TRACK | MANGLE | CLOCK | BIAS |
| 23 | HARMONICS | Additive | Palette | Additive partials around a peak | PEAK | COLOR | SPREAD | WIDTH |
| 24 | HARMONIC OSC | Additive | Plaits | Plaits additive: a spectral centroid with slope and bumps | CENTROID | SLOPE | BUMPS | AUX MIX |
| 25 | SWARM | Additive | Plaits | A swarm of 8 drifting saws/sines | SPREAD | SIZE | DENSITY | AUX MIX |
| 26 | PHASE FLOCK | Additive | Palette | A cluster of coupled oscillators | SPREAD | CLUSTER | COUPLE | TEMP |
| 27 | VOWEL | Vocal | Palette | Vowel formants with grain texture | SPREAD | SHIFT | VOWEL | GRAIN |
| 28 | VOSIM | Vocal | Palette | VOSIM pulse-train formant synthesis | FORMANT 1 | FORMANT 2 | ATTACK | BALANCE |
| 29 | CHOIR | Vocal | Native | A detuned voice ensemble with vowels and air | SPREAD | AIR | VOWEL | SMEAR |
| 30 | GRAIN FORMANT | Vocal | Plaits | Plaits grain formant oscillator | RATIO | SHAPE | FORMANT | AUX MIX |
| 31 | PULSAR | Vocal | Palette | Pulsar synthesis: windowed formant pulses | FORMANT | CLUSTER | DUTY | SKEW |
| 32 | GRAIN CLOUD | Granular | Palette | Granular cloud with a true stereo AUX | GRAIN | SCATTER | SHAPE | DENSITY |
| 33 | GLISSON | Granular | Palette | Gliding grains (glissons) | SCATTER | GLIDE | GRAINS | DURATION |
| 34 | PARTICLE BURST | Granular | Palette | Bursts of pitched particles forming chords | CHORD | JITTER | DENSITY | DECAY |
| 35 | PARTICLES | Granular | Plaits | Dust filtered through resonators | SPREAD | RESONANCE | DENSITY | AUX MIX |
| 36 | FILTER NOISE | Granular | Plaits | Resonant filtered noise | FILTER | RESONANCE | RATE | AUX MIX |
| 37 | STRING | Physical | Native | Karplus–Strong string; plucked on the gate, or bowed | BRIGHTNESS | DECAY | PLUCK | BOW |
| 38 | PLUCKED | Physical | Palette | Plucked chords with stretch and damping | CHORD | STRETCH | DAMPING | WIDTH |
| 39 | REED PIPE | Physical | Palette | Blown reed / pipe model | BREATH | STIFFNESS | PICKUP | BRIGHT |
| 40 | TWIN GUIDE | Physical | Native | Mysteron-inspired dual waveguide, glitchy and generative | GENERATION | MUTATE | TYPE | BOW / COUPLE |
| 41 | LA | LA | Native | D-50-style linear arithmetic: PCM attack plus synth body, 11 tones | BRIGHT | ATTACK | VIBRATO | CHORUS / RING |

Notes:

- **AUX MIX** (Y on the stock Plaits engines) crossfades the main channel from
  OUT to AUX; the right channel (STR R) is always pure AUX. See SYSTEM → OUTPUT
  in `ARCHITECTURE.md` (Stereo).
- **#** is the browse order, not the model number stored in patches.
- **LA** plays PCM samples from your own D-50 ROM dumps, added by the flasher;
  without them it has only its synthesized partials.
