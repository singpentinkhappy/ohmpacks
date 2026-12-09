// Trend Design 2027 — Swiss Motion Graphics, 1080×1920 (IG Reels).
// One poster, five rules; the fifth (the human touch) is the exception that leaves the grid.
import { E, snap, lin, steps, seg, lerp, clamp, track, E8, E16, BEAT, BAR } from './ease.js';

const W = 1080, H = 1920;
const C = { page: '#EEEDE8', paper: '#FFFFFF', ink: '#111111', g1: '#E4E3DE', g2: '#C9C8C3', g3: '#A9A8A3', mute: '#7D7C78', sig: '#FF5A00' };
const M = 72, CW = 136, GU = 24, colX = i => M + i * (CW + GU);
const PB = { x: 72, y: 310, w: 936, h: 1020 };                       // the poster (world coords)
const CELL = { A: { x: 72, y: 310, w: 430, h: 764 }, B: { x: 526, y: 310, w: 482, h: 482 }, C: { x: 526, y: 816, w: 482, h: 271 } };

const cv = document.getElementById('c'), g = cv.getContext('2d');
await Promise.all(['400', '500', '700', '900'].map(w => document.fonts.load(`${w} 40px Archivo`)));
const TL = await (await fetch('timeline.json')).json();
const LINES = await (await fetch('lines.json')).json();
const DURS = await (await fetch('voice/dur.json')).json();
const WORDS = await (await fetch('voice/words.json')).json();
const DUR = TL.dur, S = TL.sec;

function font(g, w, size) { g.font = `${w} ${size}px Archivo`; g.letterSpacing = size >= 90 ? `${(-size * 0.022).toFixed(1)}px` : '0px'; }
const tw = (g, s) => g.measureText(s).width;
font(g, 900, 100); const R2027 = tw(g, '2027') / 100;

// clip-reveal: rises from below the baseline (p 0→1), leaves upward (q 0→1)
function reveal(g, s, x, y, size, p, q = 0) {
  if (p <= 0 || q >= 1) return;
  const w = tw(g, s) + size * .15;
  g.save(); g.beginPath(); g.rect(x - 2, y - size * 1.0, w + 4, size * 1.28); g.clip();
  g.fillText(s, x, y + (1 - p) * size * 1.05 - q * size * 1.3);
  g.restore();
}

// ---------------------------------------------------------------- subtitles (part of the layout)
const SUB = {
  l1: { lead: 'tren desain 2027', skip: 0, num: '5', numC: C.g2 },
  l2: { lead: 'tren 01', skip: 1, num: '1' }, l3: { lead: 'tren 02', skip: 1, num: '2' },
  l4: { lead: 'tren 03', skip: 1, num: '3' }, l5: { lead: 'tren 04', skip: 1, num: '4' },
  l6: { lead: 'tren 05', skip: 0, num: '5' }, l7: { lead: 'tren 05', skip: 0, num: '5' },
  l8: { lead: 'simpan', skip: 0, num: null },
};
const ids = LINES.map(L => L.id);
const CUES = LINES.map((L, i) => {
  const t0 = TL.lines[L.id], next = i + 1 < LINES.length ? TL.lines[LINES[i + 1].id] : DUR;
  const end = Math.min(Math.max(t0 + 1.8, t0 + DURS[L.id] + 0.6), next - 0.1, L.id === 'l8' ? 49.5 : 1e9);
  const words = L.text.split(' ').slice(SUB[L.id].skip);
  const wt = WORDS[L.id].map(w => t0 + w.t0);
  return { id: L.id, t0, t1: Math.max(end, L.id === 'l8' ? 49.5 : end), text: L.text, words, wt: words.map((_, k) => wt[k + SUB[L.id].skip] ?? (t0 + k * .3)), ...SUB[L.id] };
});
for (const c of CUES) if (c.t1 - c.t0 < 1.8 || c.t1 - c.t0 < DURS[c.id] + .6 - 1e-6) throw new Error('subtitle hold too short: ' + c.id);

