"""Write an animated GIF from raw 240x240 RGB565 frames (host intro preview).
usage: python3 tools/rgb565_gif.py frames.rgb565 out.gif [delay_ms] [scale]"""
import sys, struct
src, out = sys.argv[1], sys.argv[2]
delay = int(sys.argv[3]) if len(sys.argv) > 3 else 40
scale = int(sys.argv[4]) if len(sys.argv) > 4 else 2
W = H = 240
data = open(src, 'rb').read()
fs = W * H * 2
frames = [struct.unpack('<%dH' % (W * H), data[i:i + fs]) for i in range(0, len(data) - fs + 1, fs)]
pal = {}
for f in frames:
    for p in set(f):
        if p not in pal: pal[p] = len(pal)
if len(pal) > 256: sys.exit('too many colours: %d' % len(pal))
cols = sorted(pal, key=pal.get) + [0] * (256 - len(pal))
def rgb(p): r, g, b = (p >> 11) & 31, (p >> 5) & 63, p & 31; return bytes((r * 255 // 31, g * 255 // 63, b * 255 // 31))
def lzw(indices, mcs=8):  # standard GIF LZW
    clear, eoi = 1 << mcs, (1 << mcs) + 1
    out = bytearray(); acc = 0; n = 0; size = mcs + 1
    def put(code):
        nonlocal acc, n
        acc |= code << n; n += size
        while n >= 8: out.append(acc & 255); acc >>= 8; n -= 8
    table = {bytes([i]): i for i in range(1 << mcs)}; nxt = eoi + 1
    put(clear)
    w = b''
    for v in indices:
        wc = w + bytes([v])
        if wc in table: w = wc; continue
        put(table[w])
        if nxt < 4096:
            table[wc] = nxt; nxt += 1
            if nxt > (1 << size) and size < 12: size += 1
        else:
            put(clear); table = {bytes([i]): i for i in range(1 << mcs)}; nxt = eoi + 1; size = mcs + 1
        w = bytes([v])
    if w: put(table[w])
    put(eoi)
    if n: out.append(acc & 255)
    return out
g = bytearray(b'GIF89a' + struct.pack('<HHBBB', W * scale, H * scale, 0xF7, 0, 0))
for c in cols: g += rgb(c)
g += b'\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00'
for k, f in enumerate(frames):
    d = delay if k < len(frames) - 1 else 1500
    g += b'\x21\xf9\x04\x00' + struct.pack('<H', d // 10) + b'\x00\x00'
    g += b'\x2c' + struct.pack('<HHHHB', 0, 0, W * scale, H * scale, 0)
    idx = bytearray()
    for y in range(H * scale):
        row = f[(y // scale) * W:(y // scale) * W + W]
        for p in row: idx += bytes([pal[p]]) * scale
    g += b'\x08'
    data_ = lzw(idx)
    for i in range(0, len(data_), 255): g += bytes([min(255, len(data_) - i)]) + data_[i:i + 255]
    g += b'\x00'
g += b'\x3b'
open(out, 'wb').write(g)
print('%s: %d frames, %d colours, %.1f MB' % (out, len(frames), len(pal), len(g) / 1e6))
