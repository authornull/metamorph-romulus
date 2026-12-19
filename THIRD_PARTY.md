# Third-party code and data

Unless noted, the following are under the MIT License; their copyright notices are
kept in the source files and in the upstream repositories.

| What | Where it is used | Source |
|---|---|---|
| Plaits engines, Braids oscillators, stmlib (Émilie Gillet / Mutable Instruments) | Metamorph model overlays (`metamorph/overlays`, built from `third_party/eurorack`) | https://github.com/pichenettes/eurorack, https://github.com/pichenettes/stmlib |
| Plaits integrated wave bank | `metamorph/firmware/plaits_waves.inc` (losslessly compressed) | https://github.com/pichenettes/eurorack |
| Palette engines (Lyle Mills, after Émilie Gillet) | Metamorph model overlays (built from `third_party/palette`) | https://github.com/lylepmills/eurorack |
| Rings chorus and FxEngine (Émilie Gillet); Warps "Symbiote" reverb (Leandro B) | `*/firmware/fx.c`, ported to C | https://github.com/pichenettes/eurorack, https://github.com/leandrob13/eurorack |
| Braids quantizer scales (Émilie Gillet) | `*/firmware/scales.c` | https://github.com/pichenettes/eurorack |
| PixelFonts (mcer12) | `*/firmware/ui/fonts/` | https://github.com/mcer12/PixelFonts |
| AKWF-FREE single-cycle waveforms (Kristoffer Ekstrand), **CC0 1.0** | Metamorph wave bank (`metamorph/waves`) | https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE |

`tools/fetch_third_party.py` downloads the upstream repositories at the
commits the overlays were built from.

Not included: Behringer's firmware and data (only if you supply your own
V1.06 update files does the flasher use them), Roland D-50 ROM data (from your own dumps),
and SoundFonts (your own).
