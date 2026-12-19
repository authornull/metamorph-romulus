/* NOTCHED SAW: a saw with a notch at the start of each cycle (after Braids'
 * CSAW), native, with much wider ranges than the Braids original:
 * TIMBRE = WIDTH: notch width, 0 .. 90 % of the cycle;
 * COLOR = DEPTH: the notch level, from a deep cut below the saw's floor (0)
 *   through a step (0.5) to a raised shelf at the top (1);
 * X = BEND: the saw segment from strongly concave (-1) through straight to
 *   convex (+1);
 * Y = TILT: the notch floor slopes down (-1) or up (+1) across its width,
 *   up to a second ramp.
 * Band-limited with polyBLEP at both jumps; a DC blocker keeps BEND and TILT
 * from shifting the level. AUX: the mirrored notch depth with a constant
 * extra bend (Palette's stereo idea), so the pair never collapses. A gate
 * rising edge restarts the cycle (as Braids). */
#include "synth/model.h"
#include "mathx.h"

static float phase, dc_l, dc_r;

static void reset(void)
{
    phase = 0.0f;
    dc_l = dc_r = 0.0f;
}

static inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

/* One sample of the naive shape (0..1 domain) and the two jump heights. */
static inline float shape(float p, float pw, float depth, float tilt, float bend, float *jump0, float *jump1)
{
    float plateau_end = depth + tilt * (pw - depth);
    *jump0 = depth - 1.0f;                    /* at p = 0: from the saw's top to the notch */
    *jump1 = pw - plateau_end;                /* at p = pw: from the notch to the saw */
    if (p < pw) return depth + tilt * (pw - depth) * (p / pw);
    float u = (p - pw) / (1.0f - pw);
    return pw + (1.0f - pw) * (u * (1.0f - bend) + bend * u * u);
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (f->gate_rising) phase = 0.0f;
    float dt = clampf(f->freq_hz / f->sample_rate, 0.0f, 0.45f);
    float pw = clampf(0.9f * clampf(f->timbre, 0.0f, 1.0f), 8.0f * dt + 0.002f, 0.9f);
    float color = clampf(f->color, 0.0f, 1.0f);
    float depth = -0.5f + 1.5f * color, depth_aux = -0.5f + 1.5f * (1.0f - color);
    float bend = clampf(f->x, -1.0f, 1.0f), bend_aux = clampf(bend + 0.35f, -1.0f, 1.0f);
    float tilt = clampf(f->y, -1.0f, 1.0f);
    float hp = clampf(6.2831853f * 8.0f / f->sample_rate, 0.0f, 1.0f);   /* DC blocker ~8 Hz */
    for (unsigned i = 0; i < frames; ++i) {
        float j0, j1, k0, k1;
        float s = shape(phase, pw, depth, tilt, bend, &j0, &j1);
        float a = shape(phase, pw, depth_aux, tilt, bend_aux, &k0, &k1);
        float q = phase - pw;
        if (q < 0.0f) q += 1.0f;
        float b0 = blep(phase, dt), b1 = blep(q, dt);
        s += 0.5f * (j0 * b0 + j1 * b1);      /* blep() is a -1..+1 residual: half the jump */
        a += 0.5f * (k0 * b0 + k1 * b1);
        float l = 2.0f * s - 1.0f, r = 2.0f * a - 1.0f;
        dc_l += hp * (l - dc_l);
        dc_r += hp * (r - dc_r);
        out[i] = clampf(0.6f * (l - dc_l), -1.0f, 1.0f);
        if (f->aux) f->aux[i] = clampf(0.6f * (r - dc_r), -1.0f, 1.0f);
        phase += dt;
        if (phase >= 1.0f) phase -= 1.0f;
    }
}

const model_desc model_csaw = {"NOTCHED SAW", reset, render, {"WIDTH", "DEPTH", "BEND", "TILT"}, {0, 0, 0, 0}, 0, 0};
