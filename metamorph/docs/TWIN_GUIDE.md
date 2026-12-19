# TWIN GUIDE: dual waveguide model

Model 38 (`synth/twin.c`). Two waveguide strings that are struck, bowed,
fed back and coupled, aiming at the glitchy, organic struck/plucked/bowed
resonator sound of dual-waveguide modules such as the Make Noise Mysteron.
It is an original design using the published techniques below. It is not
a copy of that module's code (which is not public), name or panel.

## Controls

| Control | Name | Behaviour |
|---|---|---|
| Gate rising edge | strike | Strikes the next guide; the two guides alternate. A guide keeps the pitch it was struck at; pitch changes move only the most recently struck guide, so overlapping notes ring on as a duo. |
| TIMBRE | GENERATION | Loop gain. 0: inverted and very short (clanky, an octave down). 50%: natural ring. 100%: regenerative, grows into self-oscillation (soft-clipped), like a bowed sustain. |
| COLOR | MUTATE | The strike burst, from filtered noise (0) to a factory wave (100%). The wave burst lasts 1–4 string periods as MUTATE rises, which moves both timbre and perceived pitch. It also darkens the loop slightly. |
| X | TYPE | Which wave strikes: scans every member of the WAVE A–D families (shown as EXCITE A–D on the MODEL page). |
| Y | BOW / COUPLE | Down: bowing at 1/8 of the string; the amount sets bow speed and pressure. Up: each guide's output feeds the other's loop. |
| WAVE A–D | EXCITE A–D | The wave families TYPE scans. |
| AUX output | | Guide 2 alone. X OUT = AUDIO MAIN with Y OUT = AUDIO AUX gives the duo spread. |

It makes no sound until it is struck (a gate) or bowed. With GENERATION
high, one strike is enough to keep it going.

## Design

Each guide is a string split at the bow point into a neck segment (1/8)
and a bridge segment (7/8). Waves reflect inverted at a rigid nut and at
the bridge. The bridge path holds the loop low-pass (loss), the GENERATION
gain, a DC blocker and a soft clipper. Strikes, the bow and coupling inject
velocity at the bow point. The bow is a friction junction: the injected
velocity is the difference between bow and string velocity times the bow
table (STK's `(|dv·slope| + 0.75)^-4`, clipped to 1).

**Lo-fi core (0.1.3).** A Mod Wiggler post attributed to the reference module's designers says it runs at about 44 kHz with 16-bit samples, with pitch set by buffer length. TWIN GUIDE now does the same:
- The strings run at about 44.8 kHz (every third sample on the module, held between).
- They store 16-bit samples, truncated downwards.
- Lengths are whole samples, so pitch gets coarse and jumpy up high.
- Above 80% GENERATION the loop wraps around on overflow instead of clipping.
- Every strike varies its burst length (±30%), noise colour and wave start point.
- The string buffers dropped to 10 KB.

Glitch sources, all deliberate:
- Segment lengths are whole samples, and they change abruptly when the
  pitch moves while a guide rings.
- Regeneration above unity is caught by a soft clipper, so the loop
  saturates rather than decays.
- Inverted feedback below 25% gives clank and octave drops.
- Wave strikes are longer than one period.
- Coupling plus regeneration makes the two loops pull on each other.

The in-loop DC blocker was needed. Without it, regeneration with coupling
or the bow drove the loops to a constant level and they locked silent.

Cost: two guides × (two delay reads, a one-pole filter, a DC blocker, a
cubic clip), plus the bow table when bowing. The buffers are 10 KB in
`.bss` (16-bit, at the loop rate). CPU on the module has not been measured yet; check it on the
MODEL page.

## Research notes

- **The reference module** ([Mysteron manual](https://www.makenoisemusic.com/wp-content/uploads/2024/03/MysteronManual.pdf); designed by Tony Rolando):
  - It is a voltage-controlled dual digital waveguide that only sounds when excited.
  - An excitation injects a burst of noise and other waveforms.
  - Its GENERATION control runs from degenerative to regenerative feedback (self-oscillation at full).
  - Its mutation section blends noise with scanned wavetables, changing timbre *and* pitch.
  - A gate input switches between a bowed attack and cross-coupled feedback between the two guides.
  - Pitch changes apply to the most recently excited guide, which gives duophonic, sample-and-hold-like behaviour.
  - The manual credits Ron Berry, Julius O. Smith, Karplus & Strong, and Jaffe as inspiration.
  - Its users describe it as "one enormous, eternally exploding glitch in Karplus-Strong form" ([Mod Wiggler thread](https://www.modwiggler.com/forum/viewtopic.php?t=200081)).
- **Karplus–Strong and the Jaffe & Smith extensions** (Computer Music Journal 7(2), 1983) ([CCRMA notes](https://ccrma.stanford.edu/~jos/pasp/Karplus_Strong_Algorithms.html)): a delay line with lossy feedback, plus tuning, decay-stretching, and dynamics filters.
- **Bowed strings** ([J. O. Smith, CCRMA](https://ccrma.stanford.edu/~jos/BowedStrings/BowedStrings.pdf); the [bow–string junction](https://ccrma.stanford.edu/~jos/pasp05/Bow_String_Scattering_Junction.html)):
  - The string is split at the bow, and the junction is a memoryless table of the friction curve. STK's `Bowed.cpp` is a real-time version of this.
  - Elasto-plastic friction (Serafin, Avanzini, Rocchesso, SMAC 2003) adds hysteresis that a table cannot.
- **Coupled strings** ([CCRMA, coupled strings](https://ccrma.stanford.edu/~jos/pasp05/Coupled_Strings.html)): real sympathetic coupling needs signal flowing from each string into the others, not just summed detuned strings. A bridge junction is the usual coupling point.
- **Ron Berry** ([Sound On Sound](https://www.soundonsound.com/people/ron-berry-acoustic-modelling-analogue-modular-synth)): acoustic modelling on analogue modulars, built from delay lines fed with pulsed noise. This is the root of the "excite a delay with bursts" approach.
- **Mutable Instruments Rings / Elements**: a string as a comb filter with filtering, dispersion and nonlinearity in the loop. The source for those is in Plaits (`plaits/dsp/physical_modelling/` in github.com/pichenettes/eurorack).

## Possible next steps

- Fractional (allpass) tuning as an option, for clean melodic use; the glitchy whole-sample default would stay.
- A dispersion allpass in the loop for stiffer, bell-like tones.
- Elasto-plastic friction for a more realistic bow, if CPU allows.
- A bridge junction coupling for true sympathetic resonance in place of output cross-feed.
- Factory presets (PATCH page) showing the main ranges.
