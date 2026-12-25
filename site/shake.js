import { score, shaken } from './mix.js';
import { FS, WINDOW, still } from './still.js';

const $ = (id) => document.getElementById(id), n = (x) => x.toLocaleString('en-CA');
const WHO = { 118: 'Person one', 119: 'Person two, whose heart skips' }, WHAT = { em: 'A loose sticker', ma: 'Tense muscles', bw: 'Breathing' };
const HOW = [null, 24, 18, 12, 6, 0, -6], SIZE = ['none at all', 'a sixteenth as strong as a heartbeat', 'an eighth as strong as a heartbeat', 'a quarter as strong as a heartbeat', 'half as strong as a heartbeat', 'as strong as a heartbeat', 'twice as strong as a heartbeat'];
const calm = matchMedia('(prefers-reduced-motion: reduce)').matches;
const SHOW = 6 * FS;

const samples = (b64) => { const s = atob(b64), b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i); return new Int16Array(b.buffer); };

let W, D, now = { who: '118', what: 'em', how: 4 }, view = null;
function detect(x) {
  const out = [], mem = W.memory.buffer;
  W.sys_init();
  for (let a = 0; a < x.length; a += 4096) { const part = x.subarray(a, a + 4096); new Int16Array(mem, W.sys_samples(), 4096).set(part); const k = W.sys_push(part.length); out.push(...new Uint32Array(mem, W.sys_beat_sample(), k)); }
  return out;
}

function run() {
  const { ecg, beats } = D.ecg[now.who], x = shaken(ecg, beats, D.noise[now.what], HOW[now.how]), got = detect(x), s = score(beats, got);
  view = { x, got, beats, ...s, at: view?.at ?? 0, blocks: Array.from({ length: Math.floor(x.length / WINDOW) }, (_, i) => still(x, got, i * WINDOW)) };
  $('much').textContent = SIZE[now.how];
  $('how').setAttribute('aria-valuetext', SIZE[now.how]);
  $('real').textContent = beats.length; $('missed').textContent = s.missed.length; $('made').textContent = s.made.length;
  const bad = view.blocks.filter((b) => !b.ok), why = bad.map((b) => b.why).sort((a, b) => bad.filter((x) => x.why === b).length - bad.filter((x) => x.why === a).length)[0];
  $('say').className = `say${bad.length * 2 > view.blocks.length ? ' move' : ''}`;
  $('saysWhat').textContent = bad.length * 2 > view.blocks.length ? 'Hold still, please' : 'Looks good';
  $('saysWhy').textContent = bad.length ? `${bad.length} of ${view.blocks.length} ten-second stretches had ${why}.` : 'Every ten seconds passed the checks.';
  draw();
}

function draw() {
  const c = $('strip'), dpr = devicePixelRatio || 1, w = c.clientWidth, h = c.clientHeight, g = c.getContext('2d'), { x, at } = view;
  if (c.width !== Math.round(w * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr); }
  g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, h);
  const show = w < 600 ? SHOW / 2 : SHOW, a = Math.floor(at) % (x.length - show), top = 52, low = h - 16;
  g.strokeStyle = '#ffdbe3'; g.lineWidth = 1; g.beginPath();
  for (let t = Math.ceil(a / 72) * 72; t < a + show; t += 72) { const X = ((t - a) / show) * w; g.moveTo(X, top - 8); g.lineTo(X, h); }
  for (let y = top; y < h; y += 24) { g.moveTo(0, y); g.lineTo(w, y); }
  g.stroke();
  let lo = 1e9, hi = -1e9;
  for (let i = a; i < a + show; i++) { lo = Math.min(lo, x[i]); hi = Math.max(hi, x[i]); }
  const mid = (lo + hi) / 2, span = Math.max(hi - lo, 500), Y = (v) => (top + low) / 2 - ((v - mid) / span) * (low - top) * 0.95;
  g.strokeStyle = '#3b1a16'; g.lineWidth = 2.2; g.lineJoin = 'round'; g.beginPath();
  for (let i = a; i < a + show; i++) g[i === a ? 'moveTo' : 'lineTo'](((i - a) / show) * w, Y(x[i]));
  g.stroke();
  const mark = (list, f) => { for (const b of list) if (b >= a && b < a + show) f(((b - a) / show) * w, Math.round(24)); };
  mark(view.found, (X, y) => { g.fillStyle = '#c8102e'; g.beginPath(); g.arc(X, y + 4, 10, 0, 7); g.fill(); g.strokeStyle = '#3b1a16'; g.lineWidth = 2.5; g.beginPath(); g.moveTo(X, y - 5); g.quadraticCurveTo(X + 1, y - 15, X + 9, y - 17); g.stroke(); g.fillStyle = '#ff9db0'; g.beginPath(); g.arc(X - 3, y, 2.6, 0, 7); g.fill(); });
  mark(view.missed, (X, y) => { g.strokeStyle = '#3b1a16'; g.lineWidth = 3; g.setLineDash([4, 4]); g.beginPath(); g.arc(X, y + 4, 10, 0, 7); g.stroke(); g.setLineDash([]); });
  mark(view.made, (X, y) => { g.strokeStyle = '#0d6b60'; g.lineWidth = 5; g.lineCap = 'round'; g.beginPath(); g.moveTo(X - 8, y - 4); g.lineTo(X + 8, y + 12); g.moveTo(X + 8, y - 4); g.lineTo(X - 8, y + 12); g.stroke(); g.lineCap = 'butt'; });
}

