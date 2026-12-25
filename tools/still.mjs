// Does "hold still, please" come up when it should? Every ten seconds of 48 ordinary recordings and 12 shaken ones.
//   node tools/still.mjs        after make score and tools/shake.py; writes site/data/still.json
import { existsSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { WINDOW, still } from '../site/still.js';

const words = (p, T) => { const b = readFileSync(p); return new T(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)); };
const found = (p) => readFileSync(p, 'utf8').split('\n').filter(Boolean).map((l) => Number(l.split(/\s/)[0]));

// Wrong means the count over the ten seconds is off by more than one beat: at least 12 beats a minute out.
function look(ecg, beats, det, from, to, avoid = []) {
  const t = { right: 0, rightFlagged: 0, wrong: 0, wrongFlagged: 0, why: {} };
  for (let a = from; a + WINDOW <= to; a += WINDOW) {
    if (avoid.some(([x, y]) => a < y && a + WINDOW > x)) continue;
    const real = beats.filter((b) => b >= a && b < a + WINDOW).length, s = still(ecg, det, a), k = Math.abs(s.beats - real) > 1 ? 'wrong' : 'right';
    t[k]++; if (!s.ok) { t[`${k}Flagged`]++; t.why[s.why] = (t.why[s.why] || 0) + 1; }
  }
  return t;
}
const add = (a, b) => { for (const [k, v] of Object.entries(b)) if (k === 'why') for (const [w, n] of Object.entries(v)) a.why[w] = (a.why[w] || 0) + n; else a[k] = (a[k] || 0) + v; return a; };

const calm = { why: {} }, shaken = {}, each = {};
for (const f of readdirSync('build/det').filter((x) => x.endsWith('.det'))) {
  const r = f.slice(0, -4), ecg = words(`data/raw/${r}.ecg`, Int16Array), vf = existsSync(`data/raw/${r}.vf`) ? [...words(`data/raw/${r}.vf`, Uint32Array)] : [];
  const one = look(ecg, [...words(`data/raw/${r}.beats`, Uint32Array)], found(`build/det/${f}`), 0, ecg.length, vf.reduce((a, x, i) => (i % 2 ? a.at(-1).push(x) : a.push([x]), a), []));
  add(calm, one); each[r] = [one.right + one.wrong, one.rightFlagged + one.wrongFlagged];
}
const minute = 60 * 360;
for (const f of readdirSync('build/shaken').filter((x) => x.endsWith('.det'))) {
  const [, db] = f.match(/_(-?\d+)\.det$/), stem = `build/shaken/${f.slice(0, -4)}`, ecg = words(`${stem}.ecg`, Int16Array);
  shaken[db] ||= { why: {} };
  for (let on = 5 * minute; on + 2 * minute <= ecg.length; on += 4 * minute) add(shaken[db], look(ecg, [...words(`${stem}.beats`, Uint32Array)], found(`${stem}.det`), on, on + 2 * minute));
}
writeFileSync('site/data/still.json', JSON.stringify({ calm, shaken, each }));
console.log('calm', JSON.stringify(calm));
for (const [k, v] of Object.entries(shaken).sort((a, b) => b[0] - a[0])) console.log(k, JSON.stringify(v));
console.log(Object.entries(each).map(([r, [n, f]]) => `${r}:${Math.round((100 * f) / n)}`).join(' '));