const SX = 392, SW = 560, SY0 = 1395, SLH = 58, SFS = 48;
function wrap(g, words) {
  font(g, 700, SFS); const out = []; let x = 0, row = 0;
  for (const w of words) { const ww = tw(g, w); if (x > 0 && x + ww > SW) { x = 0; row++; } out.push({ w, x, row }); x += ww + tw(g, ' '); }
  return out;
}
function drawSubs(g, t) {
  for (const c of CUES) {
    if (t < c.t0 - .2 || t > c.t1 + .3) continue;
    const q = snap(t, c.t1 + E8, E8);
    font(g, 500, 26); g.fillStyle = C.mute; reveal(g, c.lead, SX, SY0, 26, snap(t, c.t0 + E16, E16), q);
    g.fillStyle = C.ink; const lay = wrap(g, c.words);
    lay.forEach((L, k) => { font(g, 700, SFS); reveal(g, L.w, SX + L.x, SY0 + 60 + L.row * SLH, SFS, snap(t, c.wt[k] + E16, E16), q); });
  }
}
// giant chapter numeral, bottom left: climbs in 4 eased steps, leaves upward
const NUMS = [['5', 0.0, 5.75, C.g2], ['1', 6.0, 13.75], ['2', 14.0, 19.75], ['3', 20.0, 25.75], ['4', 26.0, 31.75], ['5', 32.0, 43.75]];
function drawNumeral(g, t) {
  const size = 330, x = 60, y = 1640;
  for (const [n, a, b, col] of NUMS) {
    if (t < a - E8 || t > b + E8) continue;
    const p = a === 0 ? 1 : steps(t, a - E8, a + E8 * 3, 4), q = snap(t, b + E8, E8);
    font(g, 900, size); g.fillStyle = col || C.ink; reveal(g, n, x, y, size, p, q);
  }
}

