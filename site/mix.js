// Adds real interference to a real recording, and scores the beats that were counted.
import { FS } from './still.js';

const TOL = 54;                                // 150 ms at 360 Hz
const trimmed = (a) => { const s = [...a].sort((x, y) => x - y), k = Math.floor(s.length * 0.05), m = s.slice(k, s.length - k); return m.reduce((x, y) => x + y, 0) / m.length; };

// How tall a heartbeat is, and how strong the interference: the test's own way of measuring both.
export function heartbeat(ecg, beats) {
  return trimmed(beats.filter((b) => b > 18 && b + 18 < ecg.length).map((b) => { let lo = 1e9, hi = -1e9; for (let i = b - 18; i <= b + 18; i++) { lo = Math.min(lo, ecg[i]); hi = Math.max(hi, ecg[i]); } return hi - lo; }));
}
export function strength(noise) {
  const each = [];
  for (let a = 0; a + FS <= noise.length; a += FS) { let m = 0, s = 0; for (let i = a; i < a + FS; i++) m += noise[i]; m /= FS; for (let i = a; i < a + FS; i++) s += (noise[i] - m) ** 2; each.push(s / FS); }
  return trimmed(each);
}
export function shaken(ecg, beats, noise, db) {
  if (db === null) return ecg;
  const k = Math.sqrt(heartbeat(ecg, beats) ** 2 / 8 / strength(noise) / 10 ** (db / 10));
  return Int16Array.from(ecg, (x, i) => Math.max(-32768, Math.min(32767, Math.round(x + noise[i] * k))));
}
export function score(real, got) {
  const used = new Set(), missed = [];
  for (const r of real) { let best = -1; got.forEach((g, i) => { if (!used.has(i) && Math.abs(g - r) <= TOL && (best < 0 || Math.abs(g - r) < Math.abs(got[best] - r))) best = i; }); if (best < 0) missed.push(r); else used.add(best); }
  return { missed, made: got.filter((_, i) => !used.has(i)), found: got.filter((_, i) => used.has(i)) };
}
