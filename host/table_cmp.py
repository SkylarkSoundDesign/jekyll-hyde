"""Harmonic table (relative to h1) per time window: reference vs Jekyll renders.
usage: python3 -I table_cmp.py ref.wav note cutoff env kbd decay [decay2 ...]"""
import sys, math, cmath, subprocess
sys.path.insert(0, 'host')
from refload import load
ref, note = sys.argv[1], int(sys.argv[2]); cut, env, kbd = sys.argv[3:6]
F0 = 440 * 2 ** ((note - 69) / 12); H = [2, 4, 8, 15]
WIN = [(0, .05), (.05, .15), (.15, .3), (.3, .45)]
def table(path):
    x, sr, _ = load(path, 0, 1.0); on = next(i for i, v in enumerate(x) if abs(v) > 0.01); x = x[on:]
    rows = []
    for a, b in WIN:
        s = x[int(a * sr):int(b * sr)]; N = len(s); w = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]
        sw = [s[i] * w[i] for i in range(N)]
        lv = lambda h: 20 * math.log10(abs(sum(sw[i] * cmath.exp(-2j * math.pi * h * F0 * i / sr) for i in range(N))) / (N / 4) + 1e-12)
        l1 = lv(1); rows.append([l1] + [lv(h) - l1 for h in H])
    return rows
R = table(ref)
print('window      h1(dBFS)   ' + '   '.join('h%d' % h for h in H))
for (a, b), r in zip(WIN, R): print('  REF %3.0f-%3.0f ms %6.1f  ' % (a * 1000, b * 1000, r[0]) + ' '.join('%6.1f' % v for v in r[1:]))
for d in sys.argv[6:]:
    subprocess.run(['./host/jh_note', '/tmp/jh_t.wav', 'note=%d' % note, 'gate=1.5', 'tail=0', 'saw=1', 'cutoff=' + cut, 'env=' + env,
                    'reso=0', 'kbd=' + kbd, 'decay=' + d, 'sustain=0', 'attack=0', 'release=0'], capture_output=True)
    J = table('/tmp/jh_t.wav'); off = R[0][0] - J[0][0]
    for (a, b), r in zip(WIN, J): print('  D%s %3.0f-%3.0f ms %6.1f  ' % (d, a * 1000, b * 1000, r[0] + off) + ' '.join('%6.1f' % v for v in r[1:]))
