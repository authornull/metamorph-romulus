# [Visit the Metamorph and Romulus firmware website](https://authornull.github.io/metamorph-romulus/)

# Victor Metamorph and Romulus: open-source custom firmware for the Behringer Victor

Free, open-source alternative firmware for the **Behringer Victor** Eurorack
module (STM32H750): two replacement firmwares, the drivers they are built on,
and a web flasher that installs them from Chrome or Edge over USB.

- **[Metamorph](metamorph/)**: a macro-oscillator synth with 41 models
  (vector, wavetable scan, analog, FM, physical, granular, LA and more), a
  modulation matrix, LFOs, envelopes with motion recording, a sequencer,
  filter, effects and 64 patch slots. [Manual](docs/manual/manual.html).
- **[Romulus](romulus/)**: a General MIDI ROMpler that plays a SoundFont from
  the module's flash, with multisample, granular, time-stretch, vocoder and
  vintage-sampler engines, and the same pages, modulation and effects. [Manual](docs/manual/romulus-manual.html).

This is unofficial firmware. It is not made, endorsed or supported by
Behringer / Music Tribe; Behringer and Victor are their trademarks, used only
to name the hardware. No Behringer code or data is in this repository.

## Read this first: no warranty, no support

**Use it entirely at your own risk.** This firmware is experimental and comes without any warranty. Flashing can fail and can leave a module unusable ("bricked"), and it may void your warranty. Nobody involved accepts responsibility for damaged, bricked or misbehaving devices, or for lost patches or data. No support is offered: please do not expect help with a bricked module, troubleshooting or replies of any kind. Behringer's bootloader is not modified, which normally leaves their own updater available for reinstalling, but that is not guaranteed. This project is not affiliated with Behringer / Music Tribe: do not contact them about it.

Back up your patches first (the flasher can), and only flash a module you are
prepared to lose.

## Install

Open the [firmware website](https://authornull.github.io/metamorph-romulus/) and its flasher in desktop
Chrome or Edge, connect the Victor by USB and follow the page. Everything happens in the browser; your
files are not uploaded anywhere.

| | Metamorph | Romulus |
|---|---|---|
| Needs | nothing else | A General MIDI SoundFont (`.sf2`, about 1.3 MB of samples fit) |
| Optional | Your own Roland D-50 PCM ROM dumps (IC30, IC29) for the LA model | |
| Optional | Behringer's V1.06 program file (`VICTOR_INTFLASH_CRY_V106.bin`), to keep Behringer's firmware on SAVE | the same |

Installing erases the module's external flash (patches and samples; the
flasher can back up patches first). Settings and calibration in the EEPROM
stay. Behringer's bootloader is never touched, so the original firmware can
normally be put back (flasher section 3, with the V1.06 files; not guaranteed). Later updates
go over USB MIDI and keep everything.

Hold at power-on:

| Buttons | Starts |
|---|---|
| none | Metamorph or Romulus |
| SAVE | Behringer's firmware (if installed with the V1.06 program file), else STM32 DFU |
| X/MOD | STM32 DFU |
| X/MOD + SAVE | Behringer's updater, to install again if the firmware does not start |

## Build

Needs Python 3 and `arm-none-eabi-gcc` (on PATH, or `ARM_GCC_BIN` set to its
`bin` directory). The released images were built with GCC 16.1.

```
python devkit/build.py metamorph/firmware      # -> metamorph/firmware/build/app.bin
python devkit/build.py romulus/firmware        # -> romulus/firmware/build/app.bin
```

Install your build with the flasher's "Use my own build". For the model
packages, the editor engine and the flasher's files:

```
python tools/fetch_third_party.py              # upstream sources, pinned commits (needs git)
python tools/build_release.py                  # apps, selector, overlays -> docs/firmware/
python tools/build_splash.py                   # boot animations for the site (needs zig or a C compiler)
python tools/build_manuals.py                  # manual PDFs and print booklets (needs Chrome/Edge and pypdf)
```

The manuals (`docs/manual/`) are HTML, printed to PDF: a normal PDF for the
screen, and booklets in letter, half-letter and quarter-letter sizes,
arranged for saddle-stitch printing (`docs/manual/print/index.html` explains
how to print them).

## Layout

| Path | Content |
|---|---|
| `metamorph/` | Metamorph firmware, model overlays, editor engine build, docs |
| `romulus/` | Romulus firmware, SoundFont bank builder, docs |
| `devkit/` | Shared startup, drivers and build script; hardware reference in its README |
| `selector/` | The boot selector Behringer's bootloader starts: picks the firmware, stock or DFU |
| `docs/` | The GitHub Pages site: home page, flasher (`flash.html`), editor, and the manuals for both firmwares |
| `tools/` | Release build, third-party fetch, manuals and splash renderers |

## How installing works

Behringer's bootloader starts whatever program record is at the start of
external flash, and its USB updater writes two records: that program
record and the external flash data. The flasher builds both in the browser:

- The program record is the boot selector. Built with your V1.06 program
  file, it is Behringer's application with two vectors changed and the
  selector appended, so SAVE still starts it; without that file, it is the
  selector alone (plus Metamorph's wave names).
- The data record holds the firmware slot, plus the wave bank and model
  packages (Metamorph) or the SoundFont bank (Romulus).

Both are encoded the way Behringer's updater expects. A V1.06 file is
checked by SHA-256 before use, and a program record built from it must
match the one tested on hardware. Going back to stock (section 3) needs
both V1.06 files.

## License

MIT (see `LICENSE`), except third-party code under its own MIT notices; see
`THIRD_PARTY.md`.
