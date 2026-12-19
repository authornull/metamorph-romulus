/* Romulus sample bank: General MIDI bank 0 (128 programs) flattened by
 * tools/sf2bank.py into zones, with 16-bit mono samples, in the external
 * QSPI flash from 0x040000 (header and zone table, then segment A up to
 * 0x17FFFF; segment B at 0x1B1000-0x1BEFFF). At boot the header and table are
 * checked and the zones copied to RAM; the samples are read in place
 * (memory mapped, see synth/rom.c). */
#ifndef ROMULUS_ROMBANK_H
#define ROMULUS_ROMBANK_H
#include <stdint.h>

#define ROM_PROGRAMS 128
#define ROM_NAME_LEN 20

typedef struct {
    uint32_t addr;                 /* QSPI offset of the first sample (16-bit LE) */
    uint32_t length;               /* samples */
    uint32_t loop_start, loop_end; /* samples from addr; end exclusive */
    uint8_t key_lo, key_hi, vel_lo, vel_hi;
    uint8_t root, mode;            /* mode: 0 no loop, 1 loop, 3 loop until release */
    uint8_t scale, pad;            /* scale tuning, cents per key */
    int16_t tune;                  /* cents */
    uint16_t atten;                /* centibels */
    int16_t delay, attack, hold, decay;   /* volume envelope, timecents */
    uint16_t sustain;              /* centibels below peak */
    int16_t release;
    uint32_t rate;                 /* Hz */
    uint32_t reserved;
} rom_zone;                        /* 48 bytes, as stored */

typedef enum { ROMBANK_MISSING, ROMBANK_OK, ROMBANK_DATA_CRC } rombank_state;

/* Boot, with QSPI mapped. Checks the header and table CRCs (and, if
   verify_data, the sample data CRC: about 0.4 s). */
rombank_state rombank_load(int verify_data);
rombank_state rombank_state_now(void);

/* Program names (uppercase); "---" without a bank. Pointer table for
   model_desc.choice_names. */
extern const char *const rombank_names[ROM_PROGRAMS];
/* The zones a program plays for key and velocity (0..127): every zone whose
   ranges hold both (SF2 layers), up to max. With none, the nearest zone by
   key (velocity mismatches ranked last). Returns the count (0: no bank). */
int rombank_find(int program, int key, int velocity, const rom_zone **out, int max);

#endif
