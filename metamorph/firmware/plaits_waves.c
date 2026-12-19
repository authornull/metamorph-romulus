/* Lossless representation of Plaits' MIT-licensed wav_integrated_waves.
 * Third-order differences, zigzagged and blockwise Rice coded. */
#include "plaits_waves.h"
#include <stdint.h>
static const uint8_t packed[] = {
#include "plaits_waves.inc"
};
static unsigned pos;
static int read_bit(void)
{
    if (pos >= sizeof packed * 8u) return -1;
    int b=(packed[pos>>3] >> (pos&7u)) & 1u;
    ++pos;
    return b;
}
int plaits_waves_expand(void)
{
    volatile uint16_t *out=(volatile uint16_t *)0x24073000u;
    uint16_t x=0, d1=0, d2=0;
    uint32_t crc=0xffffffffu;
    pos=0;
    for (unsigned i=0; i<192u*132u; i+=16u) {
        unsigned k=0;
        for (unsigned b=0; b<4; ++b) { int v=read_bit(); if (v<0) return 0; k |= (unsigned)v<<b; }
        for (unsigned j=0; j<16 && i+j<192u*132u; ++j) {
            unsigned q=0; int b;
            while ((b=read_bit())==1) { if (++q>65535u) return 0; }
            if (b<0) return 0;
            unsigned v=q<<k;
            for (unsigned t=0; t<k; ++t) { b=read_bit(); if (b<0) return 0; v |= (unsigned)b<<t; }
            if (v>65535u) return 0;
            int32_t delta=(v&1u) ? -(int32_t)((v+1u)>>1) : (int32_t)(v>>1);
            if ((i+j)%132u==0) x=d1=d2=0;
            d2=(uint16_t)(d2+delta); d1=(uint16_t)(d1+d2); x=(uint16_t)(x+d1);
            out[i+j]=x;
            for (unsigned n=0; n<2; ++n) {
                crc ^= (x>>(8u*n))&255u;
                for (unsigned c=0; c<8; ++c) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
            }
        }
    }
    return ~crc==0x8e3e64cbu;
}
