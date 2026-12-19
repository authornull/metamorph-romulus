/* Browser build of the macro engine (WebAssembly, run in an AudioWorklet).
 * The firmware's own engine, models, modulation and patch code are compiled
 * unchanged; this file stands in for the hardware drivers (shim/) and is the
 * page's interface (worklet.js). Calls come from one thread, so the engine's
 * main-loop/interrupt mailboxes behave as on the module: a set call that
 * returns 0 (busy) is retried after the next render. */
#include <stdint.h>
#include "engine.h"
#include "patch.h"
#include "waves.h"
#include "audio_dma.h"
#include "analog.h"
#include "dac_stream.h"
#include "la_samples.h"
#include "qspi.h"

#define EXPORT __attribute__((visibility("default")))

uint8_t web_flash[QSPI_SIZE];

/* ---- hardware stand-ins ---- */
static uint16_t adc1[ANALOG_ADC1_COUNT], adc2 = 32768;
static unsigned mux_selected;
static uint8_t jack[3];                    /* X IN, Y IN, GATE IN patched */
static uint32_t gpiod_idr = 0xffffffffu;   /* PD7 low = joystick pressed */
static uint32_t dummy_reg;
static audio_render_fn render_fn;
static uint32_t rate = 48000;

volatile uint32_t *web_reg(uintptr_t address)
{
    if (address == 0x58020c10u) return &gpiod_idr;
    return &dummy_reg;
}
uint16_t analog_scan_adc1(unsigned rank) { return rank < ANALOG_ADC1_COUNT ? adc1[rank] : 0; }
uint16_t analog_scan_adc2(void) { return adc2; }
void analog_mux_select(unsigned select) { mux_selected = select; }
uint16_t analog_scan_mux(void)
{
    int on = mux_selected == MUX_X_DETECT ? jack[0] : mux_selected == MUX_Y_DETECT ? jack[1] :
             mux_selected == MUX_GATE_DETECT ? jack[2] : 0;
    return on ? 0xffffu : 0u;
}
void analog_dac(unsigned channel, uint16_t value) { (void)channel; (void)value; }
void audio_dma_start(audio_render_fn render) { render_fn = render; }
uint32_t audio_dma_rate(void) { return rate; }
uint32_t audio_dma_load_permille(void) { return 0; }
uint32_t audio_dma_peak_permille(void) { return 0; }

/* Render output: MIX OUT, X OUT, Y OUT for the last web_render() call. */
#define MAX_FRAMES 1024u
static float out_mix[MAX_FRAMES], out_x[MAX_FRAMES], out_y[MAX_FRAMES];
static unsigned dac_pos;
void dac_stream_start(void) { }
void dac_stream_push(const uint16_t *x, const uint16_t *y, unsigned n)
{
    for (unsigned i = 0; i < n && dac_pos < MAX_FRAMES; ++i, ++dac_pos) {
        out_x[dac_pos] = ((float)x[i] - 2047.5f) / 2047.0f;
        out_y[dac_pos] = ((float)y[i] - 2047.5f) / 2047.0f;
    }
}

/* ---- flash writes (patch library), inside the module's window ---- */
static uint32_t flash_generation;
int qspi_erase_sector(uint32_t offset)
{
    if (offset < QSPI_WRITE_MIN || offset >= QSPI_WRITE_END || offset % QSPI_SECTOR) return 2;
    for (uint32_t i = 0; i < QSPI_SECTOR; ++i) web_flash[offset + i] = 0xff;
    ++flash_generation;
    return 0;
}
int qspi_program(uint32_t offset, const uint8_t *data, uint32_t len)
{
    if (offset < QSPI_WRITE_MIN || len > QSPI_WRITE_END - offset) return 2;
    for (uint32_t i = 0; i < len; ++i) web_flash[offset + i] &= data[i];
    ++flash_generation;
    return 0;
}

/* ---- page interface ---- */
void web_ui_init(void);
const patch *web_ui_initial(void);
void web_ui_after_block(void);

EXPORT uint8_t *web_flash_buffer(void) { return web_flash; }
/* Changes when a save wrote the patch area (the page then stores it). */
EXPORT uint32_t web_flash_generation(void) { return flash_generation; }
EXPORT float *web_out_mix(void) { return out_mix; }
EXPORT float *web_out_x(void) { return out_x; }
EXPORT float *web_out_y(void) { return out_y; }

/* After the page has filled web_flash (at least the wave and name areas;
 * erased 0xff elsewhere). Returns 0 if the factory waves were found. */
EXPORT int web_init(uint32_t sample_rate)
{
    rate = sample_rate;
    for (unsigned i = 0; i < ANALOG_ADC1_COUNT; ++i) adc1[i] = 32768;
    adc1[ANALOG_VOCT_KNOB] = 0;
    adc1[ANALOG_FM_KNOB] = 0;
    adc1[ANALOG_GATE_IN] = 0;
    int err = waves_init();
    la_samples_load();
    web_ui_init();
    engine_init(&web_ui_initial()->sound);
    engine_start();
    return err;
}

/* frames: a multiple of AUDIO_BLOCK, at most MAX_FRAMES. */
EXPORT void web_render(unsigned frames)
{
    dac_pos = 0;
    for (unsigned at = 0; at + AUDIO_BLOCK <= frames && at + AUDIO_BLOCK <= MAX_FRAMES; at += AUDIO_BLOCK) {
        render_fn(out_mix + at, AUDIO_BLOCK);
        engine_service();
        web_ui_after_block();
    }
}

/* Inputs as the ADC reads them: 0..65535, 32768 = 0 V for bipolar ones. */
EXPORT void web_set_adc(unsigned rank, unsigned value) { if (rank < ANALOG_ADC1_COUNT) adc1[rank] = (uint16_t)value; }
EXPORT void web_set_voct(unsigned value) { adc2 = (uint16_t)value; }
EXPORT void web_set_jack(unsigned which, unsigned patched) { if (which < 3) jack[which] = (uint8_t)!!patched; }
EXPORT void web_set_button(unsigned pressed) { gpiod_idr = pressed ? ~(1u << 7) : 0xffffffffu; }

static engine_status status;
EXPORT const engine_status *web_status(void)
{
    engine_get_status(&status);
    return &status;
}
/* Layout of engine_status for the page. */
EXPORT unsigned web_status_offset(unsigned field)
{
    switch (field) {
    case 0: return (unsigned)__builtin_offsetof(engine_status, source);
    case 1: return (unsigned)__builtin_offsetof(engine_status, dest);
    case 2: return (unsigned)__builtin_offsetof(engine_status, freq_hz);
    case 3: return (unsigned)__builtin_offsetof(engine_status, gate);
    case 4: return (unsigned)__builtin_offsetof(engine_status, lfo_phase);
    case 5: return (unsigned)__builtin_offsetof(engine_status, env_stage);
    default: return 0;
    }
}
EXPORT unsigned web_source_count(void) { return SRC_COUNT; }
EXPORT unsigned web_param_count(void) { return P_COUNT; }
EXPORT int web_model(void) { return engine_model(); }

/* Minimal C library pieces the freestanding build needs. */
void *memset(void *d, int c, unsigned long n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
void *memmove(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d; const unsigned char *q = s;
    if (p < q) while (n--) *p++ = *q++;
    else { p += n; q += n; while (n--) *--p = *--q; }
    return d;
}
