"""Spectrum of a WAV in the style of a 'Spectrum Curve' analyser (log
frequency 20 Hz - 20 kHz, dB), plus harmonic levels relative to the
fundamental. Two curves: energy average over the sounding part (cyan) and
peak hold (grey).

usage: python3 spectrum.py file.wav f0_hz out.png [title]
"""
import sys, wave, struct, math, cmath, subprocess, os

def fft(a):
    n = len(a)
    if n == 1: return a
    e, o = fft(a[0::2]), fft(a[1::2])
    t = [cmath.exp(-2j * math.pi * k / n) * o[k] for k in range(n // 2)]
    return [e[k] + t[k] for k in range(n // 2)] + [e[k] - t[k] for k in range(n // 2)]

path, f0, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from refload import load
x, sr, _ = load(path); n = len(x)
N = 8192; hop = 2048
win = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
avg = [0.0] * (N // 2); hold = [0.0] * (N // 2); frames = 0
for s in range(0, n - N, hop):
    seg = x[s:s + N]
    if max(abs(v) for v in seg) < 1e-3: continue
    X = fft([seg[i] * win[i] for i in range(N)])
    for k in range(N // 2):
        m = abs(X[k]) / (N / 4); avg[k] += m * m; hold[k] = max(hold[k], m)
    frames += 1
avg = [math.sqrt(v / max(frames, 1)) for v in avg]
db = lambda v: 20 * math.log10(v + 1e-9)
def level(spec, f):
    k = int(round(f * N / sr)); return db(max(spec[max(k - 2, 1):k + 3]))
H = [1, 2, 3, 4, 5, 6, 7, 8, 15, 31, 46, 76]
ref_a = level(avg, f0); ref_h = level(hold, f0)
print('  harmonic  freq     average  peak-hold   (dB relative to the fundamental)')
for h in H:
    print('  %4d  %7.0f Hz  %7.1f  %7.1f' % (h, h * f0, level(avg, h * f0) - ref_a, level(hold, h * f0) - ref_h))

# ---- draw ----
W, Hh = 1660, 300
img = bytearray([6, 6, 8] * W * Hh)
def put(px, py, c):
    if 0 <= px < W and 0 <= py < Hh:
        i = (py * W + px) * 3; img[i:i + 3] = bytes(c)
def fx(f): return int((math.log10(f) - math.log10(20)) / 3 * (W - 1))
def fy(v): return int(40 - v * 2.13)          # 0 dB at y = 40, 2.13 px / dB like the reference
for g in [50, 100, 200, 500, 1000, 2000, 5000, 10000]:
    for yy in range(Hh): put(fx(g), yy, (45, 45, 50))
for lvl in range(0, -121, -20):
    for xx in range(W): put(xx, fy(lvl), (32, 32, 36))
def curve(spec, c):
    prev = None
    for k in range(2, N // 2):
        f = k * sr / N
        if f < 20 or f > 20000: continue
        p = (fx(f), fy(db(spec[k])))
        if prev:
            steps = max(abs(p[0] - prev[0]), abs(p[1] - prev[1]), 1)
            for t in range(steps + 1):
                put(round(prev[0] + (p[0] - prev[0]) * t / steps), round(prev[1] + (p[1] - prev[1]) * t / steps), c)
        prev = p
curve(hold, (110, 110, 120)); curve(avg, (64, 178, 230))
ppm = out + '.ppm'
with open(ppm, 'wb') as o: o.write(b'P6\n%d %d\n255\n' % (W, Hh)); o.write(img)
subprocess.run(['sips', '-s', 'format', 'png', ppm, '--out', out], capture_output=True); os.remove(ppm)
