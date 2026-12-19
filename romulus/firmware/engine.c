#include "engine.h"
#include "scales.h"
#include "outcal.h"
#include "analog.h"
#include "dac_stream.h"
#include "fx.h"
#include "dyn.h"
#include "audio_dma.h"
#include "mathx.h"
#include "outputs.h"
#include "synth/model.h"
#include "synth/basic_waves.h"
#include "seq.h"
#include "filter.h"
#include "settings.h"
#include "victor_dev.h"

volatile float engine_base[P_COUNT];

static mod_matrix matrix;
static float smoothed[P_COUNT];
static int gate_state;
static float gate_level;

/* Mailboxes (main loop -> interrupt). 'pending' is set last by the writer
 * and cleared by the interrupt after applying. */
static volatile int midi_gate, midi_note = 60, midi_velocity = 127;
static volatile uint32_t midi_note_ons;      /* every note-on retriggers (ROM models) */
static uint32_t midi_note_ons_seen;
/* Joystick hold / soft takeover (engine_joystick_hold). */
static volatile int joy_hold;
static volatile float joy_live[2];
static float joy_frozen[2], joy_side[2];
static int joy_waiting[2];
static volatile int route_pending, sound_pending, motion_pending;
static volatile int calibration_pending;
static voct_calibration calibration_next, calibration_active;
static float calibration_scale;
static int calibration_enabled;

int engine_set_calibration(voct_calibration c)
{
    if (!calibration_valid(c) || calibration_pending) return 0;
    calibration_next = c;
    VICTOR_DMB();
    calibration_pending = 1;
    return 1;
}
static unsigned motion_gen;
static motion_rec motion_value;
static motion_rec motion[8];              /* playing recordings */
static volatile int rec_active;
static volatile unsigned rec_count;
static unsigned rec_div;
static int8_t rec_x[MOTION_CAPTURE_MAX], rec_y[MOTION_CAPTURE_MAX];
static volatile float rec_last_x, rec_last_y;
static unsigned route_slot;
static mod_route route_value;
static engine_sound sound_value;
static float fade = 1.0f;          /* output gain for patch / model crossfades */
static int fading_out;
static int current_model;

/* SEQ page: steps (written by the UI any time; single bytes), held MIDI keys
   in press order (for ARP), MIDI clock. */
static int8_t seq_notes[SEQ_STEPS];
static uint8_t seq_flags[SEQ_STEPS];
static volatile uint8_t held_order[16];
static volatile unsigned held_count;
static volatile uint32_t midi_ticks_in, midi_starts_in;
static uint32_t midi_ticks_seen, midi_starts_seen;
static volatile int midi_running = 1;      /* until a STOP: clocks without START also run */
static volatile uint32_t clock_out_ticks;  /* internal clock, 24 ppqn, for MIDI clock out */
static seq_output seq;

/* Morph: base values blend toward another sound's (MORPH, MORPH TO). The
   target arrives through a mailbox. */
static float morph_b[P_COUNT], morph_next[P_COUNT];
static volatile int morph_pending, morph_next_valid;
static int morph_valid;
static float morph_amount;                 /* last block's MORPH (with modulation) */

/* Final stereo output, every 4th sample (~33.6 kHz), for the SCOPE page's
   spectrogram and vector views. */
#define CAPTURE_LEN 2048u
static float capture[2][CAPTURE_LEN] VICTOR_DTCM;   /* AXI SRAM is full */
static volatile uint32_t capture_pos;
static float capture_sum[2];
static unsigned capture_div;

static int morphable(unsigned p)
{
    return p < P_X_OUT_MODE || (p >= P_LFO1_RATE && p < P_KNOB_RANGE) || (p >= P_CHORUS_MIX && p <= P_REVERB_FILTER) ||
           (p >= P_FILTER_TYPE && p <= P_FILTER_INPUT) || (p >= P_DLY_TYPE && p <= P_WAVE_D_FINE);
}

static void morph_into(const float *target, float m, float *base)
{
    for (unsigned p = 0; p < P_COUNT; ++p) {
        if (!morphable(p)) continue;
        const param_desc *d = param_get((param_id)p);
        if (!d) continue;
        if (d->curve == CURVE_INT) { if (m >= 0.5f) base[p] = target[p]; }   /* steps switch half way */
        else base[p] += m * (target[p] - base[p]);
    }
}

/* This block's base values: engine_base, morphed toward the target. */
static void effective_base(float *base)
{
    for (unsigned p = 0; p < P_COUNT; ++p) base[p] = engine_base[p];
    if (morph_valid && morph_amount > 0.0f) morph_into(morph_b, morph_amount, base);
}

/* Scope: output cycles, triggered on a rising zero crossing, for the PLAY
   page waveform (one cycle, 64 points) and the SCOPE page (1-8 cycles). */
#define SCOPE_POINTS 64
#define SCOPE_MAX 128
static volatile int scope_state;   /* 0 idle, 1 armed, 2 capturing, 3 ready */
static float scope_buf[SCOPE_MAX], scope_pos, scope_step, scope_prev;
static int scope_n;
static volatile int scope_points = SCOPE_POINTS;
static volatile float scope_cycles = 1.0f;

static engine_status status;
static volatile uint32_t status_seq;
static unsigned mux_step;
static volatile uint8_t x_patched, y_patched, gate_patched;

static float bipolar(uint16_t raw) { return (float)raw * (2.0f / 65535.0f) - 1.0f; }

static int joystick_pressed(void)
{
    return !(REG32(0x58020c10u) & (1u << 7));    /* PD7, active low */
}

/* I/O page input conditioning, per input (JOY X, JOY Y, X IN, Y IN, FM IN,
   FM KNOB): OFFSET, then RESPONSE on the magnitude (sign kept), then
   POLARITY, then LEVEL (attenuverter), then SMOOTHING. Defaults leave every
   input unchanged. */
