"""vicdiv.py <KVICE src> <out dir>: AmiC64's VIC-II without 64-bit divisions.

VICE's fast VIC-II (src/vicii) works out the raster line, the cycle within the line and the line's start
from the 64-bit CPU clock (viciitypes.h: VICII_RASTER_Y, VICII_RASTER_CYCLE, VICII_LINE_START_CLK), with
a 64-bit division or remainder each time. The 68k has no 64-bit divide, so each one is a call into libgcc
(__udivdi3 / __umoddi3): 3.7% of all 68k instructions in Defender of the Crown, which reads $D012 all the
time (68k profile, 18 Dec 2026).

This writes copies of the vicii/*.c files that use those macros into <out dir>, each with the three macros
redefined after its last #include as exact 32-bit arithmetic:
    c % d                 = ((c>>32) % d * (2^32 % d) + (c & 0xffffffff) % d) % d     (all products < 2^32)
    (c / d) % h           = (c % (d*h)) / d                                           (d*h = cycles a frame)
    (c / d) * d           = c - c % d
Checked against the 64-bit forms on 60 million clocks (incl. past 2^32, 72 minutes of C64 time). KVICE
itself stays as it is; vicdiv.cmake swaps the copies into the source lists.
"""
import os
import re
import sys

FILES = ['vicii.c', 'vicii-mem.c', 'vicii-irq.c', 'vicii-phi1.c', 'vicii-sprites.c', 'vicii-fetch.c',
         'vicii-snapshot.c']
MACROS = ('VICII_RASTER_Y', 'VICII_RASTER_CYCLE', 'VICII_LINE_START_CLK')
BLOCK = '''
/* AmiC64 vicdiv.py: the raster position from the 64-bit clock without a 64-bit division (same results) */
#undef VICII_RASTER_Y
#undef VICII_RASTER_CYCLE
#undef VICII_LINE_START_CLK
static inline unsigned int vicdiv_mod(CLOCK c, unsigned int d)
{
    uint32_t hi = (uint32_t)(c >> 32), lo = (uint32_t)c;

    if (hi == 0) {
        return lo % d;
    }
    return ((hi % d) * ((0xffffffffu % d + 1u) % d) + lo % d) % d;
}
#define VICII_RASTER_Y(clk)        (vicdiv_mod((CLOCK)(clk), vicii.cycles_per_line * vicii.screen_height) / vicii.cycles_per_line)
#define VICII_RASTER_CYCLE(clk)    vicdiv_mod((CLOCK)(clk), vicii.cycles_per_line)
#define VICII_LINE_START_CLK(clk)  ((CLOCK)(clk) - vicdiv_mod((CLOCK)(clk), vicii.cycles_per_line))
'''


def main():
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    for name in FILES:
        with open(os.path.join(src, 'vicii', name), 'rb') as f:
            text = f.read().decode('latin-1')
        if not any(m in text for m in MACROS):
            sys.exit(f'vicdiv: {name} no longer uses the raster macros')
        includes = [m.end() for m in re.finditer(r'^#include[^\n]*\n', text, re.M)]
        if not includes:
            sys.exit(f'vicdiv: no #include in {name}')
        at = includes[-1]
        first_use = min(text.find(m, at) for m in MACROS if text.find(m, at) >= 0)
        if any(0 <= text.find(m) < at for m in MACROS):
            sys.exit(f'vicdiv: {name} uses a raster macro before its last #include')
        text = text[:at] + BLOCK + text[at:]
        with open(os.path.join(out, name), 'wb') as f:
            f.write(text.encode('latin-1'))
        print(f'vicdiv: {name} (first use {first_use - at} bytes after the includes)')


if __name__ == '__main__':
    main()