// ---------------------------------------------------------------- the poster
const k1 = t => steps(t, 7.75, 9.5, 4);                    // rule 1: the title climbs to giant size on 8.0 8.5 9.0 9.5
const ITEM_T = [7.0, 15.0, 20.5, 27.0, 33.0];
const ITEMS = ['tipografi raksasa', 'satu aksen', 'layout adaptif', 'desain ramping', 'sentuhan tangan'];
const CUT_T = [29.5, 30.0, 30.5, 31.0];
function layout(b, k) {
  const su = Math.min(b.w, b.h * .92) / 936, land = b.w / b.h > 1.3, pad = Math.max(14, 42 * su);
  const E_ = {};
  if (!land) {
    const s0 = .16 * Math.min(b.w, b.h), sBig = Math.min((b.w - 2 * pad) / R2027, b.h * .30 / .72), size = lerp(s0, sBig, k);
    E_.title = { x: b.x + pad, y: b.y + pad + size * .72 + lerp(b.h * .12, 0, k), size };
    E_.tag = { x: b.x + pad, y: b.y + b.h * .43, size: 46 * su };
    E_.sub = { x: b.x + pad, y: b.y + b.h * .47, size: 22 * su };
    const bw = b.w - 2 * pad, bh = b.h * .035;
    E_.barA = { x: b.x + pad, y: b.y + b.h * .52, w: bw, h: bh };
    E_.barB = { x: b.x + pad, y: b.y + b.h * .575, w: bw * .58, h: bh };
    E_.barC = { x: b.x + pad, y: b.y + b.h * .63, w: bw * .30, h: bh };
    E_.dot = { x: b.x + b.w * .80, y: b.y + b.h * .595, d: .135 * Math.min(b.w, b.h) };
    E_.c1 = { x: b.x + b.w * .64, y: b.y + b.h * .705, size: 30 * su };
    E_.c2 = { x: b.x + pad, y: b.y + b.h * .705, size: 26 * su };
    E_.c3 = { x: b.x + pad, y: b.y + b.h * .745, size: 24 * su };
    E_.c4 = { x: b.x + pad, y: b.y + b.h * .770, w: bw, size: su };
    for (let i = 0; i < 5; i++) E_['i' + i] = { x: b.x + (i % 2 ? b.w * .52 : pad), y: b.y + b.h * (.84 + Math.floor(i / 2) * .045), w: b.w * .44 - pad, size: 24 * su };
  } else {
    const size = Math.min((b.w * .5 - pad) / R2027, b.h * .62 / .72);
    E_.title = { x: b.x + pad, y: b.y + b.h * .5 + size * .36, size };
    const rx = b.x + b.w * .56, rw = b.w * .44 - pad, bh = b.h * .06;
    E_.tag = { x: rx, y: b.y + b.h * .24, size: 46 * su * 1.6 };
    E_.sub = { x: rx, y: b.y + b.h * .33, size: 22 * su * 1.6 };
    E_.barA = { x: rx, y: b.y + b.h * .42, w: rw, h: bh };
    E_.barB = { x: rx, y: b.y + b.h * .52, w: rw * .58, h: bh };
    E_.barC = { x: rx, y: b.y + b.h * .62, w: rw * .30, h: bh };
    E_.dot = { x: rx + rw * .82, y: b.y + b.h * .58, d: .16 * b.h };
    for (let i = 0; i < 3; i++) E_['i' + i] = { x: rx + (i % 2 ? rw * .5 : 0), y: b.y + b.h * (.80 + Math.floor(i / 2) * .09), w: rw * .5, size: 22 * su * 1.6 };
  }
  return E_;
}
const ORDER = ['title', 'tag', 'sub', 'barA', 'barB', 'barC', 'dot', 'c1', 'c2', 'c3', 'c4', 'i0', 'i1', 'i2', 'i3', 'i4'];
function lerpObj(a, b, p) { if (!a) return b; if (!b) return a; const o = {}; for (const k in a) o[k] = lerp(a[k], b[k] ?? a[k], p); return o; }

// re-flow of the main poster into cell A and back (rule 3), nearest first
function mainLayout(t) {
  const k = k1(t), L0 = layout(PB, k), LA = layout(CELL.A, k), out = {};
  ORDER.forEach((id, r) => {
    const pin = snap(t, 21.0 + r * E16, E8), pout = snap(t, 25.5 + r * E16, E8);
    out[id] = lerpObj(lerpObj(L0[id], LA[id], pin), L0[id], pout);
  });
  out.box = { ...PB };
  const pb = snap(t, 21.0, E8), pb2 = snap(t, 25.5, E8);
  for (const key of ['x', 'y', 'w', 'h']) out.box[key] = lerp(lerp(PB[key], CELL.A[key], pb), PB[key], pb2);
  return out;
}

