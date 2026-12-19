# Device kit

Startup, drivers and the build script shared by Metamorph, Romulus and the
boot selector. `build.py <firmware dir>` compiles every `.c`/`.S` under that
directory (except `build/` and `host/`) with this startup and these drivers,
and writes `<firmware dir>/build/app.bin`, linked at `0x24040000`.

## Boot chain

1. Behringer's bootloader (internal flash, never modified) checks the
   buttons and the EEPROM update flag, then loads the program record from
   external flash `0x000000` to RAM `0x24000000` and starts it.
   X/MOD + SAVE held, or EEPROM `0x7FC0` = `0xAA`: it starts its USB updater
   (USB serial `1397:12A0`) instead and clears the flag.
2. The program record is the boot selector (`../selector`). X/MOD held: ROM
   DFU. SAVE held: Behringer's app (if the record contains it). Otherwise it
   checks the firmware slot's header, CRC and vectors and copies the app to
   `0x24040000`.
3. The app (`dev_start.S`) turns off SysTick, clears pending SysTick/PendSV
   and NVIC interrupts, sets VTOR, enables the FPU, clears `.bss` and calls
   `main()`. The selector hands over with interrupts masked.

## Memory

| Region | Use |
|---|---|
| `0x24040000`–`0x2406FFFF` | The app: vectors, code and data (max 192 KiB) |
| `0x24070000`–`0x2407FBFF` | Model overlay RAM (Metamorph) |
| `0x2407FC00`–`0x2407FFFF` | Crash record (kept across a reset) |
| `0x24000000`–`0x2403FFFF` | `.bss` and stack, cleared at startup |
| `0x30000000` (SRAM1, 128 KiB) | DMA buffers, non-cacheable via the MPU (`VICTOR_DMA`) |

Code is built with the hard-float ABI (`-mfpu=fpv5-d16`) and no C library
(`minilib.c` has the few helpers needed).

## External flash (W25Q16, 2 MiB, QSPI)

| Offset | Content |
|---|---|
| `0x000000`–`0x03FFFF` | Program record (the boot selector) |
| `0x040000`–`0x0FFFFF` | Metamorph: wave bank at `0x040808` (factory-wave layout); Romulus: sample bank |
| `0x100000`–`0x17FFFF` | Metamorph patch slots; Romulus: sample bank |
| `0x180000`–`0x1B0FFF` | Firmware slot: 32-byte `VMFW` header + app |
| `0x1B1000`–`0x1BFFFF` | Metamorph: LA sample bank; Romulus: samples, then patch slots from `0x1BF000` |
| `0x1C0000`–`0x1FEFFF` | Metamorph: model overlay packages |

The QSPI driver only writes `0x100000`–`0x1FEFFF`. Behringer's updater
erases the whole chip before it writes. A memory-mapped read of the last
bytes of the declared size returns bad data and stalls the controller, so
FSIZE is set to 4 MiB and the last sector is unused.

## EEPROM (24C256, 32 KiB, I2C1 address 0xA0)

| Offset | Content |
|---|---|
| `0x0000`–`0x007F` | Behringer settings and calibration |
| `0x0840`–`0x103F` | Behringer presets (32 × 64 bytes) |
| `0x1100`–`0x7EFF` | This firmware: V/OCT calibration, settings, MIDI map, autosave |
| `0x7FC0` | Behringer bootloader update flag (`0xAA` = start the updater) |

`eeprom_write()` refuses anything outside `0x1100`–`0x7EFF`;
`eeprom_request_updater()` sets only the update flag.

## Hardware

- STM32H750 at 400 MHz from an 8 MHz HSE crystal; audio at 134.375 kHz
  (SPI3 I2S to a PCM5100A DAC). Only the first I2S word of each frame
  reaches MIX OUT. An I2S underrun stalls SPI3 until it is restarted.
- The supply configuration (PWR_CR3) has to be locked before a VOS change
  takes effect.
- Display: SPI2, SH1106-type 128×64 OLED. SSI has to be set before MASTER,
  or the SPI raises MODF and disables itself.
- Buttons, active low with pull-ups: PD9 X/MOD, PD10 SAVE, PA3 FREQ,
  PC2 Y/MOD, PD7 joystick press. DATA encoder: TIM3 on PC6/PB5, no detents.
- LEDs: SPI4 shift register (PE12 SCK, PE6 MOSI, PE4 latch), two bytes,
  active high. Byte 0: b0/b1 page 5 red/green, b2/b3 page 6, b4 SAVE,
  b5 FREQ, b6 Y/MOD, b7 X/MOD. Byte 1: pages 1-4, red/green each.
- Analog inputs:

  | ADC | Pin | Function |
  |---|---|---|
  | ADC1 INP16 | PA0 | Joystick X (reads inverted) |
  | ADC1 INP17 | PA1 | Joystick Y (reads inverted) |
  | ADC1 INP14 | PA2 | V/OCT knob |
  | ADC1 INP4 | PC4 | X IN |
  | ADC1 INP11 | PC1 | FM IN |
  | ADC1 INP7 | PA7 | FM knob |
  | ADC1 INP8 | PC5 | Y IN |
  | ADC1 INP5 | PB1 | GATE IN (the input stage inverts) |
  | ADC2 INP10 | PC0 | V/OCT IN |
  | ADC3 INP1 via HC4051 6 / 5 / 3 | PC3_C | X / Y / GATE jack-detect (high when patched) |

- DAC1 ch1 (PA4) = X OUT, ch2 (PA5) = Y OUT, DC-coupled; they pass audio
  to 20 kHz.
- QSPI: bank 1, PB2 CLK, PB10 nCS, PD11 IO0, PD12 IO1 (AF9), WP#/HOLD#
  driven high; fast read `0x0B`, single line, 50 MHz.
- Watchdog: the firmware runs a 2 s IWDG. It survives a software reset and
  only a power cycle stops it; Behringer's updater does not refresh it.
  The ROM can leave an IWDG prescaler update pending, so
  `victor_watchdog_start()` waits for it first.
- The ROM DFU bootloader enters with the D-cache off but random tag RAM:
  never clean by set/way before invalidating. NVIC priority registers are
  byte-wide.
