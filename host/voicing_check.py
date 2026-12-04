"""Measure Jekyll's raw-oscillator voicing at one note against the reference traces.
usage: python3 voicing_check.py <note: C2|C3|C4>"""
import wave, struct, sys
T0 = {'C2': 0.5, 'C3': 2.3, 'C4': 4.1}[sys.argv[1] if len(sys.argv) > 1 else 'C2']
def load(f, n=6000):
    w = wave.open('out/raw/%s.wav' % f); w.setpos(int(T0 * 44100))
    d = struct.unpack('<%dh' % (n * 2), w.readframes(n)); return [d[2 * i] / 32768 for i in range(n)]
def sag(f):
    x = load(f)
    up = [i for i in range(1, len(x)) if x[i-1] < 0 <= x[i]][0]
    dn = [i for i in range(up + 1, len(x)) if x[i-1] >= 0 > x[i]][0]
    amp = (x[up + 20] - x[dn + 20]) / 2
    return 100 * (x[up + 20] - x[dn - 5]) / amp
def bow(f):
    x = load(f); r = []
    for i in range(1, len(x)):
        if x[i-1] - x[i] > 0.2 and (not r or i - r[-1] > 20): r.append(i)
    a, b = r[0], r[1]; L = b - a; q = lambda k: x[a + int(k * L)]
    return 100 * ((q(0.5) - q(0.1)) / (q(0.9) - q(0.5)) - 1)
print('  %s  saw bow %+5.1f %% (ref ~12)   square sag %5.1f %% (ref ~9)   sub -1 oct sag %5.1f %% (ref ~18)' % (
    sys.argv[1] if len(sys.argv) > 1 else 'C2', bow('jekyll_01_saw'), sag('jekyll_02_square_50'), sag('jekyll_05_sub_minus1oct_square')))
