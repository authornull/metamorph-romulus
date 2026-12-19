/* Browser build: MIDI arrives from the page (web_ui.c). */
#ifndef VICTOR_USB_MIDI_H
#define VICTOR_USB_MIDI_H
#include <stdint.h>
void usb_midi_send_short(uint8_t status, uint8_t d1, uint8_t d2);
int usb_midi_send_sysex(const uint8_t *msg, unsigned len);
int usb_midi_poll(uint8_t *buf, unsigned size, uint8_t *status, uint8_t *d1, uint8_t *d2);
#endif
