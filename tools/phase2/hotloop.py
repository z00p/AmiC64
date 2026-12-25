"""hotloop.py [--check] <vice src> <out dir> <vicii-mem.c to patch> <steps>: cheaper 6510 and VIC-II hot paths for Emu68.
Build-dir copies only; KVICE stays as it is. The emulation is the same to the cycle. Steps (any of):
  x  6510 loop: "no event due" is the expected path, so it falls through
  c  the clock's carry (once in 2^32 cycles) out of line: the usual path has no taken branch (68k only)
  g  opcode dispatch through a table of 32-bit addresses in place of the 16-bit switch table and its trampolines
  r  $D011/$D012 reads with no event due: the raster line kept from the last read of the same line, without the
     device list, the two pending-alarm calls and the divisions
  s  stores to the VIC-II's bank with no event due: straight to RAM
--check: r and s also do the old test each time and abort if they ever disagree (counts at exit).
From the reading of 24 Dec 2026 (build/opt24/hot-loops.md, ideas 1, 2 and 6a). Run with python3 -I."""
import os, re, shutil, sys

args = sys.argv[1:]
check = "--check" in args
args = [a for a in args if a != "--check"]
src, out, vmem, steps = args
os.makedirs(out + "/c64", exist_ok=True)
HEAD = "/* made by AmiC64's hotloop.py from KVICE's %s: do not edit */\n"

def rd(p):
    return open(p, encoding="latin1", newline="").read().replace("\r\n", "\n")

def wr(name, t):
    p = out + "/" + name
    if not os.path.exists(p) or open(p, encoding="latin1", newline="").read() != t:
        open(p, "w", encoding="latin1", newline="").write(t)

def rep(t, a, b, n=1):
    if t.count(a) != n:
        sys.exit("hotloop.py: %d of %d places found: %r" % (t.count(a), n, a[:80]))
    return t.replace(a, b)

# ---- the 6510 loop: c64cpu.c includes maincpu.c, which includes 6510core.c ----
core = rd(src + "/6510core.c")
if "x" in steps:
    core = rep(core, "    if (CLK >= CPU_EVENT_CLK) {", "    if (__builtin_expect(CLK >= CPU_EVENT_CLK, 0)) {")
if "g" in steps:
    i = core.index("        switch (p0) {")
    j = core.index("#if !defined(DRIVE_CPU) && !defined(CPU_EVENT_CLK)\n        if (CPU_ATTENTION) {", i)
    b = core[i:j]
    b = re.sub(r"#ifdef C64DTV\n.*?#endif\n", "", b, flags=re.S)
    b = re.sub(r"#ifndef C64DTV\n(.*?)#endif\n", r"\1", b, flags=re.S)
    ops = re.findall(r"^            case 0x([0-9a-f]{2}):", b, flags=re.M)
    if sorted(ops) != ["%02x" % n for n in range(256)] or "default:" in b:
        sys.exit("hotloop.py: the opcode switch is not the 256 cases it was")
    b = re.sub(r"^            case 0x([0-9a-f]{2}):", r"            op_\1: __attribute__((unused));", b, flags=re.M)
    tab = "static const void *const op_tab[256] = {" + ",".join("&&op_%02x" % n for n in range(256)) + "};\n"
    b = b.replace("        switch (p0) {", "        do {\n" + tab + "        goto *op_tab[p0];\n", 1).rstrip()
    if not b.endswith("}"):
        sys.exit("hotloop.py: the end of the opcode switch has moved")
    core = core[:i] + b + " while (0);\n\n" + core[j:]
clk = rd(src + "/maincpuclk.h")
if "c" in steps:
    i = clk.index('                      "bcc.s 1f')
    j = clk.index(': "+m" (maincpu_clk)', i)
    sp = " " * 22
    L = [r'"bcs.l 2f\n"', r'"1:\n\t"', r'".text 1\n"', r'"2:\taddq.l #1,_maincpu_clk\n\t"', r'"bra.l 1b\n\t"', r'".text 0"']
    clk = clk[:i] + "\n".join(sp + l for l in L) + "\n" + sp + clk[j:]
