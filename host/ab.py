"""A/B file: reference note, 0.5 s silence, Jekyll note (level-matched on the first 100 ms peak).
usage: python3 -I ab.py ref.wav jekyll.wav out.wav seconds"""
import sys, struct; sys.path.insert(0, 'host')
from refload import load
r, _, _ = load(sys.argv[1], 0, float(sys.argv[4])); j, _, _ = load(sys.argv[2], 0, float(sys.argv[4]))
g = max(abs(v) for v in r[:4410]) / max(abs(v) for v in j[:4410])
seq = r + [0.0] * 22050 + [v * g for v in j]
with open(sys.argv[3], 'wb') as f:
    n = len(seq)
    f.write(b'RIFF' + struct.pack('<I', 36 + n * 4) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, 44100, 44100 * 4, 4, 16) + b'data' + struct.pack('<I', n * 4))
    f.write(b''.join(struct.pack('<hh', int(max(-1, min(1, v)) * 32767), int(max(-1, min(1, v)) * 32767)) for v in seq))
