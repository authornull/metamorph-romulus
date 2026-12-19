/* UI application: navigation, editing, patch actions. Main loop only. */
#ifndef MACRO_UI_APP_H
#define MACRO_UI_APP_H
#include "controls.h"
#include "patch.h"

/* 'initial' is the sound already loaded into the engine; 'slot' its patch
   slot; 'dirty' if it differs from that slot's saved version. */
void ui_app_init(const patch *initial, int slot, int dirty);
/* The working sound for autosave.c (live parameters, routes, motions, steps),
   its slot and whether it is edited; 0 while it is not what plays (COMPARE). */
int ui_app_working(patch *out, int *slot, int *dirty);
void ui_app_handle(const control_events *e);
void ui_app_draw(void);   /* into gfx_fb */
/* Remote control (USB editor). */
const patch *ui_remote_current(void);
int ui_remote_slot(void);
int ui_remote_dirty(void);
int ui_remote_set_param(param_id id, float norm);
int ui_remote_set_route(int slot, const mod_route *r);
int ui_remote_load_sound(const patch *p);
void ui_remote_load_slot(int slot);
int ui_remote_save_slot(int slot);
void ui_remote_rename(const char *name);
/* MIDI Program Change (remote.c): WAVE A, the GM program (INSTRUMENT, or
   PART A on the multi models). */
void ui_midi_program(int program);
/* MIDI learn finished (remote.c): show it. */
void ui_midi_learned(int id, unsigned cc);
const char *ui_remote_slot_name(int slot, int *valid);
void ui_remote_saved_elsewhere(int slot, const char *name);

/* Front-panel LED bits for this frame (byte 0, byte 1; see devkit leds.h). */
/* LED brightness 0..255 per output (leds_set_levels); the _live call
   refreshes only the LFO / ENV LEDs and is cheap enough for every PWM tick. */
void ui_app_leds(const control_events *e, uint8_t level[16]);
void ui_app_leds_live(uint8_t level[16]);

#endif
