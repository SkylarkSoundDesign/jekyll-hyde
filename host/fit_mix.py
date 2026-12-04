"""Joint fit of Jekyll's mixer constants against two references (saw+square+
sub, square+sub; sliders at max, held C4). Levels are compared relative to
each file's k2 (main fundamental); components below -50 dB re k2 are skipped."""
import sys, math, cmath, subprocess, itertools
sys.path.insert(0, 'host')
from refload import load
FS = 130.81; K = list(range(1, 17)) + [20, 24, 32, 40, 48, 64, 80]
def comps(path):
    x, sr, _ = load(path, 1.0, 0.4); N = len(x)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]; xw = [x[i] * w[i] for i in range(N)]
    mag = lambda f: abs(sum(xw[i] * cmath.exp(-2j * math.pi * f * i / sr) for i in range(0, N, 2)))
    # the recordings are not exactly at 261.63 Hz: find the real sub frequency
    # from the 2nd component (+-1.5 %, 0.01 Hz steps) before reading harmonics
    fs = max((FS * (1 + d / 10000.0) for d in range(-150, 151, 2)), key=lambda f: mag(2 * f))
    L = {k: 20 * math.log10(abs(sum(xw[i] * cmath.exp(-2j * math.pi * k * fs * i / sr) for i in range(N))) / (N / 4) + 1e-12) for k in K}
    return {k: L[k] - L[2] for k in K}
REFS = [('ref/101osc_max.wav', ['saw=1', 'pulse=1']), ('ref/101osc_square_sub.wav', ['saw=0', 'pulse=1']), ('ref/101osc_saw_sub.wav', ['saw=1', 'pulse=0'])]
R = [comps(f) for f, _ in REFS]
def err(c, mp, ms, mi, show=False):
    e = []; rows = []
    for (f, saw), r in zip(REFS, R):
        subprocess.run(['./host/jh_note', '/tmp/jm.wav', 'note=60', 'gate=1.6', 'tail=0'] + saw + ['sub=1', 'sub_mode=0', 'pw=0',
                        'cutoff=%g' % c, 'env=0', 'reso=0', 'kbd=0.47', 'attack=0', 'decay=0.5', 'sustain=1', 'release=0',
                        'mix_pulse=%g' % mp, 'mix_sub=%g' % ms, 'mix_in=%g' % mi], capture_output=True)
        j = comps('/tmp/jm.wav')
        for k in K:
            if r[k] > -60: e.append(j[k] - r[k])
        rows.append((f, r, j))
    rms = math.sqrt(sum(v * v for v in e) / len(e))
    if show:
        for f, r, j in rows:
            print('  ' + f.split('/')[-1])
            print('    ref ' + ' '.join('%5.1f' % r[k] for k in K))
            print('    jek ' + ' '.join('%5.1f' % j[k] for k in K))
    return rms
grid = [float(v) for v in sys.argv[1].split(',')], [float(v) for v in sys.argv[2].split(',')], [float(v) for v in sys.argv[3].split(',')], [float(v) for v in sys.argv[4].split(',')]
res = sorted((err(*p), p) for p in itertools.product(*grid))
for e, p in res[:5]: print('cutoff %.2f pulse %.2f sub %.2f in %.2f  -> rms %.2f dB' % (*p, e))
print('k:     ' + ' '.join('%5d' % k for k in K)); err(*res[0][1], show=True)
