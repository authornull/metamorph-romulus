/* Romulus (Victor GM ROMpler) firmware: boot and main loop (UI rate 50 Hz).
 * Audio and modulation run in the audio DMA interrupt (engine.c).
 * DFU: hold X/MOD at power-up (boot loader), or ENTER DFU over USB
 * (PROTOCOL.md). X/MOD + Y/MOD are ordinary controls while running. */
#include "analog.h"
#include "clocks.h"
#include "controls.h"
#include "display.h"
#include "eeprom.h"
#include "leds.h"
#include "engine.h"
#include "patch.h"
#include "qspi.h"
#include "remote.h"
#include "usb_midi.h"
#include "ui/app.h"
#include "ui/gfx.h"
#include "ui/splash.h"
#include "victor_dev.h"
#include "rombank.h"
#include "synth/basic_waves.h"
#include "midi_map.h"
#include "settings.h"
#include "autosave.h"
#include "fwupdate.h"

static void splash(const char *status)
{
    ui_splash_draw(status);
    display_flush(gfx_fb);
}

int main(void)
{
    victor_watchdog_start(2000);
    int clock_error = clocks_init();
    display_init();
    splash(clock_error ? (clock_error == 6 ? "CLOCK ERROR 6: NO USB CLOCK" : "CLOCK ERROR") : "STARTING INPUTS");
    uint32_t splash_start = victor_cycles();
    analog_init();
    analog_scan_start();
    if (!clock_error) splash("CHECKING SAMPLE BANK");
    if (!qspi_init_mapped()) {
        splash("SAMPLE FLASH NOT FOUND");
        for (;;) { }   /* watchdog returns to DFU */
    }
    /* Without a bank the models are silent; say so for 3 s (the firmware
       still runs, so patches, MIDI and firmware updates work). */
    basic_waves_init();
    rombank_state bank = rombank_load(1);
    victor_watchdog_kick();
    if (bank != ROMBANK_OK) {
        splash(bank == ROMBANK_MISSING ? "NO SAMPLE BANK" : "SAMPLE BANK CRC ERROR");
        for (uint32_t t = victor_cycles(); victor_cycles() - t < 1200000000u; ) victor_watchdog_kick();
    }
    if (!clock_error) splash("LOADING SETTINGS");
    eeprom_init();
    midi_map_load();
    settings_load();                           /* global MIDI channel, clock out */
    controls_init();
    leds_init();
    leds_write(0, 0);

    static patch current;
    /* Start with the working sound from before the power cycle (autosave.c),
       unsaved edits included; else the last patch (and page, ui_app_init). */
    int slot = settings_last_slot(), dirty = 0;
    if (!autosave_load(&current, &slot, &dirty) &&
        patch_load((unsigned)slot, &current) && (slot = 0, patch_load(0, &current))) patch_init_default(&current);
    victor_watchdog_kick();
    if (!clock_error) splash("STARTING SYNTH");
    engine_init(&current.sound);
    voct_calibration cal;
    if (calibration_load(&cal)) engine_set_calibration(cal);
    {
        out_calibration oc;                         /* X / Y OUT pitch CV (default if none stored) */
        outcal_load(&oc);
        engine_set_out_calibration(&oc);
    }
    ui_app_init(&current, slot, dirty);
    /* Boot animation (3.2 s, ui/splash.c) and 0.75 s on its last frame (the
       version screen), at least 2 s since power-up
       in all; with a clock error the static splash stays up instead. */
    if (clock_error) {
        while (victor_cycles() - splash_start < 800000000u) victor_watchdog_kick();
    } else {
        static uint8_t boot_leds[16];
        uint32_t anim_start = victor_cycles();
        const uint32_t anim_len = 1280000000u;           /* 3.2 s at 400 MHz */
        const uint32_t hold = 300000000u;                /* then the version screen for 0.75 s */
        for (;;) {
            uint32_t el = victor_cycles() - anim_start;
            if (el >= anim_len + hold && victor_cycles() - splash_start >= 800000000u) break;
            ui_splash_frame(el >= anim_len ? 1.0f : (float)el / (float)anim_len, boot_leds);
            display_flush(gfx_fb);
            leds_set_levels(boot_leds);
            for (int k = 0; k < 40; ++k) { leds_pwm_tick(); victor_delay_us(250); }   /* ~10 ms */
            victor_watchdog_kick();
        }
        for (int i = 0; i < 16; ++i) boot_leds[i] = 0;
        leds_set_levels(boot_leds);
    }
    engine_start();
    usb_midi_init();

    static control_events ev;
    static uint8_t led_level[16];
    uint32_t frame = victor_cycles();
    for (;;) {
        if (fwupdate_active()) {
            remote_service();
            victor_watchdog_kick();
            frame = victor_cycles();
            continue; /* do not save patches during flash operations */
        }
        /* 20 ms frame; meanwhile USB MIDI, and the LED PWM every 250 us. */
        for (uint32_t tick = victor_cycles(); victor_cycles() - frame < 8000000u; ) {
            remote_service();
            if (fwupdate_active()) break;
            if (victor_cycles() - tick >= 100000u) {
                tick += 100000u;
                ui_app_leds_live(led_level);
                leds_set_levels(led_level);
                leds_pwm_tick();
            }
        }
        if (fwupdate_active()) continue;
        frame += 8000000u;
        controls_poll(&ev, 20);
        ui_app_handle(&ev);
        settings_service(20);
        autosave_service(20);
        engine_service();
        ui_app_draw();
        display_flush(gfx_fb);
        ui_app_leds(&ev, led_level);
        leds_set_levels(led_level);
        leds_pwm_tick();
        victor_watchdog_kick();
        /* A slow frame (EEPROM or patch save) must not cause a burst of
           catch-up frames. */
        if (victor_cycles() - frame > 8000000u) frame = victor_cycles();
    }
}
