#!/usr/bin/env python3
"""cartfast.py <KVICE src> <out dir> [check]: build-dir copies of KVICE's c64/cart/c64cartmem.c and nine
small cartridge files in which the cartridge memory reads ask "is this extra cartridge plugged in?"
without a call into another file. KVICE stays as it is.

Why: every C64 read from cartridge ROM that is not an opcode fetch (data, tables, dummy cycles) goes
through roml_read / romh_read / ultimax_romh_read_hirom in c64cartmem.c. Each first asks the "slot 0"
and "slot 1" carts (Magic Voice, IEEE Flash 64, RAMLink, MMC64, IEEE-488, Expert, ISEPIC, RAMCart,
Double Quick Brown Box) whether they are enabled: a call into another file for each, which only returns
one static variable. Wizard of Wor (an Ultimax cart) does about 3,300 such reads a frame and the chain
was ~9% of its 68k instructions (qemu profile, 20 Dec 2026).

The change, exact: each of these getters is a plain read of static variables in its own file (checked
below, word for word; a KVICE change stops the build). The copies of those files make the variables
global under a cartfast_ name (a #define at their definition, so every use in that file follows), and
the copy of c64cartmem.c reads them in place of the call. The default main-slot reads
generic_roml_read / generic_romh_read (c64-generic.c) are written out in place too, same expressions.
Nothing is cached: every read looks at the live variables, so attach/detach/reset/snapshots need no care.

check mode: every replaced call is done both ways and compared (aborts on a difference).
"""
import os
import re
import sys

src, out = sys.argv[1], sys.argv[2]
mode = sys.argv[3] if len(sys.argv) > 3 else ""
if mode not in ("", "check"):
    sys.exit("cartfast.py: unknown mode " + mode)
CART = os.path.join(src, "c64", "cart")


def load(name):
    t = open(os.path.join(CART, name), newline="", encoding="latin-1").read()
    return t, ("\r\n" if "\r\n" in t else "\n")


def rep(s, a, b, nl, name, count=1):
    a, b = a.replace("\n", nl), b.replace("\n", nl)
    n = s.count(a)
    if (count is None and n == 0) or (count is not None and n != count):
        sys.exit("cartfast.py: KVICE's %s changed: %r found %d times" % (name, a[:70], n))
    return s.replace(a, b)


# file: (variable definitions to export, getter bodies that must read exactly so)
FILES = {
    "magicvoice.c": (
        [("static sound_chip_t magicvoice_sound_chip = {", "magicvoice_sound_chip")],
        ["int magicvoice_cart_enabled(void)\n{\n    return magicvoice_sound_chip.chip_enabled;\n}\n"]),
    "ieeeflash64.c": (
        [("static int ieeeflash64_enabled = 0;", "ieeeflash64_enabled")],
        ["int ieeeflash64_cart_enabled(void) {\n    return ieeeflash64_enabled;\n}\n"]),
    "ramlink.c": (
        [("static int rl_enabled = 0;", "rl_enabled")],
        ["int ramlink_cart_enabled(void)\n{\n    return rl_enabled;\n}\n"]),
    "dqbb.c": (
        [("static int dqbb_enabled = 0;", "dqbb_enabled")],
        ["int dqbb_cart_enabled(void)\n{\n    return dqbb_enabled;\n}\n"]),
    "expert.c": (
        [("static int expert_enabled = 0;", "expert_enabled")],
        ["int expert_cart_enabled(void)\n{\n    if (expert_enabled) {\n        return 1;\n    }\n    return 0;\n}\n"]),
    "isepic.c": (
        [("static int isepic_enabled;", "isepic_enabled"), ("static int isepic_switch = 0;", "isepic_switch")],
        ["int isepic_cart_enabled(void)\n{\n    if (isepic_enabled) {\n        return 1;\n    }\n    return 0;\n}\n",
         "int isepic_cart_active(void)\n{\n    if (isepic_enabled && isepic_switch) {\n        return 1;\n    }\n    return 0;\n}\n"]),
    "ramcart.c": (
        [("static int ramcart_enabled;", "ramcart_enabled")],
        ["int ramcart_cart_enabled(void)\n{\n    return ramcart_enabled;\n}\n"]),
    "mmc64.c": (
        [("static int mmc64_enabled;", "mmc64_enabled"), ("static uint8_t mmc64_active;", "mmc64_active"),
         ("static uint8_t mmc64_biossel;", "mmc64_biossel")],
        ["int mmc64_cart_enabled(void)\n{\n    return mmc64_enabled;\n}\n",
         "int mmc64_cart_active(void)\n{\n    if (mmc64_enabled && !mmc64_active && !mmc64_biossel) {\n        return 1;\n    }\n    return 0;\n}\n"]),
    "c64tpi.c": (
        [("static int ieee488_enabled = 0;", "ieee488_enabled")],
        ["int tpi_cart_enabled(void)\n{\n    return ieee488_enabled;\n}\n"]),
}

