'use strict';
/* The Victor's 128 x 64 OLED, drawn crisply at any page size.
 *
 * Scaling a dot-matrix picture by a fractional factor makes the dot grid beat
 * against the screen's pixels (moire, uneven dots). So each screen is a canvas
 * that is always a whole number of DEVICE pixels per LCD pixel: the largest
 * whole number that fits its box (counting the browser zoom and display scale),
 * centred in the box with the spare room left as bezel. It is redrawn when the
 * box, the zoom or the display changes.
 *
 *   <img data-lcd src="manual/img/play.png">       a capture of the firmware's UI
 *   <span class="splash" data-splash="metamorph">  the boot animation (img/splash-*.bin)
 */
const LCD = (() => {
  const W = 128, H = 64;
  const ON = '#f4f1ea', OFF = '#121314', BG = '#050506';
  const all = new Set();
  const gridCache = new Map();

  /* A canvas holding the unlit dots for this cell size, drawn once. */
  function grid(cell) {
    let g = gridCache.get(cell);
    if (g) return g;
    g = document.createElement('canvas');
    g.width = W * cell; g.height = H * cell;
    const c = g.getContext('2d');
    c.fillStyle = BG; c.fillRect(0, 0, g.width, g.height);
    const gap = cell >= 3 ? (cell >= 12 ? 2 : 1) : 0;
    c.fillStyle = cell >= 3 ? OFF : BG;
    for (let y = 0; y < H; ++y) for (let x = 0; x < W; ++x) c.fillRect(x * cell, y * cell, cell - gap, cell - gap);
    gridCache.set(cell, g);
    return g;
  }

  class Screen {
    constructor(box) {
      this.box = box;
      this.cv = document.createElement('canvas');
      this.cv.style.cssText = 'display:block;position:absolute;left:0;top:0';   /* out of the layout flow: the box takes its width from the page */
      box.append(this.cv);
      this.bits = new Uint8Array(W * H);
      this.cell = 0;
      all.add(this);
      if (window.ResizeObserver) new ResizeObserver(() => {
        if (box.clientWidth === this.lastWidth) return;       /* our own height change is not a reason to refit */
        requestAnimationFrame(() => this.fit());
      }).observe(box);
    }
    /* Largest whole number of device pixels per LCD pixel that fits the box. */
    fit() {
      if (!this.box.isConnected) { all.delete(this); return; }
      const dpr = window.devicePixelRatio || 1;
      this.lastWidth = this.box.clientWidth;
      const avail = Math.floor(this.box.clientWidth * dpr + 1e-6);
      if (avail < W) return;
      const cell = Math.floor(avail / W), wd = W * cell, hd = H * cell;
      if (cell !== this.cell || this.dpr !== dpr) {
        this.cell = cell; this.dpr = dpr;
        this.cv.width = wd; this.cv.height = hd;
        this.cv.style.width = `${wd / dpr}px`; this.cv.style.height = `${hd / dpr}px`;
        this.box.style.height = `${hd / dpr}px`;
      }
      this.cv.style.left = `${Math.floor((avail - wd) / 2) / dpr}px`;
      this.draw();
    }
    draw() {
      if (!this.cell) return;
      const cell = this.cell, c = this.cv.getContext('2d'), gap = cell >= 3 ? (cell >= 12 ? 2 : 1) : 0;
      c.drawImage(grid(cell), 0, 0);
      c.fillStyle = ON;
      const b = this.bits, d = cell - gap;
      for (let y = 0; y < H; ++y) for (let x = 0; x < W; ++x) if (b[y * W + x]) c.fillRect(x * cell, y * cell, d, d);
    }
    set(bits) { this.bits = bits; this.draw(); }
  }

  /* From a capture: each LCD pixel is a 4 x 4 block (3 x 3 lit, 1 gap) in a 512 x 256 picture. */
  function bitsFromImage(img) {
    const w = img.naturalWidth, h = img.naturalHeight, k = w / W;
    const c = document.createElement('canvas');
    c.width = w; c.height = h;
    const g = c.getContext('2d', { willReadFrequently: true });
    g.drawImage(img, 0, 0);
    const px = g.getImageData(0, 0, w, h).data, bits = new Uint8Array(W * H);
    for (let y = 0; y < H; ++y) for (let x = 0; x < W; ++x) {
      const i = (Math.floor(y * k + k / 2 - 0.5) * w + Math.floor(x * k + k / 2 - 0.5)) * 4;
      bits[y * W + x] = (px[i] * 0.3 + px[i + 1] * 0.59 + px[i + 2] * 0.11) > 110 ? 1 : 0;
    }
    return bits;
  }

  function fromImage(img) {
    const go = () => {
      let bits;
      try { bits = bitsFromImage(img); } catch (e) { return; }        /* e.g. opened from disk: keep the picture */
      const box = document.createElement('span');
      box.className = 'lcd'; box.setAttribute('role', 'img'); box.setAttribute('aria-label', img.alt || 'Victor display');
      img.replaceWith(box);
      const s = new Screen(box);
      s.bits = bits; s.fit();
    };
    if (img.complete && img.naturalWidth) go(); else img.addEventListener('load', go, { once: true });
  }

  /* Boot animations. */
  const FRAMES = 64;
  const SECONDS = { metamorph: 1.6, romulus: 3.2 };
  const reduce = matchMedia('(prefers-reduced-motion: reduce)').matches;
  const splash = {};          /* fw -> { screen, frames: Uint8Array } */
  let active = 'metamorph', token = 0;

  function frameBits(frames, k) {
    const bits = new Uint8Array(W * H), o = k * 1024;
    for (let y = 0; y < H; ++y) for (let x = 0; x < W; ++x) bits[y * W + x] = (frames[o + (y >> 3) * W + x] >> (y & 7)) & 1;
    return bits;
  }
  function show(fw, k) { const s = splash[fw]; if (s && s.frames) s.screen.set(frameBits(s.frames, k)); }
  function settle() { for (const fw in splash) show(fw, FRAMES - 1); }

  /* The reduced-motion setting stops the animation starting by itself on load; a click asks for it, so it always plays then. */
  function run(fw, my, asked) {
    const s = splash[fw];
    if (!s || !s.frames || (reduce && !asked)) return;
    const ms = SECONDS[fw] * 1000;
    let start = null, last = -1;
    const tick = now => {                      /* once, at the module's speed, then the finished logo stays */
      if (my !== token || !s.screen.box.isConnected) return;
      if (start === null) start = now;
      const k = Math.min(FRAMES - 1, Math.floor(((now - start) / ms) * FRAMES));
      if (k !== last) { show(fw, k); last = k; }
      if (k < FRAMES - 1) requestAnimationFrame(tick);
    };
    show(fw, 0);
    requestAnimationFrame(tick);
  }

  function select(fw, asked) { active = fw; ++token; settle(); run(fw, token, asked === true); }

  async function initSplash(el) {
    const fw = el.dataset.splash;
    el.classList.add('lcd');
    const screen = new Screen(el);
    splash[fw] = { screen, frames: null };
    try {
      splash[fw].frames = new Uint8Array(await (await fetch(`img/splash-${fw}.bin`)).arrayBuffer());
    } catch (e) { return; }
    screen.fit();
    select(active);
  }

  function init() {
    document.querySelectorAll('img[data-lcd]').forEach(fromImage);
    document.querySelectorAll('.splash[data-splash]').forEach(initSplash);
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init); else init();

  /* Page zoom and moving between displays change devicePixelRatio. */
  const watchDpr = () => {
    const mq = matchMedia(`(resolution: ${window.devicePixelRatio}dppx)`);
    mq.addEventListener('change', () => { all.forEach(s => s.fit()); watchDpr(); }, { once: true });
  };
  watchDpr();
  window.addEventListener('resize', () => all.forEach(s => s.fit()));
  return { select, fromImage };
})();
window.Splash = LCD;
