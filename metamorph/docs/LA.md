# LA model

Model 39 (`synth/la.c`), group LA / PCM. Linear Arithmetic synthesis in the
manner of the Roland D-5 / D-10 / D-50 family. It's an independent
implementation of the published structure, not Roland code.

## Structure

- **Tone:** a tone has 4 partials in 2 pairs.
- **Partials:** each partial is one of:
  - **PCM:** a one-shot attack or a loop, from the module's sample area;
  - **synth:** a band-limited saw or pulse into a resonant low-pass TVF (a stable topology-preserving SVF), with a filter envelope and half key-follow.
- **Envelopes:** every partial has its own amplitude envelope (TVA: attack, decay, sustain, release) and a pitch offset (octaves and cents).
- **Gate:** all partials start together on the gate. The classic sound is a short PCM attack layered over a looped or synthesized body, each partial shaped by its own envelope.
- **Structures:** each pair is combined by its structure: MIX, RING (the partials multiplied), or P1 + RING.

| Control | Name | Effect |
|---|---|---|
| WAVE A | TONE | built-in tone (list below) |
| TIMBRE | BRIGHT | TVF cutoff of synth partials, tone of PCM partials |
| COLOR | ATTACK | level of the one-shot (attack) partials, 0 to 2× (50% = as designed) |
| X | DETUNE | spread between partials; pulse width |
| Y | RING | up: each pair toward ring modulation; down: more filter envelope |
| AUX | | pair 2 alone |

Tones:
- STRINGS
- SOLO CELLO
- CONTRABASS
- PIZZICATO
- AAH CHOIR
- OOH CHOIR
- MALE CHOIR
- BREATH PAD
- STRING CHOIR
- RING BELLS

They're defined as data in `la.c`, one row of four partial settings each. The FX page's chorus and reverb complete the sound.

## Samples (personal use)

No sample data is in this repository.

- **Writing:** the flasher (`buildLaBank` in `docs/images.js`) extracts the selected sounds from dumps of your own D-50 PCM ROMs (IC30 and IC29, checked by CRC) and puts them in the module's sample area during Install. That area is QSPI 0x1B1000..0x1BFFFF, above the largest firmware image.
- **Format:**
  - the area starts with a version-2 flasher header naming its target;
  - samples are 12-bit sign plus log magnitude at 32 kHz;
  - a table gives each sound's name, length, loop flag and root pitch.
- **At boot:** `la_samples.c` checks the area's CRC and decodes it to 16-bit linear in SRAM1.
- **Browser:** the editor reads the area from the module (READ FLASH) for the browser engine.

Without samples, the PCM partials are silent and the synth partials still play.

Decoding, verified against the dumps:
- chip A then chip B, 16-bit big-endian words;
- data bits in the LA32 order documented by the Munt MT-32 emulator;
- bit 15 is the sign; bits 0–14 are the log2 magnitude, 4096 per octave.

The sample table comes from a published D-50 extractor. The loops' root pitches were measured by autocorrelation; each loop is a whole number of cycles in 2,048 samples.
