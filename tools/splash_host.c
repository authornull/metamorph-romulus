/* Renders the boot animation of a firmware to raw frames (used by build_splash.py):
 *   splash_host <out.raw> <frames>
 * Each frame is the 128x64 framebuffer (1024 bytes, page-major: byte = x + 128 * (y / 8),
 * bit = y % 8) followed by 16 bytes of page-LED levels. */
#include <stdio.h>
#include <stdlib.h>
#include "ui/gfx.h"
#include "ui/splash.h"

int main(int argc, char **argv)
{
    if (argc < 3) return 1;
    FILE *f = fopen(argv[1], "wb");
    int n = atoi(argv[2]);
    uint8_t leds[16];
    for (int i = 0; i < n; ++i) {
        ui_splash_frame((float)i / (float)(n - 1), leds);
        fwrite(gfx_fb, 1, sizeof gfx_fb, f);
        fwrite(leds, 1, 16, f);
    }
    fclose(f);
    return 0;
}
