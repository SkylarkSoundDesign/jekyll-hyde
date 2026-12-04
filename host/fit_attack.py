"""Fit Jekyll's attack knob: normalised fundamental amplitude every 10 ms.
usage: python3 -I fit_attack.py ref.wav note knob1,knob2,..."""
import sys, math, cmath, subprocess
sys.path.insert(0, 'host')
from refload import load
ref, note = sys.argv[1], int(sys.argv[2]); F0 = 440 * 2 ** ((note - 69) / 12)
def curve(path):
    x, sr, _ = load(path, 0, 2.0); on = next(i for i, v in enumerate(x) if abs(v) > 1e-4); N = int(0.02 * sr)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]; a = []
    for k in range(130):
        s = x[on + k * 441:on + k * 441 + N]
        if len(s) < N: break
        a.append(abs(sum(s[i] * w[i] * cmath.exp(-2j * math.pi * F0 * i / sr) for i in range(N))) / (N / 4))
    pk = max(a[:95])                       # held part only (some notes are released at 1 s)
    return [v / pk for v in a]
def marks(c): return [next((k * 10 for k, v in enumerate(c) if v >= f), None) for f in (0.1, 0.5, 0.9, 0.99)]
r = curve(ref); print('reference      10/50/90/99 %% at %s ms' % marks(r))
for kn in sys.argv[3].split(','):
    subprocess.run(['./host/jh_note', '/tmp/jh_a.wav', 'note=%d' % note, 'gate=2.5', 'tail=0', 'saw=1', 'cutoff=0.46', 'env=0.46',
                    'reso=0', 'kbd=0.47', 'attack=' + kn, 'decay=0.5', 'sustain=1', 'release=0'], capture_output=True)
    j = curve('/tmp/jh_a.wav')
    err = math.sqrt(sum((a - b) ** 2 for a, b in zip(r[:95], j[:95])) / 95)
    print('attack %-5s  10/50/90/99 %% at %s ms   rms error %.3f' % (kn, marks(j), err))
