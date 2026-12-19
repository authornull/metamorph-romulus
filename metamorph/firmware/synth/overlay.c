/* Flash-backed engine overlay. Copied only from the main loop, never from
 * the audio interrupt. The flash partition is beyond every valid app image.
 * All failure paths leave the model silent. */
#include "synth/model.h"
#ifndef VICTOR_WEB
#include "qspi.h"
#include "victor_dev.h"
#include "plaits_waves.h"
#endif
#include <stdint.h>

#define SLOT_OFFSET 0x1c0000u
#define SLOT_END    0x1ff000u
#define OVERLAY_BASE 0x24070000u
#define OVERLAY_SIZE 0xfc00u
#define HEADER_SIZE 32u
#define PACKAGE_MAGIC 0x314b504du /* MPK1 */
#define ENTRY_MAGIC 0x31444f4du   /* MOD1 */

#ifdef VICTOR_WEB
/* Browser build (../../editor): the same models compiled into the
 * WebAssembly module, or silence where an engine is not included. */
void web_overlay_reset(uint32_t id);
int web_overlay_render(uint32_t id, const model_frame *f, float *out, unsigned frames);
static void request_model(uint32_t id) { web_overlay_reset(id); }
static void render_model(uint32_t id, const model_frame *f, float *out, unsigned frames)
{
    if (!web_overlay_render(id, f, out, frames))
        for (unsigned i = 0; i < frames; ++i) out[i] = 0.0f;
}
void model_overlay_service(void) { }
#else
struct entry { uint32_t magic; void (*reset)(void); void (*render)(const model_frame *, float *, unsigned); };
static volatile uint32_t request, requested_id;
static volatile uint32_t ready_id;
static float fade_gain;

