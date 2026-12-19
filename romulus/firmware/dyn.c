#include "dyn.h"
#include "mathx.h"
#include "victor_dev.h"

static float env;                 /* COMP: peak detector, linear */
static float reduction_db;

/* LIMIT with lookahead. The gain each incoming sample needs (ceiling /
   peak) is held at its minimum over the last LOOK samples (in SEG-sample
   segments, so the window is LOOK - SEG + 1 .. LOOK long), released, then
   averaged over BOX samples; the audio is played DELAY samples late. With
   BOX - 1 <= DELAY <= LOOK - SEG, every gain value in the average was held
   while the sample now playing was in its window, so the average is at or
   below what that sample needs: nothing passes the ceiling, and the gain
   moves smoothly (no flattened tops). DELAY 96 = 0.7 ms. */
#define LOOK 128
#define SEG 16
#define BOX 64
#define DELAY 96
static float look_l[LOOK] VICTOR_DTCM, look_r[LOOK] VICTOR_DTCM, look_h[BOX] VICTOR_DTCM;
static float seg_min[LOOK / SEG], hold_rel, box_sum;
static unsigned look_pos, box_pos;
static int look_ready;

static float db_to_lin(float db) { return exp2f_fast(db * 0.16609640f); }   /* 2^(dB / 6.02) */

static void look_reset(void)
{
    for (unsigned i = 0; i < LOOK; ++i) look_l[i] = look_r[i] = 0.0f;
    for (unsigned i = 0; i < BOX; ++i) look_h[i] = 1.0f;
    for (unsigned k = 0; k < LOOK / SEG; ++k) seg_min[k] = 1.0f;
    hold_rel = 1.0f;
    box_sum = (float)BOX;
    look_pos = box_pos = 0;
    look_ready = 1;
}

static void limit(const dyn_settings *s, float *l, float *r, unsigned frames, float rate)
{
    if (!look_ready) look_reset();
    /* Gain CEILING - THRESHOLD, then limiting at the CEILING (MAKEUP's row,
       0..-24 dB): a peak at THRESHOLD comes out at the ceiling, louder ones
       are held there, so lowering THRESHOLD raises the level by as much. */
    float drive = db_to_lin(-s->makeup_db - s->thresh_db), thr = db_to_lin(-s->makeup_db);
    float kr = 1.0f - exp2f_fast(-1.442695f / (s->release_s * rate));
    float g = 1.0f;
    for (unsigned i = 0; i < frames; ++i) {
        float a = l[i] * drive, b = r[i] * drive;
        float p = fabsf_fast(a) > fabsf_fast(b) ? fabsf_fast(a) : fabsf_fast(b);
        float need = p > thr ? thr / p : 1.0f;
        /* Minimum over the last LOOK samples: per-segment minima. */
        unsigned seg = look_pos / SEG;
        if (look_pos % SEG == 0 || need < seg_min[seg]) seg_min[seg] = need;
        float hold = seg_min[0];
        for (unsigned k = 1; k < LOOK / SEG; ++k) if (seg_min[k] < hold) hold = seg_min[k];
        /* Down at once, back up at RELEASE. */
        hold_rel = hold < hold_rel ? hold : hold_rel + kr * (hold - hold_rel);
        /* Average over BOX (running sum, recomputed each lap). */
        box_sum += hold_rel - look_h[box_pos];
        look_h[box_pos] = hold_rel;
        if (++box_pos == BOX) {
            box_pos = 0;
            box_sum = 0.0f;
            for (unsigned k = 0; k < BOX; ++k) box_sum += look_h[k];
        }
        g = box_sum * (1.0f / (float)BOX);
        look_l[look_pos] = a; look_r[look_pos] = b;
        unsigned rd = (look_pos + LOOK - DELAY) % LOOK;
        float da = look_l[rd], db = look_r[rd];
        if (++look_pos == LOOK) look_pos = 0;
        l[i] = clampf(da * g, -thr, thr);              /* float rounding only */
        r[i] = clampf(db * g, -thr, thr);
    }
    reduction_db = 6.0206f * log2f_fast(g);
}

void dyn_process(const dyn_settings *s, float *l, float *r, unsigned frames, float rate)
{
    if (s->type == DYN_LIMIT) { env = 0.0f; limit(s, l, r, frames, rate); return; }
    look_ready = 0;
    if (s->type != DYN_COMP) { env = 0.0f; reduction_db = 0.0f; return; }
    /* One-pole coefficients 1 - e^(-1 / (t * rate)). */
    float ka = 1.0f - exp2f_fast(-1.442695f / (s->attack_s * rate));
    float kr = 1.0f - exp2f_fast(-1.442695f / (s->release_s * rate));
    float thr = db_to_lin(s->thresh_db), inv_thr = 1.0f / thr, makeup = db_to_lin(s->makeup_db);
    float slope = 1.0f - 1.0f / (s->ratio < 1.0f ? 1.0f : s->ratio);
    float g = 1.0f;
    for (unsigned i = 0; i < frames; ++i) {
        float a = l[i], b = r[i];
        float p = fabsf_fast(a) > fabsf_fast(b) ? fabsf_fast(a) : fabsf_fast(b);
        env += (p > env ? ka : kr) * (p - env);
        g = env > thr ? exp2f_fast(-slope * log2f_fast(env * inv_thr)) : 1.0f;
        l[i] = a * g * makeup;
        r[i] = b * g * makeup;
    }
    reduction_db = 6.0206f * log2f_fast(g);
}

float dyn_reduction_db(void) { return reduction_db; }
