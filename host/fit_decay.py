"""Fit Jekyll's decay knob to a reference note: fundamental level every
25 ms plus the harmonic table. usage:
python3 -I fit_decay.py ref.wav note cutoff env kbd knob1,knob2,..."""
import sys, math, cmath, subprocess
sys.path.insert(0, 'host')
from refload import load
ref, note = sys.argv[1], int(sys.argv[2]); cut, env, kbd = sys.argv[3:6]
F0 = 440 * 2 ** ((note - 69) / 12)
def curve(path, step=0.025, upto=0.8):
    x, sr, _ = load(path, 0, upto + 0.2); on = next(i for i, v in enumerate(x) if abs(v) > 0.01); x = x[on:]
    out = []; N = int(0.02 * sr)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
    for k in range(int(upto / step)):
        s = x[int(k * step * sr):int(k * step * sr) + N]
        if len(s) < N: break
        v = abs(sum(s[i] * w[i] * cmath.exp(-2j * math.pi * F0 * i / sr) for i in range(N))) / (N / 4)
        out.append(20 * math.log10(v + 1e-9))
    return out
r = curve(ref)
best = None
for kn in sys.argv[6].split(','):
    subprocess.run(['./host/jh_note', '/tmp/jh_d.wav', 'note=%d' % note, 'gate=1.5', 'tail=0', 'saw=1', 'cutoff=' + cut, 'env=' + env,
                    'reso=0', 'kbd=' + kbd, 'decay=' + kn, 'sustain=0', 'attack=0', 'release=0'], capture_output=True)
    j = curve('/tmp/jh_d.wav'); off = r[0] - j[0]
    pts = [(a, b + off) for a, b in zip(r, j) if a > -60]
    err = math.sqrt(sum((a - b) ** 2 for a, b in pts) / len(pts))
    close = next((k * 25 for k, v in enumerate(j) if v + off < r[0] - 40), None)
    print('decay knob %s: rms error %.1f dB, -40 dB after %s ms' % (kn, err, close))
    if best is None or err < best[0]: best = (err, kn, j, off)
rc = next((k * 25 for k, v in enumerate(r) if v < r[0] - 40), None)
print('reference: -40 dB after %s ms' % rc)
err, kn, j, off = best
print('best %s; fundamental every 50 ms  ref / jekyll:' % kn)
print('  ' + '  '.join('%5.1f/%5.1f' % (r[k], j[k] + off) for k in range(0, min(len(r), len(j)), 2) if r[k] > -70))
