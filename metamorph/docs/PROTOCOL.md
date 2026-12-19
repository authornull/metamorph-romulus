# USB MIDI protocol (editor and librarian)

The firmware appears as a USB MIDI 1.0 device named **VICTOR METAMORPH**
(VID:PID 1209:000F, from the pid.codes test range). Romulus uses the same
name and protocol; its HELLO version starts with `R`.
Implementation: `remote.c`; USB driver: `../devkit/drivers/usb_midi.c`.

## MIDI control

| Message | Effect |
|---|---|
| Note on / off | Gate (OR-ed with GATE IN and the joystick press). The most recent held note sets pitch relative to C4 when TUNE → MIDI PITCH is ON (the default). |
| CC 1 | TIMBRE |
| CC 74 | COLOR |
| CC 16 / 17 | X / Y |
| CC 7 | LEVEL |

SYSTEM → MIDI CHANNEL (global since 0.3.0): omni or 1–16. MIDI clock (F8)
with START / CONTINUE / STOP drives the SEQ page when its CLOCK is MIDI;
SYSTEM → MIDI CLOCK OUT sends the internal SEQ clock as F8. CC values set base parameters
(0–127 over the full range), exactly like turning DATA. The CC map above is
the default; MIDI LEARN (Actions menu on any parameter) replaces it and is
kept in the EEPROM.

## SysEx framing

Every message is `F0 7D 56 4D <cmd> <payload…> F7` (7D = non-commercial
manufacturer ID, `56 4D` = "VM"). The device replies with `<cmd> | 0x40`.
Commands that return no data reply with `7E <cmd> <code>`:

| Code | Meaning |
|---|---|
| 0 | ok |
| 1 | unknown command |
| 2 | bad index |
| 3 | bad patch data |
| 4 | engine busy, retry |
| 5 | route refused (loop or not modulatable) |
| 6 | flash write failed |

Encodings inside the payload (all bytes are 7-bit):

| Name | Format |
|---|---|
| u7 | 1 byte |
| u14 | 2 bytes, least significant 7 bits first |
| u21 | 3 bytes, LS first |
| s32 | u21 then u14: a two's-complement 32-bit value |
| str | ASCII bytes then 0 |
| packed | 8-bit data in groups of up to 7 bytes, each group preceded by a byte holding the groups' MSBs (bit j = MSB of byte j) |

## Commands