let last = 0;
function tick(t) {
  const dt = Math.min(0.05, (t - last) / 1000); last = t;
  view.at += dt * FS * 0.7;
  const k = now.how / 6, swing = now.how ? k * k * 14 : 0;
  $('glass').style.transform = `rotate(${Math.sin(t / 47) * swing}deg) translate(${Math.sin(t / 31) * swing * 0.8}px,${Math.abs(Math.sin(t / 39)) * -swing}px)`;
  draw(); requestAnimationFrame(tick);
}

function pick(box, name, list, key) {
  for (const [v, text] of Object.entries(list)) {
    const l = document.createElement('label'), i = document.createElement('input'), s = document.createElement('span');
    i.type = 'radio'; i.name = name; i.value = v; i.checked = now[key] === v; s.textContent = text; l.append(i, s); box.append(l);
    i.onchange = () => { now[key] = v; run(); };
  }
}

function shakes(total) {
  const NAMES = ['a sixteenth', 'an eighth', 'a quarter', 'half', 'the same', 'double'], INK = ['#c8102e', '#0d6b60', '#f2a900', '#2f7de1', '#8a3fa0'];
  $('shakes').replaceChildren(...total.map((r, i) => {
    const f = document.createElement('figure'), full = r.found / r.beats, top = 236 - full * 120, per = Math.round((r.extra / r.beats) * 100);
    const half = (y) => 32 + ((236 - y) / 120) * 16;                           // the glass is wider at the top
    let bits = '';
    for (let k = 0; k < per; k++) { const row = Math.floor(k / 9), X = 75 + ((k % 9) - 4) * 11.5 + (row % 2 ? 4 : -2), Y = top - 7 - row * 10; bits += `<rect x="${X - 5}" y="${Y - 2}" width="11" height="4.600" rx="2.300" fill="${INK[(k * 7 + row) % 5]}" transform="rotate(${(k * 47) % 180} ${X} ${Y})"/>`; }
    f.innerHTML = `<svg viewBox="0 0 150 280" role="img" aria-label="${n(r.found)} of ${n(r.beats)} found, ${n(r.extra)} made up"><path d="M${75 - half(top)} ${top}H${75 + half(top)}L107 236H43z" fill="#ff8fab"/>${bits}<path d="M26 112h98l-17 126H43z" fill="none" stroke="#3b1a16" stroke-width="4" stroke-linejoin="round"/><path d="M60 240h30v14h22q8 8 0 14H38q-8-6 0-14h22z" fill="#fffaf0" stroke="#3b1a16" stroke-width="4" stroke-linejoin="round"/></svg><figcaption><b>${NAMES[i]}</b>${(full * 100).toFixed(full > 0.999 && full < 1 ? 1 : 0)}% found, ${n(r.extra)} made up</figcaption>`;
    return f;
  }));
  const q = total[2], e = total[4];
  $('lesson').textContent = `When the wobble's a quarter as strong as a heartbeat, it still finds ${n(q.found)} of ${n(q.beats)} beats, but adds ${n(q.extra)} of its own. By the time the two are equally strong it has invented ${n(e.extra)}, nearly as many again as there really were. That reads as a racing heart in someone who's only fidgeting.`;
}

function checks(s) {
  const bad = Object.values(s.shaken).reduce((a, x) => a + x.wrong, 0), got = Object.values(s.shaken).reduce((a, x) => a + x.wrongFlagged, 0), one = Object.entries(s.each).map(([r, [all, f]]) => [r, f / all]).sort((a, b) => a[1] - b[1]);
  $('caught').textContent = `${((got / bad) * 100).toFixed(1)}%`; $('caughtOf').textContent = `${n(got)} of ${n(bad)}`;
  $('cried').textContent = `${Math.round((s.calm.rightFlagged / s.calm.right) * 100)}%`; $('criedOf').textContent = `${n(s.calm.rightFlagged)} of ${n(s.calm.right)}`;
  $('who48').textContent = `Those false alarms aren't spread evenly. Each dot is one recording, filled by how often it got a “hold still”. For ${one.filter(([, x]) => x < 0.05).length} of the 48 it was less than one time in twenty. For ${one.filter(([, x]) => x > 0.5).length} it was more than half the time, and it was mostly for uneven gaps between beats.`;
  $('dots').append(...one.map(([r, x]) => { const i = document.createElement('i'); i.style.setProperty('--h', `${x * 100}%`); i.title = `Recording ${r}: ${Math.round(x * 100)}%`; return i; }));
}

try {
  const json = (u) => fetch(u).then((r) => { if (!r.ok) throw new Error(u); return r.json(); });
  const [shake, s, wasm] = await Promise.all([json('data/shake.json'), json('data/still.json'), fetch('systole.wasm').then((r) => r.arrayBuffer()).then((b) => WebAssembly.instantiate(b, {}))]);
  W = wasm.instance.exports;
  D = { ecg: Object.fromEntries(Object.entries(shake.ecg).map(([k, v]) => [k, { ecg: samples(v.ecg), beats: v.beats }])), noise: Object.fromEntries(Object.entries(shake.noise).map(([k, v]) => [k, samples(v.signal)])) };
  pick($('who'), 'who', WHO, 'who'); pick($('what'), 'what', WHAT, 'what');
  $('how').oninput = () => { now.how = Number($('how').value); run(); };
  shakes(shake.total); checks(s); run();
  addEventListener('resize', draw);
  if (!calm) requestAnimationFrame((t) => { last = t; tick(t); });
} catch (e) { $('broken').style.display = 'block'; console.error(e); }
