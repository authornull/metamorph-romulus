/* USB MIDI 1.0 device on the Victor's USB port (OTG2 full-speed core, PA11/
 * PA12, the port the ROM DFU uses; 48 MHz from PLL3Q, clocks_init()).
 * Enumeration and endpoint traffic run in the OTG_FS interrupt; the main
 * loop exchanges 4-byte USB-MIDI event packets through ring buffers.
 * VID:PID 1209:000F is from the pid.codes test range (personal use only).
 * Receive is flow-controlled: the host is NAKed while the ring is nearly
 * full, so call usb_midi_read/poll often; nothing is dropped. */
#ifndef VICTOR_USB_MIDI_H
#define VICTOR_USB_MIDI_H
#include <stdint.h>

void usb_midi_init(void);                 /* after clocks_init(); connects */
int usb_midi_configured(void);            /* host has selected the configuration */
/* Soft-disconnect and wait ~300 ms so the host sees the device leave (before
   a reset into ROM DFU, which then enumerates as a new device). */
void usb_midi_disconnect(void);

/* Received event packets (cable/CIN byte + 3 MIDI bytes). 0 = none. */
int usb_midi_read(uint8_t packet[4]);
/* Queue a packet for the host. 0 if the queue is full. */
int usb_midi_write(const uint8_t packet[4]);

/* Helpers on top of packets. */
void usb_midi_send_short(uint8_t status, uint8_t d1, uint8_t d2);
/* Send F0 ... F7 (the bytes passed include F0 and F7). 0 if no room. */
int usb_midi_send_sysex(const uint8_t *msg, unsigned len);
/* Feed received packets; returns the length of a complete SysEx message
   (F0..F7) placed in 'buf', 0 if none yet. Short messages are returned
   through status, d1 and d2 with return value -1. */
/* Also returns -1 for realtime bytes (status >= 0xF8, d1 = d2 = 0). */
int usb_midi_poll(uint8_t *buf, unsigned size, uint8_t *status, uint8_t *d1, uint8_t *d2);

/* Diagnostics. */
extern volatile uint32_t usb_midi_resets, usb_midi_setups, usb_midi_rx_packets, usb_midi_tx_packets;
extern volatile uint32_t usb_midi_tx_recoveries;   /* stuck IN transfers re-armed */
extern volatile uint32_t usb_midi_tx_lost_irqs;    /* completions the interrupt missed */
extern volatile uint32_t usb_midi_reconnects;      /* self disconnect / reconnect (wedged IN) */

#endif
