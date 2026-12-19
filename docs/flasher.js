'use strict';
/* Victor flasher: talks to the module (Web MIDI, Web Serial) and drives the
 * page. Images are built by images.js; nothing is uploaded anywhere.
 *
 *  Update     the running Metamorph / Romulus rewrites only its own firmware
 *             slot over USB MIDI (PROTOCOL.md commands 31-35). Patches stay.
 *  Install    Behringer's USB updater (USB serial 1397:12A0) takes the
 *             program record and the QSPI record. It erases the WHOLE
 *             external flash chip first.
 *  Stock      the same updater with Behringer's own V1.06 files.
 */

const $ = id => document.getElementById(id);
function el(tag, props = {}, ...children) {
  const e = Object.assign(document.createElement(tag), props);
  for (const c of children) e.append(c);
  return e;
}
function log(box, text, cls) {
  const line = el('div', { textContent: text });
  if (cls) line.className = cls;
  box.append(line);
  box.scrollTop = box.scrollHeight;
}
const sleep = ms => new Promise(r => setTimeout(r, ms));
let busy = false;
let manifest = null;
const fetchBytes = async path => {
  const r = await fetch(path);
  if (!r.ok) throw new Error(`could not load ${path}`);
  return new Uint8Array(await r.arrayBuffer());
};

/* ---------- MIDI: the running firmware ---------- */
const SYSEX = [0xF0, 0x7D, 0x56, 0x4D];
const ENTER_STOCK_UPDATER = [0xF0, 0x00, 0x20, 0x32, 0x00, 0x01, 0x4C, 0x02, 0xF7];   /* Behringer firmware: reboot into its updater */
const FW_ERRORS = { 1: 'unexpected transfer state', 2: 'invalid length or offset', 3: 'flash operation failed',
  4: 'flash verification failed', 5: 'invalid application vectors', 6: 'boot selector not found (install first)' };
const isCustomPort = p => /METAMORPH/i.test(p.name);
const isStockPort = p => /VICTOR/i.test(p.name) && !/METAMORPH/i.test(p.name);
let midi = null;
async function midiAccess() {
  if (!midi) midi = await navigator.requestMIDIAccess({ sysex: true });
  return midi;
}
async function customLink() {
  const a = await midiAccess();
  const inp = [...a.inputs.values()].find(isCustomPort), out = [...a.outputs.values()].find(isCustomPort);
  if (!inp || !out) throw new Error('The Victor is not running Metamorph or Romulus (no "VICTOR METAMORPH" MIDI port).');
  return { inp, out };
}
/* Send F0 7D 56 4D cmd ... F7; resolve with the reply body (cmd | 0x40) or the
   ack code (7E cmd code). */
function request(link, cmd, payload = [], timeout = 4000) {
  return new Promise((resolve, reject) => {
    const onMsg = e => {
      const d = e.data;
      if (d[0] !== 0xF0 || d[1] !== 0x7D || d[2] !== 0x56 || d[3] !== 0x4D) return;
      if (d[4] === 0x7E && d[5] === cmd) { done(); resolve({ ack: d[6] }); }
      else if (d[4] === (cmd | 0x40)) { done(); resolve({ body: d.slice(5, d.length - 1) }); }
    };
    const done = () => { link.inp.removeEventListener('midimessage', onMsg); clearTimeout(t); };
    const t = setTimeout(() => { done(); reject(new Error(`no reply to command ${cmd.toString(16)}`)); }, timeout);
    link.inp.addEventListener('midimessage', onMsg);
    link.out.send([...SYSEX, cmd, ...payload, 0xF7]);
  });
}
async function command(link, cmd, payload = [], timeout = 4000) {
  const r = await request(link, cmd, payload, timeout);
  if (r.ack === undefined) throw new Error(`unexpected reply to ${cmd.toString(16)}`);
  if (r.ack) throw new Error(`${cmd.toString(16)}: ${FW_ERRORS[r.ack] || 'error ' + r.ack}`);
}
/* HELLO: ..., name str, firmware version str. Romulus versions start with R. */
async function hello(link) {
  const { body } = await request(link, 0x00);
  let i = 9;
  const str = () => { let s = ''; while (i < body.length && body[i]) s += String.fromCharCode(body[i++]); ++i; return s; };
  str();
  const version = str();
  return { version, family: /^R/.test(version) ? 'romulus' : 'metamorph' };
}
const u7n = (v, n) => Array.from({ length: n }, (_, i) => Math.floor(v / 2 ** (7 * i)) & 127);
function pack7(b) {
  const out = [];
  for (let i = 0; i < b.length; i += 7) {
    const k = Math.min(7, b.length - i);
    let m = 0;
    for (let j = 0; j < k; ++j) m |= (b[i + j] >> 7) << j;
    out.push(m);
    for (let j = 0; j < k; ++j) out.push(b[i + j] & 127);
  }
  return out;
}
async function midiUpdate(app, bar, box) {
  const link = await customLink();
  const crc = crc32(app);
  await command(link, 0x34).catch(() => {});             /* clear a half-finished earlier attempt */
  log(box, `Erasing the firmware slot (${app.length} bytes, CRC ${hex8(crc)})…`);
  await command(link, 0x31, [...u7n(app.length, 3), ...u7n(crc, 5)], 15000);
  for (let off = 0; off < app.length; off += 256) {
    await command(link, 0x32, [...u7n(off, 3), ...pack7(app.subarray(off, off + 256))], 8000);
    bar.value = Math.min(app.length, off + 256) / app.length;
  }
  log(box, 'Verifying…');
  await command(link, 0x33, [], 15000);
  log(box, 'Restarting into the new firmware…');
  await command(link, 0x35, [], 4000).catch(() => {});   /* the port may vanish at reset */
}

