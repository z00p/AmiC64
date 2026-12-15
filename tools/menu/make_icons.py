"""AmiC64's Workbench icons (15 Dec 2026): our own drawings, OS 3.5 colour icons with a 4-colour fallback.

  AmiC64.info   tool: the C64 breadbin (AmiC64-set.info: the whole set - monitor, datasette, joystick)
  AGA.info      preset (PREFS=PROGDIR:AGA, AGA): a C64 floppy labelled AGA, blue
  RTG.info      preset (PREFS=PROGDIR:RTG, RTG): the same labelled RTG, green
  Disk.info     game disk: the floppy labelled C64 (default tool /AmiC64), for games in Games/
  Cart.info     game cartridge (default tool /AmiC64), for .crt games in Carts/

python -I tools/menu/make_icons.py preview <png>
python -I tools/menu/make_icons.py write <outdir>     (also writes the AGA and RTG prefs files)

The DiskObject headers come from Arnold 2.2's icons (templates/): only their structure is used,
the images and strings are new. coloricon.py is a copy of z00p's icon tool (a1200-sd/icons).
"""
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coloricon as ci  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
WB4 = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187)]
STACK = 500000

PAL = [
    (0, 0, 0),          # 0 transparent
    (28, 28, 30),       # 1 outline / sleeve black
    (60, 60, 66),       # 2 sleeve highlight
    (245, 245, 240),    # 3 label white
    (150, 150, 150),    # 4 hub grey
    (40, 70, 160),      # 5 AGA blue
    (40, 150, 60),      # 6 RTG green
    (186, 168, 136),    # 7 breadbin beige (top)
    (150, 132, 104),    # 8 breadbin front
    (92, 72, 56),       # 9 keys brown
    (214, 44, 44),      # 10 red
    (232, 132, 32),     # 11 orange
    (240, 212, 48),     # 12 yellow
    (64, 172, 72),      # 13 green
    (40, 110, 210),     # 14 blue
    (235, 225, 205),    # 15 key tops light
]