// the exception's path: the dot leaves its cell, pauses one eighth, then becomes the pen
const L_END = layout(PB, 1);
const STROKE = (() => {
  const T = L_END.title, su = 1, x0 = PB.x + 46, x1 = PB.x + PB.w - 210, yb = T.y + 52, pts = [];
  for (let i = 0; i <= 110; i++) {
    const u = i / 110, x = lerp(x0, x1, u);
    pts.push([x, yb + 9 * Math.sin(u * 7.1 + 1.3) + 5 * Math.sin(u * 19.7 + .4) - 22 * u + 3 * Math.sin(u * 43)]);
  }
  const [xe, ye] = pts[pts.length - 1], r = 34;
  for (let i = 1; i <= 46; i++) { const a = i / 46 * Math.PI * 2; pts.push([xe + 1.15 * r * Math.sin(a) + i * .55, ye + r * (1 - Math.cos(a)) * .9]); }
  const [xl, yl] = pts[pts.length - 1];
  for (let i = 1; i <= 14; i++) { const u = i / 14; pts.push([xl + 70 * u, yl - 30 * u * u]); }
  // cumulative length for constant-speed drawing
  const len = [0]; for (let i = 1; i < pts.length; i++) len.push(len[i - 1] + Math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]));
  return { pts, len, total: len[len.length - 1] };
})();
function strokeAt(f) {        // point at fraction f of the stroke's length
  const L = f * STROKE.total, { pts, len } = STROKE; let i = 1; while (i < len.length - 1 && len[i] < L) i++;
  const u = clamp((L - len[i - 1]) / (len[i] - len[i - 1] || 1)); return [lerp(pts[i - 1][0], pts[i][0], u), lerp(pts[i - 1][1], pts[i][1], u), i];
}
const T_GO = 36.2, T_PAUSE = [37.0, 37.25], T_PEN = 38.0, T_DONE = 41.0;
function dotState(t, base) {   // → {x, y, d, off}
  if (t < T_GO) return { ...base, off: false };
  const start = [base.x, base.y], P1 = STROKE.pts[0], penD = 30;
  if (t < T_PEN) {
    const f = lin(t, T_GO, T_PAUSE[0]) * .45 + lin(t, T_PAUSE[1], T_PEN) * .55;
    return { x: lerp(start[0], P1[0], f), y: lerp(start[1], P1[1], f), d: lerp(base.d, penD, f), off: true };
  }
  const [x, y] = strokeAt(lin(t, T_PEN, T_DONE));
  return { x, y, d: penD, off: true };
}