/* Patch backup: LIST (20) then READ SLOT (21) each valid slot -> .vmp files
   (the patch record as stored; the editor's Library imports them). */
function unpack7(d) {
  const out = [];
  for (let i = 0; i < d.length; i += 8) { const m = d[i]; for (let j = 1; j < 8 && i + j < d.length; ++j) out.push(d[i + j] | ((m >> (j - 1)) & 1) << 7); }
  return new Uint8Array(out);
}
async function backupPatches(box) {
  const link = await customLink();
  const { family, version } = await hello(link);
  const { body } = await request(link, 0x20, [], 5000);
  let i = 1, n = 0;
  for (let s = 0; s < body[0]; ++s) {
    const valid = body[i++];
    let name = '';
    while (body[i]) name += String.fromCharCode(body[i++]);
    ++i;
    if (!valid) continue;
    const r = await request(link, 0x21, [s], 6000);
    const a = el('a', { download: `${NAMES[family]}-${String(s + 1).padStart(2, '0')}-${(name || 'patch').replace(/[^\w -]/g, '_')}.vmp`,
                        href: URL.createObjectURL(new Blob([unpack7(r.body.slice(3))])) });
    a.click();
    ++n;
    await sleep(250);
  }
  log(box, `${n} patches from ${NAMES[family]} ${version} downloaded (check your downloads folder).`, 'pos');
}

/* ---------- Behringer's updater over Web Serial ---------- */
const UPDATER_FILTER = { usbVendorId: 0x1397, usbProductId: 0x12A0 };
class SerialLink {
  constructor(port) { this.port = port; this.buf = []; this.closed = false; this.wake = null; }
  async open() {
    await this.port.open({ baudRate: 115200 });
    try { await this.port.setSignals({ dataTerminalReady: false, requestToSend: false }); } catch (e) { /* not every driver */ }
    this.writer = this.port.writable.getWriter();
    this.reader = this.port.readable.getReader();
    this.pump();
  }
  async pump() {
    try {
      for (;;) {
        const { value, done } = await this.reader.read();
        if (done) break;
        for (const b of value) this.buf.push(b);
        if (this.wake) this.wake();
      }
    } catch (e) { /* the port vanished (normal after Go) */ }
    this.closed = true;
    if (this.wake) this.wake();
  }
  async read(n, ms) {
    const end = Date.now() + ms;
    while (this.buf.length < n && !this.closed) {
      const left = end - Date.now();
      if (left <= 0) break;
      await new Promise(r => { this.wake = r; setTimeout(r, left); });
      this.wake = null;
    }
    return this.buf.splice(0, Math.min(n, this.buf.length));
  }
  write(bytes) { return this.writer.write(new Uint8Array(bytes)); }
  async close() {
    try { await this.reader.cancel(); } catch (e) {}
    try { this.reader.releaseLock(); this.writer.releaseLock(); } catch (e) {}
    try { await this.port.close(); } catch (e) {}
  }
}
const xorAll = b => b.reduce((a, x) => a ^ x, 0);
/* Sync, Get ID, whole-chip erase, QSPI record at 0x90040000, then the
   program record at 0x24000000, in 128-byte writes, then Go. */
