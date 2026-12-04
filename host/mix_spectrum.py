"""Component levels at multiples of the sub frequency for a held saw+square+sub
note. usage: python3 -I mix_spectrum.py file.wav sub_hz [start_s dur_s]"""
import sys, math, cmath; sys.path.insert(0, 'host')
from refload import load
path, fs = sys.argv[1], float(sys.argv[2])
t0 = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0; d = float(sys.argv[4]) if len(sys.argv) > 4 else 0.5
x, sr, _ = load(path, t0, d); N = len(x)
w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]; xw = [x[i] * w[i] for i in range(N)]
def lv(f): return 20 * math.log10(abs(sum(xw[i] * cmath.exp(-2j * math.pi * f * i / sr) for i in range(N))) / (N / 4) + 1e-12)
K = list(range(1, 17)) + [20, 24, 32, 40, 48, 64, 80]
L = {k: lv(k * fs) for k in K}
print(' '.join('k%d %.1f' % (k, L[k]) for k in K))