function drawPoster(g, t, b, L, opt) {
  // paper + its own grid (6 cols × 12 rows)
  g.fillStyle = C.paper; g.fillRect(b.x, b.y, b.w, b.h * (opt.wipe ?? 1));
  if ((opt.wipe ?? 1) < 1) return;
  const gridOut = opt.main ? lin(t, 44.0, 44.5) : 0;
  g.fillStyle = C.g1; const pad = Math.max(14, 42 * Math.min(b.w, b.h * .92) / 936), cw = (b.w - 2 * pad) / 6;
  for (let i = 0; i <= 6; i++) g.fillRect(b.x + pad + i * cw - .5, b.y, 1, b.h * (1 - gridOut));
  for (let r = 1; r < 12; r++) g.fillRect(b.x, b.y + r * b.h / 12 - .5, b.w * (1 - gridOut), 1);
  const pin = id => opt.pin ? opt.pin(id) : 1;
  // title
  const T = L.title; font(g, 900, T.size); g.fillStyle = C.ink; reveal(g, '2027', T.x, T.y, T.size, pin('title'));
  // tag + sub
  font(g, 700, L.tag.size); reveal(g, 'tren desain', L.tag.x, L.tag.y, L.tag.size, pin('tag'));
  font(g, 500, L.sub.size); g.fillStyle = C.mute; reveal(g, 'edisi 2027 · lima prinsip', L.sub.x, L.sub.y, L.sub.size, pin('sub'));
  // bars: ink, overprinted grey from rule 2 (a wipe, never a fade)
  ['barA', 'barB', 'barC'].forEach((id, i) => {
    const r = L[id], p = pin(id); if (p <= 0) return;
    g.fillStyle = C.ink; g.fillRect(r.x, r.y, r.w * p, r.h);
    const gp = snap(t, 15.5 + i * .5, E8); if (gp > 0) { g.fillStyle = C.g2; g.fillRect(r.x, r.y, r.w * gp * p, r.h); }
  });
  // clutter (cut in rule 4)
  if (L.c1) {
    const cuts = [['c1', 'BARU!'], ['c2', '★ edisi terbatas ★'], ['c3', 'lihat sekarang →'], ['c4', null]];
    cuts.forEach(([id, s], i) => {
      const r = L[id], ct = CUT_T[i]; if (t > ct + E8 || pin(id) <= 0) return;
      const col = 1 - snap(t, ct + E8, E8), my = id === 'c4' ? r.y + 5 : r.y - r.size * .35;
      g.save(); if (col < 1) { g.translate(0, my); g.scale(1, Math.max(.001, col)); g.translate(0, -my); }
      let wdt;
      if (id === 'c1') { font(g, 900, r.size); wdt = tw(g, s) + r.size * .8; g.fillStyle = C.ink; g.fillRect(r.x, r.y - r.size * 1.05, wdt, r.size * 1.4); g.fillStyle = C.paper; g.fillText(s, r.x + r.size * .4, r.y); }
      else if (id === 'c2') { font(g, 700, r.size); g.fillStyle = C.ink; g.fillText(s, r.x, r.y); wdt = tw(g, s); }
      else if (id === 'c3') { font(g, 500, r.size); g.fillStyle = C.ink; g.fillText(s, r.x, r.y); wdt = tw(g, s); g.fillRect(r.x, r.y + 6, wdt, 2); }
      else { g.fillStyle = C.ink; g.fillRect(r.x, r.y, r.w, 2); g.fillRect(r.x, r.y + 8, r.w, 2); wdt = r.w; }
      g.restore();
      if (t > ct - E16 && t < ct + E8) { g.fillStyle = C.ink; g.fillRect(r.x - 14, my - 1, (wdt + 28) * lin(t, ct - E16, ct), 2); }   // knife line
    });
  }
  // the list of the five rules
  for (let i = 0; i < 5; i++) {
    const r = L['i' + i]; if (!r || t < ITEM_T[i] - E16) continue;
    const p = snap(t, ITEM_T[i], E16) * pin('i' + i); if (p <= 0) continue;
    g.fillStyle = C.ink; g.fillRect(r.x, r.y - r.size * 1.4, r.w * p, 1);
    font(g, 500, r.size); g.fillStyle = C.mute; reveal(g, '0' + (i + 1), r.x, r.y, r.size, p);
    g.fillStyle = C.ink; font(g, 700, r.size); reveal(g, ITEMS[i], r.x + r.size * 1.6, r.y, r.size, p);
  }
  // the one colour
  const dp = snap(t, 17.5, E8) * pin('dot');
  if (dp > 0 && L.dot) {
    const D = opt.main ? dotState(t, L.dot) : { ...L.dot, off: false };
    if (opt.main && t >= T_PEN) {   // the hand stroke, drawn by the dot
      const f = lin(t, T_PEN, T_DONE), n = STROKE.len.findIndex(l => l >= f * STROKE.total);
      const [hx, hy] = strokeAt(f);
      g.save(); g.strokeStyle = C.sig; g.lineWidth = 15; g.lineCap = 'round'; g.lineJoin = 'round'; g.beginPath();
      g.moveTo(STROKE.pts[0][0], STROKE.pts[0][1]);
      for (let i = 1; i < (n < 0 ? STROKE.pts.length : n); i++) g.lineTo(STROKE.pts[i][0], STROKE.pts[i][1]);
      g.lineTo(hx, hy); g.stroke(); g.restore();
    }
    g.save(); g.beginPath(); g.rect(D.x - D.d, D.y - D.d / 2, D.d * 2, D.d * dp); g.clip();
    g.fillStyle = C.sig; g.beginPath(); g.arc(D.x, D.y, D.d / 2, 0, Math.PI * 2); g.fill(); g.restore();
    if (opt.main && t >= 33.0 && t < 44.0) {   // coordinate readout
      const cw2 = (PB.w - 84) / 6, col = (D.x - PB.x - 42) / cw2, row = (D.y - PB.y) / (PB.h / 12);
      const on = !D.off, s = on ? `col ${col.toFixed(2)} · row ${row.toFixed(2)} · on grid` : `col ${col.toFixed(2)} · row ${row.toFixed(2)} · off grid`;
      font(g, 500, 20); g.fillStyle = on ? C.mute : C.sig;
      reveal(g, s, Math.min(D.x + D.d / 2 + 14, PB.x + PB.w - tw(g, s) - 16), D.y + D.d / 2 + 30, 20, snap(t, 33.0, E16), snap(t, 44.0, E8));
    }
  }
}