function* updaterPlan(program, qspi) {
  yield { stage: 'sync', data: [0x7F], expect: [0x79] };
  yield { stage: 'get id', data: [0x02, 0xFD], expect: [0x79, 0x01, 0x04, 0x21, 0x79] };
  yield { stage: 'erase command', data: [0x44, 0xBB], expect: [0x79] };
  yield { stage: 'erasing the whole flash chip', data: [0xFF, 0xFF, 0x00], expect: [0x79], timeout: 30000, erase: true };
  for (const [name, base, image] of [['writing flash data', 0x90040000, qspi], ['writing the boot program', 0x24000000, program]]) {
    for (let off = 0; off < image.length; off += 128) {
      const chunk = image.subarray(off, off + 128), a = base + off;
      const addr = [a >>> 24 & 255, a >>> 16 & 255, a >>> 8 & 255, a & 255];
      const payload = [chunk.length - 1, ...chunk];
      yield { stage: name, done: off + chunk.length, data: [0x31, 0xCE], expect: [0x79] };
      yield { stage: name, data: [...addr, xorAll(addr)], expect: [0x79] };
      yield { stage: name, data: [...payload, xorAll(payload)], expect: [0x79] };
    }
  }
  yield { stage: 'go', data: [0x21, 0xDE], go: true };
}
async function runUpdater(port, program, qspi, bar, box) {
  if (program.length !== VIC.PROGRAM_LEN || (qspi.length !== 0x40848 && qspi.length !== VIC.QSPI_END - VIC.QSPI_START))
    throw new Error('unexpected record sizes');
  const link = new SerialLink(port);
  await link.open();
  const total = qspi.length + program.length;
  let lastStage = '';
  try {
    for (const step of updaterPlan(program, qspi)) {
      if (step.stage !== lastStage) { log(box, step.stage + '…'); lastStage = step.stage; }
      await link.write(step.data);
      if (step.go) {
        await link.read(1, 3000);
        return;
      }
      const t0 = Date.now();
      const r = await link.read(step.expect.length, step.timeout || 30000);
      if (r.length !== step.expect.length || r.some((b, i) => b !== step.expect[i]))
        throw new Error(`${step.stage}: expected ${step.expect.map(b => b.toString(16)).join(' ')}, got ${r.map(b => b.toString(16)).join(' ') || 'nothing'}`);
      if (step.erase) {
        /* The bootloader acknowledges after at most 25 s even if the chip is
           still erasing: give it time to finish. */
        log(box, `Erase acknowledged after ${((Date.now() - t0) / 1000).toFixed(1)} s; waiting 60 s for the chip to finish…`);
        for (let s = 0; s < 60; ++s) { bar.value = s / 60 * 0.05; await sleep(1000); }
      }
      if (step.done) bar.value = 0.05 + 0.95 * ((step.stage.includes('boot') ? qspi.length : 0) + step.done) / total;
    }
  } finally { await link.close(); }
}

/* ---------- detection ---------- */
async function detect() {
  const r = { midi: 'requestMIDIAccess' in navigator, serial: 'serial' in navigator, custom: null, stock: false, updater: false };
  if (r.midi) {
    try {
      const a = await midiAccess();
      r.stock = [...a.outputs.values()].some(isStockPort);
      if ([...a.outputs.values()].some(isCustomPort)) {
        try { r.custom = await hello(await customLink()); } catch (e) { r.custom = { version: '?', family: null }; }
      }
    } catch (e) { r.midiError = e.message; }
  }
  if (r.serial) {
    const ports = await navigator.serial.getPorts();
    r.updater = ports.some(p => { const i = p.getInfo(); return i.usbVendorId === 0x1397 && i.usbProductId === 0x12A0; });
  }
  return r;
}
const NAMES = { metamorph: 'Metamorph', romulus: 'Romulus' };
let state = {};
async function refresh() {
  state = await detect();
  const lines = [];
  if (!state.midi || !state.serial) lines.push('<b class="neg">This browser lacks Web MIDI or Web Serial: use desktop Chrome or Edge.</b>');
  if (state.midiError) lines.push(`MIDI unavailable: ${state.midiError}`);
  if (state.custom) lines.push(`<b>${NAMES[state.custom.family] || 'Custom firmware'} ${state.custom.version}</b> is running.`);
  if (state.stock) lines.push('<b>Behringer\'s firmware</b> is running.');
  if (state.updater) lines.push('<b>Behringer\'s updater</b> is waiting (USB serial port).');
  if (!state.custom && !state.stock && !state.updater && state.midi) lines.push('No Victor found. Connect it by USB, switch it on and press Detect again.');
  $('status').innerHTML = lines.join('<br>');
  updatePanel();
}