# getter call in c64cartmem.c -> the same test on the exported variables
GETTERS = {
    "magicvoice_cart_enabled()": "(cartfast_magicvoice_sound_chip.chip_enabled)",
    "ieeeflash64_cart_enabled()": "(cartfast_ieeeflash64_enabled)",
    "ramlink_cart_enabled()": "(cartfast_rl_enabled)",
    "dqbb_cart_enabled()": "(cartfast_dqbb_enabled)",
    "expert_cart_enabled()": "(cartfast_expert_enabled ? 1 : 0)",
    "isepic_cart_enabled()": "(cartfast_isepic_enabled ? 1 : 0)",
    "isepic_cart_active()": "((cartfast_isepic_enabled && cartfast_isepic_switch) ? 1 : 0)",
    "ramcart_cart_enabled()": "(cartfast_ramcart_enabled)",
    "mmc64_cart_enabled()": "(cartfast_mmc64_enabled)",
    "mmc64_cart_active()": "((cartfast_mmc64_enabled && !cartfast_mmc64_active && !cartfast_mmc64_biossel) ? 1 : 0)",
    "tpi_cart_enabled()": "(cartfast_ieee488_enabled)",
}

os.makedirs(out, exist_ok=True)


def write(name, text):
    p = os.path.join(out, name)
    old = None
    if os.path.exists(p):
        old = open(p, newline="", encoding="latin-1").read()
    if old != text:
        open(p, "w", newline="", encoding="latin-1").write(text)


for name, (defs, bodies) in FILES.items():
    t, nl = load(name)
    for body in bodies:
        if t.count(body.replace("\n", nl)) != 1:
            sys.exit("cartfast.py: KVICE's %s changed: getter %r" % (name, body.split("\n")[0]))
    for line, var in defs:
        t = rep(t, line, "/* AmiC64 cartfast.py: global, read in place by c64cartmem.c */\n#define %s cartfast_%s\n%s"
                % (var, var, line[len("static "):]), nl, name)
    write(name, t)

# c64cartmem.c
name = "c64cartmem.c"
c, nl = load(name)
EXTERNS = '''
/* AmiC64 cartfast.py: the slot carts' enable flags, read in place of their getters (same values) */
#include "sound.h"
extern sound_chip_t cartfast_magicvoice_sound_chip;
extern int cartfast_ieeeflash64_enabled, cartfast_rl_enabled, cartfast_dqbb_enabled, cartfast_expert_enabled;
extern int cartfast_isepic_enabled, cartfast_isepic_switch, cartfast_ramcart_enabled, cartfast_mmc64_enabled;
extern int cartfast_ieee488_enabled;
extern uint8_t cartfast_mmc64_active, cartfast_mmc64_biossel;
'''
if mode == "check":
    EXTERNS += '''#include <stdio.h>
#include <stdlib.h>
static unsigned long cartfast_checked;
static int cartfast_chk(int fast, int vice, const char *what)
{
    if (fast != vice) {
        fprintf(stderr, "cartfast: %s gave %d, VICE %d\\n", what, fast, vice);
        abort();
    }
    cartfast_checked++;
    return fast;
}
static void __attribute__((destructor)) cartfast_report(void)
{
    fprintf(stderr, "cartfast: %lu getter calls checked\\n", cartfast_checked);
}
'''
c = rep(c, '#include "c64cartsystem.h"\n', '#include "c64cartsystem.h"\n' + EXTERNS, nl, name)

# calls only (c64cartmem.c defines none of the getters); whole words, so no longer name is touched
for call, expr in GETTERS.items():
    pat = re.compile(r"(?<![A-Za-z0-9_])" + re.escape(call))
    if not pat.search(c):
        sys.exit("cartfast.py: KVICE's c64cartmem.c changed: no %s" % call)
    if mode == "check":
        expr = "cartfast_chk(%s, %s, \"%s\")" % (expr, call, call[:-2])
    c = pat.sub(lambda m: expr, c)

# the default main-slot reads, written out (bodies checked in c64-generic.c)
g, gnl = load("c64-generic.c")
for body in ("uint8_t generic_roml_read(uint16_t addr)\n{\n    if (export_ram) {\n        return export_ram0[addr & 0x1fff];\n"
             "    }\n\n    return roml_banks[(addr & 0x1fff) + (roml_bank << 13)];\n}\n",
             "uint8_t generic_romh_read(uint16_t addr)\n{\n    return romh_banks[(addr & 0x1fff) + (romh_bank << 13)];\n}\n"):
    if g.count(body.replace("\n", gnl)) != 1:
        sys.exit("cartfast.py: KVICE's c64-generic.c changed: %r" % body.split("\n")[0])
ROML = "(export_ram ? export_ram0[addr & 0x1fff] : roml_banks[(addr & 0x1fff) + (roml_bank << 13)])"
ROMH = "romh_banks[(addr & 0x1fff) + (romh_bank << 13)]"
if mode == "check":
    ROML = "(uint8_t)cartfast_chk(%s, generic_roml_read(addr), \"generic_roml_read\")" % ROML
    ROMH = "(uint8_t)cartfast_chk(%s, generic_romh_read(addr), \"generic_romh_read\")" % ROMH
c = rep(c, "return generic_roml_read(addr);", "return %s;" % ROML, nl, name, None)
c = rep(c, "return generic_romh_read(addr);", "return %s;" % ROMH, nl, name, None)
write(name, c)
