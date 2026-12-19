/* Front-panel buttons and the DATA encoder, polled at the UI rate.
 * A short press is reported on release; a long press (>= 600 ms) is
 * reported once at the threshold and suppresses the release event.
 * Turning DATA while a button is held, or holding two buttons together
 * (e.g. X/MOD + Y/MOD), makes a chord: those presses then report neither a
 * short nor a long event. */
#ifndef MACRO_CONTROLS_H
#define MACRO_CONTROLS_H

typedef enum { BTN_XMOD, BTN_YMOD, BTN_FREQ, BTN_SAVE, BTN_COUNT } button_id;
typedef enum { PRESS_NONE, PRESS_SHORT, PRESS_LONG } press_event;

typedef struct {
    press_event press[BTN_COUNT];
    int held[BTN_COUNT];     /* currently down */
    int encoder;             /* accelerated steps this poll, clockwise positive */
    int encoder_raw;         /* raw counts this poll */
} control_events;

void controls_init(void);
void controls_poll(control_events *e, unsigned elapsed_ms);

#endif
