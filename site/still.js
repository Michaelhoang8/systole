// "Hold still, please": should this ten seconds be trusted, or is the person moving?
// The published checks of Orphanidou and others (IEEE J. Biomed. Health Inform. 19(3), 2015), with their limits unchanged:
// a heart rate from 40 to 180, no gap over 3 seconds, no gap 2.2 times another, and beats that look alike (0.66 or more).
export const FS = 360, WINDOW = 10 * FS;

const mean = (a) => a.reduce((x, y) => x + y, 0) / a.length;
const middle = (a) => { const s = [...a].sort((x, y) => x - y), h = s.length >> 1; return s.length % 2 ? s[h] : (s[h - 1] + s[h]) / 2; };

export function alike(a, b) {
  const ma = mean(a), mb = mean(b);
  let ab = 0, aa = 0, bb = 0;
  for (let i = 0; i < a.length; i++) { const x = a[i] - ma, y = b[i] - mb; ab += x * y; aa += x * x; bb += y * y; }
  return aa && bb ? ab / Math.sqrt(aa * bb) : 0;
}

// ecg: the samples. beats: where the detector found beats, in samples. from: where the ten seconds start.
export function still(ecg, beats, from, length = WINDOW) {
  const inside = beats.filter((b) => b >= from && b < from + length);
  if (inside.length < 2) return { ok: false, why: 'too few beats', beats: inside.length, alike: null };
  const gaps = inside.slice(1).map((b, i) => b - inside[i]), rate = (60 * FS) / mean(gaps), long = Math.max(...gaps), short = Math.min(...gaps);
  const half = Math.floor(middle(gaps) / 2), whole = inside.filter((b) => b - half >= 0 && b + half < ecg.length).map((b) => Array.from(ecg.slice(b - half, b + half)));
  let same = null;
  if (whole.length && half > 2) {
    const usual = whole[0].map((_, i) => mean(whole.map((w) => w[i])));
    same = mean(whole.map((w) => alike(w, usual)));
  }
  const why = rate < 40 || rate > 180 ? 'an unlikely heart rate' : long > 3 * FS ? 'a long gap' : long / short > 2.2 ? 'uneven gaps' : same === null || same < 0.66 ? "beats that don't look alike" : '';
  return { ok: !why, why, beats: inside.length, rate, alike: same };
}