GLYPH5 = {
    'A': ['.###.', '#...#', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
    'G': ['.###.', '#...#', '#....', '#.###', '#...#', '#...#', '#...#', '.###.'],
    'R': ['####.', '#...#', '#...#', '####.', '#.#..', '#..#.', '#...#', '#...#'],
    'T': ['#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..'],
    'C': ['.###.', '#...#', '#....', '#....', '#....', '#....', '#...#', '.###.'],
    '6': ['.###.', '#....', '#....', '####.', '#...#', '#...#', '#...#', '.###.'],
    '4': ['...#.', '..##.', '.#.#.', '#..#.', '#####', '...#.', '...#.', '...#.'],
}


class Canvas:
    def __init__(self, w, h):
        self.w, self.h, self.px = w, h, [0] * (w * h)

    def put(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y * self.w + x] = c

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.put(x, y, c)

    def text(self, x, y, s, c):
        for ch in s:
            for ry, row in enumerate(GLYPH5[ch]):
                for rx, b in enumerate(row):
                    if b == '#':
                        self.put(x + rx, y + ry, c)
            x += 6


def floppy(label, col):
    """a 5.25-inch floppy: black sleeve, white label with the text, hub, read slot, notch"""
    c = Canvas(46, 46)
    x0, y0, x1, y1 = 3, 2, 42, 43
    c.rect(x0, y0, x1, y1, 1)
    c.rect(x0 + 1, y0 + 1, x1 - 1, y0 + 1, 2)        # top highlight
    c.rect(x0 + 1, y0 + 1, x0 + 1, y1 - 1, 2)        # left highlight
    c.rect(x1, 9, x1, 12, 0)                          # write-protect notch
    c.rect(x1 - 1, 9, x1 - 1, 12, 0)
    c.rect(x0 + 4, y0 + 3, x1 - 4, y0 + 14, 3)       # label
    c.rect(x0 + 4, y0 + 3, x1 - 4, y0 + 4, col)      # coloured band on it
    tw = len(label) * 6 - 1
    c.text((46 - tw) // 2, y0 + 6, label, col if col != 3 else 1)
    for y in range(-4, 5):                            # hub ring
        for x in range(-4, 5):
            d = x * x + y * y
            if d <= 20:
                c.put(23 + x, 28 + y, 4 if d >= 6 else 1)
    c.rect(21, 36, 25, 41, 4)                         # read slot
    c.rect(22, 37, 24, 40, 1)
    return c


# C64 colours (the usual VICE "Pepto" palette, rounded) and the casing beiges, from pen 16 on
SYS = [
    (40, 36, 32),       # 16 outline
    (222, 212, 184),    # 17 beige light
    (196, 184, 152),    # 18 beige
    (158, 146, 116),    # 19 beige shade
    (86, 70, 56),       # 20 key brown
    (128, 110, 92),     # 21 key top
    (66, 66, 70),       # 22 dark grey
    (24, 24, 26),       # 23 black
    (136, 57, 50),      # 24 C64 red
    (103, 182, 189),    # 25 C64 cyan
    (139, 63, 150),     # 26 C64 purple
    (85, 160, 73),      # 27 C64 green
    (64, 49, 141),      # 28 C64 blue
    (191, 206, 114),    # 29 C64 yellow
    (139, 84, 41),      # 30 C64 orange
    (184, 105, 98),     # 31 C64 light red
    (154, 210, 132),    # 32 C64 light green
    (112, 100, 214),    # 33 C64 light blue
    (210, 40, 40),      # 34 bright red (joystick)
    (250, 120, 110),    # 35 red highlight
    (150, 150, 152),    # 36 grey
]
PAL += SYS
O, BL, BE, BS, KB, KT, DG, BK = 16, 17, 18, 19, 20, 21, 22, 23
STRIPES = [33, 29, 31, 25, 32, 26, 30, 33, 34, 29, 25, 27]   # bright bands, two lines each


def box(c, x0, y0, x1, y1, fill, light=None, shade=None, outline=O):
    c.rect(x0, y0, x1, y1, outline)
    c.rect(x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill)
    if light is not None:
        c.rect(x0 + 1, y0 + 1, x1 - 1, y0 + 1, light)
        c.rect(x0 + 1, y0 + 1, x0 + 1, y1 - 1, light)
    if shade is not None:
        c.rect(x0 + 2, y1 - 1, x1 - 1, y1 - 1, shade)
        c.rect(x1 - 1, y0 + 2, x1 - 1, y1 - 1, shade)


def system():
    """the whole set, our own drawing: monitor with loading stripes, breadbin, datasette, joystick"""
    c = Canvas(88, 66)
    # monitor: casing 42 x 37, screen with the tape-loading border stripes
    mx0, my0, mx1, my1 = 23, 0, 64, 34
    box(c, mx0, my0, mx1, my1, BE, BL, BS)
    c.rect(mx0 + 1, my0 + 1, mx1 - 1, my0 + 2, BL)          # lighter top
    c.rect(mx0 + 4, my0 + 4, mx1 - 4, my1 - 8, DG)          # bezel
    c.rect(mx0 + 5, my0 + 5, mx1 - 5, my1 - 9, BK)
    sx0, sy0, sx1, sy1 = mx0 + 7, my0 + 6, mx1 - 7, my1 - 10
    for y in range(sy0, sy1 + 1):
        c.rect(sx0, y, sx1, y, STRIPES[(y // 2) % len(STRIPES)])
    c.rect(mx0 + 3, my1 - 6, mx1 - 3, my1 - 6, BS)          # panel line under the screen
    for i, pen in enumerate((24, 30, 29, 27, 28)):          # badge
        c.put(mx0 + 18 + i, my1 - 4, pen)
    c.rect(mx1 - 9, my1 - 4, mx1 - 8, my1 - 3, DG)          # knobs
    c.rect(mx1 - 6, my1 - 4, mx1 - 5, my1 - 3, DG)
    c.rect(mx0 + 3, my1 + 1, mx1 - 3, my1 + 2, BS)          # foot
    c.rect(mx0 + 3, my1 + 2, mx1 - 3, my1 + 2, O)
    # breadbin: 46 wide, top with keys, front face
    bx0, by0, bx1, by1 = 21, 40, 66, 63
    box(c, bx0, by0, bx1, by1, BE, BL, BS)
    c.rect(bx0 + 1, by1 - 4, bx1 - 1, by1 - 1, BS)          # front face
    c.rect(bx0 + 1, by1 - 5, bx1 - 1, by1 - 5, O)
    for i, pen in enumerate((24, 30, 29, 27, 28)):          # rainbow badge, top left
        c.rect(bx0 + 4 + i, by0 + 2, bx0 + 4 + i, by0 + 3, pen)
    c.put(bx1 - 5, by0 + 3, 34)                             # power light
    for r in range(4):                                      # key rows
        y = by0 + 6 + r * 3
        x = bx0 + 3 + (r + 1) // 2
        while x + 2 < bx1 - 9:
            c.rect(x, y, x + 1, y + 1, KB)
            c.put(x, y, KT)
            x += 3
    c.rect(bx0 + 12, by0 + 18, bx0 + 30, by0 + 18, KB)       # space bar
    for i in range(4):                                      # function keys
        c.rect(bx1 - 6, by0 + 6 + i * 3, bx1 - 4, by0 + 7 + i * 3, 36)
    # datasette
    dx0, dy0, dx1, dy1 = 1, 44, 19, 63
    box(c, dx0, dy0, dx1, dy1, BE, BL, BS)
    c.rect(dx0 + 2, dy0 + 2, dx1 - 2, dy0 + 10, DG)         # lid
    c.rect(dx0 + 3, dy0 + 3, dx1 - 3, dy0 + 9, 36)          # cassette window
    c.rect(dx0 + 5, dy0 + 5, dx1 - 5, dy0 + 7, BK)          # tape between the reels
    c.rect(dx0 + 5, dy0 + 6, dx0 + 6, dy0 + 6, 36)
    c.rect(dx1 - 6, dy0 + 6, dx1 - 5, dy0 + 6, 36)
    c.rect(dx0 + 2, dy0 + 13, dx1 - 2, dy0 + 16, BK)        # key row
    for i in range(6):
        c.rect(dx0 + 3 + i * 2 + (i // 3), dy0 + 13, dx0 + 3 + i * 2 + (i // 3), dy0 + 15, 36)
    c.put(dx1 - 3, dy0 + 12, 34)
    # joystick: black base, red fire button, stick with a red top
    jx0, jy0, jx1, jy1 = 72, 52, 86, 63
    box(c, jx0, jy0, jx1, jy1, DG, 36, None)
    c.rect(jx0 + 1, jy1 - 4, jx1 - 1, jy1 - 1, BK)          # front of the base
    c.rect(jx0 + 1, jy1 - 4, jx1 - 1, jy1 - 4, O)
    c.rect(jx0 + 6, jy0 + 2, jx0 + 9, jy0 + 3, BK)          # boot round the stick
    c.rect(jx0 + 2, jy0 - 2, jx0 + 4, jy0, 34)              # fire button
    c.rect(jx0 + 2, jy0 - 2, jx0 + 4, jy0 - 2, 35)
    c.rect(jx0 + 7, jy0 - 9, jx0 + 8, jy0, BK)              # shaft
    c.rect(jx0 + 5, jy0 - 15, jx0 + 10, jy0 - 9, 34)        # knob
    c.rect(jx0 + 6, jy0 - 16, jx0 + 9, jy0 - 16, 34)
    c.rect(jx0 + 6, jy0 - 15, jx0 + 7, jy0 - 13, 35)
    for x, y in ((jx0 + 5, jy0 - 15), (jx0 + 10, jy0 - 15), (jx0 + 5, jy0 - 9), (jx0 + 10, jy0 - 9)):
        c.put(x, y, 0)
    return c


def computer():
    """just the breadbin, larger: beige wedge, dark keys with lighter tops, grey function keys,
    the rainbow badge and power light along the top strip, front lip (our own drawing)"""
    c = Canvas(72, 40)
    x0, x1, y0, y1 = 1, 70, 2, 37
    for y in range(y0, y1 + 1):                            # wedge: the back is narrower
        ins = max(0, 3 - (y - y0) // 3)
        c.rect(x0 + ins, y, x1 - ins, y, O)
        if y0 < y < y1:
            c.rect(x0 + ins + 1, y, x1 - ins - 1, y, BE)
    c.rect(x0 + 4, y0 + 1, x1 - 4, y0 + 1, BL)             # back highlight
    c.rect(x0 + 3, y0 + 2, x1 - 3, y0 + 5, BL)             # top strip
    c.rect(x0 + 3, y0 + 6, x1 - 3, y0 + 6, BS)
    for i, pen in enumerate((24, 30, 29, 27, 28)):         # badge
        c.rect(x0 + 6 + i * 2, y0 + 3, x0 + 7 + i * 2, y0 + 4, pen)
    c.rect(x0 + 17, y0 + 3, x0 + 26, y0 + 4, 36)           # name plate
    c.rect(x1 - 9, y0 + 3, x1 - 8, y0 + 4, 34)             # power light
    # keyboard: keys 3 x 3 on a 4-pixel grid, the casing shade between them
    kx0, ky0, kx1 = x0 + 5, y0 + 9, x1 - 12
    c.rect(kx0 - 1, ky0 - 1, kx1 + 1, ky0 + 19, BS)
    for r in range(4):
        y = ky0 + r * 4
        x = kx0 + (0, 2, 3, 1)[r]
        while x + 2 <= kx1:
            c.rect(x, y, x + 2, y + 2, KB)
            c.rect(x, y, x + 2, y, KT)
            x += 4
    c.rect(kx0 + 12, ky0 + 16, kx1 - 16, ky0 + 18, KB)     # space bar
    c.rect(kx0 + 12, ky0 + 16, kx1 - 16, ky0 + 16, KT)
    for i in range(4):                                     # function keys, grey
        y = ky0 + i * 5
        c.rect(x1 - 9, y - 1, x1 - 4, y + 3, BS)
        c.rect(x1 - 8, y, x1 - 5, y + 2, 36)
        c.rect(x1 - 8, y, x1 - 5, y, BL)
    c.rect(x0 + 1, y1 - 5, x1 - 1, y1 - 1, BS)             # front lip
    c.rect(x0 + 1, y1 - 6, x1 - 1, y1 - 6, BE)
    c.rect(x0 + 1, y1 - 1, x1 - 1, y1 - 1, 20)
    return c


def cartridge():
    """a C64 cartridge: dark grey case, a label with the rainbow stripes, gold edge contacts (our own drawing)"""
    c = Canvas(46, 46)
    x0, y0, x1, y1 = 5, 2, 40, 36
    box(c, x0, y0, x1, y1, DG, 36, BK)
    c.rect(x0 + 1, y0 + 1, x1 - 1, y0 + 3, 36)              # ridged top
    for x in range(x0 + 3, x1 - 2, 3):
        c.put(x, y0 + 2, DG)
    c.rect(x0 + 4, y0 + 7, x1 - 4, y1 - 5, 3)               # label
    c.rect(x0 + 4, y0 + 7, x1 - 4, y0 + 7, 1)
    for i, pen in enumerate((24, 30, 29, 27, 28)):          # stripes on the label
        c.rect(x0 + 7, y0 + 10 + i * 2, x1 - 7, y0 + 10 + i * 2, pen)
    c.text(x0 + 9, y0 + 21, 'C64', 1)
    c.rect(x0 + 6, y1 + 1, x1 - 6, y1 + 6, 23)              # the edge connector
    for x in range(x0 + 7, x1 - 6, 2):
        c.rect(x, y1 + 2, x, y1 + 6, 12)
    return c


def image(cv):
    im = Image.new('RGBA', (cv.w, cv.h))
    im.putdata([(0, 0, 0, 0) if v == 0 else PAL[v] + (255,) for v in cv.px])
    return im


def planar(idx, w, h, depth):
    wpr = ((w + 15) // 16) * 2
    data = bytearray(wpr * h * depth)
    for y in range(h):
        for x in range(w):
            v = idx[y * w + x]
            for p in range(depth):
                if v >> p & 1:
                    data[p * wpr * h + y * wpr + x // 8] |= 0x80 >> (x % 8)
    return struct.pack('>hhhhhIBBI', 0, 0, w, h, depth, 1, (1 << depth) - 1, 0, 0) + bytes(data)


def to_wb4(im):
    out = []
    for r, g, b, a in list(im.getdata()):
        if a == 0:
            out.append(0)
            continue
        out.append(min(range(1, 4), key=lambda i: (WB4[i][0] - r) ** 2 + (WB4[i][1] - g) ** 2 + (WB4[i][2] - b) ** 2))
    return out


def strings_block(deftool, tooltypes):
    def s(t):
        b = t.encode('latin-1') + b'\0'
        return struct.pack('>I', len(b)) + b
    out = s(deftool) if deftool else b''
    if tooltypes:
        out += struct.pack('>I', (len(tooltypes) + 1) * 4) + b''.join(s(t) for t in tooltypes)
    return out


def write(out, template, cv, deftool, tooltypes):
    pre = open(os.path.join(HERE, 'templates', template), 'rb').read()
    pre = pre[:pre.index(b'FORM')]
    d = bytearray(pre[:78])
    w, h = cv.w, cv.h
    struct.pack_into('>hh', d, 12, w, h)                          # gadget size
    flags = struct.unpack('>H', d[16:18])[0]
    struct.pack_into('>H', d, 16, (flags & ~0x3) | 0x4)          # GADGIMAGE, highlight by complement
    struct.pack_into('>II', d, 22, 1, 0)                          # one image
    struct.pack_into('>II', d, 50, 1 if deftool else 0, 1 if tooltypes else 0)
    struct.pack_into('>II', d, 58, 0x80000000, 0x80000000)       # no position: Workbench places it
    struct.pack_into('>I', d, 0x42, 0)                            # no drawer data
    struct.pack_into('>I', d, 0x46, 0)                            # no tool window
    struct.pack_into('>I', d, 0x4A, STACK)
    body = bytes(d) + planar(to_wb4(image(cv)), w, h, 2) + strings_block(deftool, tooltypes)
    face = bytes([w - 1, h - 1, 0, 0x11]) + struct.pack('>H', len(PAL) * 3 - 1)
    ci.write(out, body, face, w, h, [(cv.px, PAL, 0)])


ICONS = [
    ('AmiC64.info', 'tool.info', computer, None, []),
    ('AmiC64-set.info', 'tool.info', system, None, []),     # the other choice: the whole set
    ('AGA.info', 'project.info', lambda: floppy('AGA', 5), 'AmiC64', ['PREFS=PROGDIR:AGA', 'AGA']),
    ('RTG.info', 'project.info', lambda: floppy('RTG', 6), 'AmiC64', ['PREFS=PROGDIR:RTG', 'RTG']),
    ('Disk.info', 'project.info', lambda: floppy('C64', 3), '/AmiC64', []),   # for games in a drawer below AmiC64
    ('Cart.info', 'project.info', cartridge, '/AmiC64', []),   # for .crt games in a drawer below AmiC64
]

PREFS = {
    'AGA': '; AmiC64 prefs for the AGA preset (Save Prefs writes here)\n',
    'RTG': '; AmiC64 prefs for the RTG preset (Save Prefs writes here)\n',
}


def main():
    if sys.argv[1] == 'preview':
        z = 5
        ims = [image(f()) for _, _, f, _, _ in ICONS]
        sheet = Image.new('RGB', (sum(i.width * z + 12 for i in ims) + 12, max(i.height for i in ims) * z + 24), (170, 170, 170))
        x = 12
        for im in ims:
            sheet.paste(im.resize((im.width * z, im.height * z), Image.NEAREST), (x, 12), im.resize((im.width * z, im.height * z), Image.NEAREST))
            x += im.width * z + 12
        sheet.save(sys.argv[2])
    else:
        out = sys.argv[2]
        for name, tpl, f, deftool, tts in ICONS:
            write(os.path.join(out, name), tpl, f(), deftool, tts)
        for name, text in PREFS.items():
            with open(os.path.join(out, name), 'w', newline='\n') as fh:
                fh.write(text)
        print('written to', out)


if __name__ == '__main__':
    main()
