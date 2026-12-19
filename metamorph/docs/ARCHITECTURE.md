# Victor macro oscillator: architecture

This document describes the firmware's structure and control scheme. It
runs from RAM, copied from external flash at power-on by the boot selector
(see `../../README.md`). Hardware facts are in `../../devkit/README.md`. To
add synthesis models, see `MODELS.md`.

## Hardware it builds on

| Resource | Use |
|---|---|
| 400 MHz Cortex-M7 (8 MHz HSE, stock clock tree), I and D caches, DTCM 128 KiB | DSP in the audio interrupt |
| I2S DAC: only the first word reaches MIX OUT; 134.375 kHz; DMA double buffer of 64-frame blocks | Mono audio out (SYSTEM > OUTPUT) |
| DAC1 ch1/ch2 → X OUT / Y OUT, 12-bit, audio-capable in standalone tests | Patch-selectable control signals, updated at audio block rate |
| ADC1 scan by DMA: joystick X/Y (inverted), V/OCT knob, FM knob, X/Y/FM/GATE jacks; ADC2: V/OCT jack | Controls and CV |
| HC4051 via ADC3: X, Y, GATE jack-detect (positions 6, 5, 3) | X/Y IN read 0 when unplugged; GATE IN ignored when unplugged |
| SPI2 128×64 OLED (SH1106-type) | UI |
| Buttons X/MOD, Y/MOD, FREQ, SAVE, joystick press; endless DATA encoder (no push) | Navigation; joystick press = manual gate |
| SPI4 shift register: 6 red/green page LEDs, 4 button LEDs | Page and activity feedback |
| QSPI W25Q16: factory waves at 0x40808 (copied to RAM at boot); writes allowed only 0x100000–0x1FEFFF | Patches 0x100000–0x17FFFF; firmware image 0x180000 |
| 24C256 EEPROM | Stock data preserved; guarded pages hold V/OCT calibration |

## Modules

| Module | Responsibility | Runs in |
|---|---|---|
| `../devkit/drivers/` | Clocks, audio DMA, ADC/DAC, display, LEDs, EEPROM, QSPI (read and guarded write) | — |
| `waves.c` | Factory waves (RAM copy), names and families from the module's own flash, brightness ordering, band-limited table builder | Boot / main loop |
| `params.c` | Parameter registry: stable IDs, name, unit, range, default, curve, smoothing, can-modulate | Shared |
| `mod.c` | 4 LFOs, 4 envelopes (including MOTION playback), 16-route matrix, loop prevention, generator ordering | Audio (per block) |
| `synth/` | Seven native models and on-demand overlays (`MODELS.md`) | Audio |
| `engine.c` | Per block: inputs, gate, modulation, smoothing, pitch, model, level, crossfades, X/Y OUT, scope, motion capture, band-limited table cache | Audio interrupt (+ `engine_service` in the main loop) |
| `patch.c` | Patch format v2 (CRC-32, sequence numbers, two copies per slot), QSPI storage | Main loop |
| `presets.c` | Built-in patch definitions; used when no saved patch occupies the slot | Main loop |
| `calibration.c` | Two-point V/OCT calibration and protected EEPROM records | Main loop |
| `outputs.c` | X/Y control-output source selection and DAC scaling | Audio interrupt |
| `controls.c` | Buttons (short/long/chord), encoder with acceleration | Main loop |
| `ui/` | Graphics, PixelFonts, formatting, pages, MOD grid, menus, motion recorder, LEDs | Main loop (50 Hz) |

Data flow: base values (edited by the UI or a patch load) → the engine
reads them once per block → adds the modulation sum per destination →
smoothing → model. The UI never writes modulated values, and modulation
never writes base values.

Concurrency: the UI writes base values as single 32-bit stores. Route
edits, motion recordings and patch loads go through one-slot mailboxes
(`engine_set_route`, `engine_set_motion`, `engine_load_sound`), applied at a
block boundary. Patch loads and model changes fade out over about 5 ms,
swap and reset at silence, then fade back in.

## Shared model controls

Every model reads the same four macro controls, so routes carry across
models; each model names them on screen (`model_param_name`):

