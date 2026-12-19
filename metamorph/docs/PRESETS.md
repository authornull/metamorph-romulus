# Factory starting sounds

Slots 01–50 contain built-in sounds. Slots 51–64 are left empty for your
patches.

Since 0.4.1 every built-in sound has a gate-triggered amplitude envelope
(ENV 1 → LEVEL, shaped per sound: pad, swell, keys, pluck, bass, lead, bell
or organ), an optional filter with ENV 2 on the cutoff (50 % key tracking),
chorus and a reverb voicing chosen per sound, a delay where it suits the
sound (leads, plucks, keys, bells, glitchy and granular voices; pads and
basses stay dry), a slow LFO drift on pads, and
X / Y OUT set to STR L / STR R. With no cable in GATE IN (SYSTEM → LEVEL ENV = AUTO) it plays
continuously at its level, for an external VCA. If a slot already contains a user save, that save appears instead of
the built-in sound. The bank itself is part of the firmware image and never
writes to patch flash. Saving to any slot writes a normal user patch there.

These are original starting points inspired by familiar synthesizer sounds
and the model descriptions in the [Braids manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/braids/manual/)
and [Plaits manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/plaits/manual/),
not transcriptions of specific commercial presets. The patch names describe
intent; the sounds still need listening and adjustment on the Victor.

| Slot | Name | Model |
|---:|---|---|
| 01 | VECTOR PAD | VECTOR |
| 02 | WAVE SWEEP | SCAN |
| 03 | SOFT ANALOG | ANALOG |
| 04 | WEST COAST | FOLD |
| 05 | GLASS FM | FM |
| 06 | PLUCK STRING | STRING |
| 07 | TAPE CHOIR | CHOIR |
| 08 | CLASSIC VA | VIRTUAL ANALOG |
| 09 | CS80 SAW | NOTCHED SAW |
| 10 | FORMANT | VOSIM |
| 11 | SOFT VOWEL | VOWEL |
| 12 | SOFT GRAINS | GLISSON |
| 13 | FM BELL | RAW FM |
| 14 | RING TONE | RING MOD |
| 15 | LOFI KEYS | TOY OSC |
| 16 | SAW SQUARE | SAW SQUARE |
| 17 | SOFT SYNC | DUAL SYNC |
| 18 | FOLD SINE | WAVEFOLDER |
| 19 | SUB BASS | SUB OSC |
| 20 | PHASE PAD | PHASE WEAVE |
| 21 | PULSE FORM | PULSAR |
| 22 | HARM ORGAN | HARMONICS |
| 23 | MORPH TONE | WAVE MORPH |
| 24 | GRAIN CLOUD | GRAIN CLOUD |
| 25 | PARTICLE | PARTICLE BURST |
| 26 | PHASE CHOIR | PHASE FLOCK |
| 27 | REED PIPE | REED PIPE |
| 28 | PLUCKED | PLUCKED |
| 29 | EP FM TONE | TWO OP FM |
| 30 | GRAIN VOICE | GRAIN FORMANT |
| 31 | HARMONIC | HARMONIC OSC |
| 32 | STRING ENS | SWARM |
| 33 | SOFT NOISE | FILTER NOISE |
| 34 | PARTICLES | PARTICLES |
| 35 | WAVE TABLE | WAVETABLE |
| 36 | PHASE TONE | PHASE DISTORT |
| 37 | TERRAIN | WAVE TERRAIN |
| 38 | OHH CHOIR | CHOIR |
| 39 | AHH CHOIR | CHOIR |
| 40 | CHAMBER VOX | CHOIR |
| 41 | WARM BASS | ANALOG |
| 42 | BRIGHT LEAD | VIRTUAL ANALOG |
| 43 | PULSE BASS | SUB OSC |
| 44 | DIGITAL BELL | TWO OP FM |
| 45 | GLASS ORGAN | HARMONIC OSC |
| 46 | MELLOW PLUCK | PLUCKED |
| 47 | BOWED STRING | STRING |
| 48 | MELLOW VEC | VECTOR |
| 49 | HYPER SAW | SUPERSAW |
| 50 | COMPLEX LPG | COMPLEX OSC |

The former drum starting sounds in slots 35–37 now use the replacement models.
Any user-saved patch takes precedence, but user patches referencing the former
drum model IDs will also select the replacement models.

Joystick and X/Y CV remain assigned to the model's X/Y controls. For models
whose pitch-related joystick control moved to TIMBRE, the FM knob has the full
TIMBRE range; on other factory presets its TIMBRE adjustment is restrained.
The FM input remains a TIMBRE modulation source. Built-in automatic LFO and
envelope routes are off. Trigger the plucked sounds with GATE IN or the
joystick press. Depending on the model and connected gate, other
sounds may sustain continuously. All 30 overlay presets rendered finite,
nonzero audio in the ARM emulator with a gate; this is not a listening test.
