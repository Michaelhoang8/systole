import { test } from 'node:test';
import assert from 'node:assert/strict';
import { FS, WINDOW, alike, still } from '../site/still.js';
import { heartbeat, score, shaken, strength } from '../site/mix.js';

// A made-up heartbeat: a sharp spike every `gap` samples.
function heart(gap, seconds = 20, extra = () => 0) {
  const x = new Int16Array(seconds * FS), beats = [];
  for (let b = 100; b + 100 < x.length; b += gap) { beats.push(b); for (let i = -12; i <= 12; i++) x[b + i] += Math.round(400 * (1 - Math.abs(i) / 12)); }
  return { x: x.map((v, i) => v + extra(i)), beats };
}

test('a steady heart passes', () => {
  const { x, beats } = heart(300), s = still(x, beats, 0);
  assert.ok(s.ok && s.alike > 0.99 && Math.abs(s.rate - 72) < 1e-9);
});

test('each check says what it saw', () => {
  const { x, beats } = heart(300);
  assert.equal(still(x, [100], 0).why, 'too few beats');
  assert.equal(still(x, beats.filter((_, i) => i !== 4 && i !== 5), 0).why, 'uneven gaps');
  assert.equal(still(x, [100, 100 + 3.5 * FS, 100 + 7 * FS], 0).why, 'an unlikely heart rate');
  assert.equal(still(x, [0, 1, 2, 3, 4, 5, 6].map((k) => 100 + k * 110), 0).why, 'an unlikely heart rate');
  assert.equal(still(x, [100, 400, 700, 1000, 2100], 0).why, 'a long gap');
  let seed = 3;
  const noise = Int16Array.from({ length: WINDOW }, () => ((seed = (seed * 48271) % 2147483647) % 800) - 400);
  assert.equal(still(noise, beats.filter((b) => b < WINDOW), 0).why, "beats that don't look alike");
});

test('only the ten seconds asked about count', () => {
  const { x, beats } = heart(300);
  assert.equal(still(x, beats, WINDOW).beats, beats.filter((b) => b >= WINDOW && b < 2 * WINDOW).length);
  assert.ok(Math.abs(alike([1, 2, 3], [2, 4, 6]) - 1) < 1e-12 && Math.abs(alike([1, 2, 3], [3, 2, 1]) + 1) < 1e-12 && alike([1, 1], [2, 3]) === 0);
});

test('interference is added at the strength asked for', () => {
  const { x, beats } = heart(300), hum = Int16Array.from(x, (_, i) => Math.round(1000 * Math.sin((i * 2 * Math.PI) / 36)));
  assert.equal(heartbeat(x, beats), 400);
  assert.ok(Math.abs(strength(hum) - 500000) < 1000);
  assert.equal(shaken(x, beats, hum, null), x);
  for (const db of [12, 0, -6]) {
    const y = shaken(x, beats, hum, db), added = y.map((v, i) => v - x[i]);
    assert.ok(Math.abs(10 * Math.log10(400 ** 2 / 8 / strength(added)) - db) < 0.1, `${db} dB`);
  }
});

test('beats are found, missed or made up', () => {
  const s = score([1000, 2000, 3000], [1010, 2060, 2500]);
  assert.deepEqual([s.found, s.missed, s.made], [[1010], [2000, 3000], [2060, 2500]]);
  assert.equal(score([1000], [990, 1005]).made.length, 1);           // one beat can't be found twice
});
