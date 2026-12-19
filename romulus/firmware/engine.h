/* Audio engine: runs once per 64-frame block in the audio DMA interrupt.
 * Main-loop code communicates only through the functions below. */
#ifndef MACRO_ENGINE_H
#define MACRO_ENGINE_H
#include <stdint.h>
#include "mod.h"
#include "calibration.h"

#define SEQ_STEPS 16
#define SEQ_ON 1u                 /* step flags */
#define SEQ_TIE 2u
typedef struct {
    float base[P_COUNT];
    mod_route routes[MOD_ROUTES];
    motion_rec motion[8];         /* LFO 1-4, ENV 1-4 */
    int8_t seq_note[SEQ_STEPS];   /* SEQ page: semitones (-24..24) */
    uint8_t seq_flags[SEQ_STEPS];
} engine_sound;   /* the part of a patch the engine plays */

void engine_init(const engine_sound *initial);
void engine_start(void);                     /* starts audio DMA */
int engine_set_calibration(voct_calibration c);

/* Base values: the UI may write single entries at any time. */
extern volatile float engine_base[P_COUNT];

/* Replace one route (validated with mod_route_allowed). Applied at the next
 * block. Returns 0 if a previous request is still pending or not allowed. */
int engine_set_route(unsigned slot, const mod_route *route);
/* Load a whole sound with a ~5 ms fade out / fade in. Returns 0 if busy. */
int engine_load_sound(const engine_sound *s);
int engine_busy(void);
/* Replace one generator's recording (0-3 LFO, 4-7 ENV) at the next block. */
int engine_set_motion(unsigned generator, const motion_rec *m);

/* Joystick motion capture: about 131 samples/s, up to MOTION_MAX_S. */
#define MOTION_MAX_S 8
#define MOTION_CAPTURE_MAX 1100
void engine_record_start(void);
/* Stops; returns the number of samples captured, fills x/y (-127..127)
   and the duration in ms. */
unsigned engine_record_stop(int8_t *x, int8_t *y, uint16_t *duration_ms);
/* While recording: samples so far, and the latest joystick position. */
unsigned engine_record_progress(float *x, float *y);

/* Read-only status for the UI (copied once per block). */
typedef struct {
    float source[SRC_COUNT];
    float dest[P_COUNT];
    mod_route routes[MOD_ROUTES];
    float freq_hz;
    uint8_t gate, x_patched, y_patched, gate_patched;
    int8_t seq_step;                /* SEQ / ARP step playing, -1 if off */
    uint32_t load_permille, peak_permille;
    float lfo_phase[4];             /* live generator state for the graphs */
    uint8_t env_stage[4], env_motion_active[4];
    float env_t[4];
    float dyn_reduction_db;         /* DYN gain reduction now (<= 0) */
} engine_status;
void engine_get_status(engine_status *out);

/* Main loop (every UI frame): cycle the jack-detect multiplexer. */
void engine_service(void);

/* One output cycle for the display (-1..1), from the scope capture. */
void engine_preview_wave(float *out, unsigned points);
/* Output (before LEVEL) over 'cycles' periods, triggered on a rising zero
   crossing; up to 128 points. Returns 1 when a new capture arrived; re-arms. */
int engine_scope(float *out, unsigned points, float cycles);
/* The latest n (<= 2048) samples of the final stereo output at a quarter of
   the audio rate (for the spectrogram / vector views). Returns that rate. */
unsigned engine_capture(float *l, float *r, unsigned n);
/* Joystick handed to the UI (MOD grid cursor): while held, the sound keeps
   the joystick's last position; after release each axis is ignored until
   the stick comes back to that position (soft takeover, no jump). */
void engine_joystick_hold(int hold);
/* Live joystick position (-1..1, axes as the engine reads them). */
void engine_joystick_raw(float *x, float *y);
/* MIDI note input (main loop): velocity 1..127 = note-on, 0 = note-off; the
   most recent note sounds, and each note-on starts a new note. */
void engine_midi_note(int note, int velocity);
/* MIDI realtime (main loop): clock F8, START FA, CONTINUE FB, STOP FC. */
void engine_midi_realtime(uint8_t status);
/* Internal SEQ clock ticks (24 ppqn) since the last call, for MIDI clock out. */
unsigned engine_take_clock_ticks(void);
/* One SEQ step (note -24..24, SEQ_ON / SEQ_TIE flags); applies at once. */
void engine_set_seq_step(unsigned step, int note, unsigned flags);
/* Morph target: another sound's base values (copied), or 0 for none.
   Returns 0 if the previous target has not been taken yet. */
int engine_set_morph_target(const float *target);
int engine_morph_busy(void);
/* The morph the engine applies (MORPH amount toward target), for baking it
   into a sound in the UI. */
void engine_morph_apply(const float *target, float amount, float *base);

/* Largest audio block load (per mille) and overrun count since the last
   call; both restart from zero. */
void engine_diag_take(uint32_t *max_permille, uint32_t *overruns);
/* Profiler: cycles per engine stage (16) since the last call, and blocks. */
unsigned engine_profile_take(uint32_t *cycles, unsigned max);
/* Record the model output (before the filter) from the next note start:
   16384 samples at the audio rate. Read returns 0 until it is full. */
void engine_diag_capture_arm(int now);   /* now: start at once, else at the next note */
unsigned engine_diag_capture_read(unsigned offset, int16_t *dst, unsigned n);

/* X / Y OUT pitch CV: the measured calibration (outcal.h), applied at the next
   block; and a fixed DAC code per output while calibrating (code < 0: off). */
#include "outcal.h"
void engine_set_out_calibration(const out_calibration *c);
void engine_xy_override(int channel, int code);

/* Model currently playing (after any crossfade). */
int engine_model(void);

#endif
