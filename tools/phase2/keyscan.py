#!/usr/bin/env python3
"""keyscan.py <KVICE src> <out dir> [check]: a build-dir copy of KVICE's c64/c64cia1.c in which a read of
CIA 1's ports skips the keyboard matrix walk while no key is down. KVICE stays as it is.

Why: many games poll the joystick in their main loop, often hundreds of times a frame (Commando: about
1,000 port reads a frame). For each read of $DC00 or $DC01, VICE solves the 8x8 keyboard matrix: for every
active row or column it walks the matrix recursively (matrix_activate_row/_column), even when no key is
down. In Commando that is 13% of all 68k instructions (qemu profile, 20 Dec 2026).

The change, exact: with keyarr[0..7] and rev_keyarr[0..7] all 0 (no key in the matrix; shift lock is only
looked at for a connected row, and there is none), the matrix helpers give
    rows_by_row(i) = 1 << i, columns_by_column(i) = 1 << i, columns_by_row(i) = 0, rows_by_column(i) = 0
so in read_ciapa the first loop changes nothing (it clears rev_keyarr[i] or rows_by_column(i), both 0) and
the second clears each bit that is 0 in msk: val &= msk. In read_ciapb the first loop clears
columns_by_row(i) = 0 and its force-low test needs that to be non-zero, so it does nothing, and the second
loop is val &= msk again. Every read_joyport_dig call happens as before, in the same order. With any bit
set in the matrix, VICE's own loops run.

check mode: every read done both ways (VICE's two functions kept beside the new ones); a difference aborts.
"""
import os
import sys

src, out = sys.argv[1], sys.argv[2]
mode = sys.argv[3] if len(sys.argv) > 3 else ""
if mode not in ("", "check"):
    sys.exit("keyscan.py: unknown mode " + mode)

c = open(os.path.join(src, "c64", "c64cia1.c"), newline="", encoding="latin-1").read()
NL = "\r\n" if "\r\n" in c else "\n"
orig = c


def rep(s, a, b):
    a, b = a.replace("\n", NL), b.replace("\n", NL)
    if s.count(a) != 1:
        sys.exit("keyscan.py: KVICE's c64cia1.c changed: %r found %d times" % (a[:60], s.count(a)))
    return s.replace(a, b)


def func(text, name):
    """start and end of 'static uint8_t <name>(cia_context...' up to its closing brace"""
    a = text.index("static uint8_t %s(cia_context_t" % name)
    end = NL + "}" + NL
    return a, text.index(end, a) + len(end)


HELPER = '''
/* AmiC64 keyscan.py: no key in the matrix? (then the port reads skip the matrix walk, same results) */
static inline int keyscan_empty(void)
{
    int i, k = 0;

    for (i = 0; i < 8; i++) {
        k |= keyarr[i] | rev_keyarr[i];
    }
    return k == 0;
}
'''
c = rep(c, '''static uint8_t read_ciapa(cia_context_t *cia_context PARAMREG(a0))
{''', HELPER + '''
static uint8_t read_ciapa(cia_context_t *cia_context PARAMREG(a0))
{''')

SKIP = ("    if (c64keyboard_active) {", "    if (c64keyboard_active && !keyscan_empty()) {")
MASK = ("    if (c64keyboard_active) {", '''    if (c64keyboard_active && keyscan_empty()) {
        val &= msk;
    } else if (c64keyboard_active) {''')

# read_ciapa, first loop (over columns): nothing to do with an empty matrix
A1 = '''    msk = cia_context->old_pb & read_joyport_dig(JOYPORT_1);
    if (c64keyboard_active) {
        for (m = 0x1, i = 0; i < 8; m <<= 1, i++) {
            if (!(msk & m)) {
                tmp = matrix_get_active_columns_by_column(i);
'''
c = rep(c, A1, A1.replace(*SKIP, 1))

# read_ciapa, second loop (over rows): val &= msk
A2 = '''    msk = cia_context->old_pa & read_joyport_dig(JOYPORT_2);
    if (c64keyboard_active) {
        for (m = 0x1, i = 0; i < 8; m <<= 1, i++) {
            if (!(msk & m)) {
                val &= ~matrix_get_active_rows_by_row(i);
            }
        }
    }
'''
c = rep(c, A2, A2.replace(*MASK, 1))

# read_ciapb, first loop (over rows): nothing to do with an empty matrix
B1 = '''    msk = cia_context->old_pa & read_joyport_dig(JOYPORT_2);
    if (c64keyboard_active) {
        for (m = 0x1, i = 0; i < 8; m <<= 1, i++) {
            if (!(msk & m)) {
                tmp = matrix_get_active_columns_by_row(i);
'''
c = rep(c, B1, B1.replace(*SKIP, 1))

# read_ciapb, second loop (over columns): val &= msk
B2 = '''    if (c64keyboard_active) {
        for (m = 0x1, i = 0; i < 8; m <<= 1, i++) {
            if (!(msk & m)) {
                val &= ~matrix_get_active_columns_by_column(i);
            }
        }
    }
'''
c = rep(c, B2, B2.replace(*MASK, 1))

# check mode: VICE's own functions kept as keyscan_vice_*, the new ones renamed keyscan_fast_*, and
# read_ciapa/b run both and compare (the joyport reads happen twice: joysticks only, no side effects)
if mode == "check":
    for name in ("read_ciapa", "read_ciapb"):
        a, b = func(c, name)
        c = c[:a] + c[a:b].replace(name, "keyscan_fast_" + name[5:], 1) + c[b:]
    vice = ""
    for name in ("read_ciapa", "read_ciapb"):
        a, b = func(orig, name)
        vice += orig[a:b].replace(name, "keyscan_vice_" + name[5:], 1) + NL
    wrap = "unsigned long keyscan_checked, keyscan_fast;   /* reads compared, of them with an empty matrix */\n\n"
    for port in ("pa", "pb"):
        wrap += '''static uint8_t read_cia%(p)s(cia_context_t *cia_context PARAMREG(a0))
{
    uint8_t f = keyscan_fast_cia%(p)s(cia_context), v = keyscan_vice_cia%(p)s(cia_context);

    if (f != v) {
        fprintf(stderr, "keyscan: %(P)s %%02x != %%02x (pra %%02x ddra %%02x prb %%02x ddrb %%02x old %%02x %%02x)\\n",
                f, v, cia_context->c_cia[CIA_PRA], cia_context->c_cia[CIA_DDRA], cia_context->c_cia[CIA_PRB],
                cia_context->c_cia[CIA_DDRB], cia_context->old_pa, cia_context->old_pb);
        abort();
    }
    keyscan_checked++;
    keyscan_fast += keyscan_empty();
    return v;
}

''' % {"p": port, "P": "P" + port[1].upper()}
    wrap += '''static void keyscan_report(void) __attribute__((destructor));
static void keyscan_report(void)
{
    fprintf(stderr, "keyscan: %lu port reads checked, %lu with an empty matrix\\n", keyscan_checked, keyscan_fast);
}

'''
    a, b = func(c, "keyscan_fast_ciapb")
    c = c[:b] + vice + wrap.replace("\n", NL) + c[b:]
    c = rep(c, '#include <stdio.h>\n', '#include <stdio.h>\n#include <stdlib.h>\n')

os.makedirs(out, exist_ok=True)
open(os.path.join(out, "c64cia1.c"), "w", newline="", encoding="latin-1").write(c)
print("keyscan: c64cia1.c" + (" (check mode)" if mode else ""))
