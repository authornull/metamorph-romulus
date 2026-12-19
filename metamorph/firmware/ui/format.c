#include "ui/format.h"
#include "mathx.h"

static int append(char *buf, int n, const char *s)
{
    while (*s && n < FMT_MAX - 1) buf[n++] = *s++;
    buf[n] = 0;
    return n;
}

int fmt_int(char *buf, int value, int force_sign)
{
    char tmp[12];
    int n = 0, len = 0;
    unsigned v = value < 0 ? (unsigned)(-value) : (unsigned)value;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    if (value < 0) buf[len++] = '-';
    else if (force_sign) buf[len++] = value ? '+' : ' ';
    while (n) buf[len++] = tmp[--n];
    buf[len] = 0;
    return len;
}

int fmt_fixed(char *buf, float value, int decimals, int force_sign)
{
    int scale = 1;
    for (int i = 0; i < decimals; ++i) scale *= 10;
    int neg = value < 0.0f;
    int total = (int)((neg ? -value : value) * (float)scale + 0.5f);
    int len = 0;
    if (neg && total) buf[len++] = '-';
    else if (force_sign) buf[len++] = total ? '+' : ' ';
    len += fmt_int(buf + len, total / scale, 0);
    if (decimals) {
        buf[len++] = '.';
        int frac = total % scale;
        for (int d = scale / 10; d; d /= 10) { buf[len++] = (char)('0' + frac / d); frac %= d; }
    }
    buf[len] = 0;
    return len;
}

static int fmt_seconds(char *buf, float s, int sign)
{
    float a = s < 0 ? -s : s;
    if (a < 0.1f) return append(buf, fmt_int(buf, (int)roundf_fast(s * 1000.0f), sign), " ms");
    return append(buf, fmt_fixed(buf, s, a < 10.0f ? 2 : 1, sign), " s");
}

static int fmt_hz(char *buf, float hz, int sign)
{
    float a = hz < 0 ? -hz : hz;
    return append(buf, fmt_fixed(buf, hz, a < 1.0f ? 2 : (a < 10.0f ? 1 : 0), sign), " Hz");
}

void fmt_param(char *buf, param_id id, float norm)
{
    const param_desc *d = param_get(id);
    buf[0] = 0;
    if (!d) return;
    float v = param_to_value(id, norm);
    switch (d->unit) {
    case UNIT_ENUM: {
        int i = (int)v - (int)d->min;
        append(buf, 0, d->labels ? d->labels[i < 0 ? 0 : i] : "?");
        break;
    }
    case UNIT_HZ: fmt_hz(buf, v, 0); break;
    case UNIT_SEC: fmt_seconds(buf, v, 0); break;
    case UNIT_SEMI: append(buf, fmt_int(buf, (int)roundf_fast(v), d->min < 0), " st"); break;
    case UNIT_CENT: append(buf, fmt_int(buf, (int)roundf_fast(v), 1), " ct"); break;
    case UNIT_PCT: append(buf, fmt_int(buf, (int)roundf_fast(v), d->min < 0), "%"); break;
    case UNIT_DEG: append(buf, fmt_int(buf, (int)roundf_fast(v), 0), " deg"); break;
    case UNIT_OCT: append(buf, fmt_int(buf, (int)roundf_fast(v), 0), " oct"); break;
    case UNIT_MS: append(buf, fmt_int(buf, (int)roundf_fast(v), 0), " ms"); break;
    case UNIT_DB: append(buf, fmt_int(buf, (int)roundf_fast(v), d->min < 0), " dB"); break;
    case UNIT_RATIO: append(buf, fmt_fixed(buf, v, v < 9.95f ? 1 : 0, 0), ":1"); break;
    case UNIT_NOTE: {
        /* MIDI note number -> name, C4 = 60 (C1 = 24 = 32.7 Hz). */
        static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        int n = (int)roundf_fast(v);
        if (n < 0) n = 0;
        int len = append(buf, 0, names[n % 12]);
        fmt_int(buf + len, n / 12 - 1, 0);
        break;
    }
    default: fmt_int(buf, (int)roundf_fast(v), 0); break;
    }
}

void fmt_depth(char *buf, param_id id, float depth)
{
    const param_desc *d = param_get(id);
    buf[0] = 0;
    if (!d) return;
    float span = d->max - d->min, v = depth * span;
    switch (d->unit) {
    case UNIT_SEMI: append(buf, fmt_fixed(buf, v, (v < 10.0f && v > -10.0f) ? 1 : 0, 1), " st"); break;
    case UNIT_CENT: append(buf, fmt_int(buf, (int)roundf_fast(v), 1), " ct"); break;
    case UNIT_PCT: append(buf, fmt_int(buf, (int)roundf_fast(v), 1), "%"); break;
    case UNIT_DEG: append(buf, fmt_int(buf, (int)roundf_fast(v), 1), " deg"); break;
    case UNIT_HZ:
    case UNIT_SEC:
        /* Exponential ranges: express as octaves of change. */
        append(buf, fmt_fixed(buf, depth * log2f_fast(d->max / d->min), 1, 1), " oct");
        break;
    default: append(buf, fmt_int(buf, (int)roundf_fast(depth * 100.0f), 1), "%"); break;
    }
}