| Model | TIMBRE | COLOR | X | Y | Waves used |
|---|---|---|---|---|---|
| VECTOR | SCAN (position within each family) | TONE | VECTOR X | VECTOR Y | WAVE A–D (A west, B north, C east, D south) |
| SCAN | SPREAD | TONE | POSITION through SEQ 1→4 | SUB | SEQ 1–4 |
| ANALOG | DETUNE | CUTOFF | SHAPE | SUB | — |
| FOLD | FOLD | BIAS | SINE/TRI | WARP | — |
| FM | INDEX | RATIO | FEEDBACK | WAVE | CARRIER |
| STRING | BRIGHTNESS | DECAY | PLUCK | BOW | — |
| CHOIR | SPREAD | AIR | VOWEL | SMEAR | — |

The waves are grouped into families by name, such as ARCH 1–9,
and ordered by their strongest partial above the fundamental, then by
spectral centroid. WAVE A–D select a family; patches store the stock wave
number.

## Modulation

Sources: JOY X, JOY Y, X IN, Y IN, FM IN, FM KNOB, GATE (GATE IN or the
joystick press), LFO 1–4, ENV 1–4. V/OCT knob and jack are fixed pitch
controls. Defaults: joystick and X/Y IN → X/Y; FM knob and FM IN → TIMBRE;
LFO 1 → X (small); ENV 1 → COLOR.

For models whose original joystick X controls pitch, detuning, frequency
ratio, chord or pitch spread, TIMBRE and X are swapped before rendering and
their labels follow the controls. PLUCKED also swaps COLOR and Y to move its
pitch-affecting STRETCH off the joystick. See `MODELS.md` for the mappings.
The physical FM knob normally reaches TIMBRE through the modulation matrix;
individual patches can change that routing. Built-in presets for affected
models assign its full travel to TIMBRE. Existing saved patches retain their
stored routes and parameter positions, so they may sound different with the
new mapping and may need their FM-knob route adjusted.

LFO shapes: sine, triangle, saw, ramp, pulse, S&H (seeded, deterministic
after reset), MOTION. ENV modes: gate ADSR, trigger AD, MOTION. Retrigger:
from zero, from current level, ignore while active.

Motion recording: each LFO and ENV owns a recording of both joystick axes
(128 points per axis, up to 8 s). AXIS picks the axis played. An LFO loops
it (RATE = speed, 1 Hz = as recorded); an ENV plays it once per gate and
holds the last point. Recordings are saved with the patch.

## Control scheme

Short actions fire on release; a long press (≥ 600 ms) fires at the
threshold and suppresses the release. Turning DATA while a button is held,
or holding two buttons together, is a chord: those buttons fire neither a
short nor a long press.

| Control | Short / turn | Long |
|---|---|---|
| DATA | Move focus; while editing, change the value (accelerates) | — |
| SAVE | Select / confirm | Actions menu (save patch first, then items for the focused element) |
| FREQ | Back / cancel; at a page's top level, go to PLAY | TUNE page |
| X/MOD | Next page (also from inside an edit: the value stays as edited; an unconfirmed MODEL choice is dropped) | MOD grid at the focused parameter's column (from other pages; held at power-on: DFU) |
| Y/MOD | Previous page (likewise from inside an edit) | The focused parameter's routes menu (from other pages); on the MOD page, TIDY ROUTES |
| Joystick press | Manual gate | — |

MOD grid columns run in signal order: the sound parameters, FILTER,
CHORUS / REVERB, MORPH, SEQ, X/Y OUT CV, then LFO 1–4 and ENV 1–4 (dotted
lines between groups). X/MOD + DATA moves across destinations, Y/MOD + DATA across
sources, DATA alone sets the cell's depth. Holding X/MOD + Y/MOD hands the
joystick to the grid: it points at the cell (left-right = destination,
up-down = source) for fast selection, and DATA sets that cell's depth. Meanwhile the sound keeps the
joystick's last position. After release, each axis has no effect until the
stick returns to that position (soft takeover, no jump). Cell fill shows
|depth|: positive fills from the bottom, negative from the top.

**Parameter routes menu** (hold Y/MOD on any routable parameter, also from
inside an edit): ASSIGN…, then REMOVE <source> for each route into it
(immediate, undoable; the menu stays open for the next), CLEAR ALL HERE
(two or more, confirmed) and UNDO ROUTES. A parameter with no routes and
nothing to undo goes straight to ASSIGN.

