/* Global settings (SYSTEM page), not per patch: MIDI channel, MIDI clock
 * out, output mode, display brightness and screen saver, and the slot and
 * page to start on. Stored in the EEPROM (two copies at 0x1300 / 0x1340,
 * inside the firmware's write window, like the MIDI map). Changes are written
 * about 2 s after the last edit (settings_service), not on every DATA step. */
#ifndef MACRO_SETTINGS_H
#define MACRO_SETTINGS_H

void settings_load(void);                      /* boot, after eeprom_init */
void settings_service(unsigned elapsed_ms);    /* UI frame: deferred save */

int settings_midi_channel(void);               /* 0 = omni, 1..16 */
void settings_set_midi_channel(int channel);
int settings_clock_out(void);                  /* send MIDI clock (0/1) */
void settings_set_clock_out(int on);
/* OUTPUT: what the stereo pair and MIX OUT carry (engine.c). */
enum { OUTPUT_MODE_MAIN, OUTPUT_MODE_SUM, OUTPUT_MODE_MAIN_FX, OUTPUT_MODE_AUX_FX, OUTPUT_MODE_COUNT };
int settings_output_mode(void);
void settings_set_output_mode(int mode);
int settings_brightness(void);                 /* 0..100 % (display contrast) */
void settings_set_brightness(int level);
/* Screen saver time as a step: 0 = OFF, 1..59 = seconds, 60..89 = 1..30 min.
   The display dims at half the time, the saver starts at the full time. */
#define SAVER_STEPS 90
int settings_saver(void);                      /* step 0..SAVER_STEPS-1 */
void settings_set_saver(int step);
unsigned settings_saver_seconds(void);         /* 0 = off */
/* LEVEL ENV (global): what envelopes routed to LEVEL do.
   AUTO (default): decided by the GATE IN jack alone: with no cable they
     count as fully open (the sound runs, for an external VCA); with a cable
     they shape LEVEL. The joystick and MIDI do not change the mode.
   ENVELOPE: they always shape LEVEL.
   IGNORE: they always count as fully open, even with a gate. */
enum { LEVEL_ENV_AUTO, LEVEL_ENV_ALWAYS, LEVEL_ENV_IGNORE, LEVEL_ENV_MODES };
int settings_level_env(void);
void settings_set_level_env(int mode);
/* GATE IN (global): GATE = the jack is a gate (high = held); TRIGGER = a
   rising edge starts a note and the volume envelope sets its length: sample
   models with SF2 envelopes release once their attack / hold / decay is done,
   other models get a gate as long as ENV 1's attack + decay. MIDI and the
   joystick press stay gates. */
enum { GATE_MODE_GATE, GATE_MODE_TRIGGER, GATE_MODES };
int settings_gate_mode(void);
void settings_set_gate_mode(int mode);
int settings_last_slot(void);                  /* start up with the last patch and page */
void settings_set_last_slot(int slot);
int settings_last_page(void);
void settings_set_last_page(int page);
int settings_popup(void);                      /* big value popup while turning DATA (0/1) */
void settings_set_popup(int on);
int settings_slide(void);                      /* page-change slide animation (0/1) */
void settings_set_slide(int on);
/* MASTER volume 0..100 % (PLAY page, DATA): all audio outputs, after the
   patch's VOLUME; CV outputs are not scaled. */
int settings_master(void);
void settings_set_master(int pct);

#endif
