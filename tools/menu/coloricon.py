"""Read/write AmigaOS ColorIcon (GlowIcon) data: the FORM ICON chunk (FACE + IMAG) appended to a .info file.

IMAG: transparent(1) numcolors-1(1) flags(1) imgcomp(1) palcomp(1) depth(1) imgsize-1(2) palsize-1(2) then data.
Compression 1 = bit-packed ByteRun1 over `depth`-bit values (palette uses 8 bits).
"""
import struct


class Bits:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def get(self, n):
        v = 0
        for _ in range(n):
            byte = self.data[self.pos >> 3] if (self.pos >> 3) < len(self.data) else 0
            v = (v << 1) | ((byte >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v


def rle_decode(data, depth, count):
    b, out = Bits(data), []
    while len(out) < count:
        c = b.get(8)
        if c < 128:
            out += [b.get(depth) for _ in range(c + 1)]
        elif c > 128:
            v = b.get(depth)
            out += [v] * (257 - c)
    return out[:count]


class BitWriter:
    def __init__(self):
        self.bits = []

    def put(self, v, n):
        self.bits += [(v >> (n - 1 - i)) & 1 for i in range(n)]

    def bytes(self):
        bits = self.bits + [0] * (-len(self.bits) % 8)
        return bytes(int(''.join(map(str, bits[i:i + 8])), 2) for i in range(0, len(bits), 8))


def rle_encode(values, depth):
    w, i, n = BitWriter(), 0, len(values)
    while i < n:
        j = i
        while j + 1 < n and values[j + 1] == values[i] and j - i < 127:
            j += 1
        if j - i >= 1:
            w.put(257 - (j - i + 1), 8)
            w.put(values[i], depth)
            i = j + 1
            continue
        j = i
        while j + 1 < n and j - i < 127 and not (j + 2 < n and values[j + 1] == values[j + 2]):
            j += 1
        w.put(j - i, 8)
        for k in range(i, j + 1):
            w.put(values[k], depth)
        i = j + 1
    return w.bytes()


def read(path):
    """Returns (prefix_bytes, width, height, [(pixels, palette_rgb_list, transparent_index)])."""
    b = open(path, 'rb').read()
    at = b.index(b'FORM')
    prefix, form = b[:at], b[at:]
    pos = 12
    w = h = 0
    images = []
    while pos < len(form):
        tag, size = form[pos:pos + 4], struct.unpack('>I', form[pos + 4:pos + 8])[0]
        body = form[pos + 8:pos + 8 + size]
        if tag == b'FACE':
            w, h = body[0] + 1, body[1] + 1
        elif tag == b'IMAG':
            trans, ncol, flags, ic, pc, depth, isz, psz = struct.unpack('>BBBBBBHH', body[:10])
            ncol += 1
            data = body[10:]
            idata, pdata = data[:isz + 1], data[isz + 1:isz + 1 + psz + 1]
            px = rle_decode(idata, depth, w * h) if ic else list(idata[:w * h])
            pal = []
            if flags & 2:
                raw = rle_decode(pdata, 8, ncol * 3) if pc else list(pdata[:ncol * 3])
                pal = [tuple(raw[k:k + 3]) for k in range(0, ncol * 3, 3)]
            images.append((px, pal, trans if flags & 1 else None, depth))
        pos += 8 + size + (size & 1)
    return prefix, w, h, images, form


def chunk(tag, data):
    return tag + struct.pack('>I', len(data)) + data + (b'\0' if len(data) & 1 else b'')


def write(path, prefix, face_body, w, h, images):
    """images: list of (pixels, palette, transparent_index). Palette <= 256 entries."""
    parts = [chunk(b'FACE', face_body)]
    for px, pal, trans in images:
        ncol = len(pal)
        depth = max(1, (ncol - 1).bit_length())
        idata = rle_encode(px, depth)
        pdata = rle_encode([c for rgb in pal for c in rgb], 8)
        flags = 2 | (1 if trans is not None else 0)
        head = struct.pack('>BBBBBBHH', trans or 0, ncol - 1, flags, 1, 1, depth, len(idata) - 1, len(pdata) - 1)
        parts.append(chunk(b'IMAG', head + idata + pdata))
    form = b'ICON' + b''.join(parts)
    open(path, 'wb').write(prefix + b'FORM' + struct.pack('>I', len(form)) + form)