**ASSIGN**:
move a control and it becomes the source: a joystick axis, X / Y / FM IN or
the FM knob (sources already moving when the screen opens, e.g. an LFO into a
jack, are ignored; DATA picks any source, LFOs, envelopes and SEQ included).
Nothing changes until SAVE adds the route, at 50 % depth, and opens the route
editor on DEPTH. If the source already drives something, the screen says what
(ALSO DRIVES CUTOFF +1), and X/MOD replaces instead: afterwards the control drives only this
parameter and the parameter follows only this control (both kinds of other
route are listed: ALSO DRIVES …, ALSO FROM …). A diagonal joystick push on a parameter with a partner (VECTOR X / Y,
TIMBRE / COLOR, WAVE A / B and C / D, CUTOFF / RES) assigns both axes at once
(JOY X + Y). The sound keeps the stick's last position while the screen is
open (soft takeover after).

**TIDY ROUTES** (MOD page: hold Y/MOD alone for 0.6 s; turning DATA sooner moves the rows instead): UNDO ROUTES (the
last ASSIGN or TIDY change, until a sound is loaded), DEFAULT CONTROLS (the
joystick, FM knob, X / Y IN and FM IN go back to the INIT patch's routes),
and CLEAR JOYSTICK / FM KNOB / JACKS / LFOS / ENVS / SEQ / DISABLED / ALL,
each listed only when it has routes and confirmed with a count. CLEAR ENVS and
CLEAR ALL keep envelopes into LEVEL (the presets' amp envelope). UNDO ROUTES
is also in the hold-SAVE menu. A parameter row shows `~` when routed and
`~2`… when several sources drive it.

SUPERSAW (`synth/supersaw.c`): seven polyBLEP saws on the JP-8000's detune and
mix curves (Adam Szabo's analysis), random free-running phases, a high-pass at
the fundamental. TIMBRE = DETUNE, COLOR = MIX, X = SPREAD (the six detuned
voices pan across L / R; (L + R) / 2 is the full stack), Y = SUB (saw an
octave down).

COMPLEX OSC (`synth/complex.c`): a West Coast complex oscillator after the
Buchla 259: a sine modulator into a sine carrier (linear, through-zero FM),
then a sine wavefolder. TIMBRE = FOLD, COLOR = FM INDEX, X = MOD RATIO (1/4 ..
8, sticky at 1/4, 1/2, 1, 3/2 and 2 .. 8, so a centred joystick rests on 1:1),
Y = AM. AUX is the FM carrier before folding.

MODEL selection follows a browse order grouped by type (`synth/models.c`):

| Group | Models |
|---|---|
| WAVETABLE | VECTOR, SCAN, WAVETABLE, WAVE TERRAIN, WAVE MORPH |
| ANALOG | ANALOG, VIRTUAL ANALOG, SUPERSAW, SAW SQUARE, NOTCHED SAW, SUB OSC, DUAL SYNC |
| FM / PHASE | FM, TWO OP FM, RAW FM, PHASE DISTORT, PHASE WEAVE, RING MOD |
| SHAPING | FOLD, WAVEFOLDER, COMPLEX OSC, TOY OSC |
| ADDITIVE / ENSEMBLE | HARMONICS, HARMONIC OSC, SWARM, PHASE FLOCK |
| VOCAL / FORMANT | VOWEL, VOSIM, CHOIR, GRAIN FORMANT, PULSAR |
| GRANULAR / NOISE | GRAIN CLOUD, GLISSON, PARTICLE BURST, PARTICLES, FILTER NOISE |
| PHYSICAL | STRING, PLUCKED, REED PIPE, TWIN GUIDE |

While editing MODEL, DATA steps through this order, and holding SAVE + turning DATA jumps between groups (to a group's first model). The MODEL page title shows the shown model's group, with CPU now/peak % at the right. Patches and presets still store the model number, so the order never affects stored data. The browser editor's model menu uses the same groups.

Pages, in X/MOD order, grouped as the six page LEDs (since 0.3.5): PLAY →
SCOPE | MODEL → FLT → CHR → DLY → VRB | TUNE → I/O | MOD → SEQ | LFO → ENV |
PATCH → SYSTEM. Each group's pages are the tabs in the title; FLT, CHR, DLY
and VRB are the FX tabs (sharing the FX LED colour). Holding FREQ opens the
page overview for long jumps. Page and screen design follows `UI_STYLE.md`.

FLT tab (`filter.c`): after the model, before LEVEL, on both channels at the
full audio rate. TYPE (stored as a value; new types are appended):
- OFF (default, bypassed);
- LP 12, BP, HP, NOTCH: a clean zero-delay-feedback state-variable filter;
- LADDER: a 4-pole (24 dB/oct) transistor-ladder model with saturation in
  its feedback loop (shown as "LP 24" in 0.3.0–0.3.3);
- FORMANT: three resonant vowel-like peaks at 1 : 1.9 : 3.6 of CUTOFF;
  SPREAD moves them together (0%, one peak) or apart (100%, twice the
  spacing in octaves), CUTOFF moves them all;
- COMB: a feedback comb tuned to CUTOFF (40 Hz up), RESONANCE = feedback,
  SPREAD (shown as DAMPING) darkens the feedback;
- PHASER: six all-pass stages around CUTOFF with feedback, SPREAD spaces
  the notches.

INPUT (level into the filter, default 100%), CUTOFF 20 Hz–20 kHz, RESONANCE
(self-oscillates at 100% on the SVF and LADDER types), SPREAD (only shown for
FORMANT, COMB and PHASER), KEY TRACK (0–100%: the cutoff follows the pitch,
unchanged at C4) and DRIVE (input saturation). Everything but TYPE and KEY
TRACK is a modulation destination; there is no default route. Cost while not
OFF: about 1.5% CPU (SVF), 4% (ladder, phaser), 4.5% (formant), 2% (comb).
The comb's delay lines (2 × 4096 16-bit samples) are in SRAM1.

DLY tab (`delay.c`): a stereo delay between the chorus and the reverb
(chorus → delay → reverb), in SRAM4 (two 16-bit lines at 16.8 kHz, 0.97 s
each; a memory check at boot keeps it off if SRAM4 fails). TYPE: DIGITAL,
BBD (darker at long times, saturating), TAPE (wow and flutter, saturation),
PING-PONG, MULTITAP (four taps L R L centre), REVERSE (windows played
backwards), STUTTER (random 2-8× slice repeats, crossfaded in, out and at each repeat: no clicks), SHIMMER (an octave up in the
feedback). MIX (equal-power dry / wet, 0 = off, the default), SYNC (OFF or a
note value 1/32 .. 1/2 with triplets and dotted, at the SEQ BPM), TIME (10 ms
to 0.97 s, hidden while SYNC is on; changes glide, bending the repeats'
pitch), FEEDBACK, TONE and MOD, named per type (WOBBLE, CHORUS, WOW, WIDTH,
SWING, JITTER, CHANCE, OCTAVE). The strip shows the repeats.

VECTOR per-wave tuning (MODEL page, VECTOR only, as on the original Victor):
each WAVE row is followed by its COARSE (−24…+24 semitones) and FINE
(−100…+100 cents), parameters 160–167. Each wave runs its own phase at its
own ratio, and each source's anti-aliasing tables follow its own pitch. All
eight are routable and morphable; at 0 the four waves stay in step, so
existing patches sound as before.

DYN tab (`dyn.c`): the last effect, after the reverb, stereo-linked (one gain
from the louder channel). TYPE: OFF (default: the signal is untouched), COMP
or LIMIT. COMP: THRESHOLD (−40…0 dB), RATIO (1:1…20:1), ATTACK (1–100 ms),
RELEASE (10 ms–2 s) and MAKEUP (0–24 dB, after). LIMIT: THRESHOLD, RELEASE
and CEILING (MAKEUP's row, shown 0…−24 dB, default 0 dB = full scale). The
gain is CEILING − THRESHOLD and peaks are held at the ceiling, so lowering
THRESHOLD limits harder and makes it louder by as much (like a mastering
limiter); the ceiling stays where it is. The limiter looks 0.7 ms ahead (the
audio is delayed that much in LIMIT only): the gain each sample needs is held
over the window and averaged, so the gain is already down when a peak
arrives. No sample passes the ceiling and the waveform is not flattened
(measured: each peak touches the ceiling for one sample, no clipped runs). All but TYPE are routable. The strip draws the transfer curve
(input −48…0 dB across) and the gain reduction now as a bar at the right
(24 dB full). About 1–2% CPU while on.

**Volume:** VOLUME (I/O page, per patch, 0–100%, default 100%, routable) and
MASTER (global, the fifth DATA target on PLAY: SAVE steps TIMBRE, COLOR,
LEVEL, COARSE, MASTER; stored with the settings) scale every audio output
after DYN, both with a squared (audio) taper (50% = −12 dB), ramped per
block. X / Y OUT in CV modes are not scaled.

CHR and VRB tabs (`fx.c`), after LEVEL, stereo:
- **Chorus:** the Rings chorus, with MIX, RATE (0.25–16× Rings' rate) and DEPTH.
- **Reverb:** the Warps Symbiote reverb (a Griesinger/Dattorro plate) in its four voicings, CAVEMAN, RINGS, CLOUDS and ELEMENTS, with AMOUNT, TIME, DIFFUSION and FILTER, following Symbiote's mappings:
  - CLOUDS: FILTER is FEEDBACK.
  - ELEMENTS: TIME ≥ 95% freezes the reverb.

Both effects run at about 33.6 kHz (Clouds and Elements run at 32 kHz); their wet signals are interpolated and mixed with the full-rate dry signal. A MIX or AMOUNT of 0 bypasses that effect. Reverb AMOUNT is a plain equal-power dry/wet control (0 = dry, 100% = tail only) with each voicing's tail level-matched to the dry signal, so the level holds across the sweep; Symbiote's per-voicing AMOUNT mappings (mix floors, ELEMENTS input gain and TIME-set wet level) are not used. The effects work on the stereo pair; STR L / STR R (X/Y OUT) carry it, MIX OUT as SYSTEM > OUTPUT sets. The reverb's delay memory is in DTCM (zero-wait; the reverb is memory-bound). All FX parameters except the reverb type are modulation destinations. The LFO and ENV pages select generator 1–4 in their first row and
show a graph above the list. X/MOD + Y/MOD have no DFU function while
running (they are page and grid controls): enter DFU by holding X/MOD at
power-up (ENTER DFU over USB exists but is unreliable, see PROTOCOL.md).

Page LEDs: each of the six LEDs stands for up to two pages,
green for the first and red for the second:

| LED | Green | Red |
|---|---|---|
| 1 | PLAY | SCOPE |
| 2 | MODEL | FX |
| 3 | TUNE | I/O |
| 4 | MOD | SEQ |
| 5 | LFO | ENV (the mod sources) |
| 6 | PATCH | SYSTEM |

The current page lights its LED in its colour. On other LEDs:
- LED 1 lights amber while the gate is on.
- LED 5 glows green with the selected LFO's output and red with the selected envelope's level (amber when both are up). It lights full amber while a generator is being recorded.
- LED 6 lights amber for unsaved edits, and blinks amber during COMPARE. Button LEDs light while held; SAVE also stays lit while
editing.

TUNE page: KNOB RANGE (octaves covered by the V/OCT knob, default 5), KNOB
BASE (note at the knob's minimum, default C1), COARSE, FINE, TRANSPOSE,
QUANTIZE (off, chromatic, major, minor, major/minor pentatonic, whole tone;
0.6-semitone hysteresis), LOW FREQ (−7 octaves), MIDI PITCH. Pitch = base +
knob × range + transpose + coarse + calibrated V/OCT (+ MIDI note, + SEQ / ARP
note), quantised, + fine.

MODEL page: after the model's parameters, MORPH (0–100%, a modulation
destination) and MORPH TO (a slot, or OFF). The engine blends this sound's
base values toward the MORPH TO slot's: continuous parameters glide, stepped
ones (MODEL, WAVE A–D, menus) switch at 50%. TUNE, I/O, X/Y OUT, SEQ and the
morph settings themselves are never morphed, and routes and motion
recordings stay this patch's. The target's sound is read when the patch
loads or MORPH TO changes (re-select it to pick up a later save of that
slot). Cost: about 130 multiply-adds per audio block, only while MORPH > 0.

SEQ page (`seq.c`): MODE (OFF, SEQ, ARP), then only what that mode and clock
use:
- **CLOCK:** INTERNAL (BPM 30–300, RATE 1/4–1/32 incl. triplets, SWING
  50–75%), GATE IN (one step per pulse; GATE IN then no longer gates), or
  MIDI (24 ppqn from USB; START restarts at step 1, STOP pauses).
- **SEQ:** EDIT STEPS, LENGTH (1–16), DIRECTION (forward, reverse,
  ping-pong, random). In the step editor, DATA moves along the 16 steps,
  SAVE edits the step's note (−24…+24 semitones), X/MOD turns the step on
  or off, Y/MOD ties it to the next (legato: the gate stays open, no new
  attack), FREQ goes back. Steps past LENGTH are shown as corners; a bar
  under a step marks the one playing.
- **ARP:** PATTERN (up, down, up-down, random, as played), OCTAVES (1–4),
  CHORD (octave, fifth, major, minor, maj 7, min 7, dom 7, sus 4). It plays
  the held MIDI keys, or with none held the CHORD on the current pitch,
  continuously.
- **GATE LEN:** 5–100% of a step (a modulation destination, as is SWING).

While MODE is on, the sequencer owns the gate (the joystick press still
gates by hand) and its note adds to the pitch; MIDI keys still transpose a
SEQ. The step note is also a modulation source, SEQ (±24 semitones = ±1),
with a row in the MOD grid. The steps are saved with the patch.

LEVEL ENV (SYSTEM, global): what envelopes routed to LEVEL do. AUTO
(default) is decided by the GATE IN jack alone: with no cable they count as
fully open, so the sound runs at its level for an external VCA; with a cable
they shape LEVEL (the joystick and MIDI do not change the mode). ENVELOPE =
they always shape LEVEL; IGNORE = always fully open, even with a gate.
Plugging or unplugging fades between the two over 50 ms. The factory sounds
all use ENV 1 → LEVEL.

SYSTEM page: VERSION, CPU (now and peak), PATCHES (slots used), MIDI CHANNEL
(global: omni or 1–16; it was a per-patch TUNE setting before 0.3.0), MIDI
CLOCK OUT (sends the internal SEQ clock as MIDI clock), MIDI MAP (the
learned CCs; SAVE on one forgets it), CALIBRATE V/OCT, and the USB status
line (bus resets, setup requests, MIDI packets in and out). The global
settings are stored in the EEPROM at 0x1300 (two copies, like the MIDI map),
written 2 s after the last change (`settings.c`).

**Working sound** (`autosave.c`): while the current sound has unsaved
edits it is kept in the EEPROM at 0x2000 and 0x3000 (two copies written
alternately, sequence number and CRC; the stock EEPROM leaves 0x1400–0x7BFF
blank), with its slot number. A copy is written once the sound has stayed
unchanged for 3 s, at most once per 10 s, one 64-byte page per UI frame with
the header page last (a power cut mid-write keeps the other copy), and pages
that already hold the same bytes are skipped: a typical edit writes one or
two pages. At power-on the edited sound comes back as it was, marked unsaved,
without touching any patch slot. A saved sound is not stored (it comes back
through the last slot); when the sound turns clean (SAVE, REVERT, loading a
patch) one small record says so at once, so an old edit is not recalled.
COMPARE (hearing the saved version) is never stored. Wear: at the worst rate
(an edit every 10 s, nonstop) a 1M-cycle page lasts thousands of hours, and
only these pages are written.

SCOPE page: three views as tabs, SAVE steps through them, DATA zooms.
- **WAV:** a tuner and an oscilloscope. The tuner shows the note, cents
  (with a ±50 c bar) and frequency the oscillator is set to, V/OCT jack
  included, so V/OCT tracking can be checked without an external tuner. The
  scope shows the output after the filter, before LEVEL, triggered on a
  rising zero crossing; DATA shows 1, 2, 4 or 8 cycles.
- **SPC:** a scrolling spectrogram of the final output, 40 Hz–8 kHz on a log
  axis (marks at 100, 1K, 8K), newest at the right, brightness by
  dithering over 0 to −60 dB; DATA sets the speed (2.3 to 18 s across the
  screen). A 512-point FFT at ~16.8 kHz in the main loop.
- **VEC:** a stereo vector display (goniometer) of the final output: mono
  is a vertical line, wide stereo spreads sideways, the L and R axes are
  the diagonals. The bar at the right is the L/R correlation (+1 mono at
  the top, −1 out of phase at the bottom). DATA zooms ×1–×8.
The output is captured at a quarter of the audio rate into a 2048-sample
stereo ring (DTCM).

I/O page: VOLUME (see above), X OUT SRC and Y OUT SRC, then INPUT (JOY X, JOY Y, X IN, Y IN,
FM IN, FM KNOB) with that input's LEVEL (attenuverter, −100…+100%, default
100%; it scales the input for every route that uses it), POLARITY, RESPONSE
(linear, exp, log; sign kept), SMOOTHING (0–500 ms) and OFFSET. Order of
processing: OFFSET, RESPONSE, POLARITY, LEVEL, SMOOTHING. Conditioning is applied before
modulation; motion recording keeps the raw joystick.

LFO graph: one cycle of the shape (S&H shows an illustrative pattern; MOTION
shows the recording on the chosen axis), with a live phase marker. ENV
graph: the ADSR or AD curve with the CURVE setting, segment widths following
the normalised times, the focused parameter's segment drawn bold, and a live
level dot; MOTION shows the recording with a playback marker.

## Actions menu (long SAVE)

The menu scrolls. The patch commands come first, on every page, then the
items for the focused element.

- **Patch commands:**
  - PATCH page only, first: SAVE HERE (the focused slot) and LOAD SOUND ONLY (the focused slot's sound, while this patch keeps its TUNE, I/O and X/Y OUT setup and its name).
  - SAVE TO nn: the current slot.
  - COMPARE: hear the saved version of the current slot; any control goes back to the edited sound (nothing is lost). LED 6 blinks amber and the screen says COMPARE: SAVED meanwhile.
  - MORPH TO…: pick a slot, then the MORPH screen: DATA sets the amount, SAVE bakes the morphed sound into this patch (MORPH back to 0, MORPH TO off), FREQ leaves it as a live, routable morph.
  - SAVE AS…: save the current sound to another slot, which becomes the current one.
  - COPY TO… / MOVE TO…: copy the slot (the focused one on the PATCH page, else the current one) to another; MOVE then marks the source empty. Both ask before overwriting.
  - SWAP WITH…: exchange two slots (an empty slot swaps as empty).
  - RENAME PATCH: DATA picks the letter, X/MOD and Y/MOD move the cursor, SAVE finishes, FREQ cancels; save the patch to keep the new name.
  - REVERT TO SAVED: drop the edits (shown only with unsaved edits).
  - INIT PATCH.
  - DELETE SLOT nn: PATCH page, the focused slot; it then reads as empty (not as its factory preset).
- **Any parameter:**
  - MIDI LEARN: then move a CC on your controller (FREQ cancels), or FORGET CC n if one is already assigned;
  - ROUTES HERE (n): the routes modulating this parameter, with source and depth; select one to open it in the route editor.
- **Routes, LFO / ENV pages:** route details, enable / disable, delete, ADD ROUTE.

MIDI learn assignments are global, not per patch. They're stored in the EEPROM at 0x1200 as two copies with sequence number and CRC, like the V/OCT calibration (`midi_map.c`), and replace the default map (CC1 TIMBRE, CC74 COLOR, CC16 X, CC17 Y, CC7 LEVEL).

## Patch storage

The first 48 slots have built-in starting sounds, described in `PRESETS.md`;
the last 16 are empty. A saved patch overrides the built-in sound at the same
slot, and browsing the factory bank does not write flash.

64 slots in QSPI. A slot has two copies, each one 4 KiB sector. A save
erases and writes the older copy with the next sequence number and a CRC,
then verifies it; a load takes the newest valid copy. Integer and menu
parameters are stored as values, others normalised, so new menu entries
do not shift stored patches. Format v3 also stores the parameter count, so
patches from firmware with fewer parameters (v2: 80) load with defaults for
the new ones. Patches store parameters by ID;
parameter IDs are never reused. Model indices 34–36 are an intentional
exception to stable model identity: they previously selected the three drum
engines and now select WAVETABLE, PHASE DISTORT, and WAVE TERRAIN.

## Not yet built

A second (aux) channel from the overlay models and CHOIR, and DMA display
flush.

## USB and the browser editor

The module is a USB MIDI device (VICTOR METAMORPH): notes, a few CCs and the
SysEx editor/librarian protocol in `PROTOCOL.md` (`remote.c`). The browser
editor in `../web` edits every parameter, route and generator, manages the
64 patch slots, and plays the patch in the browser with this firmware's own
code compiled to WebAssembly (`../web/README.md`). The browser build reuses
`remote.c` as a "virtual module", so the editor works the same with and
without hardware.

Memory: the factory wave tables (126 KiB) live in DTCM (`VICTOR_DTCM`);
`.bss` in low AXI SRAM must leave room for the stack, which grows down from
0x24040000.

## X/Y control outputs

On the I/O page, X OUT SRC and Y OUT SRC select JOY (the
default for each axis), MATRIX, CENTER, X IN, Y IN, LFO 1–4, ENV 1–4, GATE,
STR L or STR R.
To change an assignment, navigate to I/O, turn DATA to the desired output,
press SAVE, turn DATA to select the source, and press SAVE again. Save the
patch to retain the assignment. Existing v2 patches select JOY. Input
selections output the jack input when patched and the centre DAC code when
unplugged; GATE is two-state and envelopes are unipolar control signals.
CENTER selects the centre DAC code, not a verified 0 V output.

For a mixture, set the desired output to MATRIX and add routes to X OUT CV or
Y OUT CV in the MOD grid. A +100% depth on a bipolar source corresponds to
the full output range; multiple routes and offsets are summed and clipped.
For example, set X OUT SRC to MATRIX, open MOD, hold Y/MOD while turning DATA
to select LFO 1, hold X/MOD while turning DATA to select X OUT CV, then turn
DATA alone to set the route depth. A positive 100% depth sends the full bipolar
LFO range; negative depth inverts it. A direct LFO or ENV source selection
does not require a matrix route.
Both DACs are written at the audio rate (`dac_stream.c`: TIM6 triggers
both channels together, DMA from a ring). Control sources are interpolated
across each 64-frame block.

## Stereo

Every model renders a pair: left = its main output, right = its second
(AUX) output, as on Plaits, where AUX is an alternate signal rather than a
matched stereo channel (no mid/side processing). The pair runs
through the filter, LEVEL, chorus and reverb. X OUT = STR L with Y OUT =
STR R is the stereo output (after the effects). X/Y OUT are DC-coupled
12-bit outputs; use them with inputs that accept that.

SYSTEM > OUTPUT (global, saved with the other settings):

| OUTPUT | Left / right (STR L / STR R) | MIX OUT |
|---|---|---|
| MAIN (default) | model main / model AUX | left (the model's main, with the effects' left side) |
| L+R | model main / model AUX | (L + R) / 2 |
| MAIN FX | the model's main in both, made stereo by chorus / reverb | (L + R) / 2 |
| AUX FX | the model's AUX in both (main if it has none), made stereo by chorus / reverb | (L + R) / 2 |

What the right channel is:
- Ported Plaits / Palette models (overlays): the engine's AUX output, which
  the overlay wrapper now passes on (it used to discard it). Palette
  engines (NOTCHED SAW, VOSIM, GRAIN CLOUD, FOLD, ...) have dedicated stereo
  variants; GRAIN CLOUD's AUX is its right channel. The stock Plaits engines
  keep Y as the OUT/AUX crossfade on main (as before), with pure AUX on the
  right, so their MIX OUT in OUTPUT = MAIN is unchanged.
- VECTOR: the same X/Y mix (the joystick works fully in mono) with the other
  of the two family members TIMBRE is between.
- ANALOG: DETUNE adds an oscillator detuned up on the left and one detuned
  down on the right; main and sub oscillators on both sides.
- SCAN: the other detuned voice; STRING: a second pickup; TWIN GUIDE: the
  second waveguide; LA: its stereo chorus.
- FM: the modulator; FOLD: the unfolded input (alternate signals). PLL2 is trimmed fractionally so the I2S audio
rate matches the DAC timer; the rest of the drift is absorbed by repeating
or dropping one sample (`dac_stream_slips`). The output voltage range and
offsets have not been calibrated or measured; test them with a meter before
relying on a specific voltage range.

## V/OCT calibration

Open the SYSTEM page and select CALIBRATE V/OCT. Patch a precise 1.000 V to
V/OCT IN and press SAVE, then patch 3.000 V and press SAVE again. Each point
is averaged over 256 UI frames (about five seconds). Keep the reference steady
until sampling has finished. The screen rejects clipped or unstable readings and an insufficient
span; correct the reference and press SAVE to retry, or press FREQ to cancel.
When the screen says SAVED, press FREQ to exit. If it says RESTART TO APPLY,
the record was saved but the engine could not apply it immediately; restarting
the firmware reloads it. Two CRC-checked EEPROM records at 0x1100 and 0x1140
preserve the last valid calibration across power cycles. Saving replaces the
older or invalid record in this firmware's EEPROM area. Until calibration
succeeds, the V/OCT jack does not affect pitch. Tracking was confirmed over
the calibrated 1-3 V span; behavior well outside it has not been
characterized.
