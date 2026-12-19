# Wave bank

`akwf_bank.bin` is the wave bank Metamorph's VECTOR, SCAN and other wave
models play, in place of the Victor's factory waves. It is built entirely from [AKWF-FREE](https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE)
(core `AKWF/` set, CC0 1.0). It contains no stock wave data.

- Format: the factory-wave layout read by `../firmware/waves.c`: 126 groups x 4 variants x
  128 little-endian float32 (258,048 bytes), for QSPI `0x40808`. Variant v
  keeps harmonics 1..(64 >> v); the firmware reads variant 0 only.
- Each slot holds a distinct AKWF wave chosen (global optimal assignment) to
  resemble the stock wave in that slot. Families (DOME, SOFT WAVE, TRASHY...)
  and slot numbers stored in patches therefore keep a similar character.
  Waves are rotated/polarity-aligned to the stock wave for VECTOR/SCAN morphs.
- Each slot has its own name (`name` in `akwf_bank.json`); slots sharing a
  name stem form a family (ARCH 1-9, GLINT 1-13, ...), grouped exactly like
  the factory families. The firmware reads the names from QSPI `0x1178C` (10 characters, space-padded,
  plus a zero byte each). The flasher writes that table into the boot record
  when Behringer's program is not installed; with it installed, Behringer's
  own names (from your copy) are shown instead, in the same families.
- Checked in the browser engine: all 41 models pass; VECTOR level 0.153 -> 0.155 RMS
  (factory waves: 0.153).