cpu = rep(rd(src + "/c64/c64cpu.c"), '#include "vice.h"\n', '#include "vice.h"\n#include "../maincpuclk.h"   /* before maincpu.h brings KVICE\'s own */\n')
wr("6510core.c", HEAD % "6510core.c" + core)
wr("maincpuclk.h", HEAD % "maincpuclk.h" + clk)
wr("maincpu.c", HEAD % "maincpu.c" + rd(src + "/maincpu.c"))
wr("c64/c64cpu.c", HEAD % "c64/c64cpu.c" + cpu)

# ---- vicii-mem.c and c64io.c ----
m = rd(vmem)
if "s" in steps:
    m = rep(m, "{\n    unsigned int f;\n\n    if (vicii.viciie != 0) {", """{
    unsigned int f;

    if (maincpu_clk < maincpu_event_clk) {      /* no fetch or draw is due: only the RAM write is left */
        HOT_CHECK
        vicii.ram_base_phi2[addr] = value;
        return;
    }
    if (vicii.viciie != 0) {""")
if "r" in steps or "s" in steps:
    a = "/* Store a value in the video bank (it is assumed to be in RAM).  */"
    m = rep(m, a, '#include "maincpuattention.h"\n' + ("""#include <stdlib.h>
#include <stdio.h>
static unsigned long hot_n, hot_r;
static void hot_end(void) { printf("hotcheck: %lu uses, %lu of them raster reads, all agree\\n", hot_n, hot_r); }
static void hot_check(void)
{
    if (!hot_n++) atexit(hot_end);
    if (maincpu_clk >= vicii.fetch_clk || maincpu_clk >= vicii.draw_clk || vicii.viciie) {
        printf("hotcheck: FAILED at %lu\\n", (unsigned long)maincpu_clk); abort();
    }
}
#define HOT_CHECK hot_check();
""" if check else "#define HOT_CHECK\n") + "\n" + a)
if "r" in steps:
    m = rep(m, "uint8_t vicii_read(uint16_t addr)\n{", """/* $D011/$D012 with no event due (c64io.c has tested it): the line is worked out once and kept while the
   clock stays in it. The line depends on the clock and the two sizes only, and all three are compared. */
uint8_t vicii_read_raster(unsigned int addr)
{
    static CLOCK start = 1;
    static unsigned int line, cpl, height;
    CLOCK d = maincpu_clk - start;
    unsigned int y;

    if (d >= cpl || cpl != vicii.cycles_per_line || height != vicii.screen_height) {
        cpl = vicii.cycles_per_line; height = vicii.screen_height;
        d = VICII_RASTER_CYCLE(maincpu_clk);
        start = maincpu_clk - d;
        line = VICII_RASTER_Y(maincpu_clk);
    }
    y = line;
    if (y == 0 && d == 0) {                     /* as read_raster_y() */
        y = height - 1;
    }
""" + ("""    hot_check(); hot_r++;
    if (y != read_raster_y()) { printf("hotcheck: raster FAILED\\n"); abort(); }
""" if check else "") + """    return vicii.last_read = addr == 0x11 ? (vicii.regs[0x11] & 0x7f) | ((y & 0x100) >> 1) : (y & 0xff);
}

uint8_t vicii_read(uint16_t addr)
{""")
wr("vicii-mem.c", m)
io = rd(src + "/c64/c64io.c")
if "r" in steps:
    i = io.index("uint8_t c64io_d000_read(uint16_t addr")
    j = io.index("    return io_read(", i)
    io = io[:i] + "extern uint8_t vicii_read_raster(unsigned int addr);\n" + io[i:j] + """    if (((addr & 0xff3f) == 0xd012 || (addr & 0xff3f) == 0xd011) && maincpu_clk < maincpu_event_clk
        && c64io_d000_head.next != NULL && c64io_d000_head.next->device->read == vicii_read
        && c64io_d000_head.next->device->io_source_prio == IO_PRIO_HIGH) {
        return vicii_read_raster(addr & 0x3f);
    }
""" + io[j:]
    io = rep(io, '#include "vicii.h"', '#include "vicii.h"\n#include "maincpu.h"\n#include "maincpuattention.h"\n#include "vicii-mem.h"')
wr("c64/c64io.c", io)
