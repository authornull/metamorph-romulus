#include "mod.h"
#include "mathx.h"

/* ---- envelope ---- */

/* Segment shape: progress x in [0,1] -> [0,1]. curve > 0 rises fast and
 * settles slowly (exponential-like); curve < 0 starts slowly. */
static float shape(float x, float curve)
{
    x = clampf(x, 0.0f, 1.0f);
    if (curve > 0.0f) {
        float k = 1.0f + 4.0f * curve, y = 1.0f - x;
        return 1.0f - (y > 0.0f ? exp2f_fast(k * log2f_fast(y)) : 0.0f);
    }
    if (curve < 0.0f) {
        float k = 1.0f - 4.0f * curve;
        return x > 0.0f ? exp2f_fast(k * log2f_fast(x)) : 0.0f;
    }
    return x;
}

float mod_env_shape(float x, float curve)
{
    return shape(x, curve);
}

static void enter(env_state *e, env_stage stage)
{
    e->stage = stage;
    e->start = e->level;
    e->t = 0.0f;
}

float motion_sample(const motion_rec *m, int axis, float pos)
{
    if (!m || !m->duration_ms) return 0.0f;
    const int8_t *v = axis ? m->y : m->x;
    pos = clampf(pos, 0.0f, 1.0f) * (float)(MOTION_POINTS - 1);
    int i = (int)pos;
    if (i >= MOTION_POINTS - 1) return (float)v[MOTION_POINTS - 1] / 127.0f;
    float f = pos - (float)i;
    return ((float)v[i] + f * (float)(v[i + 1] - v[i])) / 127.0f;
}

float env_process(env_state *e, const env_settings *s, int rising, int falling, float dt)
{
    if (s->mode == ENV_MODE_MOTION) {
        /* One shot of the recording per rising edge; holds the last point. */
        float dur = s->motion && s->motion->duration_ms ? (float)s->motion->duration_ms * 0.001f : 0.0f;
        if (rising) { e->t = 0.0f; e->motion_active = 1; }
        if (!dur) { e->level = 0.0f; return 0.0f; }
        if (e->motion_active) {
            e->t += dt;
            if (e->t >= dur) { e->t = dur; e->motion_active = 0; }
        }
        e->level = motion_sample(s->motion, s->axis, e->t / dur);
        return e->level;
    }
    if (rising) {
        int active = e->stage != ENV_IDLE;
        if (!(active && s->retrig == RETRIG_IGNORE)) {
            if (s->retrig == RETRIG_FROM_ZERO) e->level = 0.0f;
            enter(e, ENV_ATTACK);
        }
    }
    /* A falling edge ends a gated envelope from any stage, including one
       started in this same block (a short trigger). */
    if (falling && s->mode == ENV_MODE_GATE_ADSR &&
        (e->stage == ENV_ATTACK || e->stage == ENV_DECAY || e->stage == ENV_SUSTAIN))
        enter(e, ENV_RELEASE);

    e->t += dt;
    float sustain = s->mode == ENV_MODE_GATE_ADSR ? clampf(s->sustain, 0.0f, 1.0f) : 0.0f;
    for (int guard = 0; guard < 4; ++guard) {   /* allow several segments per block */
        switch (e->stage) {
        case ENV_IDLE:
            e->level = 0.0f;
            return 0.0f;
        case ENV_ATTACK: {
            float d = s->attack > 1e-4f ? s->attack : 1e-4f;
            if (e->t < d) { e->level = e->start + (1.0f - e->start) * shape(e->t / d, s->curve); return e->level; }
            e->t -= d; e->level = 1.0f; e->start = 1.0f; e->stage = ENV_DECAY;
            continue;
        }
        case ENV_DECAY: {
            float d = s->decay > 1e-4f ? s->decay : 1e-4f;
            if (e->t < d) { e->level = 1.0f + (sustain - 1.0f) * shape(e->t / d, s->curve); return e->level; }
            e->t -= d; e->level = sustain; e->start = sustain;
            e->stage = s->mode == ENV_MODE_GATE_ADSR ? ENV_SUSTAIN : ENV_IDLE;
            continue;
        }
        case ENV_SUSTAIN:
            e->level = sustain;
            return e->level;
        case ENV_RELEASE: {
            float d = s->release > 1e-4f ? s->release : 1e-4f;
            if (e->t < d) { e->level = e->start * (1.0f - shape(e->t / d, s->curve)); return e->level; }
            e->level = 0.0f; e->stage = ENV_IDLE;
            return 0.0f;
        }
        }
    }
    return e->level;
}

