'use strict';
/* Builds what Behringer's Victor updater accepts, entirely in the browser.
 *
 * The updater takes two records: a program record (loaded to RAM by the
 * Behringer bootloader at every power-on) and a QSPI record (external flash
 * from 0x040000). Both are SPECK64/128-CBC encoded; the program record also
 * has a 16-byte header (length, byte sum, marker) and 64 zero bytes after it.
 *
 *  Program record = the boot selector (selector/). With the user's V1.06
 *    program file it keeps Behringer's app inside (SAVE at power-on = stock);
 *    without, the no-stock selector is used, carrying Metamorph's wave-slot
 *    names where Behringer's app would have them (QSPI 0x1178C).
 *  QSPI record = 0x040000-0x1FEFFF: Metamorph's wave bank (AKWF) at 0x040808,
 *    firmware, LA samples and model packages; Romulus's sample bank and
 *    firmware.
 *
 * Nothing here touches a device; flasher.js sends the result.
 */
const VIC = {
  PROGRAM_LEN: 0x40040, PAYLOAD_LEN: 0x40000, STOCK_APP_LEN: 0x12c48,
  QSPI_START: 0x040000, QSPI_END: 0x1ff000, FW_SLOT: 0x180000, LA_START: 0x1b1000, LA_END: 0x1c0000,
  LOAD: 0x24040000,
  APP_MAX: Math.min(0x2407f800 - 0x24050000 - 32, 0x1b1000 - 0x180000 - 32, 0x24070000 - 0x24040000),
  SELECTOR_APP_MAX: 0x30000,
  /* Behringer's V1.06 update files and what they decode to. */
  V106_PROGRAM_SHA: '2566d6d45d4347a83078be2be0bd30beef390352441ab6fd5f4e721167d41b5b',
  V106_QSPI_SHA: 'aaca7c321372b9cf0ae18c41c2b3166d8bcf5b1740b854026b829745055a26a4',
  V106_PAYLOAD_SHA: '7233fc29f6accc049c85cd86d56004f96f7cfb98480802c166ef8f651e220812',
  WAVES_AT: 0x040808, NAMES_AT: 0x1178c,
  /* The selector program record built from V1.06 + selector-patch.bin, as
     installed and confirmed on hardware. */
  TESTED_SELECTOR_SHA: 'a11953f645104d8707c1a6394f4c13a67823b4ba47bb9b97acc24d23f056cc34',
  /* D-50 PCM ROM dumps (first 256 KiB of each; MAME CRCs). */
  D50_IC30_CRC: 0x1461c0fb, D50_IC29_CRC: 0xe50599bf,
  KEY: new TextEncoder().encode('-MakeLoveNotWar-'),
  IV: [0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55],
};

