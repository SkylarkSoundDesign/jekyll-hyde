"""Fit Jekyll's cutoff/env knobs to the reference note's time-windowed
harmonic levels. usage: python3 -I fit_filter.py decay_knob kbd cut1,cut2.. env1,env2.."""
import sys, math, cmath, subprocess
sys.path.insert(0, 'host')
from refload import load
F0 = 65.406; SR = 44100
H = [8, 15, 31, 46, 76]; WIN = [(0, .05), (.05, .15), (.15, .3), (.3, .6), (.6, 1.0)]
def table(path, t0=0.0):
    x, sr, _ = load(path, t0, 1.2)
    on = next(i for i, v in enumerate(x) if abs(v) > 0.01); x = x[on:]
    out = []; h1s = []
    for a, b in WIN:
        s = x[int(a * sr):int(b * sr)]; N = len(s)
        w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
        sw = [s[i] * w[i] for i in range(N)]
        def lv(h):
            f = h * F0; return 20 * math.log10(abs(sum(sw[i] * cmath.exp(-2j * math.pi * f * i / sr) for i in range(N))) / (N / 4) + 1e-12)
        l1 = lv(1); h1s.append(l1)
        out.append([lv(h) - l1 for h in H])
    return out, h1s
ref, ref_h1 = table('ref/101decay.wav')
decay, kbd = sys.argv[1], sys.argv[2]
res = []
for c in sys.argv[3].split(','):
    for e in sys.argv[4].split(','):
        subprocess.run(['./host/jh_note', '/tmp/jh_fit.wav', 'note=36', 'gate=1.3', 'tail=0.1', 'saw=1', 'cutoff=' + c, 'env=' + e,
                        'reso=0', 'kbd=' + kbd, 'decay=' + decay, 'sustain=0', 'attack=0', 'release=0'], capture_output=True)
        t, h1 = table('/tmp/jh_fit.wav')
        err = math.sqrt(sum((t[i][j] - ref[i][j]) ** 2 for i in range(len(WIN)) for j in range(len(H))) / (len(WIN) * len(H)))
        res.append((err, c, e, t, h1))
res.sort(key=lambda r: r[0])
for err, c, e, t, h1 in res[:3]:
    print('cutoff %s env %s  rms error %.1f dB   h1 drop over 1 s: %.1f dB (reference %.1f)' % (c, e, err, h1[-1] - h1[0], ref_h1[-1] - ref_h1[0]))
err, c, e, t, h1 = res[0]
print('  window      ' + ''.join('%14s' % ('h%d ref/jek' % h) for h in H))
for i, (a, b) in enumerate(WIN):
    print('  %4.0f-%4.0f ms' % (a * 1000, b * 1000) + ''.join('   %6.1f/%6.1f' % (ref[i][j], t[i][j]) for j in range(len(H))))
