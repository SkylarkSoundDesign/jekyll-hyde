"""Energy per octave band (dB re total) of a held note segment.
usage: python3 -I bands.py file.wav start_s dur_s"""
import sys, math, cmath; sys.path.insert(0, 'host')
from refload import load
x, sr, _ = load(sys.argv[1], float(sys.argv[2]), float(sys.argv[3]))
N = 8192; x = x[:N * (len(x) // N)]
def fft(a):
    n = len(a)
    if n == 1: return a
    e, o = fft(a[0::2]), fft(a[1::2]); t = [cmath.exp(-2j * math.pi * k / n) * o[k] for k in range(n // 2)]
    return [e[k] + t[k] for k in range(n // 2)] + [e[k] - t[k] for k in range(n // 2)]
P = [0.0] * (N // 2); w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
for s in range(0, len(x) - N + 1, N):
    X = fft([x[s + i] * w[i] for i in range(N)])
    for k in range(N // 2): P[k] += abs(X[k]) ** 2
tot = sum(P); edges = [62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
out = []
for lo, hi in zip(edges, edges[1:]):
    e = sum(P[k] for k in range(N // 2) if lo <= k * sr / N < hi); out.append('%d-%dHz %6.1f' % (lo, hi, 10 * math.log10(e / tot + 1e-15)))
print('  '.join(out))
