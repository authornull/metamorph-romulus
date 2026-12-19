/* Browser build of one overlay model: the module's overlay wrapper
 * (../overlays/plaits_va.cpp, configured by build_overlays.py
 * exactly as for the module) with a scalar entry point, so the page can run
 * each model as its own small WebAssembly instance. */
#include "../overlays/plaits_va.cpp"

#define EXPORT extern "C" __attribute__((visibility("default")))

static float out_buffer[1024], aux_buffer[1024];

EXPORT float *ov_buffer() { return out_buffer; }
EXPORT float *ov_aux_buffer() { return aux_buffer; }   /* second channel (AUX) */
EXPORT void ov_reset() { overlay_reset(); }
EXPORT void ov_render(float freq, float rate, float timbre, float color, float x, float y,
                      int rising, int high, int connected, unsigned frames)
{
    model_frame f = {};
    f.freq_hz = freq; f.sample_rate = rate;
    f.timbre = timbre; f.color = color; f.x = x; f.y = y;
    f.gate_rising = rising; f.gate_high = high; f.gate_connected = connected;
    f.aux = aux_buffer;
    overlay_render(&f, out_buffer, frames > 1024 ? 1024 : frames);
}