static void condition_inputs(float *in, float dt)
{
    static const uint8_t src[INPUT_COUNT] = {SRC_JOY_X, SRC_JOY_Y, SRC_X_IN, SRC_Y_IN, SRC_FM_IN, SRC_FM_KNOB};
    static float state[INPUT_COUNT];
    for (int n = 0; n < INPUT_COUNT; ++n) {
        int native_uni = src[n] == SRC_FM_KNOB;
        float v = in[src[n]];
        float b = native_uni ? 2.0f * v - 1.0f : v;
        b = clampf(b + 0.01f * param_to_value(IN_PARAM(n, P_IN1_OFFSET), engine_base[IN_PARAM(n, P_IN1_OFFSET)]), -1.0f, 1.0f);
        int response = (int)param_to_value(IN_PARAM(n, P_IN1_RESPONSE), engine_base[IN_PARAM(n, P_IN1_RESPONSE)]);
        float a = b < 0.0f ? -b : b;
        if (response == 1) a = a * a;
        else if (response == 2 && a > 0.0f) a = exp2f_fast(0.5f * log2f_fast(a));
        b = b < 0.0f ? -a : a;
        int uni = (int)param_to_value(IN_PARAM(n, P_IN1_POLARITY), engine_base[IN_PARAM(n, P_IN1_POLARITY)]);
        float out = uni ? 0.5f * (b + 1.0f) : b;
        out *= param_to_value(IN_LEVEL(n), engine_base[IN_LEVEL(n)]) * 0.01f;
        float ms = param_to_value(IN_PARAM(n, P_IN1_SMOOTH), engine_base[IN_PARAM(n, P_IN1_SMOOTH)]);
        if (ms > 0.0f) {
            float k = dt * 1000.0f / ms;
            state[n] += (k > 1.0f ? 1.0f : k) * (out - state[n]);
        } else {
            state[n] = out;
        }
        in[src[n]] = state[n];
    }
}

/* Diagnostics (remote STATUS): the largest block load since the last read
   and the number of blocks over 100 % (each one an audible glitch). */
static volatile uint32_t diag_max, diag_overruns;
/* Profiler (remote 18): CPU cycles per engine stage since the last read. */
#define PROF_STAGES 16
static volatile uint32_t prof[PROF_STAGES], prof_blocks;
static uint32_t prof_t;
#define PROF(n) do { uint32_t now_ = victor_cycles(); prof[n] += now_ - prof_t; prof_t = now_; } while (0)
/* Last resort (after the model governor, romcore.h): if blocks keep running
   over 95 % (20 in a row, ~10 ms), fade the chorus and reverb out (~50 ms)
   until the load has stayed under 70 % for ~0.5 s. A stalled main loop would
   stop USB and the UI and let the watchdog reset the module. */
static float fx_relief = 1.0f;              /* 1 = effects as set, 0 = shed */
static int fx_shed;
/* Diagnostics: the model's raw output at the full rate, from the next note
   start after engine_diag_capture_arm() (remote 16 / 17). */
#define DIAG_CAP 16384u
static int16_t diag_cap[DIAG_CAP] VICTOR_DMA;      /* SRAM1: off the CPU-critical memories */
static volatile uint32_t diag_cap_n;
static volatile int diag_cap_state;          /* 0 idle, 1 armed, 2 recording, 3 full */

/* X / Y OUT pitch CV (engine_set_out_calibration, engine_xy_override). */
static out_calibration outcal = {{409.5f, 409.5f}, {2047.5f, 2047.5f}}, outcal_next;
static volatile int outcal_pending;
static volatile int xy_override[2] = {-1, -1};
static float pitch_midi = 60.0f, pitch_seq = 60.0f, pitch_qnt = 60.0f;

void engine_set_out_calibration(const out_calibration *c)
{
    while (outcal_pending) { }
    outcal_next = *c;
    VICTOR_DMB();
    outcal_pending = 1;
}

void engine_xy_override(int channel, int code)
{
    if (channel >= 0 && channel < 2) xy_override[channel] = code < 0 ? -1 : (code > 4095 ? 4095 : code);
}

