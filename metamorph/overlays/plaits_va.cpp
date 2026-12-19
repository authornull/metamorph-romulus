/* Plaits virtual-analog engine wrapper. The engine and its dependent source
 * retain Emilie Gillet's MIT notices in the upstream reference checkout. */
#include <new>
#include <stdint.h>
extern "C" {
#include "synth/model.h"
}
#include "mathx.h"
#ifdef PALETTE_ENGINE
#include PALETTE_HEADER
using EngineType = plaits::PALETTE_ENGINE;
#elif defined(STOCK_ENGINE)
#include STOCK_HEADER
using EngineType = plaits::STOCK_ENGINE;
#else
#include "plaits/dsp/engine/virtual_analog_engine.h"
using EngineType = plaits::VirtualAnalogEngine;
#endif
#include "stmlib/utils/buffer_allocator.h"
#ifdef VICTOR_LIMITER
#include "stmlib/dsp/limiter.h"
static stmlib::Limiter limiter, limiter_aux;
/* One copy of the (inline) limiter code for both channels: packages are
   tight in their flash slots. */
__attribute__((noinline)) static void limit(stmlib::Limiter &l, float *x) { l.Process(VICTOR_GAIN, x, 24); }
#endif

/* Module state lives in the same fixed-address overlay as the code. */
alignas(EngineType) static unsigned char object_mem[sizeof(EngineType)];
static EngineType *osc;
#ifndef VICTOR_ARENA_SIZE
#define VICTOR_ARENA_SIZE 1024
#endif
static unsigned char arena[VICTOR_ARENA_SIZE] __attribute__((aligned(8)));
static float block[24], aux[24], points[4], points_aux[4], pos;
static unsigned index_in_block;
static bool pending_trigger;
static int gate_flags;
#ifndef PALETTE_ENGINE
static float aux_blend;
#endif
static plaits::EngineParameters params;

/* One 48 kHz sample, stereo: main and the engine's AUX (Plaits' AUX is an
   alternate signal; Palette's engines even have stereo variants). Stock
   Plaits engines keep Y as the OUT/AUX crossfade on main (as before), so
   MIX OUT in OUTPUT = MAIN is unchanged; Palette engines use Y for MACRO. */
static float next_sample(float *right)
{
    if (index_in_block >= 24) {
        bool enveloped = false;
        params.trigger = gate_flags | (pending_trigger ? plaits::TRIGGER_RISING_EDGE : 0);
        pending_trigger = false;
        osc->Render(params, block, aux, 24, &enveloped);
#ifdef VICTOR_LIMITER
        limit(limiter, block);
        limit(limiter_aux, aux);
#else
        for (unsigned i = 0; i < 24; ++i) { block[i] *= VICTOR_GAIN; aux[i] *= VICTOR_GAIN; }
#endif
        index_in_block = 0;
    }
    unsigned i = index_in_block++;
#ifdef PALETTE_ENGINE
    *right = aux[i];
    return block[i];
#else
    *right = aux[i];
    return block[i] + aux_blend * (aux[i] - block[i]);
#endif
}

extern "C" void overlay_reset()
{
    stmlib::BufferAllocator alloc(arena, sizeof(arena));
    osc = new (object_mem) EngineType();
    osc->Init(&alloc);
#ifdef VICTOR_LOAD_WAVES
    osc->LoadUserData(0);
#endif
    /* Plaits calls Reset when selecting an engine; some models, including
       Swarm, initialize essential per-voice state there rather than Init. */
    osc->Reset();
#ifdef VICTOR_LIMITER
    limiter.Init();
    limiter_aux.Init();
#endif
    params = {};
    params.note = 57.0f; params.timbre = params.morph = params.harmonics = 0.5f;
    params.accent = 1.0f;
    index_in_block = 24; pos = 0.0f; pending_trigger = false; gate_flags = plaits::TRIGGER_UNPATCHED;
#ifndef PALETTE_ENGINE
    aux_blend = 0.5f;
#endif
    for (unsigned i = 0; i < 4; ++i) points[i] = next_sample(&points_aux[i]);
}

/* Four-point cubic interpolation at t in [0, 1) between q[1] and q[2]. */
__attribute__((noinline)) static float cubic(const float *q, float t)
{
    float a = -0.5f * q[0] + 1.5f * q[1] - 1.5f * q[2] + 0.5f * q[3];
    float b = q[0] - 2.5f * q[1] + 2.0f * q[2] - 0.5f * q[3];
    float c = -0.5f * q[0] + 0.5f * q[2];
    return ((a * t + b) * t + c) * t + q[1];          /* no clamp: the output stage limits */
}

extern "C" void overlay_render(const model_frame *f, float *out, unsigned frames)
{
    params.note = 69.0f + 12.0f * log2f_fast(clampf(f->freq_hz, 1.0f, 20000.0f) / 440.0f);
#ifdef VICTOR_VOWEL
    params.timbre = clampf(f->color, 0.0f, 1.0f); /* formant shift */
    params.morph = clampf(f->timbre, 0.0f, 1.0f); /* vowel */
#elif defined(VICTOR_RING)
    /* Palette's two ring detune controls are swapped relative to Braids. */
    params.harmonics = clampf(f->timbre, 0.0f, 1.0f);
    params.timbre = clampf(f->color, 0.0f, 1.0f);
    params.morph = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
#elif defined(VICTOR_BRAIDS)
    /* Palette puts Braids' original COLOR on HARMONICS; preserve the
       instrument's TIMBRE/COLOR pairing and put the new MORPH on X. */
    params.timbre = clampf(f->timbre, 0.0f, 1.0f);
    params.harmonics = clampf(f->color, 0.0f, 1.0f);
    params.morph = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
#else
    params.timbre = clampf(f->timbre, 0.0f, 1.0f);
    params.morph = clampf(f->color, 0.0f, 1.0f);
#endif
#if !defined(VICTOR_BRAIDS) && !defined(VICTOR_RING)
    params.harmonics = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
#endif
#ifdef PALETTE_ENGINE
    params.macro = 0.5f * (clampf(f->y, -1.0f, 1.0f) + 1.0f);
#else
    aux_blend = 0.5f * (clampf(f->y, -1.0f, 1.0f) + 1.0f);
#endif
    gate_flags = f->gate_high ? plaits::TRIGGER_HIGH : (f->gate_connected ? plaits::TRIGGER_LOW : plaits::TRIGGER_UNPATCHED);
    if (f->gate_rising) pending_trigger = true;
    float step = 48000.0f / f->sample_rate;
    float *right = f->aux;                               /* second channel (always given; pre-marked unset) */
    for (unsigned i = 0; i < frames; ++i) {
        /* Cubic interpolation, with a single input-sample delay. */
        out[i] = cubic(points, pos);
        right[i] = cubic(points_aux, pos);
        pos += step;
        if (pos >= 1.0f) {                                   /* step < 1: 48 kHz is below the output rate */
            pos -= 1.0f;
            points[0] = points[1]; points[1] = points[2]; points[2] = points[3];
            points_aux[0] = points_aux[1]; points_aux[1] = points_aux[2]; points_aux[2] = points_aux[3];
            points[3] = next_sample(&points_aux[3]);
        }
    }
}

struct Entry { uint32_t magic; void (*reset)(); void (*render)(const model_frame *, float *, unsigned); };
extern "C" __attribute__((section(".entry"), used)) const Entry overlay_entry = {0x31444f4d, overlay_reset, overlay_render};
extern "C" void __cxa_pure_virtual() { for (;;) {} }
