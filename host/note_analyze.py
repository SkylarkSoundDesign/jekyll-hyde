"""Analyse one note: pitch, amplitude envelope, and harmonic levels over time
(shows the filter sweep). usage: python3 -I note_analyze.py file.wav start_s dur_s"""
import sys, math, cmath
sys.path.insert(0, 'host')
from refload import load
path, t0, dur = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
x, sr, _ = load(path, t0, dur)
# onset: first sample above -40 dBFS
on = next(i for i, v in enumerate(x) if abs(v) > 0.01)
x = x[on:]
# pitch from autocorrelation over 30-200 ms
seg = x[int(0.03 * sr):int(0.2 * sr)]
best, lag = 0, 0
for L in range(int(sr / 400), int(sr / 25)):
    c = sum(seg[i] * seg[i + L] for i in range(0, len(seg) - L, 2))
    if c > best: best, lag = c, L
f0 = sr / lag
# refine f0 with parabolic peak? good enough for harmonic picking (bins use +-2 tolerance)
blk = int(0.005 * sr)
env = [max(abs(v) for v in x[i:i + blk]) for i in range(0, len(x) - blk, blk)]
pk = max(env); ip = env.index(pk)
def t_below(level_db):
    th = pk * 10 ** (level_db / 20)
    for i in range(ip, len(env)):
        if env[i] < th: return (i - ip) * 5
    return None
print('pitch %.1f Hz (note %.1f)' % (f0, 69 + 12 * math.log2(f0 / 440)))
print('peak %.1f dBFS at %d ms after onset; decay from peak: -6 dB %s ms, -20 dB %s ms, -40 dB %s ms, -60 dB %s ms' % (
    20 * math.log10(pk), ip * 5, t_below(-6), t_below(-20), t_below(-40), t_below(-60)))
def harm(seg, h, f0):
    N = len(seg); w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
    best = 0
    for df in (-0.01, 0, 0.01):
        f = h * f0 * (1 + df)
        s = sum(seg[i] * w[i] * cmath.exp(-2j * math.pi * f * i / sr) for i in range(0, N))
        best = max(best, abs(s) / (N / 4))
    return 20 * math.log10(best + 1e-12)
H = [1, 2, 4, 8, 15, 31, 46, 76]
print('harmonic levels relative to h1 in time windows (filter sweep):')
print('  window        ' + ''.join('%7s' % ('h%d' % h) for h in H))
for a, b in [(0.000, 0.050), (0.050, 0.150), (0.150, 0.300), (0.300, 0.600), (0.600, 1.000)]:
    s = x[int(a * sr):int(b * sr)]
    if len(s) < 512: continue
    l = [harm(s, h, f0) for h in H]
    print('  %4.0f-%4.0f ms  ' % (a * 1000, b * 1000) + ''.join('%7.1f' % (v - l[0]) for v in l) + '   (h1 %.1f dBFS)' % l[0])