/* ---------- 1. update ---------- */
function updatePanel() {
  const info = $('update-info'), go = $('update-go');
  const fam = state.custom && state.custom.family;
  if (!fam || !manifest) {
    info.textContent = 'Needs Metamorph or Romulus running on the Victor. To install either for the first time, use Install below.';
    go.disabled = true; go.textContent = 'Update';
    return;
  }
  const latest = manifest[fam].version;
  info.innerHTML = `${NAMES[fam]} ${state.custom.version} is running; this page has <b>${NAMES[fam]} ${latest}</b>.` +
    (latest === state.custom.version ? ' It is up to date (updating again does no harm).' : '');
  go.textContent = `Update to ${NAMES[fam]} ${latest}`;
  go.disabled = busy;
}
/* Nothing is written to the module until the risk notice at the top of the page is accepted. */
function riskOk(box) {
  if ($('risk-ok') && $('risk-ok').checked) return true;
  log(box, 'Read the notice at the top of the page and tick the box first.', 'warn');
  return false;
}
async function doUpdate(app) {
  const box = $('update-log'), bar = $('update-bar');
  if (busy || !riskOk(box)) return;
  if (!confirm('Replace the firmware on the Victor?\n\nKeep it connected and switched on until it finishes (about a minute).')) return;
  busy = true; $('update-go').disabled = $('update-own').disabled = true;
  try {
    await midiUpdate(app, bar, box);
    log(box, 'Done. The Victor restarts with the new firmware; press Detect to check the version.', 'pos');
  } catch (e) {
    log(box, 'Failed: ' + e.message, 'neg');
    log(box, 'Leave the Victor switched on and try again: it keeps running the old firmware until it is switched off. ' +
             'If it is switched off now, it will not start the custom firmware and needs Install again.', 'warn');
  } finally { busy = false; $('update-own').disabled = false; updatePanel(); }
}

/* ---------- files ---------- */
const files = {};
function filePicker(key, label, accept, onChange) {
  const name = el('span', { className: 'file-name', textContent: 'none chosen' });
  const input = el('input', { type: 'file', accept, hidden: true });
  input.onchange = async () => {
    const f = input.files[0];
    if (!f) return;
    files[key] = { name: f.name, bytes: new Uint8Array(await f.arrayBuffer()) };
    name.textContent = f.name;
    for (const n of document.querySelectorAll(`[data-file="${key}"]`)) n.textContent = f.name;
    onChange();
  };
  name.dataset.file = key;
  return el('label', { className: 'file' }, el('span', { className: 'file-label', textContent: label }),
            el('button', { type: 'button', textContent: 'Choose…', onclick: () => input.click() }), name, input);
}