// ---------------------------------------------------------------- camera (world → screen), moves only with the precise ease, on beats
const AY = 820, WIN = [290, 1360];   // the artifact window (top of the spread); below it, the programme
const cam = track([
  [0, [286, 574, 2.6]],
  [2.0, [360, 620, 2.0], E8 * 2], [3.0, [430, 690, 1.6], E8 * 2], [4.0, [500, 760, 1.25], E8 * 2], [5.0, [540, 820, 1.0], E8 * 2],
  [10.0, [540, 600, 1.22], BEAT * 1.5], [13.5, [540, 820, 1.0], BEAT],
  [18.5, [700, 820, 1.0], E8 * 2], [20.0, [540, 820, 1.0], E8 * 2],
  [36.5, [540, 610, 1.12], BEAT], [42.5, [540, 820, 1.0], BEAT],
  [44.5, [540, 815, .94], BEAT],
]);
function applyCam(g, t) { const [cx, cy, s] = cam(t); g.translate(W / 2, AY); g.scale(s, s); g.translate(-cx, -cy); }
const toScreen = (t, x, y) => { const [cx, cy, s] = cam(t); return [(x - cx) * s + W / 2, (y - cy) * s + AY]; };

// ---------------------------------------------------------------- frame
function render(t) {
  g.setTransform(1, 0, 0, 1, 0, 0); g.fillStyle = C.page; g.fillRect(0, 0, W, H);
  g.save(); g.beginPath(); g.rect(0, WIN[0], W, WIN[1] - WIN[0]); g.clip(); applyCam(g, t);
  // frame grid guides grow on sixteenths, retract at the end
  const out = lin(t, 44.0, 44.5);
  g.fillStyle = C.g2;
  for (let i = 0; i < 12; i++) {
    const x = colX(Math.floor(i / 2)) + (i % 2 ? CW : 0), p = lin(t, i * E16 * .5, i * E16 * .5 + .5) * (1 - out);
    g.fillRect(x - .5, -400, 1, (H + 800) * p);
  }
  // rule 3: two more cells, same programme
  const ML = mainLayout(t);
  for (const [k, tw0, tout] of [['B', 22.0, 25.25], ['C', 22.5, 25.25]]) {
    if (t < tw0 - E8 || t > tout + E8 * 2) continue;
    const b = CELL[k], L = layout(b, k1(t)), col = 1 - snap(t, tout + E8, E8);
    g.save(); const my = b.y + b.h / 2; if (col < 1) { g.translate(0, my); g.scale(1, Math.max(.001, col)); g.translate(0, -my); }
    drawPoster(g, t, b, L, { wipe: snap(t, tw0, E8), pin: id => snap(t, tw0 + .25 + ORDER.indexOf(id) * E16 * .5, E16) });
    g.restore();
    if (t > tout - E16 && t < tout + E8) { g.fillStyle = C.ink; g.fillRect(b.x - 10, my - 1, (b.w + 20) * lin(t, tout - E16, tout), 2); }
  }
  drawPoster(g, t, ML.box, ML, { main: true });
  // format labels
  const lab = [['9:16', CELL.A], ['1:1', CELL.B], ['16:9', CELL.C]];
  lab.forEach(([s, b], i) => {
    const p = snap(t, 23.25 + i * E16, E16), q = snap(t, 25.25 + E8, E8); if (p <= 0 || q >= 1) return;
    font(g, 700, 30); g.fillStyle = C.ink; reveal(g, s, b.x, b.y + b.h + 44, 30, p, q);
    g.fillRect(b.x, b.y + b.h + 8, b.w * p * (1 - q), 2);
  });
  g.restore();
  // screen-space layout: top caption row, numerals, subtitles
  g.fillStyle = C.ink; g.fillRect(M, 228, (W - 2 * M) * lin(t, 0, .5), 1);
  font(g, 500, 22); g.fillStyle = C.ink;
  const topL = t < 44 ? 'tren desain / 2027' : 'simpan · bagikan';
  reveal(g, topL, M, 262, 22, 1, 0);
  const bar = String(Math.min(25, Math.floor(t / BAR) + 1)).padStart(2, '0'), topR = `grid 6×12 · 120 bpm · bar ${bar}`;
  g.fillStyle = C.mute; g.fillText(topR, W - M - tw(g, topR), 262);
  drawNumeral(g, t);
  drawSubs(g, t);
}

