"""AmiC64's menu logo: src/amiga/amiga_logo.c (296 x 44 runs of pens 8-15 on the black panel).

The word AmiC64 in C64 light blue with a white face, and the C64 badge's five stripes on the right.
Drawn without anti-aliasing (a pixel either is a pen or it isn't), so it stays sharp when the big
RTG menu blows it up. Run: python -I tools/menu/make_logo.py [preview.png]
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 296, 44
# pens 8-15
PAL = [(250, 250, 250),   # 8 white
       (134, 122, 222),   # 9 C64 light blue
       (64, 49, 141),     # 10 C64 blue
       (214, 44, 44),     # 11 red
       (232, 132, 32),    # 12 orange
       (240, 212, 48),    # 13 yellow
       (64, 172, 72),     # 14 green
       (40, 110, 210)]    # 15 stripe blue
WHITE, LBLUE, DBLUE = 8, 9, 10
STRIPES = [11, 12, 13, 14, 15]

FONTS = [r"C:\Windows\Fonts\arialbd.ttf", r"C:\Windows\Fonts\segoeuib.ttf", r"C:\Windows\Fonts\verdanab.ttf"]


def main():
    font = next((ImageFont.truetype(f, 34) for f in FONTS if os.path.exists(f)), None)
    if font is None:
        sys.exit("no bold TrueType font found")
    img = Image.new("P", (W, H), 0)
    img.putpalette([0, 0, 0] * 8 + [c for rgb in PAL for c in rgb] + [0, 0, 0] * 240)
    pix = img.load()

    def text_mask(dx, dy):
        m = Image.new("L", (W, H), 0)
        d = ImageDraw.Draw(m)
        d.fontmode = "1"                      # no anti-aliasing
        d.text((10 + dx, 3 + dy), "AmiC64", font=font, fill=255)
        return m.load()

    face, shade, edge = text_mask(0, 0), text_mask(2, 2), text_mask(1, 1)
    for y in range(H):
        for x in range(W):
            if face[x, y]:
                pix[x, y] = WHITE if y < 20 else LBLUE      # a white top half over light blue
            elif edge[x, y] or shade[x, y]:
                pix[x, y] = DBLUE                           # the drop shadow
    # the badge stripes: five bars, slanted like the C64's
    x0, top, bar, gap = 196, 6, 5, 2
    for i, pen in enumerate(STRIPES):
        y = top + i * (bar + gap)
        for yy in range(y, y + bar):
            sl = (yy - top) // 2
            for xx in range(x0 - sl, x0 - sl + 86):
                if 0 <= xx < W:
                    pix[xx, yy] = pen

    runs = []
    for y in range(H):
        x = 0
        while x < W:
            p = pix[x, y]
            if p == 0:
                x += 1
                continue
            s = x
            while x < W and pix[x, y] == p:
                x += 1
            runs.append((p, s, y, x - s))

    out = os.path.join(os.path.dirname(__file__), "..", "..", "src", "amiga", "amiga_logo.c")
    with open(out, "w", newline="\n") as f:
        f.write("/* AmiC64 menu logo: horizontal runs (pen, x, y, length) on a black panel, and\n"
                " * the RGB of pens 8-15. Made by tools/menu/make_logo.py; do not edit.\n"
                " * (The names are Arnold's: the menu code is his.) */\n")
        f.write('#include "amiga_logo.h"\n')
        f.write(f"const int Arnold_LogoWidth = {W}, Arnold_LogoHeight = {H};\n")
        f.write(f"const int Arnold_LogoRuns = {len(runs)};\n")
        f.write("const unsigned char Arnold_LogoPalette[8][3] = {\n\t")
        f.write(", ".join("{%d,%d,%d}" % c for c in PAL) + ",\n};\n")
        f.write("const unsigned short Arnold_Logo[][4] = {\n")
        for i in range(0, len(runs), 6):
            f.write("\t" + " ".join("{%d,%d,%d,%d}," % r for r in runs[i:i + 6]) + "\n")
        f.write("};\n")
    print(f"{len(runs)} runs -> {os.path.normpath(out)}")
    if len(sys.argv) > 1:
        img.convert("RGB").resize((W * 3, H * 3), Image.NEAREST).save(sys.argv[1])


if __name__ == "__main__":
    main()