/* ---- LFO ---- */

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *s = x;
}

static float random_bipolar(uint32_t *s)
{
    return (float)(xorshift(s) >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

void lfo_init(lfo_state *l)
{
    l->phase = 0.0f;
    l->rng = LFO_SEED;
    l->held = l->smoothed = random_bipolar(&l->rng);
}

float lfo_process(lfo_state *l, const lfo_settings *s, int reset, float dt)
{
    if (reset) lfo_init(l);
    if (s->shape == LFO_MOTION) {
        /* Loop of the recording; RATE scales speed (1 Hz = as recorded). */
        float dur = s->motion && s->motion->duration_ms ? (float)s->motion->duration_ms * 0.001f : 0.0f;
        if (!dur) return 0.0f;
        l->phase += clampf(s->rate_hz, 0.0f, 1000.0f) * dt / dur;
        l->phase -= floorf_fast(l->phase);
        float p = l->phase + s->phase_offset;
        return motion_sample(s->motion, s->axis, p - floorf_fast(p));
    }
    float inc = clampf(s->rate_hz, 0.0f, 1000.0f) * dt;
    l->phase += inc;
    if (l->phase >= 1.0f) {
        l->phase -= floorf_fast(l->phase);
        l->held = random_bipolar(&l->rng);    /* new step once per cycle */
    }
    float p = l->phase + s->phase_offset;
    p -= floorf_fast(p);
    float v;
    switch (s->shape) {
    case LFO_SINE: v = sin2pi(p); break;
    case LFO_TRI: v = 1.0f - 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f); break;
    case LFO_SAW: v = 1.0f - 2.0f * p; break;
    case LFO_RAMP: v = 2.0f * p - 1.0f; break;
    case LFO_PULSE: v = p < clampf(s->width, 0.01f, 0.99f) ? 1.0f : -1.0f; break;
    default: {
        /* One-pole glide toward the held value; time = smooth * period. */
        float tau = s->smooth * (s->rate_hz > 1e-3f ? 1.0f / s->rate_hz : 1000.0f);
        float a = tau > dt ? dt / tau : 1.0f;
        l->smoothed += a * (l->held - l->smoothed);
        v = l->smoothed;
        break;
    }
    }
    return s->unipolar ? 0.5f * (v + 1.0f) : v;
}

/* ---- matrix ---- */

static const char *const source_names[SRC_COUNT] = {
    "NONE", "X", "Y", "JOY X", "JOY Y", "X IN", "Y IN", "FM IN", "V/OCT IN", "GATE",
    "LFO 1", "LFO 2", "LFO 3", "LFO 4", "ENV 1", "ENV 2", "ENV 3", "ENV 4", "FM KNOB", "SEQ",
};

const char *mod_source_name(mod_source s)
{
    return (unsigned)s < SRC_COUNT ? source_names[s] : "?";
}

/* Generator index 0-3 = LFO 1-4, 4-7 = ENV 1-4; -1 if not a generator. */
static int generator_of_source(unsigned s)
{
    if (s >= SRC_LFO1 && s <= SRC_LFO4) return (int)(s - SRC_LFO1);
    if (s >= SRC_ENV1 && s <= SRC_ENV4) return 4 + (int)(s - SRC_ENV1);
    return -1;
}

static int generator_of_param(unsigned p)
{
    if (p >= P_LFO1_RATE && p < P_LFO1_RATE + 32) return (int)((p - P_LFO1_RATE) / 8);
    if (p >= P_ENV1_MODE && p < P_ENV1_MODE + 32) return 4 + (int)((p - P_ENV1_MODE) / 8);
    return -1;
}

/* Topological sort of generator dependencies; returns 0 on a cycle. */
static int sort_generators(const mod_route *routes, uint8_t order[8])
{
    uint8_t edge[8][8] = {{0}}, indeg[8] = {0}, done[8] = {0};
    for (unsigned r = 0; r < MOD_ROUTES; ++r) {
        if (!routes[r].enabled) continue;
        int from = generator_of_source(routes[r].source), to = generator_of_param(routes[r].dest);
        if (from >= 0 && to >= 0 && !edge[from][to]) { edge[from][to] = 1; ++indeg[to]; }
    }
    for (unsigned n = 0; n < 8; ++n) {
        int pick = -1;
        for (int g = 0; g < 8 && pick < 0; ++g) if (!done[g] && !indeg[g]) pick = g;
        if (pick < 0) return 0;
        done[pick] = 1;
        order[n] = (uint8_t)pick;
        for (int g = 0; g < 8; ++g) if (edge[pick][g]) --indeg[g];
    }
    return 1;
}

void mod_init(mod_matrix *m)
{
    for (unsigned i = 0; i < MOD_ROUTES; ++i) m->routes[i] = (mod_route){0};
    for (unsigned i = 0; i < 4; ++i) { m->env[i] = (env_state){0}; lfo_init(&m->lfo[i]); }
    m->motion = 0;
    for (unsigned i = 0; i < SRC_COUNT; ++i) m->source[i] = 0.0f;
    for (unsigned i = 0; i < P_COUNT; ++i) { m->dest[i] = 0.0f; m->routed[i] = 0; }
    mod_update_order(m);
}

int mod_route_allowed(const mod_matrix *m, unsigned slot, const mod_route *route)
{
    if (slot >= MOD_ROUTES || route->source >= SRC_COUNT) return 0;
    if (route->enabled) {
        const param_desc *d = param_get((param_id)route->dest);
        if (!d || !d->modulatable || route->source == SRC_NONE) return 0;
    }
    mod_route trial[MOD_ROUTES];
    uint8_t order[8];
    for (unsigned i = 0; i < MOD_ROUTES; ++i) trial[i] = m->routes[i];
    trial[slot] = *route;
    return sort_generators(trial, order);
}

void mod_update_order(mod_matrix *m)
{
    if (!sort_generators(m->routes, m->order)) {
        /* Cannot happen if edits go through mod_route_allowed(); stay safe. */
        for (unsigned i = 0; i < MOD_ROUTES; ++i)
            if (generator_of_source(m->routes[i].source) >= 0) m->routes[i].enabled = 0;
        sort_generators(m->routes, m->order);
    }
    for (unsigned p = 0; p < P_COUNT; ++p) m->routed[p] = 0;
    for (unsigned r = 0; r < MOD_ROUTES; ++r)
        if (m->routes[r].enabled && m->routes[r].dest < P_COUNT) m->routed[m->routes[r].dest] = 1;
}

static float route_sum(const mod_matrix *m, unsigned dest)
{
    if (!m->routed[dest]) return 0.0f;             /* most params: no route, no scan */
    float sum = 0.0f;
    for (unsigned r = 0; r < MOD_ROUTES; ++r) {
        const mod_route *rt = &m->routes[r];
        if (rt->enabled && rt->dest == dest) sum += rt->offset + rt->depth * m->source[rt->source];
    }
    return sum;
}

float mod_value(const mod_matrix *m, const float *base, param_id id)
{
    return clampf(base[id] + m->dest[id], 0.0f, 1.0f);
}

/* Generator settings in display units. param_to_value (exp / log curves) runs
   only when a setting's normalised value changes: the same result, without
   64 conversions per block. Audio interrupt only. */
static float pv_in[P_COUNT], pv_out[P_COUNT];
static uint8_t pv_ok[P_COUNT];

static float pv(const mod_matrix *m, const float *base, param_id id)
{
    float n = clampf(base[id] + m->dest[id], 0.0f, 1.0f);
    if (pv_ok[id] && pv_in[id] == n) return pv_out[id];
    pv_in[id] = n;
    pv_out[id] = param_to_value(id, n);
    pv_ok[id] = 1;
    return pv_out[id];
}

void mod_process(mod_matrix *m, const float *inputs, const float *base, int gate_rising,
                 int gate_falling, float dt)
{
    for (unsigned s = 0; s < SRC_COUNT; ++s)
        if (generator_of_source(s) < 0) m->source[s] = s == SRC_NONE ? 0.0f : inputs[s];
    for (unsigned n = 0; n < 8; ++n) {
        unsigned g = m->order[n];
        unsigned first = g < 4 ? P_LFO1_RATE + 8 * g : P_ENV1_MODE + 8 * (g - 4);
        for (unsigned p = first; p < first + 8; ++p) m->dest[p] = route_sum(m, p);
        if (g < 4) {
            lfo_settings s = {
                .shape = (lfo_shape)pv(m, base, LFO_PARAM(g, P_LFO1_SHAPE)),
                .rate_hz = pv(m, base, LFO_PARAM(g, P_LFO1_RATE)),
                .width = pv(m, base, LFO_PARAM(g, P_LFO1_WIDTH)) * 0.01f,
                .phase_offset = pv(m, base, LFO_PARAM(g, P_LFO1_PHASE)) / 360.0f,
                .gate_reset = (uint8_t)pv(m, base, LFO_PARAM(g, P_LFO1_RESET)),
                .unipolar = (uint8_t)pv(m, base, LFO_PARAM(g, P_LFO1_POLARITY)),
                .smooth = pv(m, base, LFO_PARAM(g, P_LFO1_SMOOTH)) * 0.01f,
                .motion = m->motion ? &m->motion[g] : 0,
                .axis = (uint8_t)pv(m, base, LFO_PARAM(g, P_LFO1_AXIS)),
            };
            m->source[SRC_LFO1 + g] = lfo_process(&m->lfo[g], &s, s.gate_reset && gate_rising, dt);
        } else {
            unsigned e = g - 4;
            env_settings s = {
                .mode = (env_mode)pv(m, base, ENV_PARAM(e, P_ENV1_MODE)),
                .attack = pv(m, base, ENV_PARAM(e, P_ENV1_ATTACK)),
                .decay = pv(m, base, ENV_PARAM(e, P_ENV1_DECAY)),
                .sustain = pv(m, base, ENV_PARAM(e, P_ENV1_SUSTAIN)) * 0.01f,
                .release = pv(m, base, ENV_PARAM(e, P_ENV1_RELEASE)),
                .curve = pv(m, base, ENV_PARAM(e, P_ENV1_CURVE)) * 0.01f,
                .retrig = (env_retrig)pv(m, base, ENV_PARAM(e, P_ENV1_RETRIG)),
                .motion = m->motion ? &m->motion[4 + e] : 0,
                .axis = (uint8_t)pv(m, base, ENV_PARAM(e, P_ENV1_AXIS)),
            };
            m->source[SRC_ENV1 + e] = env_process(&m->env[e], &s, gate_rising, gate_falling, dt);
        }
    }
    for (unsigned p = 0; p < P_LFO1_RATE; ++p) m->dest[p] = route_sum(m, p);
    /* Everything after the generators (FX, filter, SEQ, MORPH, ...): one pass
       over the routes. These used to be left at 0, so modulating them did
       nothing (found with the filter). */
    for (unsigned p = P_KNOB_RANGE; p < P_COUNT; ++p) m->dest[p] = 0.0f;
    for (unsigned r = 0; r < MOD_ROUTES; ++r) {
        const mod_route *rt = &m->routes[r];
        if (rt->enabled && rt->dest >= P_KNOB_RANGE && rt->dest < P_COUNT)
            m->dest[rt->dest] += rt->offset + rt->depth * m->source[rt->source];
    }
}