// ---------------------------------------------------------------- sound events (for the mixer)
function buildEvents() {
  const ev = [];
  const e = (t, type, extra = {}) => ev.push({ t: +t.toFixed(4), type, ...extra });
  e(0, 'rule');
  [2, 3, 4, 5].forEach(t => e(t, 'thunk'));
  [8, 8.5, 9, 9.5].forEach(t => e(t, 'clackBig'));
  NUMS.slice(1).forEach(([, a]) => [0, 1, 2, 3].forEach(i => e(a - E8 + (i + 1) * E8, 'thunk', { g: .6 })));
  [10.0, 13.5, 18.5, 20.0, 36.5, 42.5, 44.5].forEach(t => e(t - .3, 'slide', { g: .7 }));
  ITEM_T.forEach(t => e(t, 'clack'));
  [15.5, 16.0, 16.5].forEach(t => e(t, 'snap', { g: .7 }));
  e(17.5, 'thump'); e(17.5, 'bell');
  for (let r = 0; r < ORDER.length; r += 2) { e(21.0 + r * E16, 'snap', { g: .5 }); e(25.5 + r * E16, 'snap', { g: .5 }); }
  e(22.0, 'paper'); e(22.5, 'paper');
  for (let r = 0; r < ORDER.length; r += 3) { e(22.25 + r * E16 * .5, 'clack', { g: .5 }); e(22.75 + r * E16 * .5, 'clack', { g: .5 }); }
  e(23.25, 'clack'); e(25.25, 'knife');
  CUT_T.forEach(t => e(t, 'knife'));
  e(33.0, 'tick');
  e(T_PEN, 'pen', { d: T_DONE - T_PEN });
  e(44.5, 'thump', { g: .8 }); e(46.0, 'clack');
  // the exception sings: the dot's height, sampled for the sine glide
  const base = layout(PB, 1).dot, pts = [];
  for (let t = T_GO; t <= T_DONE + 1e-6; t += .02) { const d = dotState(t, base); pts.push([+t.toFixed(3), +d.y.toFixed(1), +d.x.toFixed(1)]); }
  e(T_GO, 'glide', { pts, y0: PB.y, y1: PB.y + PB.h });
  return ev.sort((a, b) => a.t - b.t);
}

// ---------------------------------------------------------------- texts for readcheck (subtitles are checked by their .srt)
window.TEXTS = t => {
  const out = [];
  const L = mainLayout(t);
  ITEMS.forEach((s, i) => {
    const r = L['i' + i]; if (!r || t < ITEM_T[i]) return;
    const [x0, y0] = toScreen(t, r.x, r.y - r.size), [x1, y1] = toScreen(t, r.x + r.w, r.y + 4);
    out.push({ id: 'item' + i, text: '0' + (i + 1) + ' ' + s, x0, y0, x1, y1 });
  });
  out.push({ id: 'top', text: 'grid · bpm · bar', x0: 0, y0: 230, x1: W, y1: 270, pass: true });
  return out;
};

window.DUR = DUR;
window.EV = buildEvents();
window.CUES = CUES.map(c => ({ t0: c.t0, t1: c.t1, text: c.text }));
window.render = render;
window.READY = true;