/* ---------- helpers ---------- */
const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; ++n) { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; }
  return t;
})();
function crc32(b, c = 0xffffffff) { for (let i = 0; i < b.length; ++i) c = CRC_TABLE[(c ^ b[i]) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; }
async function sha256hex(b) {
  const d = await crypto.subtle.digest('SHA-256', b);
  return [...new Uint8Array(d)].map(x => x.toString(16).padStart(2, '0')).join('');
}
function concat(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}
function words(...v) { const b = new Uint8Array(4 * v.length), d = new DataView(b.buffer); v.forEach((x, i) => d.setUint32(4 * i, x >>> 0, true)); return b; }
const hex8 = v => (v >>> 0).toString(16).padStart(8, '0');

/* ---------- SPECK64/128, CBC ---------- */
const rol = (v, n) => ((v << n) | (v >>> (32 - n))) >>> 0;
const ror = (v, n) => ((v >>> n) | (v << (32 - n))) >>> 0;
function speckKeys(key) {
  const d = new DataView(key.buffer, key.byteOffset, 16);
  const w = [0, 1, 2, 3].map(i => d.getUint32(4 * i, true)), keys = new Uint32Array(27);
  for (let i = 0; i < 27; ++i) {
    keys[i] = w[0];
    const j = 1 + i % 3;
    w[j] = (((ror(w[j], 8) + w[0]) >>> 0) ^ i) >>> 0;
    w[0] = (rol(w[0], 3) ^ w[j]) >>> 0;
  }
  return keys;
}
function speckCbc(data, encrypt) {
  if (data.length % 8) throw new Error('CBC input must be a multiple of 8 bytes');
  const keys = speckKeys(VIC.KEY), out = new Uint8Array(data.length);
  const src = new DataView(data.buffer, data.byteOffset, data.length), dst = new DataView(out.buffer);
  const ivv = new DataView(new Uint8Array(VIC.IV).buffer);
  let p0 = ivv.getUint32(0, true), p1 = ivv.getUint32(4, true);
  for (let o = 0; o < data.length; o += 8) {
    let y = src.getUint32(o, true), x = src.getUint32(o + 4, true);
    if (encrypt) {
      y = (y ^ p0) >>> 0; x = (x ^ p1) >>> 0;
      for (let r = 0; r < 27; ++r) { x = (((ror(x, 8) + y) >>> 0) ^ keys[r]) >>> 0; y = (rol(y, 3) ^ x) >>> 0; }
      p0 = y; p1 = x;
      dst.setUint32(o, y, true); dst.setUint32(o + 4, x, true);
    } else {
      const c0 = y, c1 = x;
      for (let r = 26; r >= 0; --r) { y = ror((y ^ x) >>> 0, 3); x = rol(((x ^ keys[r]) - y) >>> 0, 8); }
      dst.setUint32(o, (y ^ p0) >>> 0, true); dst.setUint32(o + 4, (x ^ p1) >>> 0, true);
      p0 = c0; p1 = c1;
    }
  }
  return out;
}

/* ---------- Behringer files ---------- */
/* V1.06 program file -> Behringer's application (0x12c48 bytes). */
async function stockAppFromProgram(file) {
  if (await sha256hex(file) !== VIC.V106_PROGRAM_SHA) throw new Error('not Behringer\'s V1.06 program file (VICTOR_INTFLASH_CRY_V106.bin)');
  const payload = speckCbc(file.subarray(0, VIC.PAYLOAD_LEN), false);
  if (await sha256hex(payload) !== VIC.V106_PAYLOAD_SHA) throw new Error('V1.06 program did not decode as expected');
  const len = new DataView(payload.buffer).getUint32(0, true);
  const app = payload.slice(16, len);
  if (app.length !== VIC.STOCK_APP_LEN) throw new Error('unexpected V1.06 application size');
  return app;
}

/* ---------- program record ---------- */
/* A RAM image linked at 0x24000000 -> the encoded 0x40040-byte record. */
function programRecord(image) {
  if (image.length < 8 || image.length > VIC.PAYLOAD_LEN - 16) throw new Error('program image too large');
  const len = (16 + image.length + 3) & ~3;
  const payload = new Uint8Array(VIC.PAYLOAD_LEN);
  payload.set(image, 16);
  let sum = 0;
  for (let i = 16; i < len; ++i) sum = (sum + payload[i]) >>> 0;
  payload.set(words(len, sum, 0xefacefac, 0), 0);
  return concat(speckCbc(payload, true), new Uint8Array(64));
}
/* selector-patch.bin = new vectors (8) + code from 0x12c48; splice V1.06 in. */
function selectorWithStock(stockApp, patch) {
  return programRecord(concat(patch.subarray(0, 8), stockApp.subarray(8), patch.subarray(8)));
}
/* selector-nostock.bin, optionally with the wave-name table placed where
   Behringer's app keeps it (QSPI 0x1178C = record image offset 0x1177C). */
function selectorNoStock(image, names) {
  const out = image.slice();
  if (names) {
    const at = VIC.NAMES_AT - 16;
    if (at + names.length > VIC.STOCK_APP_LEN || out.subarray(at, at + names.length).some(b => b !== 0xff))
      throw new Error('name table does not fit the selector placeholder');
    out.set(names, at);
  }
  return programRecord(out);
}

/* ---------- QSPI record ---------- */
/* Firmware slot image: 32-byte 'VMFW' header + app (what the selector loads). */
function firmwareSlot(app) {
  if (app.length < 8 || app.length > VIC.APP_MAX) throw new Error(`app is ${app.length} bytes; at most ${VIC.APP_MAX} fit`);
  const d = new DataView(app.buffer, app.byteOffset), sp = d.getUint32(0, true), reset = d.getUint32(4, true);
  if (sp !== VIC.LOAD || !(reset & 1) || (reset & ~1) >>> 0 < VIC.LOAD || (reset & ~1) >>> 0 >= VIC.LOAD + app.length)
    throw new Error('not a Victor firmware app.bin (vectors are not linked for 0x24040000)');
  return concat(words(0x57464d56, 1, app.length, crc32(app), VIC.LOAD, 0, 0, 0), app);
}
function qspiImage() { return new Uint8Array(VIC.QSPI_END - VIC.QSPI_START).fill(0xff); }
function place(image, at, data, end) {
  if (at < VIC.QSPI_START || at + data.length > (end || VIC.QSPI_END)) throw new Error(`data at ${at.toString(16)} does not fit`);
  image.set(data, at - VIC.QSPI_START);
}
/* Metamorph: wave bank, firmware slot, LA bank (optional), model overlays. */
function metamorphQspi(waves, app, overlays, laBank) {
  if (waves.length !== 126 * 4 * 128 * 4) throw new Error('wave bank has the wrong size');
  const image = qspiImage();
  place(image, VIC.WAVES_AT, waves, 0x100000);
  place(image, VIC.FW_SLOT, firmwareSlot(app), VIC.LA_START);
  if (laBank) place(image, VIC.LA_START, laBank, VIC.LA_END);
  for (const o of overlays) place(image, o.start, o.data, o.end);
  return speckCbc(image, true);
}
/* Romulus: sample bank (0x040000-0x1BEFFF minus the slot), firmware slot. */
function romulusQspi(bank, app) {
  if (app.length > VIC.SELECTOR_APP_MAX) throw new Error('app too large for the selector');
  const image = qspiImage();
  place(image, VIC.QSPI_START, bank, 0x1bf000);
  for (let a = VIC.FW_SLOT; a < VIC.LA_START; ++a) if (image[a - VIC.QSPI_START] !== 0xff) throw new Error('bank overlaps the firmware slot');
  place(image, VIC.FW_SLOT, firmwareSlot(app), VIC.LA_START);
  return speckCbc(image, true);
}

/* ---------- Romulus sample bank from a SoundFont (port of romulus/tools/sf2bank.py) ---------- */
const SF2 = {
  BANK_START: 0x040000, SEG_A: [0x040000, 0x180000], SEG_B: [0x1b1000, 0x1bf000],
  MAGIC: 0x31424d52, VERSION: 1, HEADER: 48, PROGRAM_SIZE: 32, ZONE_SIZE: 48, PROGRAMS: 128, NAME_LEN: 20, CHUNK_ALIGN: 64,
};
const G = { START: 0, END: 1, LOOP_START: 2, LOOP_END: 3, START_COARSE: 4, END_COARSE: 12, LOOP_START_COARSE: 45, LOOP_END_COARSE: 50,
  DELAY: 33, ATTACK: 34, HOLD: 35, DECAY: 36, SUSTAIN: 37, RELEASE: 38, INSTRUMENT: 41, KEYS: 43, VELS: 44, ATTEN: 48,
  COARSE: 51, FINE: 52, SAMPLE: 53, MODES: 54, SCALE: 56, ROOT: 58 };
const ADDITIVE = new Set([G.DELAY, G.ATTACK, G.HOLD, G.DECAY, G.SUSTAIN, G.RELEASE, G.ATTEN, G.COARSE, G.FINE, G.SCALE]);
const DEFAULTS = [[G.DELAY, -12000], [G.ATTACK, -12000], [G.HOLD, -12000], [G.DECAY, -12000], [G.SUSTAIN, 0],
  [G.RELEASE, -12000], [G.ATTEN, 0], [G.COARSE, 0], [G.FINE, 0], [G.SCALE, 100], [G.ROOT, -1], [G.MODES, 0],
  [G.START, 0], [G.END, 0], [G.LOOP_START, 0], [G.LOOP_END, 0], [G.START_COARSE, 0], [G.END_COARSE, 0],
  [G.LOOP_START_COARSE, 0], [G.LOOP_END_COARSE, 0]];
const s16 = v => v >= 0x8000 ? v - 0x10000 : v;

function parseSf2(data) {
  const dv = new DataView(data.buffer, data.byteOffset, data.length);
  const tag = o => String.fromCharCode(data[o], data[o + 1], data[o + 2], data[o + 3]);
  if (tag(0) !== 'RIFF' || tag(8) !== 'sfbk') throw new Error('not a SoundFont 2 file');
  function* chunks(o, end) { while (o + 8 <= end) { const size = dv.getUint32(o + 4, true); yield [tag(o), o + 8, size]; o += 8 + size + (size & 1); } }
  const lists = {};
  for (const [id, o, s] of chunks(12, data.length))
    if (id === 'LIST') for (const [sub, o2, s2] of chunks(o + 4, o + s)) lists[sub] = [o2, s2];
  if (!lists.smpl || !lists.shdr) throw new Error('SoundFont has no sample data');
  const [so, ss] = lists.smpl;
  const smpl = new Int16Array(data.slice(so, so + ss - (ss & 1)).buffer);
  const recs = (t, size, read) => { const [o, s] = lists[t]; const out = []; for (let i = 0; i < Math.floor(s / size); ++i) out.push(read(o + i * size)); return out; };
  const u16 = o => dv.getUint16(o, true), u32 = o => dv.getUint32(o, true);
  const name = o => { let s = ''; for (let i = 0; i < 20 && data[o + i]; ++i) s += String.fromCharCode(data[o + i]); return s.trim(); };
  const bag = o => [u16(o), u16(o + 2)];
  return {
    smpl,
    phdr: recs('phdr', 38, o => ({ name: name(o), preset: u16(o + 20), bank: u16(o + 22), bag: u16(o + 24) })),
    pbag: recs('pbag', 4, bag), pgen: recs('pgen', 4, bag),
    inst: recs('inst', 22, o => ({ name: name(o), bag: u16(o + 20) })),
    ibag: recs('ibag', 4, bag), igen: recs('igen', 4, bag),
    shdr: recs('shdr', 46, o => ({ start: u32(o + 20), end: u32(o + 24), loopStart: u32(o + 28), loopEnd: u32(o + 32),
      rate: u32(o + 36), pitch: data[o + 40], correction: dv.getInt8(o + 41), type: u16(o + 44) })),
  };
}
function sfZones(bags, gens, first, last) {
  const out = [];
  for (let b = first; b < last; ++b) {
    const zone = new Map();
    for (let g = bags[b][0]; g < bags[b + 1][0]; ++g) zone.set(gens[g][0], gens[g][1]);
    out.push(zone);
  }
  return out;
}
const rangeOf = (zone, gen) => zone.has(gen) ? [zone.get(gen) & 0xff, zone.get(gen) >> 8] : [0, 127];
function sfFlatten(sf, program) {
  let i = sf.phdr.slice(0, -1).findIndex(p => p.preset === program && p.bank === 0);
  if (i < 0) return [null, []];
  const pzones = sfZones(sf.pbag, sf.pgen, sf.phdr[i].bag, sf.phdr[i + 1].bag);
  const pglobal = pzones.length && !pzones[0].has(G.INSTRUMENT) ? pzones.shift() : new Map();
  const merged = [];
  for (let pz of pzones) {
    if (!pz.has(G.INSTRUMENT)) continue;
    pz = new Map([...pglobal, ...pz]);
    const ii = pz.get(G.INSTRUMENT);
    const izones = sfZones(sf.ibag, sf.igen, sf.inst[ii].bag, sf.inst[ii + 1].bag);
    const iglobal = izones.length && !izones[0].has(G.SAMPLE) ? izones.shift() : new Map();
    for (let iz of izones) {
      if (!iz.has(G.SAMPLE)) continue;
      iz = new Map([...iglobal, ...iz]);
      const pk = rangeOf(pz, G.KEYS), ik = rangeOf(iz, G.KEYS), pv = rangeOf(pz, G.VELS), iv = rangeOf(iz, G.VELS);
      const keys = [Math.max(pk[0], ik[0]), Math.min(pk[1], ik[1])], vels = [Math.max(pv[0], iv[0]), Math.min(pv[1], iv[1])];
      if (keys[0] > keys[1] || vels[0] > vels[1]) continue;
      const sample = iz.get(G.SAMPLE), stype = sf.shdr[sample].type;
      if (stype & 0x8000 || (stype & 0x7fff) === 2) continue;   /* ROM or right channel */
      const gen = {};
      for (const [g, def] of DEFAULTS) {
        let v = iz.has(g) ? s16(iz.get(g)) : def;
        if (ADDITIVE.has(g) && pz.has(g)) v += s16(pz.get(g));
        gen[g] = v;
      }
      merged.push({ keys, vels, sample, gen });
    }
  }
  return [sf.phdr[i].name, merged];
}
function roundHalfEven(x) { const r = Math.round(x); return Math.abs(x % 1) === 0.5 && r % 2 ? r - 1 : r; }
function sfDecimate(pcm) {
  const taps = 31, h = [];
  for (let n = 0; n < taps; ++n) {
    const m = n - (taps >> 1), x = 0.45 * m, sinc = m === 0 ? 1 : Math.sin(Math.PI * x) / (Math.PI * x);
    h.push(0.45 * sinc * (0.54 - 0.46 * Math.cos(2 * Math.PI * n / (taps - 1))));
  }
  const out = new Int16Array(Math.ceil(pcm.length / 2));
  for (let i = 0; i < pcm.length; i += 2) {
    let acc = 0;
    for (let k = 0; k < taps; ++k) { const j = i + k - (taps >> 1); if (j >= 0 && j < pcm.length) acc += h[k] * pcm[j]; }
    out[i >> 1] = Math.max(-32768, Math.min(32767, roundHalfEven(acc)));
  }
  return out;
}
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
/* Returns { image (0x040000-0x1BF000), programs, zones, samples, freeBytes }. */
function buildSf2Bank(data, decimate = false) {
  const sf = parseSf2(data), programs = [], zones = [], samples = new Map();
  for (let prog = 0; prog < SF2.PROGRAMS; ++prog) {
    const [name, merged] = sfFlatten(sf, prog);
    programs.push({ name: (name || '---').toUpperCase().slice(0, SF2.NAME_LEN), first: zones.length, count: 0 });
    for (const z of merged) {
      const sh = sf.shdr[z.sample], g = z.gen;
      const start = sh.start + g[G.START] + 32768 * g[G.START_COARSE], end = sh.end + g[G.END] + 32768 * g[G.END_COARSE];
      let loopStart = sh.loopStart + g[G.LOOP_START] + 32768 * g[G.LOOP_START_COARSE];
      let loopEnd = sh.loopEnd + g[G.LOOP_END] + 32768 * g[G.LOOP_END_COARSE];
      if (!(start >= 0 && start < end && end <= sf.smpl.length)) continue;
      let mode = g[G.MODES] & 3;
      if (mode === 2) mode = 0;
      if (mode && !(start <= loopStart && loopStart < loopEnd && loopEnd <= end)) mode = 0;
      if (!mode) { loopStart = start; loopEnd = end; }
      const key = `${start},${end}`;
      if (!samples.has(key)) {
        let pcm = sf.smpl.slice(start, end), rate = sh.rate;
        if (decimate) { pcm = sfDecimate(pcm); rate = Math.floor(rate / 2); }
        samples.set(key, { pcm, rate, flash: null, decimated: decimate });
      }
      const smp = samples.get(key), div = smp.decimated ? 2 : 1;
      let root = g[G.ROOT] >= 0 && g[G.ROOT] <= 127 ? g[G.ROOT] : sh.pitch;
      if (!(root >= 0 && root <= 127)) root = 60;
      zones.push({
        sample: key, length: smp.pcm.length,
        loopStart: Math.floor((loopStart - start) / div), loopEnd: Math.floor((loopEnd - start) / div),
        keys: z.keys, vels: z.vels, root, mode, scale: clamp(g[G.SCALE], 0, 255),
        tune: g[G.COARSE] * 100 + g[G.FINE] + sh.correction, atten: clamp(g[G.ATTEN], 0, 1440),
        env: [G.DELAY, G.ATTACK, G.HOLD, G.DECAY].map(x => clamp(g[x], -12000, 8000))
          .concat([clamp(g[G.SUSTAIN], 0, 1440), clamp(g[G.RELEASE], -12000, 8000)]),
        rate: smp.rate,
      });
      programs[programs.length - 1].count++;
    }
  }
  /* Place: largest first, segment A after the table, then B. */
  const tableLen = SF2.PROGRAMS * SF2.PROGRAM_SIZE + zones.length * SF2.ZONE_SIZE;
  const tableEnd = SF2.BANK_START + SF2.HEADER + tableLen;
  const free = [[Math.ceil(tableEnd / SF2.CHUNK_ALIGN) * SF2.CHUNK_ALIGN, SF2.SEG_A[1]], [SF2.SEG_B[0], SF2.SEG_B[1]]];
  const order = [...samples.keys()].sort((a, b) => samples.get(b).pcm.length - samples.get(a).pcm.length);
  for (const key of order) {
    const size = 2 * samples.get(key).pcm.length, seg = free.find(s => s[1] - s[0] >= size);
    if (!seg) {
      const need = [...samples.values()].reduce((n, s) => n + 2 * s.pcm.length, 0);
      throw new Error(`the samples need ${need} bytes but about ${SF2.SEG_A[1] - tableEnd + SF2.SEG_B[1] - SF2.SEG_B[0]} fit` +
                      (decimate ? '' : '; try "halve sample rates"'));
    }
    samples.get(key).flash = seg[0];
    seg[0] = Math.floor((seg[0] + size + 3) / 4) * 4;
  }
  const used = [[tableEnd, free[0][0]], [SF2.SEG_B[0], free[1][0]]];
  /* Pack. */
  const image = new Uint8Array(SF2.SEG_B[1] - SF2.BANK_START).fill(0xff);
  const table = new Uint8Array(tableLen), t = new DataView(table.buffer);
  let o = 0;
  for (const p of programs) {
    for (let i = 0; i < SF2.NAME_LEN; ++i) { const c = p.name.charCodeAt(i); table[o + i] = i < p.name.length ? (c < 128 ? c : 63) : 0; }
    t.setUint16(o + 20, p.first, true); t.setUint16(o + 22, p.count, true);
    o += SF2.PROGRAM_SIZE;
  }
  for (const z of zones) {
    t.setUint32(o, samples.get(z.sample).flash, true); t.setUint32(o + 4, z.length, true);
    t.setUint32(o + 8, z.loopStart, true); t.setUint32(o + 12, z.loopEnd, true);
    table.set([z.keys[0], z.keys[1], z.vels[0], z.vels[1], z.root, z.mode, z.scale, 0], o + 16);
    t.setInt16(o + 24, z.tune, true); t.setUint16(o + 26, z.atten, true);
    for (let i = 0; i < 4; ++i) t.setInt16(o + 28 + 2 * i, z.env[i], true);
    t.setUint16(o + 36, z.env[4], true); t.setInt16(o + 38, z.env[5], true);
    t.setUint32(o + 40, z.rate, true);
    o += SF2.ZONE_SIZE;
  }
  for (const s of samples.values()) {
    const raw = new Uint8Array(s.pcm.buffer, s.pcm.byteOffset, 2 * s.pcm.length);
    image.set(raw, s.flash - SF2.BANK_START);
  }
  image.set(table, SF2.HEADER);
  let dataCrc = 0xffffffff;
  for (const [a, b] of used) {
    const part = image.subarray(a - SF2.BANK_START, b - SF2.BANK_START);
    for (let i = 0; i < part.length; ++i) dataCrc = CRC_TABLE[(dataCrc ^ part[i]) & 255] ^ (dataCrc >>> 8);
  }
  dataCrc = (dataCrc ^ 0xffffffff) >>> 0;
  const header = words(SF2.MAGIC, SF2.VERSION, SF2.PROGRAMS, zones.length, tableLen, crc32(table),
                       used[0][0], used[0][1], used[1][0], used[1][1], dataCrc);
  image.set(concat(header, words(crc32(header))), 0);
  const freeBytes = (SF2.SEG_A[1] - used[0][1]) + (SF2.SEG_B[1] - used[1][1]);
  return { image, programs: programs.filter(p => p.count).length, zones: zones.length, samples: samples.size, freeBytes };
}

/* ---------- Metamorph LA bank from D-50 PCM ROM dumps (for the LA model) ---------- */
const LA = {
  ORDER: [0, 9, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 8],
  /* number, name, start block, blocks (2048 samples each), loops, root Hz */
  SOUNDS: [[32, 'breath', 64, 2, 0, 250], [43, 'contrabass', 82, 2, 0, 62.5], [44, 'cello', 84, 2, 0, 62.5],
    [45, 'violin_bow', 86, 2, 0, 250], [46, 'violins', 88, 2, 0, 250], [47, 'pizzicato', 90, 2, 0, 250],
    [60, 'cello_loop', 104, 1, 1, 62.5], [61, 'violin_loop', 105, 1, 1, 250], [65, 'aah_loop', 109, 1, 1, 250],
    [66, 'ooh_loop', 110, 1, 1, 250], [67, 'male_loop1', 111, 1, 1, 125], [75, 'male_loop2', 119, 1, 1, 125]],
};
function checkD50Rom(file, crc, label) {
  if (file.length !== 0x40000 && file.length !== 0x80000) throw new Error(`${label}: expected a 256 or 512 KiB dump`);
  if (crc32(file.subarray(0, 0x40000)) !== crc) throw new Error(`${label}: not the expected D-50 PCM ROM (CRC ${hex8(crc32(file.subarray(0, 0x40000)))})`);
}
function buildLaBank(ic30, ic29) {
  checkD50Rom(ic30, VIC.D50_IC30_CRC, 'IC30 (PCM ROM A)');
  checkD50Rom(ic29, VIC.D50_IC29_CRC, 'IC29 (PCM ROM B)');
  const rom = concat(ic30.subarray(0, 0x40000), ic29.subarray(0, 0x40000));
  const word = (hi, lo) => {
    let v = 0;
    for (let u = 0; u < 15; ++u) {
      const k = LA.ORDER[u], bit = k < 8 ? (hi >> (7 - k)) & 1 : (lo >> (7 - (k - 8))) & 1;
      v |= bit << (15 - u);
    }
    return v;
  };
  const entries = [], data = [];
  for (const [, name, start, blocks, loop, root] of LA.SOUNDS) {
    const codes = [];
    for (let i = start * 2048; i < (start + blocks) * 2048; ++i) {
      const w = word(rom[2 * i], rom[2 * i + 1]);
      codes.push(((w >> 15) << 11) | ((w & 0x7fff) >> 4));
    }
    const offset = data.length;
    for (let i = 0; i < codes.length; i += 2) {
      const a = codes[i], b = i + 1 < codes.length ? codes[i + 1] : 0;
      data.push(a & 0xff, (a >> 8) | ((b & 0x0f) << 4), b >> 4);
    }
    entries.push({ name: name.toUpperCase().slice(0, 12), offset, n: codes.length, loop, root });
  }
  const tableSize = 16 + 32 * entries.length;
  const table = new Uint8Array(tableSize), t = new DataView(table.buffer);
  table.set(new TextEncoder().encode('LAS1'), 0);
  t.setUint32(4, entries.length, true);
  entries.forEach((e, i) => {
    const o = 16 + 32 * i;
    table.set(new TextEncoder().encode(e.name), o);
    t.setUint32(o + 12, tableSize + e.offset, true); t.setUint32(o + 16, e.n, true);
    t.setUint32(o + 20, e.loop, true); t.setFloat32(o + 24, e.root, true);
  });
  const payload = concat(table, new Uint8Array(data));
  const area = concat(words(0x57464d56, 2, payload.length, crc32(payload), 0, VIC.LA_START, 0, 0), payload);
  if (VIC.LA_START + area.length > VIC.LA_END) throw new Error('LA bank too large');
  return area;
}
