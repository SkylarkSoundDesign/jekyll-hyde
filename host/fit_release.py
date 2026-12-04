"""Fit Jekyll's release knob: fundamental level (dB re sustain) every 100 ms
after note-off. usage: python3 -I fit_release.py ref.wav note gate_s knob1,..."""
import sys, math, cmath, subprocess
sys.path.insert(0, 'host')
from refload import load
ref, note, gate = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]); F0 = 440 * 2 ** ((note - 69) / 12)
def curve(path):
    x, sr, _ = load(path, 0, gate + 3.0); on = next(i for i, v in enumerate(x) if abs(v) > 1e-4); N = int(0.02 * sr)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
    lv = lambda t: abs(sum(s * ww * cmath.exp(-2j * math.pi * F0 * i / sr) for i, (s, ww) in enumerate(zip(x[on + int(t * sr):on + int(t * sr) + N], w)))) / (N / 4)
    pl = lv(gate - 0.2)
    return [20 * math.log10(lv(gate + k * 0.1) / pl + 1e-9) for k in range(25)]
r = curve(ref)
close = lambda c: next((k * 100 for k, v in enumerate(c) if v < -40), None)
print('reference: -40 dB after %s ms' % close(r))
for kn in sys.argv[4].split(','):
    subprocess.run(['./host/jh_note', '/tmp/jh_r.wav', 'note=%d' % note, 'gate=%g' % gate, 'tail=3', 'saw=1', 'cutoff=0.46', 'env=0.46',
                    'reso=0', 'kbd=0.47', 'attack=0', 'decay=0.5', 'sustain=1', 'release=' + kn], capture_output=True)
    j = curve('/tmp/jh_r.wav')
    pts = [(a, b) for a, b in zip(r, j) if a > -45 and b > -45]
    err = math.sqrt(sum((a - b) ** 2 for a, b in pts) / max(len(pts), 1))
    print('release %-5s -40 dB after %s ms, rms error %.1f dB   ' % (kn, close(j), err) + ' '.join('%.1f/%.1f' % (a, b) for a, b in zip(r[:20:2], j[:20:2])))
