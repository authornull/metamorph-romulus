/* Two independently checksummed EEPROM records at 0x1100/0x1140, inside the
 * firmware's own EEPROM window (blank on a stock unit). The older record is
 * replaced whatever it holds, so a torn or old-format record can't block saving. */
#include "calibration.h"
#include "eeprom.h"

#define SLOT0 0x1100u
#define SLOT1 0x1140u
#define MAGIC 0x31435656u /* VVC1; includes the format version */
#define RECORD_SIZE 20u

typedef struct { uint8_t bytes[64]; int valid; uint32_t seq; voct_calibration cal; } slot;

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i=0; i<4; ++i) p[i]=(uint8_t)(v>>(8*i));
}
static uint32_t crc(const uint8_t *p, unsigned n) {
    uint32_t c=0xffffffffu;
    while (n--) { c ^= *p++; for (unsigned i=0; i<8; ++i) c=(c>>1) ^ (0xedb88320u & (0u-(c&1u))); }
    return ~c;
}
int calibration_valid(voct_calibration c) {
    int delta=(int)c.three-(int)c.one;
    return delta >= 1000 || delta <= -1000;
}
float calibration_semitones(voct_calibration c, uint16_t raw) {
    return 12.0f + ((float)raw-(float)c.one) * (24.0f / ((float)c.three-(float)c.one));
}
static int read_slot(unsigned addr, slot *s) {
    int err=eeprom_read((uint16_t)addr,s->bytes,sizeof s->bytes);
    if (err) return err;
    uint32_t magic=get32(s->bytes), a=get32(s->bytes+8), b=get32(s->bytes+12);
    s->seq=get32(s->bytes+4);
    s->cal.one=(uint16_t)a; s->cal.three=(uint16_t)b;
    s->valid=magic==MAGIC && a<=65535u && b<=65535u && calibration_valid(s->cal)
        && get32(s->bytes+16)==crc(s->bytes,16);
    return 0;
}
static int newer(uint32_t a, uint32_t b) { return (int32_t)(a-b)>0; }
int calibration_load(voct_calibration *out) {
    slot a,b;
    if (read_slot(SLOT0,&a) || read_slot(SLOT1,&b)) return 0;
    if (!a.valid && !b.valid) return 0;
    *out=(!b.valid || (a.valid && newer(a.seq,b.seq))) ? a.cal : b.cal;
    return 1;
}
int calibration_save(voct_calibration c) {
    slot a,b;
    int err;
    if (!calibration_valid(c)) return CAL_SAVE_SPAN;
    if ((err=read_slot(SLOT0,&a)) || (err=read_slot(SLOT1,&b))) return CAL_SAVE_READ | err;
    int latest = !a.valid ? (b.valid ? 1 : -1) : (!b.valid || newer(a.seq,b.seq) ? 0 : 1);
    int target = latest==0 ? 1 : 0;
    uint32_t seq=latest<0 ? 1u : (latest ? b.seq : a.seq)+1u;
    uint8_t record[RECORD_SIZE], check[RECORD_SIZE];
    put32(record,MAGIC); put32(record+4,seq); put32(record+8,c.one); put32(record+12,c.three);
    put32(record+16,crc(record,16));
    unsigned addr=target ? SLOT1 : SLOT0;
    if ((err=eeprom_write((uint16_t)addr,record,sizeof record))) return CAL_SAVE_WRITE | err;
    if ((err=eeprom_read((uint16_t)addr,check,sizeof check))) return CAL_SAVE_READ | err;
    for (unsigned i=0; i<sizeof record; ++i) if (record[i]!=check[i]) return CAL_SAVE_VERIFY;
    return 0;
}
