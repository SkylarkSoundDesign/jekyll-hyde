"""Load a 16/24-bit PCM WAV (left channel) quickly without numpy."""
import struct
from array import array
def load(path, start_s=0.0, dur_s=None):
    f = open(path, 'rb'); head = f.read(4096); pos = 12; ch = sr = bits = None; data_at = size = None
    while pos < len(head) - 8:
        cid = head[pos:pos + 4]; sz = struct.unpack('<I', head[pos + 4:pos + 8])[0]
        if cid == b'fmt ': _, ch, sr, _, _, bits = struct.unpack('<HHIIHH', head[pos + 8:pos + 24])
        if cid == b'data': data_at, size = pos + 8, sz; break
        pos += 8 + sz + (sz & 1)
    bps = bits // 8; frame = bps * ch
    n_total = size // frame
    a = int(start_s * sr); n = n_total - a if dur_s is None else min(int(dur_s * sr), n_total - a)
    f.seek(data_at + a * frame); raw = f.read(n * frame)
    if bits == 16:
        hi, lo = raw[1::frame], raw[0::frame]
    else:                                   # 24-bit: keep the top 16 bits
        hi, lo = raw[2::frame], raw[1::frame]
    b = bytearray(2 * len(hi)); b[0::2] = lo; b[1::2] = hi
    x = array('h'); x.frombytes(bytes(b))
    return [v / 32768.0 for v in x], sr, n_total / sr
