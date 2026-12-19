/* USB MIDI remote control (editor protocol, MIDI notes and CCs). */
#ifndef MACRO_REMOTE_H
#define MACRO_REMOTE_H

/* Call often from the main loop (also while waiting for the next frame). */
void remote_service(void);

#endif