static uint32_t crc32(const volatile uint8_t *src, uint32_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *src++;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void request_model(uint32_t id)
{
    ready_id = 0;
    requested_id = id;
    fade_gain = 0.0f;
    VICTOR_DMB();
    ++request;
}

static void render_model(uint32_t id, const model_frame *f, float *out, unsigned frames)
{
    if (ready_id != id) { for (unsigned i = 0; i < frames; ++i) out[i] = 0.0f; return; }
    ((const struct entry *)OVERLAY_BASE)->render(f, out, frames);
    float step = 1.0f / (0.005f * f->sample_rate);
    for (unsigned i = 0; i < frames; ++i) {
        fade_gain += step;
        if (fade_gain > 1.0f) fade_gain = 1.0f;
        out[i] *= fade_gain;
    }
}

/* Called from engine_service(), with QSPI mapped. A request is consumed once;
 * selecting the model again retries after a missing/corrupt package. */
void model_overlay_service(void)
{
    static uint32_t serviced;
    uint32_t generation = request;
    if (generation == serviced) return;
    uint32_t id = requested_id, offset = SLOT_OFFSET;
    const volatile uint32_t *h = 0;
    while (offset < SLOT_END) {
        h = (const volatile uint32_t *)(QSPI_MAPPED + offset);
        if (h[0] == PACKAGE_MAGIC && h[1] == 1u && h[2] == id) break;
        offset += QSPI_SECTOR;
    }
    if (offset >= SLOT_END) { serviced = generation; return; }
    uint32_t length = h[3], used = h[4];
    if (length < 12u || length > SLOT_END - offset - HEADER_SIZE ||
        length > used || used > OVERLAY_SIZE ||
        crc32((const volatile uint8_t *)(QSPI_MAPPED + offset + HEADER_SIZE), length) != h[5]) {
        serviced = generation; return;
    }
    const volatile uint8_t *src = (const volatile uint8_t *)(QSPI_MAPPED + offset + HEADER_SIZE);
    volatile uint8_t *dst = (volatile uint8_t *)OVERLAY_BASE;
    for (uint32_t i = 0; i < length; ++i) dst[i] = src[i];
    for (uint32_t i = length; i < used; ++i) dst[i] = 0;
    if ((id == 32u || id == 34u) && (used > 0x3000u || !plaits_waves_expand())) {
        serviced = generation; return;
    }
    victor_dcache_clean((const void *)OVERLAY_BASE, used);
    __asm volatile ("dsb sy" ::: "memory");
    REG32(0xe000ef50u) = 0; /* ICIALLU, copied code may replace previous code */
    __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
    const struct entry *e = (const struct entry *)OVERLAY_BASE;
    uintptr_t reset_addr = (uintptr_t)e->reset, render_addr = (uintptr_t)e->render;
    if (e->magic != ENTRY_MAGIC || !(reset_addr & 1u) || !(render_addr & 1u) ||
        (reset_addr & ~1u) < OVERLAY_BASE || (reset_addr & ~1u) >= OVERLAY_BASE + length ||
        (render_addr & ~1u) < OVERLAY_BASE || (render_addr & ~1u) >= OVERLAY_BASE + length) {
        serviced = generation; return;
    }
    e->reset();
    VICTOR_DMB();
    if (generation == request) ready_id = id;
    serviced = generation;
}

#endif

static void reset_va(void) { request_model(1u); }
static void render_va(const model_frame *f, float *out, unsigned n) { render_model(1u, f, out, n); }
const model_desc model_plaits_va = {"VIRTUAL ANALOG", reset_va, render_va, {"SQUARE", "SAW", "DETUNE", "AUX MIX"}, {0, 0, 0, 0}};
/* NOTCHED SAW is native now (synth/notched_saw.c); package slot 2 is unused. */

static void reset_vosim(void) { request_model(3u); }
static void render_vosim(const model_frame *f, float *out, unsigned n) { render_model(3u, f, out, n); }
static void reset_vowel(void) { request_model(4u); }
static void render_vowel(const model_frame *f, float *out, unsigned n) { render_model(4u, f, out, n); }
static void reset_glisson(void) { request_model(5u); }
static void render_glisson(const model_frame *f, float *out, unsigned n) { render_model(5u, f, out, n); }
const model_desc model_vosim = {"VOSIM", reset_vosim, render_vosim, {"FORMANT 1", "FORMANT 2", "ATTACK", "BALANCE"}, {0, 0, 0, 0}};
const model_desc model_vowel = {"VOWEL", reset_vowel, render_vowel, {"VOWEL", "SHIFT", "SPREAD", "GRAIN"}, {0, 0, 0, 0}};
const model_desc model_glisson = {"GLISSON", reset_glisson, render_glisson, {"GRAINS", "GLIDE", "SCATTER", "DURATION"}, {0, 0, 0, 0}};

static void reset_raw_fm(void) { request_model(6u); }
static void render_raw_fm(const model_frame *f, float *out, unsigned n) { render_model(6u, f, out, n); }
const model_desc model_raw_fm = {"RAW FM", reset_raw_fm, render_raw_fm, {"INDEX", "RATIO", "MODE", "FEEDBACK"}, {0, 0, 0, 0}};

static void reset_ring_mod(void) { request_model(7u); }
static void render_ring_mod(const model_frame *f, float *out, unsigned n) { render_model(7u, f, out, n); }
const model_desc model_ring_mod = {"RING MOD", reset_ring_mod, render_ring_mod, {"MOD 1", "MOD 2", "DEPTH", "DRIVE"}, {0, 0, 0, 0}};

static void reset_toy(void) { request_model(8u); }
static void render_toy(const model_frame *f, float *out, unsigned n) { render_model(8u, f, out, n); }
const model_desc model_toy = {"TOY OSC", reset_toy, render_toy, {"CLOCK", "MANGLE", "TRACK", "BIAS"}, {0, 0, 0, 0}};

static void reset_saw_square(void) { request_model(9u); }
static void render_saw_square(const model_frame *f, float *out, unsigned n) { render_model(9u, f, out, n); }
const model_desc model_saw_square = {"SAW SQUARE", reset_saw_square, render_saw_square, {"SHAPE", "BLEND", "PHASE", "SQ LEVEL"}, {0, 0, 0, 0}};

static void reset_dual_sync(void) { request_model(10u); }
static void render_dual_sync(const model_frame *f, float *out, unsigned n) { render_model(10u, f, out, n); }
const model_desc model_dual_sync = {"DUAL SYNC", reset_dual_sync, render_dual_sync, {"INTERVAL", "BALANCE", "SHAPE", "RESET"}, {0, 0, 0, 0}};

static void reset_fold(void) { request_model(11u); }
static void render_fold(const model_frame *f, float *out, unsigned n) { render_model(11u, f, out, n); }
const model_desc model_palette_fold = {"WAVEFOLDER", reset_fold, render_fold, {"FOLD", "BLEND", "SYMMETRY", "DRIVE"}, {0, 0, 0, 0}};

static void reset_sub_oscillator(void) { request_model(12u); }
static void render_sub_oscillator(const model_frame *f, float *out, unsigned n) { render_model(12u, f, out, n); }
const model_desc model_sub_oscillator = {"SUB OSC", reset_sub_oscillator, render_sub_oscillator, {"WIDTH", "SUB", "WAVE", "SUB WIDTH"}, {0, 0, 0, 0}};

static void reset_phase_weave(void) { request_model(13u); }
static void render_phase_weave(const model_frame *f, float *out, unsigned n) { render_model(13u, f, out, n); }
const model_desc model_phase_weave = {"PHASE WEAVE", reset_phase_weave, render_phase_weave, {"SPREAD", "CANCEL", "PATTERN", "ROTATE"}, {0, 0, 0, 0}};

static void reset_pulsar(void) { request_model(14u); }
static void render_pulsar(const model_frame *f, float *out, unsigned n) { render_model(14u, f, out, n); }
const model_desc model_pulsar = {"PULSAR", reset_pulsar, render_pulsar, {"DUTY", "CLUSTER", "FORMANT", "SKEW"}, {0, 0, 0, 0}};

static void reset_harmonics(void) { request_model(15u); }
static void render_harmonics(const model_frame *f, float *out, unsigned n) { render_model(15u, f, out, n); }
const model_desc model_harmonics = {"HARMONICS", reset_harmonics, render_harmonics, {"PEAK", "COLOR", "SPREAD", "WIDTH"}, {0, 0, 0, 0}};

static void reset_morph(void) { request_model(16u); }
static void render_morph(const model_frame *f, float *out, unsigned n) { render_model(16u, f, out, n); }
const model_desc model_morph = {"WAVE MORPH", reset_morph, render_morph, {"SHAPE", "FUZZ", "TONE", "DRIVE"}, {0, 0, 0, 0}};

static void reset_granular_cloud(void) { request_model(17u); }
static void render_granular_cloud(const model_frame *f, float *out, unsigned n) { render_model(17u, f, out, n); }
const model_desc model_granular_cloud = {"GRAIN CLOUD", reset_granular_cloud, render_granular_cloud, {"GRAIN", "SCATTER", "SHAPE", "DENSITY"}, {0, 0, 0, 0}};

static void reset_particle_burst(void) { request_model(18u); }
static void render_particle_burst(const model_frame *f, float *out, unsigned n) { render_model(18u, f, out, n); }
const model_desc model_particle_burst = {"PARTICLE BURST", reset_particle_burst, render_particle_burst, {"DENSITY", "JITTER", "CHORD", "DECAY"}, {0, 0, 0, 0}};

static void reset_phase_flock(void) { request_model(21u); }
static void render_phase_flock(const model_frame *f, float *out, unsigned n) { render_model(21u, f, out, n); }
const model_desc model_phase_flock = {"PHASE FLOCK", reset_phase_flock, render_phase_flock, {"COUPLE", "CLUSTER", "SPREAD", "TEMP"}, {0, 0, 0, 0}};

static void reset_reed_pipe(void) { request_model(23u); }
static void render_reed_pipe(const model_frame *f, float *out, unsigned n) { render_model(23u, f, out, n); }
const model_desc model_reed_pipe = {"REED PIPE", reset_reed_pipe, render_reed_pipe, {"BREATH", "STIFFNESS", "PICKUP", "BRIGHT"}, {0, 0, 0, 0}};

static void reset_plucked(void) { request_model(24u); }
static void render_plucked(const model_frame *f, float *out, unsigned n) { render_model(24u, f, out, n); }
const model_desc model_plucked = {"PLUCKED", reset_plucked, render_plucked, {"DAMPING", "WIDTH", "CHORD", "STRETCH"}, {0, 0, 0, 0}};

static void reset_stock_fm(void) { request_model(25u); }
static void render_stock_fm(const model_frame *f, float *out, unsigned n) { render_model(25u, f, out, n); }
const model_desc model_stock_fm = {"TWO OP FM", reset_stock_fm, render_stock_fm, {"INDEX", "FEEDBACK", "RATIO", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_grain(void) { request_model(27u); }
static void render_stock_grain(const model_frame *f, float *out, unsigned n) { render_model(27u, f, out, n); }
const model_desc model_stock_grain = {"GRAIN FORMANT", reset_stock_grain, render_stock_grain, {"FORMANT", "SHAPE", "RATIO", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_additive(void) { request_model(28u); }
static void render_stock_additive(const model_frame *f, float *out, unsigned n) { render_model(28u, f, out, n); }
const model_desc model_stock_additive = {"HARMONIC OSC", reset_stock_additive, render_stock_additive, {"CENTROID", "SLOPE", "BUMPS", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_swarm(void) { request_model(29u); }
static void render_stock_swarm(const model_frame *f, float *out, unsigned n) { render_model(29u, f, out, n); }
const model_desc model_stock_swarm = {"SWARM", reset_stock_swarm, render_stock_swarm, {"DENSITY", "SIZE", "SPREAD", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_noise(void) { request_model(30u); }
static void render_stock_noise(const model_frame *f, float *out, unsigned n) { render_model(30u, f, out, n); }
const model_desc model_stock_noise = {"FILTER NOISE", reset_stock_noise, render_stock_noise, {"RATE", "RESONANCE", "FILTER", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_particle(void) { request_model(31u); }
static void render_stock_particle(const model_frame *f, float *out, unsigned n) { render_model(31u, f, out, n); }
const model_desc model_stock_particle = {"PARTICLES", reset_stock_particle, render_stock_particle, {"DENSITY", "RESONANCE", "SPREAD", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_wavetable(void) { request_model(32u); }
static void render_stock_wavetable(const model_frame *f, float *out, unsigned n) { render_model(32u, f, out, n); }
const model_desc model_stock_wavetable = {"WAVETABLE", reset_stock_wavetable, render_stock_wavetable, {"WAVE X", "WAVE Y", "BANK", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_phase_distortion(void) { request_model(33u); }
static void render_stock_phase_distortion(const model_frame *f, float *out, unsigned n) { render_model(33u, f, out, n); }
const model_desc model_stock_phase_distortion = {"PHASE DISTORT", reset_stock_phase_distortion, render_stock_phase_distortion, {"AMOUNT", "SHAPE", "RATIO", "AUX MIX"}, {0, 0, 0, 0}};

static void reset_stock_wave_terrain(void) { request_model(34u); }
static void render_stock_wave_terrain(const model_frame *f, float *out, unsigned n) { render_model(34u, f, out, n); }
const model_desc model_stock_wave_terrain = {"WAVE TERRAIN", reset_stock_wave_terrain, render_stock_wave_terrain, {"RADIUS", "OFFSET", "TERRAIN", "AUX MIX"}, {0, 0, 0, 0}};
