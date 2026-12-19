/* Overlay models in the browser: each runs as its own WebAssembly instance
 * (build_overlays.py); the page connects these imports to them. A model the
 * page has not loaded plays silence, as a missing package does on the module. */
#include <stdint.h>
#include "synth/model.h"

__attribute__((import_module("env"), import_name("overlay_reset")))
void js_overlay_reset(uint32_t id);
__attribute__((import_module("env"), import_name("overlay_render")))
int js_overlay_render(uint32_t id, float freq, float rate, float timbre, float color, float x, float y,
                      int rising, int high, int connected, float *out, float *aux, unsigned frames);

void web_overlay_reset(uint32_t id) { js_overlay_reset(id); }
int web_overlay_render(uint32_t id, const model_frame *f, float *out, unsigned frames)
{
    return js_overlay_render(id, f->freq_hz, f->sample_rate, f->timbre, f->color, f->x, f->y,
                             f->gate_rising, f->gate_high, f->gate_connected, out, f->aux, frames);
}