/* ---------- 2 / 3. install through Behringer's updater ---------- */
function updaterSteps(prefix, prepare, finished) {
  const box = $(`${prefix}-log`), bar = $(`${prefix}-bar`), confirmBox = $(`${prefix}-confirm`), start = $(`${prefix}-start`);
  let port = null;
  const ready = () => { start.disabled = busy || !port || confirmBox.value.trim().toUpperCase() !== 'ERASE'; };
  $(`${prefix}-enter`).onclick = async () => {
    try {
      await refresh();
      if (state.custom) {
        await command(await customLink(), 0x36);
        log(box, 'Done. Now switch the Victor OFF and ON again: it starts Behringer\'s updater (blank screen) instead of the firmware. Then choose the update port (step 2).', 'pos');
      } else if (state.stock) {
        const out = [...(await midiAccess()).outputs.values()].find(isStockPort);
        out.send(ENTER_STOCK_UPDATER);
        log(box, 'Update mode requested: the screen goes blank and a USB serial port appears within a few seconds. Then choose the update port (step 2).', 'pos');
      } else if (state.updater) {
        log(box, 'Behringer\'s updater is already waiting: go on to step 2.', 'pos');
      } else {
        log(box, 'No running firmware found. Switch the Victor on while holding X/MOD and SAVE: the Behringer bootloader then starts its updater (blank screen). Then choose the update port (step 2).', 'warn');
      }
    } catch (e) { log(box, e.message, 'neg'); }
  };
  $(`${prefix}-port`).onclick = async () => {
    if (!('serial' in navigator)) { log(box, 'Web Serial is not available: use desktop Chrome or Edge.', 'neg'); return; }
    try { port = await navigator.serial.requestPort({ filters: [UPDATER_FILTER] }); log(box, 'Update port chosen.'); }
    catch (e) { log(box, 'No port chosen. The Victor must be in update mode first (step 1).', 'warn'); }
    ready();
  };
  confirmBox.oninput = ready;
  start.onclick = async () => {
    if (busy || !port || !riskOk(box)) return;
    let records;
    try { records = await prepare(box); } catch (e) { log(box, e.message, 'neg'); return; }
    if (!records) return;
    busy = true; start.disabled = true;
    log(box, 'Installing. Do not disconnect or switch off until it says done (a few minutes).', 'warn');
    try {
      await runUpdater(port, records.program, records.qspi, bar, box);
      bar.value = 1;
      log(box, finished(), 'pos');
    } catch (e) {
      log(box, 'Stopped: ' + e.message, 'neg');
      log(box, 'Switch the Victor off, then on while holding X/MOD and SAVE to start Behringer\'s updater again, and repeat from step 2.', 'warn');
    } finally { busy = false; port = null; confirmBox.value = ''; ready(); }
  };
}

let installTarget = 'metamorph';
function installForm() {
  const form = $('install-files');
  form.innerHTML = '';
  const changed = () => { $('install-summary').textContent = ''; };
  const stockOption = () => [
    el('p', { className: 'note', innerHTML: 'Optional: Behringer\'s V1.06 program file. With it, holding SAVE at power-on still starts Behringer\'s firmware ' +
      '(without its factory waves, which are replaced). Without it, holding SAVE (or a failed update) enters STM32 DFU instead.' }),
    filePicker('v106program', 'Program: VICTOR_INTFLASH_CRY_V106.bin', '.bin', changed)];
  if (installTarget === 'metamorph') {
    form.append(
      el('p', { className: 'note', innerHTML: 'Nothing else is needed: the wave bank and models come with this page.' }),
      el('p', { className: 'note', innerHTML: 'Optional, for the LA model: dumps of your own Roland D-50 PCM ROMs. Without them LA plays only its synthesized part; everything else works.' }),
      filePicker('d50a', 'D-50 PCM ROM A (IC30)', '.bin,.rom', changed),
      filePicker('d50b', 'D-50 PCM ROM B (IC29)', '.bin,.rom', changed),
      ...stockOption());
  } else {
    const halve = el('input', { type: 'checkbox', id: 'sf2-halve', onchange: changed });
    form.append(
      el('p', { className: 'note', innerHTML: 'A General MIDI SoundFont (required). Bank 0 programs 0-127 are used, mono. About 1.3 MB of sample data fits; for larger SoundFonts, halve the sample rates.' }),
      filePicker('sf2', 'SoundFont (.sf2)', '.sf2', changed),
      el('label', { className: 'check' }, halve, ' Halve sample rates'),
      ...stockOption());
  }
}
async function prepareInstall(box) {
  const summary = $('install-summary');
  let program, qspi;
  /* Boot record: with Behringer's program if given, else the no-stock
     selector (carrying the wave names for Metamorph). */
  const bootProgram = async names => {
    if (files.v106program) {
      const p = selectorWithStock(await stockAppFromProgram(files.v106program.bytes), await fetchBytes('firmware/' + manifest.selector.file));
      if (await sha256hex(p) !== VIC.TESTED_SELECTOR_SHA) throw new Error('the boot program did not build as expected');
      return p;
    }
    return selectorNoStock(await fetchBytes('firmware/' + manifest.selector_nostock.file), names);
  };
  const saveText = () => `SAVE at power-on = ${files.v106program ? 'Behringer firmware' : 'DFU'}.`;
  if (installTarget === 'metamorph') {
    let la = null;
    if (files.d50a || files.d50b) {
      if (!files.d50a || !files.d50b) throw new Error('Choose both D-50 ROM dumps, or neither.');
      la = buildLaBank(files.d50a.bytes, files.d50b.bytes);
    }
    const m = manifest.metamorph;
    const [names, waves, app, overlays] = await Promise.all([
      fetchBytes('firmware/' + m.wave_names.file), fetchBytes('firmware/' + m.waves.file), fetchBytes('firmware/' + m.file),
      Promise.all(m.overlays.map(async o => ({ ...o, data: await fetchBytes('firmware/' + o.file) })))]);
    program = await bootProgram(names);
    qspi = metamorphQspi(waves, app, overlays, la);
    summary.textContent = `Metamorph ${m.version}, ${overlays.length} model packages, ` +
      (la ? 'LA samples from your D-50 ROMs; ' : 'no LA samples; ') + saveText();
  } else {
    if (!files.sf2) throw new Error('Choose a SoundFont.');
    const bank = buildSf2Bank(files.sf2.bytes, $('sf2-halve').checked);
    const app = await fetchBytes('firmware/' + manifest.romulus.file);
    program = await bootProgram(null);
    qspi = romulusQspi(bank.image, app);
    summary.textContent = `Romulus ${manifest.romulus.version}: ${bank.programs} programs, ${bank.zones} zones, ${bank.samples} samples ` +
      `(${Math.round(bank.freeBytes / 1024)} KB free); SAVE at power-on = ${files.v106program ? 'Behringer firmware' : 'DFU'}.`;
  }
  log(box, summary.textContent);
  return { program, qspi };
}
async function prepareStock() {
  if (!files.v106program || !files.v106qspi) throw new Error('Choose both Behringer V1.06 files.');
  if (await sha256hex(files.v106program.bytes) !== VIC.V106_PROGRAM_SHA) throw new Error('The program file is not Behringer\'s V1.06 VICTOR_INTFLASH_CRY_V106.bin.');
  if (await sha256hex(files.v106qspi.bytes) !== VIC.V106_QSPI_SHA) throw new Error('The waveform file is not Behringer\'s V1.06 VICTOR_QSPI_CRY_V106.bin.');
  return { program: files.v106program.bytes, qspi: files.v106qspi.bytes };
}