| Cmd | Request payload | Reply |
|---|---|---|
| `00` HELLO | — | `40`: proto u7 (1), param count u14, model count u7, source count u7, routes u7, patch slots u7, inputs u7, motion points u7, name str, firmware version str (e.g. `0.1.0`; absent before 0.1.0) |
| `01` PARAM DESC | id u14 | `41`: id u14, exists u7; then unit u7, curve u7, modulatable u7, min s32, max s32, default s32 (all ×1000, in display units), name str, label count u7, labels str… |
| `02` MODEL INFO | model u7 | `42`: model u7, name str, names of TIMBRE, COLOR, X, Y (str each), names of WAVE A–D (str each, empty = unused), group str, browse position u7 (from 0.1.5), choice count u7 + choice names str (WAVE A as named choices, e.g. LA tones; from 0.2.0) |
| `03` SOURCE NAME | source u7 | `43`: source u7, name str |
| `10` GET CURRENT | — | `50`: slot u7, valid u7 (1), dirty u7, patch packed |
| `11` SET CURRENT | patch packed | ack; replaces the edit buffer (5 ms crossfade), not saved |
| `12` SET PARAM | id u14, value u21 (0–65535 = normalised 0–1) | none on success (fire and forget); `7E` on error |
| `13` SET ROUTE | slot u7, enabled u7, source u7, dest u14, depth u21, offset u21 (each = value × 32767 + 65536) | ack (5 = refused) |
| `14` STATUS | — | `54`: source count u7, then per source u14 (value × 8191 + 8192), gate u7, LFO 1–4 phase u14 (×16383), ENV 1–4 stage u7, frequency u21 (Hz × 10), peak CPU u14 (per mille) |
| `15` SCOPE | — | `55`: 64 × u7 (one output cycle, value × 63 + 64) |
| `20` LIST | — | `60`: slots u7, per slot valid u7 + name str, current slot u7 |
| `21` READ SLOT | slot u7 | `61`: slot u7, valid u7, dirty u7, patch packed (empty if not valid) |
| `22` WRITE SLOT | slot u7, patch packed | ack; saves to flash (two-copy commit) without touching the edit buffer |
| `23` LOAD SLOT | slot u7 | ack; loads into the edit buffer, as on the PATCH page |
| `24` SAVE CURRENT | slot u7 | ack; saves the edit buffer to the slot |
| `25` RENAME | name: up to 12 ASCII bytes | ack; renames the edit buffer (dirty) |
| `30` READ FLASH | offset u21, length u14 (1–1024) | `70`: offset u21, bytes packed. Read-only view of the module's 2 MiB flash; the editor reads the factory waves (0x40808, 258,048 bytes) and wave names (0x1178C, 126 × 11) to play the browser preview |
| `31` FW BEGIN | length u21, CRC-32 u35 | ack; checks the compatible selector, invalidates and erases the first firmware-slot sector |
| `32` FW DATA | offset u21, up to 256 bytes packed | ack; sequential; identical accepted chunks may be retried |
| `33` FW FINISH | — | ack; verifies readback CRC and vectors, then commits the image header |
| `34` FW ABORT | — | ack; leaves any incomplete slot unbootable and resumes normal operation |
| `35` FW REBOOT | — | ack; only after successful finish; resets without entering DFU |
| `36` ARM UPDATER | — | ack (6 = EEPROM write failed); sets the Behringer bootloader's update flag (EEPROM `0x7FC0` = `AA`). Nothing else happens until the module is switched off and on: it then starts Behringer's USB updater (`1397:12A0`) instead of the firmware, and the bootloader clears the flag. A power cycle is needed because the firmware's watchdog survives a reset and the updater does not refresh it |
| `70` ENTER DFU | — | ack, then the module reboots into USB DFU (firmware updates without button holds). Unreliable: the first ROM DFU after a software reset may not enumerate. If it does not appear, power-cycle with X/MOD held |

Firmware-update acknowledgements use command-specific codes: `0` success,
`1` wrong state, `2` invalid length/offset, `3` flash operation failure,
`4` readback/CRC failure, `5` invalid vectors, `6` compatible selector not
found. The main loop services MIDI and the watchdog during a transfer but
pauses UI, patch writes and overlay loads. Audio may be interrupted. Writes
are limited to `0x180000..0x1b0fff`; factory waves, preset sectors, the LA
bank and model packages are outside that range. The compatible selector falls
back to stock if the slot is missing or corrupt.

The web flasher (`docs/flasher.js`, section 1) is the host side. The module
first needs the boot selector, which the flasher's Install puts in place;
without it the update is refused (`6`). Installing through Behringer's
updater erases the whole external flash.

## Patch data (v3)

The bytes are exactly the patch record stored in flash (`patch.c`):

```
header 16:  'VMP2' u32 | version u16 (3) | payload length u16 | sequence u32 | CRC-32 u32
payload:    name 12 bytes (ASCII, 0-padded)
            parameter count u16 (N)
            N × u16: integer/enum parameters as value + 32768, others normalised × 65535
            16 routes × 8: enabled, source, dest, 0, depth s16 (×32767), offset s16
            8 motion recordings × 258: duration_ms u16, 128 × s8 X, 128 × s8 Y
            'SQ', 16 × s8 step note (semitones), 16 × u8 step flags (1 on, 2 tie)
```

The 'SQ' block (0.3.0) is optional on read: older records load with all
steps on at note 0, and older firmware ignores it. A deleted slot is a
header-only record (version 0xDE1E, length 0); it reads as empty.

All values are little endian. The CRC-32 (zlib polynomial) covers the
payload. Version 2 records (80 parameters, no count field) are also
accepted.
