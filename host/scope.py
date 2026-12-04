"""Draw an oscilloscope-style PNG (black, cyan trace) from WAV segments.
usage: python3 scope.py out.png file.wav:start_s:freq_hz[:label] ...  (2 periods each)"""
import sys, wave, struct, subprocess, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from refload import load
W, PANE = 1700, 300
panes = sys.argv[2:]
H = PANE * len(panes)
img = bytearray([8, 8, 10] * W * H)
def put(x, y, c):
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3; img[i:i+3] = bytes(c)
def line(x0, y0, x1, y1, c):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for k in range(n + 1):
        x = round(x0 + (x1 - x0) * k / n); y = round(y0 + (y1 - y0) * k / n)
        for dy in (-1, 0, 1): put(x, y + dy, c)
for p, spec in enumerate(panes):
    f, t0, hz = spec.split(':')[:3]
    x, sr, _ = load(f, float(t0), 2.2 / float(hz) + 0.01); n = len(x)
    start = next(i for i in range(1, n - 10) if x[i-1] < 0 <= x[i])         # rising edge
    seg = x[start - 4: start - 4 + int(sr / float(hz) * 2)]
    top, mid = p * PANE, p * PANE + PANE // 2
    for xx in range(W): put(xx, mid, (70, 70, 70))
    for xx in range(W): put(xx, top, (200, 200, 200)); put(xx, top + PANE - 1, (200, 200, 200))
    peak = max(abs(v) for v in seg) or 1
    pts = [(int(i * (W - 1) / (len(seg) - 1)), int(mid - v / peak * (PANE * 0.44))) for i, v in enumerate(seg)]
    for a, b in zip(pts, pts[1:]): line(*a, *b, (64, 178, 230))
ppm = sys.argv[1] + '.ppm'
with open(ppm, 'wb') as o: o.write(b'P6\n%d %d\n255\n' % (W, H)); o.write(img)
subprocess.run(['sips', '-s', 'format', 'png', ppm, '--out', sys.argv[1]], capture_output=True); os.remove(ppm)