/* ---------- page ---------- */
window.addEventListener('DOMContentLoaded', async () => {
  try {
    manifest = await (await fetch('firmware/manifest.json')).json();
    $('versions').textContent = `Metamorph ${manifest.metamorph.version} · Romulus ${manifest.romulus.version}`;
  } catch (e) { $('status').textContent = 'Could not load firmware/manifest.json: open this page from a web server (e.g. GitHub Pages), not from disk.'; }
  $('risk-ok').onchange = () => document.body.classList.toggle('risk-ok', $('risk-ok').checked);
  $('detect').onclick = () => refresh().catch(e => { $('status').textContent = e.message; });
  $('update-go').onclick = async () => {
    try { await doUpdate(await fetchBytes('firmware/' + manifest[state.custom.family].file)); }
    catch (e) { log($('update-log'), e.message, 'neg'); }
  };
  $('update-own').onclick = () => {
    const input = el('input', { type: 'file', accept: '.bin' });
    input.onchange = async () => {
      const app = new Uint8Array(await input.files[0].arrayBuffer());
      try { firmwareSlot(app); } catch (e) { log($('update-log'), `${input.files[0].name}: ${e.message}`, 'neg'); return; }
      doUpdate(app);
    };
    input.click();
  };
  for (const id of ['install', 'stock'])
    $(`${id}-backup`).onclick = () => backupPatches($(`${id}-log`)).catch(e => log($(`${id}-log`), e.message, 'neg'));
  for (const r of document.querySelectorAll('input[name="target"]'))
    r.onchange = () => { installTarget = r.value; installForm(); };
  installForm();
  $('stock-files').append(
    filePicker('v106program', 'Program: VICTOR_INTFLASH_CRY_V106.bin', '.bin', () => {}),
    filePicker('v106qspi', 'Waveforms: VICTOR_QSPI_CRY_V106.bin', '.bin', () => {}));
  updaterSteps('install', prepareInstall, () => installTarget === 'metamorph'
    ? 'Done. The Victor restarts into Metamorph within a few seconds. If the screen stays blank, switch it off and on.'
    : 'Done. The Victor restarts into Romulus within a few seconds. If the screen stays blank, switch it off and on.');
  updaterSteps('stock', prepareStock, () => 'Done. The Victor restarts into Behringer\'s firmware.');
  updatePanel();
});