static void render(float *out, unsigned frames)
{
    if (outcal_pending) { outcal = outcal_next; outcal_pending = 0; }
    prof_t = victor_cycles();
    {
        uint32_t prev = audio_dma_load_permille();     /* the block before this one */
        if (prev > diag_max) diag_max = prev;
        if (prev >= 1000u) diag_overruns = diag_overruns + 1u;
        /* CPU governor (romcore.h): step up at once when a block runs long,
           back down one level after ~0.1 s of headroom. */
        static unsigned calm;
        extern volatile uint8_t rom_cpu_shed;
        extern volatile uint32_t rom_fill_budget;
        rom_fill_budget = rom_cpu_shed >= 2 ? 16u : 32u;    /* flash chunks this block (~11 us each) */
        if (prev >= 1000u) { rom_cpu_shed = 3; calm = 0; }
        else if (prev > 800u) { if (rom_cpu_shed < 3) rom_cpu_shed = (uint8_t)(rom_cpu_shed + 1u); calm = 0; }
        else if (prev < 600u && rom_cpu_shed) { if (++calm > 200u) { rom_cpu_shed = (uint8_t)(rom_cpu_shed - 1u); calm = 0; } }
        else calm = 0;
        static unsigned hot, cool;
        if (prev > 950u) { cool = 0; if (++hot >= 20u) fx_shed = 1; }
        else { hot = 0; if (prev < 700u && fx_shed && ++cool > 1000u) { fx_shed = 0; cool = 0; } }
    }
    if (calibration_pending) {
        calibration_active = calibration_next;
        calibration_scale = 24.0f / ((float)calibration_active.three - (float)calibration_active.one);
        calibration_enabled = 1;
        calibration_pending = 0;
    }
    float rate = (float)audio_dma_rate();
    float dt = (float)frames / rate;

    if (motion_pending) {
        motion[motion_gen] = motion_value;
        motion_pending = 0;
    }
    if (route_pending) {
        matrix.routes[route_slot] = route_value;
        mod_update_order(&matrix);
        route_pending = 0;
    }
    if (morph_pending) {
        morph_valid = morph_next_valid;
        if (morph_valid) for (unsigned p = 0; p < P_COUNT; ++p) morph_b[p] = morph_next[p];
        morph_pending = 0;
    }
    float base[P_COUNT];
    effective_base(base);
    int want_model = (int)param_to_value(P_MODEL, base[P_MODEL]);
    if (want_model < 0 || want_model >= MODEL_COUNT) want_model = 0;
    if ((sound_pending || want_model != current_model) && !fading_out && fade >= 1.0f) fading_out = 1;
    if (fading_out && fade <= 0.0f) {
        /* Silent: apply a pending patch, or switch model, then fade back in. */
        if (sound_pending) {
            for (unsigned p = 0; p < P_COUNT; ++p) engine_base[p] = sound_value.base[p];
            for (unsigned r = 0; r < MOD_ROUTES; ++r) matrix.routes[r] = sound_value.routes[r];
            for (unsigned g = 0; g < 8; ++g) motion[g] = sound_value.motion[g];
            for (unsigned i = 0; i < SEQ_STEPS; ++i) { seq_notes[i] = sound_value.seq_note[i]; seq_flags[i] = sound_value.seq_flags[i]; }
            mod_update_order(&matrix);
            effective_base(base);
            for (unsigned p = 0; p < P_COUNT; ++p) smoothed[p] = base[p];
            want_model = (int)param_to_value(P_MODEL, base[P_MODEL]);
            if (want_model < 0 || want_model >= MODEL_COUNT) want_model = 0;
            sound_pending = 0;
        }
        current_model = want_model;
        models[current_model]->reset();
        fading_out = 0;
    }

    PROF(0);
    /* Inputs. Joystick axes read inverted (confirmed on hardware). */
    float in[SRC_COUNT] = {0};
    in[SRC_JOY_X] = -bipolar(analog_scan_adc1(ANALOG_JOY_X));
    in[SRC_JOY_Y] = -bipolar(analog_scan_adc1(ANALOG_JOY_Y));
    for (int a = 0; a < 2; ++a) {
        float live = in[SRC_JOY_X + a];
        joy_live[a] = live;
        if (joy_hold) {                                   /* the UI has the stick */
            joy_waiting[a] = 1;
            joy_side[a] = live - joy_frozen[a];
            in[SRC_JOY_X + a] = joy_frozen[a];
        } else if (joy_waiting[a]) {                      /* soft takeover */
            float side = live - joy_frozen[a];
            if (fabsf_fast(side) < 0.03f || (side > 0.0f) != (joy_side[a] > 0.0f)) joy_waiting[a] = 0;
            else in[SRC_JOY_X + a] = joy_frozen[a];
        } else {
            joy_frozen[a] = live;
        }
    }
    in[SRC_X_IN] = x_patched ? bipolar(analog_scan_adc1(ANALOG_X_IN)) : 0.0f;
    in[SRC_Y_IN] = y_patched ? bipolar(analog_scan_adc1(ANALOG_Y_IN)) : 0.0f;
    in[SRC_FM_KNOB] = (float)analog_scan_adc1(ANALOG_FM_KNOB) / 65535.0f;
    in[SRC_FM_IN] = bipolar(analog_scan_adc1(ANALOG_FM_IN));
    uint16_t voct_raw = analog_scan_adc2();
    in[SRC_VOCT_IN] = bipolar(voct_raw);
    /* Motion capture: every 16th block (~131 Hz). */
    if (rec_active) {
        rec_last_x = in[SRC_JOY_X];
        rec_last_y = in[SRC_JOY_Y];
        if (++rec_div >= 16u) {
            rec_div = 0;
            if (rec_count < MOTION_CAPTURE_MAX) {
                rec_x[rec_count] = (int8_t)(clampf(in[SRC_JOY_X], -1.0f, 1.0f) * 127.0f);
                rec_y[rec_count] = (int8_t)(clampf(in[SRC_JOY_Y], -1.0f, 1.0f) * 127.0f);
                ++rec_count;
            }
        }
    }
    PROF(11);
    condition_inputs(in, dt);
    in[SRC_X] = x_patched ? in[SRC_X_IN] : in[SRC_JOY_X];
    in[SRC_Y] = y_patched ? in[SRC_Y_IN] : in[SRC_JOY_Y];

    PROF(12);
    /* Gate: GATE IN with hysteresis, OR the joystick press. */
    /* GATE IN's input stage inverts (0 V reads high, unplugged too): read it
       the right way up. */
    float g = 1.0f - (float)analog_scan_adc1(ANALOG_GATE_IN) / 65535.0f;
    if (gate_level < 0.5f && g > 0.6f) gate_level = 1.0f;
    else if (gate_level > 0.5f && g < 0.4f) gate_level = 0.0f;
    /* GATE IN only counts when a cable is in (jack detect): unplugged it reads
       high, which held the gate on so the joystick press made no edge. */
    static int gate_in_prev;
    int gate_in = gate_patched && gate_level > 0.5f;
    int gate_in_rising = gate_in && !gate_in_prev;
    gate_in_prev = gate_in;
    /* SYSTEM > GATE IN = TRIGGER: a pulse becomes a gate as long as ENV 1's
       attack + decay (the volume envelope in the presets); sample models with
       SF2 envelopes also hold each layer until its own decay is done. */
    int trig_mode = settings_gate_mode() == GATE_MODE_TRIGGER;
    if (trig_mode) {
        static float trig_left;
        if (gate_in_rising) {
            float ad = param_to_value(ENV_PARAM(0, P_ENV1_ATTACK), engine_base[ENV_PARAM(0, P_ENV1_ATTACK)]) +
                       param_to_value(ENV_PARAM(0, P_ENV1_DECAY), engine_base[ENV_PARAM(0, P_ENV1_DECAY)]);
            trig_left = clampf(ad, 0.005f, 10.0f);
        } else if (trig_left > 0.0f) trig_left -= dt;
        gate_in = trig_left > 0.0f;
    }

    /* SEQ / ARP (seq.c): while on it owns the gate (GATE IN is its clock when
       CLOCK = GATE IN); the joystick press still gates by hand. */
    {
        uint8_t held[16];
        unsigned hn = held_count < 16u ? held_count : 16u;
        for (unsigned i = 0; i < hn; ++i) held[i] = held_order[i];
        uint32_t ticks = midi_ticks_in, starts = midi_starts_in;
        seq_input si = {
            .notes = seq_notes, .flags = seq_flags, .base = base, .mod = matrix.dest,
            .held = held, .held_count = hn, .gate_in_rising = gate_in_rising,
            .midi_ticks = midi_running ? ticks - midi_ticks_seen : 0u,
            .midi_start = starts != midi_starts_seen, .dt = dt,
        };
        midi_ticks_seen = ticks;
        midi_starts_seen = starts;
        seq_process(&si, &seq);
        clock_out_ticks += seq.clock_ticks;
    }
    PROF(13);
    in[SRC_SEQ] = seq.cv;
    int clocked_by_gate = seq.active && (int)param_to_value(P_SEQ_CLOCK, base[P_SEQ_CLOCK]) == CLOCK_GATE;
    int gate = seq.active ? (seq.gate || joystick_pressed() || (gate_in && !clocked_by_gate))
                          : (gate_in || joystick_pressed() || midi_gate);
    /* The joystick press is a trigger button too: pressing it always restarts
       the envelopes, even while GATE IN (or a MIDI note) already holds the
       gate high. */
    static int joy_prev;
    int joy = joystick_pressed(), joy_rising = joy && !joy_prev;
    joy_prev = joy;
    /* A MIDI note-on while a note is held starts a new note (legato keys
       still move the pitch of other sources' gates). */
    uint32_t ons = midi_note_ons;
    int midi_retrig = ons != midi_note_ons_seen && midi_gate && !seq.active;
    midi_note_ons_seen = ons;
    int rising = (gate && !gate_state) || (gate && seq.retrigger) || joy_rising || midi_retrig ||
                 (trig_mode && gate_in_rising && !seq.active), falling = !gate && gate_state;
    if (rising) {                                   /* the note's gate source decides how it ends */
        extern volatile uint8_t rom_trigger_mode;
        rom_trigger_mode = (uint8_t)(trig_mode && gate_in_rising);
    }
    gate_state = gate;
    in[SRC_GATE] = (float)gate;

    mod_process(&matrix, in, base, rising, falling, dt);
    PROF(14);
    morph_amount = clampf(base[P_MORPH] + matrix.dest[P_MORPH], 0.0f, 1.0f);

    /* SYSTEM > LEVEL ENV (settings.h): AUTO = open while GATE IN has no cable
       (jack detect only), IGNORE = always open, ENVELOPE = never. "Open":
       envelopes routed to LEVEL count as 1, so the sound runs at its level
       (for an external VCA). Plugging or unplugging the gate cable fades
       between the two over 50 ms (no click). */
    {
        static float open_k = 1.0f;
        int mode = settings_level_env();
        int open = mode == LEVEL_ENV_IGNORE || (mode == LEVEL_ENV_AUTO && !gate_patched);
        float step = dt * 20.0f;
        open_k = open ? (open_k + step > 1.0f ? 1.0f : open_k + step) : (open_k - step < 0.0f ? 0.0f : open_k - step);
        if (open_k > 0.0f) {
            float sum = 0.0f;
            for (unsigned r = 0; r < MOD_ROUTES; ++r) {
                const mod_route *rt = &matrix.routes[r];
                if (!rt->enabled || rt->dest != P_LEVEL) continue;
                int env = rt->source >= SRC_ENV1 && rt->source <= SRC_ENV4;
                sum += rt->offset + rt->depth * (env ? 1.0f : matrix.source[rt->source]);
            }
            matrix.dest[P_LEVEL] += open_k * (sum - matrix.dest[P_LEVEL]);
        }
    }

    PROF(15);
    /* Smoothing toward base + modulation, per parameter time constant: the
       sound parameters, then VECTOR's per-wave tuning. */
    for (unsigned p = 0; p < P_WAVE_D_FINE + 1u; p = p + 1u == P_LFO1_RATE ? P_WAVE_A_COARSE : p + 1u) {
        const param_desc *d = param_get((param_id)p);
        float target = clampf(base[p] + matrix.dest[p], 0.0f, 1.0f);
        if (!d || d->smooth_ms <= 0.0f) { smoothed[p] = target; continue; }
        float a = dt * 1000.0f / d->smooth_ms;
        smoothed[p] += (a > 1.0f ? 1.0f : a) * (target - smoothed[p]);
    }

    PROF(1);
    /* Pitch (TUNE page), as a MIDI note number: KNOB BASE + V/OCT knob over
       KNOB RANGE octaves + TRANSPOSE + COARSE (+ the calibrated V/OCT jack at
       12 semitones/volt), optionally quantised to a scale, then + FINE.
       Defaults (C1, 5 octaves) match the earlier fixed mapping. LOW FREQ
       shifts everything down 7 octaves for LFO-rate use. */
    float knob = (float)analog_scan_adc1(ANALOG_VOCT_KNOB) / 65535.0f;
    float note = param_to_value(P_KNOB_BASE, engine_base[P_KNOB_BASE]) +
                 12.0f * param_to_value(P_KNOB_RANGE, engine_base[P_KNOB_RANGE]) * knob +
                 param_to_value(P_TRANSPOSE, engine_base[P_TRANSPOSE]) +
                 param_to_value(P_COARSE, smoothed[P_COARSE]);
    if (calibration_enabled)
        note += 12.0f + ((float)voct_raw - (float)calibration_active.one) * calibration_scale;
    if ((int)param_to_value(P_MIDI_PITCH, engine_base[P_MIDI_PITCH]) && !seq.replaces_midi) note += (float)(midi_note - 60);
    note += seq.note;
    note = scale_quantize(note, (int)param_to_value(P_SCALE, engine_base[P_SCALE]));
    /* Pitch CV for X / Y OUT (OUTPUT_PITCH_*): MIDI, MIDI + SEQ, the whole
       quantised pitch (before FINE and LOW FREQ). */
    pitch_midi = (float)midi_note;
    pitch_seq = (seq.replaces_midi ? 60.0f : (float)midi_note) + seq.note;
    pitch_qnt = note;
    note += param_to_value(P_FINE, smoothed[P_FINE]) * 0.01f;
    if ((int)param_to_value(P_LOW_FREQ, engine_base[P_LOW_FREQ])) note -= 84.0f;
    float freq = 440.0f * exp2f_fast(clampf((note - 69.0f) / 12.0f, -20.0f, 20.0f));
    freq = clampf(freq, 0.01f, 0.45f * rate);
    /* Multi models: each part's COARSE / FINE as a ratio (other models: 1). */
    float ratio[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    if (models[current_model]->parts)
        for (int s = 0; s < 4; ++s) {
            float st = param_to_value(WAVE_COARSE(s), smoothed[WAVE_COARSE(s)]) + 0.01f * param_to_value(WAVE_FINE(s), smoothed[WAVE_FINE(s)]);
            if (st != 0.0f) ratio[s] = exp2f_fast(st * (1.0f / 12.0f));
            if (freq * ratio[s] > 0.45f * rate) ratio[s] = 0.45f * rate / freq;
        }

    PROF(2);
    model_frame frame = {
        .freq_hz = freq, .sample_rate = rate,
        .timbre = param_to_value(P_TIMBRE, smoothed[P_TIMBRE]) * 0.01f,
        .color = param_to_value(P_COLOR, smoothed[P_COLOR]) * 0.01f,
        .x = param_to_value(P_VEC_X, smoothed[P_VEC_X]) * 0.01f,
        .y = param_to_value(P_VEC_Y, smoothed[P_VEC_Y]) * 0.01f,
        .gate_rising = rising, .gate_high = gate, .gate_connected = gate_patched,
        .velocity = midi_gate ? midi_velocity : 127,
    };
    static float aux[AUDIO_BLOCK];
    frame.aux = aux;
    for (int s = 0; s < 4; ++s) frame.ratio[s] = ratio[s];
    for (int w = 0; w < 4; ++w) frame.wave_value[w] = (int)param_to_value((param_id)(P_WAVE_A + w), base[P_WAVE_A + w]);
    if (models[current_model]->choice_names == basic_wave_names) {   /* FM carrier, TWIN exciters */
        for (int w = 0; w < 4; ++w) frame.seq[w] = basic_wave(frame.wave_value[w]);
        frame.seq_count = models[current_model] == &model_fm ? 1 : 4;
    }
    model_map_controls(current_model, &frame);
    aux[0] = MODEL_AUX_UNSET;
    models[current_model]->render(&frame, out, frames);
    if (diag_cap_state == 1 && rising) { diag_cap_n = 0; diag_cap_state = 2; }
    if (diag_cap_state == 2) {
        for (unsigned i = 0; i < frames && diag_cap_n < DIAG_CAP; ++i) {
            float v = clampf(out[i], -1.0f, 1.0f) * 32767.0f;
            diag_cap[diag_cap_n] = (int16_t)(v < 0.0f ? v - 0.5f : v + 0.5f);
            diag_cap_n = diag_cap_n + 1u;
        }
        if (diag_cap_n >= DIAG_CAP) diag_cap_state = 3;
    }
    PROF(3);
    /* SYSTEM > OUTPUT: MAIN FX / AUX FX feed the model's main / AUX into both
       channels (the effects make the stereo; AUX FX falls back to main for
       models without AUX); otherwise right = the model's AUX. */
    int output_mode = settings_output_mode();
    int has_aux = aux[0] != MODEL_AUX_UNSET;
    if (output_mode == OUTPUT_MODE_AUX_FX && has_aux)
        for (unsigned i = 0; i < frames; ++i) out[i] = aux[i];
    int stereo = has_aux && output_mode != OUTPUT_MODE_MAIN_FX && output_mode != OUTPUT_MODE_AUX_FX;
    if (!stereo)                                      /* one source in both channels */
        for (unsigned i = 0; i < frames; ++i) aux[i] = out[i];

    /* Filter (FLT page), before LEVEL: cutoff with modulation and key
       tracking (KEY TRACK 100% = follows the pitch, 0 at C4 = MIDI 60). */
    {
        float v[6];
        for (int k = 0; k < 6; ++k) {
            param_id id = (param_id)(P_FILTER_TYPE + k);
            v[k] = clampf(base[id] + matrix.dest[id], 0.0f, 1.0f);
        }
        filter_settings fs = {
            (int)param_to_value(P_FILTER_TYPE, base[P_FILTER_TYPE]),
            param_to_value(P_FILTER_CUTOFF, v[1]) *
                exp2f_fast(clampf(param_to_value(P_FILTER_KEYTRACK, v[3]) * 0.01f * (note - 60.0f) / 12.0f, -8.0f, 8.0f)),
            param_to_value(P_FILTER_RES, v[2]) * 0.01f, param_to_value(P_FILTER_DRIVE, v[4]) * 0.01f,
            param_to_value(P_FILTER_SPREAD, v[5]) * 0.01f,
            param_to_value(P_FILTER_INPUT, clampf(base[P_FILTER_INPUT] + matrix.dest[P_FILTER_INPUT], 0.0f, 1.0f)) * 0.01f,
        };
        filter_process(&fs, out, aux, frames, rate, stereo);
    }

    PROF(4);
    /* Scope capture (after the filter, before level/fade, so the shape is visible at any level). */
    if (scope_state == 1 || scope_state == 2) {
        scope_step = rate / freq * scope_cycles / (float)scope_points;
        for (unsigned i = 0; i < frames && scope_state != 3; ++i) {
            if (scope_state == 1) {
                if (scope_prev < 0.0f && out[i] >= 0.0f) { scope_state = 2; scope_pos = 0.0f; scope_n = 0; }
            }
            if (scope_state == 2) {
                if (scope_pos <= 0.0f) {
                    scope_buf[scope_n++] = out[i];
                    scope_pos += scope_step;
                    if (scope_n >= scope_points) scope_state = 3;
                }
                scope_pos -= 1.0f;
            }
            scope_prev = out[i];
        }
    }

    /* Level with a per-block ramp (no zipper noise), and the patch fade. */
    static float level_prev;
    float level = param_to_value(P_LEVEL, smoothed[P_LEVEL]) * 0.01f;
    float target_fade = fading_out ? 0.0f : 1.0f;
    float fade_step = dt / 0.005f;
    float next_fade = fading_out ? fade - fade_step : fade + fade_step;
    next_fade = clampf(next_fade, 0.0f, 1.0f);
    (void)target_fade;
    const float inv_frames = 1.0f / (float)frames;   /* per-sample ramps: multiply, not divide */
    for (unsigned i = 0; i < frames; ++i) {
        float t = (float)(i + 1) * inv_frames;
        float gain = (level_prev + t * (level - level_prev)) * (fade + t * (next_fade - fade));
        out[i] *= gain;
        aux[i] *= gain;
    }
    level_prev = level;
    fade = next_fade;

    PROF(5);
    /* FX (after LEVEL, so tails ring out): stereo, main = left, aux = right. */
    {
        float v[8];
        for (int k = 0; k < 8; ++k) {
            param_id id = (param_id)(P_CHORUS_MIX + k);
            v[k] = clampf(base[id] + matrix.dest[id], 0.0f, 1.0f);
        }
        {
            float step = dt / 0.05f;
            fx_relief = fx_shed ? (fx_relief - step < 0.0f ? 0.0f : fx_relief - step)
                                : (fx_relief + step > 1.0f ? 1.0f : fx_relief + step);
            v[0] *= fx_relief;                  /* chorus mix */
            v[4] *= fx_relief;                  /* reverb amount (0 bypasses it) */
        }
        fx_settings fx = {v[0], v[1], v[2], (int)param_to_value(P_REVERB_TYPE, base[P_REVERB_TYPE]),
                          v[4], v[5], v[6], v[7], 0, 0, 0, 0, 0, 0};
        /* Delay: TIME, or with SYNC a note value at the SEQ page's BPM. */
        static const float beats[13] = {0.0f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f,
                                        2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f};
        int sync = (int)param_to_value(P_DLY_SYNC, base[P_DLY_SYNC]);
        float dv[5];
        static const param_id dp[5] = {P_DLY_TIME, P_DLY_FEEDBACK, P_DLY_MIX, P_DLY_TONE, P_DLY_MOD};
        for (int k = 0; k < 5; ++k) dv[k] = clampf(base[dp[k]] + matrix.dest[dp[k]], 0.0f, 1.0f);
        fx.delay_type = (int)param_to_value(P_DLY_TYPE, base[P_DLY_TYPE]);
        fx.delay_time_s = sync > 0 && sync < 13 ? beats[sync] * 60.0f / param_to_value(P_SEQ_BPM, base[P_SEQ_BPM])
                                                : param_to_value(P_DLY_TIME, dv[0]);
        fx.delay_feedback = dv[1]; fx.delay_mix = dv[2]; fx.delay_tone = dv[3]; fx.delay_mod = dv[4];
        fx_process(&fx, out, aux, frames, rate);
    }

    PROF(6);
    /* DYN (compressor / limiter), then the patch's VOLUME and the global
       MASTER (both squared: an audio taper), ramped across the block. */
    {
        float dv[6];
        for (int k = 1; k < 6; ++k) {
            param_id id = (param_id)(P_DYN_TYPE + k);
            dv[k] = param_to_value(id, clampf(base[id] + matrix.dest[id], 0.0f, 1.0f));
        }
        dyn_settings ds = {(int)param_to_value(P_DYN_TYPE, base[P_DYN_TYPE]), dv[1], dv[2], dv[3] * 0.001f, dv[4] * 0.001f, dv[5]};
        dyn_process(&ds, out, aux, frames, rate);
        static float vol_prev = 1.0f;
        float v = clampf(base[P_VOLUME] + matrix.dest[P_VOLUME], 0.0f, 1.0f), m = (float)settings_master() * 0.01f;
        float vol = v * v * m * m;
        if (vol != 1.0f || vol_prev != 1.0f)
            for (unsigned i = 0; i < frames; ++i) {
                float g = vol_prev + (vol - vol_prev) * (float)(i + 1) * inv_frames;
                out[i] *= g;
                aux[i] *= g;
            }
        vol_prev = vol;
    }

    PROF(7);
    for (unsigned i = 0; i < frames; ++i) {           /* SCOPE capture of the final output */
        capture_sum[0] += out[i];
        capture_sum[1] += aux[i];
        if (++capture_div >= 4u) {
            uint32_t w = capture_pos % CAPTURE_LEN;
            capture[0][w] = capture_sum[0] * 0.25f;
            capture[1][w] = capture_sum[1] * 0.25f;
            capture_sum[0] = capture_sum[1] = 0.0f;
            capture_div = 0;
            capture_pos = capture_pos + 1u;
        }
    }

    PROF(8);
    /* X / Y OUT at audio rate (dac_stream.c): AUDIO MAIN / AUX per sample;
       CV sources are interpolated across the block (no 2 kHz steps). */
    {
        static float cv_prev[2];
        static uint16_t xs[AUDIO_BLOCK + 1], ys[AUDIO_BLOCK + 1];
        unsigned mode[2] = {(unsigned)param_to_value(P_X_OUT_MODE, base[P_X_OUT_MODE]),
                            (unsigned)param_to_value(P_Y_OUT_MODE, base[P_Y_OUT_MODE])};
        uint16_t *dst[2] = {xs, ys};
        for (int ch = 0; ch < 2; ++ch) {
            if (xy_override[ch] >= 0) {                    /* CALIBRATE X/Y OUT */
                for (unsigned i = 0; i < frames; ++i) dst[ch][i] = (uint16_t)xy_override[ch];
                cv_prev[ch] = 0.0f;
            } else if (mode[ch] >= OUTPUT_PITCH_MIDI && mode[ch] <= OUTPUT_PITCH_QNT) {
                float p = mode[ch] == OUTPUT_PITCH_MIDI ? pitch_midi : (mode[ch] == OUTPUT_PITCH_SEQ ? pitch_seq : pitch_qnt);
                float code = outcal.zero[ch] + outcal.per_volt[ch] * (p - 60.0f) * (1.0f / 12.0f);
                uint16_t c = (uint16_t)(code < 0.0f ? 0.0f : (code > 4095.0f ? 4095.0f : code + 0.5f));
                for (unsigned i = 0; i < frames; ++i) dst[ch][i] = c;   /* steps at once: no glide */
                cv_prev[ch] = 0.0f;
            } else if (mode[ch] == OUTPUT_AUDIO_MAIN || mode[ch] == OUTPUT_AUDIO_AUX) {
                const float *src = mode[ch] == OUTPUT_AUDIO_MAIN ? out : aux;
                for (unsigned i = 0; i < frames; ++i) dst[ch][i] = output_dac_code(src[i]);
                cv_prev[ch] = 0.0f;
            } else {
                float cv = mode[ch] == OUTPUT_VELOCITY ? (float)midi_velocity * (1.0f / 127.0f)
                                                       : output_signal((unsigned)ch, mode[ch], &matrix);
                for (unsigned i = 0; i < frames; ++i)
                    dst[ch][i] = output_dac_code(cv_prev[ch] + (cv - cv_prev[ch]) * (float)(i + 1) * inv_frames);
                cv_prev[ch] = cv;
            }
        }
        dac_stream_push(xs, ys, frames);
    }

    PROF(9);
    /* MIX OUT (the only I2S channel that reaches a jack): the left / main
       channel (OUTPUT = MAIN), or the mono mix of the pair (L+R, MAIN FX).
       X / Y OUT carry STR L / STR R above. */
    if (output_mode != OUTPUT_MODE_MAIN)
        for (unsigned i = 0; i < frames; ++i) out[i] = 0.5f * (out[i] + aux[i]);

    ++status_seq;
    for (unsigned s = 0; s < SRC_COUNT; ++s) status.source[s] = matrix.source[s];
    for (unsigned p = 0; p < P_COUNT; ++p) status.dest[p] = matrix.dest[p];
    for (unsigned r = 0; r < MOD_ROUTES; ++r) status.routes[r] = matrix.routes[r];
    status.freq_hz = freq;
    for (int g = 0; g < 4; ++g) {
        status.lfo_phase[g] = matrix.lfo[g].phase;
        status.env_stage[g] = (uint8_t)matrix.env[g].stage;
        status.env_t[g] = matrix.env[g].t;
        status.env_motion_active[g] = matrix.env[g].motion_active;
    }
    status.gate = (uint8_t)gate;
    status.seq_step = (int8_t)seq.step;
    status.x_patched = x_patched;
    status.y_patched = y_patched;
    status.gate_patched = gate_patched;
    status.dyn_reduction_db = dyn_reduction_db();
    ++status_seq;
    PROF(10);
    prof_blocks = prof_blocks + 1u;
}

void engine_init(const engine_sound *initial)
{
    mod_init(&matrix);
    fx_init();
    filter_reset();
    for (unsigned g = 0; g < 8; ++g) motion[g] = initial->motion[g];
    matrix.motion = motion;
    for (unsigned p = 0; p < P_COUNT; ++p) smoothed[p] = engine_base[p] = initial->base[p];
    for (unsigned i = 0; i < SEQ_STEPS; ++i) { seq_notes[i] = initial->seq_note[i]; seq_flags[i] = initial->seq_flags[i]; }
    for (unsigned r = 0; r < MOD_ROUTES; ++r) matrix.routes[r] = initial->routes[r];
    mod_update_order(&matrix);
    current_model = (int)param_to_value(P_MODEL, engine_base[P_MODEL]);
    if (current_model < 0 || current_model >= MODEL_COUNT) current_model = 0;
    models[current_model]->reset();
    engine_service();
}

void engine_start(void)
{
    dac_stream_start();
    audio_dma_start(render);
}

int engine_set_route(unsigned slot, const mod_route *route)
{
    if (route_pending || slot >= MOD_ROUTES || !mod_route_allowed(&matrix, slot, route)) return 0;
    route_slot = slot;
    route_value = *route;
    VICTOR_DMB();
    route_pending = 1;
    return 1;
}

int engine_load_sound(const engine_sound *s)
{
    if (sound_pending) return 0;
    sound_value = *s;
    VICTOR_DMB();
    sound_pending = 1;
    return 1;
}

int engine_busy(void)
{
    return route_pending || sound_pending || motion_pending;
}

int engine_set_motion(unsigned generator, const motion_rec *m)
{
    if (motion_pending || generator >= 8) return 0;
    motion_gen = generator;
    motion_value = *m;
    VICTOR_DMB();
    motion_pending = 1;
    return 1;
}

void engine_record_start(void)
{
    rec_active = 0;
    rec_count = 0;
    rec_div = 0;
    VICTOR_DMB();
    rec_active = 1;
}

unsigned engine_record_stop(int8_t *x, int8_t *y, uint16_t *duration_ms)
{
    rec_active = 0;
    VICTOR_DMB();
    unsigned n = rec_count;
    for (unsigned i = 0; i < n; ++i) { x[i] = rec_x[i]; y[i] = rec_y[i]; }
    /* 16 blocks of 64 frames per sample. */
    *duration_ms = (uint16_t)((uint64_t)n * 16u * AUDIO_BLOCK * 1000u / audio_dma_rate());
    return n;
}

unsigned engine_record_progress(float *x, float *y)
{
    *x = rec_last_x;
    *y = rec_last_y;
    return rec_count;
}

void engine_get_status(engine_status *out)
{
    uint32_t seq;
    do {
        seq = status_seq;
        *out = status;
    } while ((seq & 1u) || seq != status_seq);
    out->load_permille = audio_dma_load_permille();
    out->peak_permille = audio_dma_peak_permille();
}

void engine_service(void)
{
    if (models[current_model]->service) models[current_model]->service();
    /* Jack detects: read the selected HC4051 input, then move to the next. */
    static const uint8_t mux_pos[3] = {MUX_X_DETECT, MUX_Y_DETECT, MUX_GATE_DETECT};
    uint16_t v = analog_scan_mux();
    int patched = v > 0xc000u;
    if (mux_step == 0) x_patched = (uint8_t)patched;
    else if (mux_step == 1) y_patched = (uint8_t)patched;
    else gate_patched = (uint8_t)patched;
    mux_step = (mux_step + 1u) % 3u;
    analog_mux_select(mux_pos[mux_step]);
}

void engine_preview_wave(float *out, unsigned points)
{
    /* The last captured cycle; re-arms for the next frame. */
    float peak = 1e-6f;
    engine_scope(out, points, 1.0f);
    for (unsigned i = 0; i < points; ++i) { if (out[i] > peak) peak = out[i]; if (-out[i] > peak) peak = -out[i]; }
    for (unsigned i = 0; i < points; ++i) out[i] /= peak;   /* fit the preview box */
}

int engine_scope(float *out, unsigned points, float cycles)
{
    static float last[SCOPE_MAX];
    static int last_n = SCOPE_POINTS;
    int fresh = 0;
    if (points > SCOPE_MAX) points = SCOPE_MAX;
    if (scope_state == 3) {
        last_n = scope_points;
        for (int i = 0; i < last_n; ++i) last[i] = scope_buf[i];
        scope_state = 0;
        fresh = 1;
    }
    if (scope_state == 0) {
        scope_points = (int)points;
        scope_cycles = cycles;
        VICTOR_DMB();
        scope_state = 1;
    }
    for (unsigned i = 0; i < points; ++i) out[i] = last[i * (unsigned)last_n / points];
    return fresh;
}

unsigned engine_capture(float *l, float *r, unsigned n)
{
    if (n > CAPTURE_LEN) n = CAPTURE_LEN;
    uint32_t end = capture_pos;
    for (unsigned i = 0; i < n; ++i) {
        uint32_t k = (end - n + i) % CAPTURE_LEN;
        l[i] = capture[0][k];
        r[i] = capture[1][k];
    }
    return audio_dma_rate() / 4u;
}

int engine_model(void)
{
    return current_model;
}

void engine_diag_capture_arm(int now) { diag_cap_n = 0; diag_cap_state = now ? 2 : 1; }
unsigned engine_diag_capture_read(unsigned offset, int16_t *dst, unsigned n)
{
    if (diag_cap_state != 3 || offset >= DIAG_CAP) return 0;
    if (n > DIAG_CAP - offset) n = DIAG_CAP - offset;
    for (unsigned i = 0; i < n; ++i) dst[i] = diag_cap[offset + i];
    return n;
}

unsigned engine_profile_take(uint32_t *cycles, unsigned max)
{
    unsigned n = max < PROF_STAGES ? max : PROF_STAGES;
    for (unsigned i = 0; i < n; ++i) { cycles[i] = prof[i]; prof[i] = 0; }
    unsigned blocks = prof_blocks;
    prof_blocks = 0;
    return blocks;
}

void engine_diag_take(uint32_t *max_permille, uint32_t *overruns)
{
    *max_permille = diag_max;
    *overruns = diag_overruns;
    diag_max = 0;
    diag_overruns = 0;
}

void engine_joystick_hold(int hold) { joy_hold = hold; }

void engine_joystick_raw(float *x, float *y)
{
    *x = joy_live[0];
    *y = joy_live[1];
}

void engine_midi_note(int note, int velocity)
{
    int on = velocity > 0;
    static uint8_t held[128];
    static int count;
    if (note < 0 || note > 127) return;
    if (on && !held[note]) {
        held[note] = 1; ++count; midi_note = note;
        midi_velocity = velocity > 127 ? 127 : velocity;
        midi_note_ons = midi_note_ons + 1u;
        if (held_count < 16u) { held_order[held_count] = (uint8_t)note; held_count = held_count + 1u; }
    } else if (!on && held[note]) {
        held[note] = 0;
        --count;
        if (count > 0 && note == midi_note)                    /* fall back to a held note */
            for (int n = 127; n >= 0; --n) if (held[n]) { midi_note = n; break; }
        unsigned n = held_count, k = 0;                        /* drop it from the press order */
        for (unsigned i = 0; i < n; ++i) if (held_order[i] != note) held_order[k++] = held_order[i];
        held_count = k;
    }
    midi_gate = count > 0;
}

void engine_midi_realtime(uint8_t status)
{
    if (status == 0xf8u) midi_ticks_in = midi_ticks_in + 1u;
    else if (status == 0xfau || status == 0xfbu) {
        midi_running = 1;
        if (status == 0xfau) midi_starts_in = midi_starts_in + 1u;
    } else if (status == 0xfcu) midi_running = 0;
}

unsigned engine_take_clock_ticks(void)
{
    static uint32_t seen;
    uint32_t now = clock_out_ticks, n = now - seen;
    seen = now;
    return n;
}

void engine_set_seq_step(unsigned step, int note, unsigned flags)
{
    if (step >= SEQ_STEPS) return;
    seq_notes[step] = (int8_t)note;
    seq_flags[step] = (uint8_t)flags;
}

int engine_set_morph_target(const float *target)
{
    if (morph_pending) return 0;
    if (target) for (unsigned p = 0; p < P_COUNT; ++p) morph_next[p] = target[p];
    morph_next_valid = target != 0;
    VICTOR_DMB();
    morph_pending = 1;
    return 1;
}

int engine_morph_busy(void) { return morph_pending; }

void engine_morph_apply(const float *target, float amount, float *base)
{
    morph_into(target, amount, base);
}