Rebuild (needs numpy, scipy, an AKWF-FREE checkout and a dump of a stock
Victor's external flash, used only to measure the factory slots):

    python -I build_akwf_bank.py QSPI_DUMP AKWF-FREE/AKWF OUT_DIR

`spec` = spectral similarity to the stock slot (1.0 identical, < 0.85 is a
loose match where no close AKWF wave exists).

| # | Name | AKWF wave | spec |
|---|---|---|---|
| 0 | PLUCKY | `AKWF_bw_squ/AKWF_squ_0029.wav` | 0.98 |
| 1 | KEYCLICK | `AKWF_0006/AKWF_0593.wav` | 0.89 |
| 2 | MALLET 1 | `AKWF_snippets/AKWF_snippet_0013.wav` | 0.90 |
| 3 | GLIDE | `AKWF_bw_blended/AKWF_blended_0070.wav` | 0.88 |
| 4 | CLANGOR | `AKWF_stereo/AKWF_stereo_0155.wav` | 0.98 |
| 5 | MALLET 2 | `AKWF_0012/AKWF_1193.wav` | 0.89 |
| 6 | WARM BOX 1 | `AKWF_bitreduced/AKWF_bitreduced_0038.wav` | 0.98 |
| 7 | STORM 1 | `AKWF_0007/AKWF_0668.wav` | 0.77 |
| 8 | STORM 2 | `AKWF_0005/AKWF_0422.wav` | 0.91 |
| 9 | STORM 3 | `AKWF_bw_squ/AKWF_squ_0051.wav` | 0.95 |
| 10 | STORM 4 | `AKWF_bitreduced/AKWF_bitreduced_0032.wav` | 0.96 |
| 11 | SHINY BOX | `AKWF_0013/AKWF_1208.wav` | 0.96 |
| 12 | TUBE | `AKWF_0007/AKWF_0680.wav` | 0.80 |
| 13 | NARROW BOX | `AKWF_snippets/AKWF_snippet_0037.wav` | 0.97 |
| 14 | DOWNHILL | `AKWF_bw_saw/AKWF_saw_0044.wav` | 0.92 |
| 15 | GRIT 1 | `AKWF_vgame/AKWF_vgame_0115.wav` | 0.92 |
| 16 | CHIME | `AKWF_dbass/AKWF_dbass_0056.wav` | 0.88 |
| 17 | FURRY | `AKWF_0011/AKWF_1084.wav` | 0.90 |
| 18 | SILKEN | `AKWF_bitreduced/AKWF_bitreduced_0039.wav` | 0.94 |
| 19 | VIVID | `AKWF_0007/AKWF_0659.wav` | 0.96 |
| 20 | DAWN | `AKWF_0016/AKWF_1571.wav` | 0.94 |
| 21 | CHARGE | `AKWF_0005/AKWF_0423.wav` | 0.95 |
| 22 | NASAL | `AKWF_0003/AKWF_0284.wav` | 0.97 |
| 23 | MULTIPULSE | `AKWF_oscchip/AKWF_oscchip_0053.wav` | 0.94 |
| 24 | WARM BOX 2 | `AKWF_0016/AKWF_1575.wav` | 0.96 |
| 25 | OVERTONE A | `AKWF_0009/AKWF_0892.wav` | 0.95 |
| 26 | WIRE RAMP | `AKWF_0009/AKWF_0850.wav` | 0.85 |
| 27 | MALLET 3 | `AKWF_bw_blended/AKWF_blended_0019.wav` | 0.81 |
| 28 | WIRE BOX | `AKWF_0013/AKWF_1207.wav` | 0.92 |
| 29 | OVERTONE B | `AKWF_0006/AKWF_0543.wav` | 0.92 |
| 30 | STIR | `AKWF_0006/AKWF_0565.wav` | 0.97 |
| 31 | RISE | `AKWF_0011/AKWF_1059.wav` | 0.93 |
| 32 | SINE | `AKWF_eorgan/AKWF_eorgan_0054.wav` | 1.00 |
| 33 | SAW | `AKWF_0016/AKWF_1540.wav` | 1.00 |
| 34 | SQUARE | `AKWF_bitreduced/AKWF_squ2bit.wav` | 1.00 |
| 35 | ARCH 1 | `AKWF_linear/AKWF_linear_0031.wav` | 0.91 |
| 36 | ARCH 2 | `AKWF_pluckalgo/AKWF_pluckalgo_0008.wav` | 0.86 |
| 37 | WARM ARCH | `AKWF_eorgan/AKWF_eorgan_0023.wav` | 0.89 |
| 38 | ARCH 3 | `AKWF_0005/AKWF_0494.wav` | 0.80 |
| 39 | ARCH 4 | `AKWF_0002/AKWF_0179.wav` | 0.77 |
| 40 | GRIT 2 | `AKWF_bw_squ/AKWF_squ_0052.wav` | 0.91 |
| 41 | GRIT 3 | `AKWF_overtone/AKWF_overtone_0038.wav` | 0.90 |
| 42 | GRIT 4 | `AKWF_snippets/AKWF_snippet_0041.wav` | 0.94 |
| 43 | GRIT 5 | `AKWF_0004/AKWF_0309.wav` | 0.90 |
| 44 | ARCH 5 | `AKWF_snippets/AKWF_snippet_0016.wav` | 0.88 |
| 45 | AIRY SAW | `AKWF_bw_sawgap/AKWF_gapsaw_0030.wav` | 0.97 |
| 46 | PEAK SAW | `AKWF_0003/AKWF_0285.wav` | 0.96 |
| 47 | PEAK BOX | `AKWF_0002/AKWF_0110.wav` | 0.93 |
| 48 | THROAT | `AKWF_0003/AKWF_0265.wav` | 0.78 |
| 49 | BELLOWS | `AKWF_0017/AKWF_1678.wav` | 0.94 |
| 50 | PULSE | `AKWF_0006/AKWF_0503.wav` | 0.96 |
| 51 | LAZY SAW | `AKWF_0014/AKWF_1345.wav` | 0.97 |
| 52 | GLINT 1 | `AKWF_0015/AKWF_1423.wav` | 0.81 |
| 53 | GLINT 2 | `AKWF_0014/AKWF_1327.wav` | 0.82 |
| 54 | GLINT 3 | `AKWF_0010/AKWF_0907.wav` | 0.79 |
| 55 | MIDRANGE | `AKWF_0010/AKWF_0976.wav` | 0.95 |
| 56 | CLATTER 1 | `AKWF_0013/AKWF_1271.wav` | 0.74 |
| 57 | HUM | `AKWF_clarinett/AKWF_clarinett_0025.wav` | 0.93 |
| 58 | ARCH 6 | `AKWF_fmsynth/AKWF_fmsynth_0122.wav` | 0.66 |
| 59 | CUSHION 1 | `AKWF_eorgan/AKWF_eorgan_0123.wav` | 0.93 |
| 60 | ARCH 7 | `AKWF_0009/AKWF_0896.wav` | 0.86 |
| 61 | GLINT 4 | `AKWF_theremin/AKWF_theremin_0017.wav` | 0.80 |
| 62 | GLINT 5 | `AKWF_0008/AKWF_0701.wav` | 0.95 |
| 63 | CUSHION 2 | `AKWF_eorgan/AKWF_eorgan_0055.wav` | 0.84 |
| 64 | ARCH 8 | `AKWF_0003/AKWF_0267.wav` | 0.80 |
| 65 | DRAWBAR | `AKWF_0012/AKWF_1188.wav` | 0.84 |
| 66 | GLINT 6 | `AKWF_0009/AKWF_0803.wav` | 0.97 |
| 67 | MELLOW 1 | `AKWF_stereo/AKWF_stereo_0066.wav` | 0.97 |
| 68 | MELLOW 2 | `AKWF_vgamebasic/AKWF_vgsaw_0006.wav` | 0.98 |
| 69 | GLINT 7 | `AKWF_raw/AKWF_raw_0021.wav` | 0.92 |
| 70 | REED | `AKWF_0017/AKWF_1670.wav` | 0.97 |
| 71 | MELLOW 3 | `AKWF_0007/AKWF_0608.wav` | 0.97 |
| 72 | MELLOW 4 | `AKWF_0006/AKWF_0590.wav` | 0.97 |
| 73 | HORN | `AKWF_0014/AKWF_1314.wav` | 0.98 |
| 74 | MELLOW 5 | `AKWF_0007/AKWF_0698.wav` | 0.97 |
| 75 | JUNK 1 | `AKWF_stereo/AKWF_stereo_0083.wav` | 0.97 |
| 76 | JUNK 2 | `AKWF_hdrawn/AKWF_hdrawn_0017.wav` | 0.97 |
| 77 | JUNK 3 | `AKWF_bw_sawgap/AKWF_gapsaw_0018.wav` | 0.96 |
| 78 | JUNK 4 | `AKWF_0018/AKWF_1776.wav` | 0.96 |
| 79 | JUNK 5 | `AKWF_0013/AKWF_1250.wav` | 0.96 |
| 80 | JUNK 6 | `AKWF_0007/AKWF_0609.wav` | 0.98 |
| 81 | TWANGER 1 | `AKWF_0014/AKWF_1336.wav` | 0.97 |
| 82 | TWANGER 2 | `AKWF_bitreduced/AKWF_bitreduced_0007.wav` | 0.97 |
| 83 | MELLOW 6 | `AKWF_0011/AKWF_1053.wav` | 0.98 |
| 84 | NEEDLE 1 | `AKWF_0004/AKWF_0380.wav` | 0.77 |
| 85 | NEEDLE 2 | `AKWF_bw_sawgap/AKWF_gapsaw_0029.wav` | 0.93 |
| 86 | GLINT 8 | `AKWF_0007/AKWF_0618.wav` | 0.89 |
| 87 | GLINT 9 | `AKWF_raw/AKWF_raw_0018.wav` | 0.93 |
| 88 | GLINT 10 | `AKWF_0017/AKWF_1619.wav` | 0.80 |
| 89 | CUSHION 3 | `AKWF_0001/AKWF_0038.wav` | 0.73 |
| 90 | CUSHION 4 | `AKWF_0009/AKWF_0843.wav` | 0.90 |
| 91 | CLATTER 2 | `AKWF_0009/AKWF_0861.wav` | 0.59 |
| 92 | NEEDLE 3 | `AKWF_0006/AKWF_0595.wav` | 0.86 |
| 93 | GLINT 11 | `AKWF_distorted/AKWF_distorted_0007.wav` | 0.79 |
| 94 | CUSHION 5 | `AKWF_fmsynth/AKWF_fmsynth_0119.wav` | 0.88 |
| 95 | MELLOW 7 | `AKWF_fmsynth/AKWF_fmsynth_0031.wav` | 0.95 |
| 96 | SINE 2 | `AKWF_granular/AKWF_granular_0042.wav` | 0.99 |
| 97 | HARD SYNC | `AKWF_0005/AKWF_0426.wav` | 0.96 |
| 98 | JUNK 7 | `AKWF_0009/AKWF_0858.wav` | 0.95 |
| 99 | SHIMMER | `AKWF_0003/AKWF_0254.wav` | 0.91 |
| 100 | ARCH 9 | `AKWF_eorgan/AKWF_eorgan_0137.wav` | 0.80 |
| 101 | NEEDLE 4 | `AKWF_0019/AKWF_1820.wav` | 0.74 |
| 102 | NEEDLE 5 | `AKWF_bw_sawgap/AKWF_gapsaw_0031.wav` | 0.62 |
| 103 | JUNK 8 | `AKWF_clavinet/AKWF_clavinet_0031.wav` | 0.87 |
| 104 | JUNK 9 | `AKWF_hvoice/AKWF_hvoice_0093.wav` | 0.78 |
| 105 | JUNK 10 | `AKWF_piano/AKWF_piano_0022.wav` | 0.80 |
| 106 | JUNK 11 | `AKWF_clavinet/AKWF_clavinet_0009.wav` | 0.82 |
| 107 | JUNK 12 | `AKWF_0015/AKWF_1483.wav` | 0.88 |
| 108 | JUNK 13 | `AKWF_clavinet/AKWF_clavinet_0015.wav` | 0.84 |
| 109 | GLINT 12 | `AKWF_granular/AKWF_granular_0028.wav` | 0.65 |
| 110 | GLINT 13 | `AKWF_0017/AKWF_1620.wav` | 0.80 |
| 111 | JUNK 14 | `AKWF_0011/AKWF_1079.wav` | 0.72 |
| 112 | JUNK 15 | `AKWF_cello/AKWF_cello_0014.wav` | 0.83 |
| 113 | PRISM | `AKWF_birds/AKWF_birds_0011.wav` | 0.69 |
| 114 | CUSHION 6 | `AKWF_fmsynth/AKWF_fmsynth_0057.wav` | 0.77 |
| 115 | JUNK 16 | `AKWF_granular/AKWF_granular_0015.wav` | 0.94 |
| 116 | CALM 1 | `AKWF_ebass/AKWF_ebass_0045.wav` | 0.95 |
| 117 | CALM 2 | `AKWF_eorgan/AKWF_eorgan_0104.wav` | 0.98 |
| 118 | NEBULA | `AKWF_0012/AKWF_1113.wav` | 0.74 |
| 119 | FIFTH GRIT | `AKWF_overtone/AKWF_overtone_0027.wav` | 0.95 |
| 120 | OCTAVES | `AKWF_vgame/AKWF_vgame_0116.wav` | 0.99 |
| 121 | TRI PLUS | `AKWF_vgame/AKWF_vgame_0084.wav` | 0.92 |
| 122 | PULSE PLUS | `AKWF_0006/AKWF_0513.wav` | 0.98 |
| 123 | CLIMB BOX | `AKWF_0012/AKWF_1128.wav` | 0.96 |
| 124 | MELLOW 8 | `AKWF_0019/AKWF_1886.wav` | 0.99 |
| 125 | CLATTER 3 | `AKWF_snippets/AKWF_snippet_0043.wav` | 0.63 |
