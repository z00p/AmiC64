"""fast1541.py [--up <dir>] <VICE src dir> <out dir> [test mode]: AmiC64's faster True 1541, as patched copies of four KVICE files.

KVICE itself is never changed: this writes copies into the build dir, and fast1541.cmake swaps them in.
Every change gives the same emulation, bit for bit (checked with the frame hash on the drive regression
set, tools/phase2/drive_regress.sh):

rotation.c        the .g64 read-circuit loop keeps its state in locals for the whole call; the 300 RPM
                  reference count (a 64-bit division by the RPM) is cached per drive and worked out
                  again only when the RPM changes; the simple (.d64) path's rpm scale likewise; the
                  AMIGA_M68K wobble step comes from a table of the same truncated values (no 64-bit
                  division in libgcc at every rotation call)
memiec.c          the 1540/1541/1541-II RAM and ROM pages get fetch limits, so the drive CPU reads its
                  opcodes straight from memory instead of through 2-3 table calls an instruction
6510core_drive.c  6510core.c for the drive only: that direct fetch sets the open-bus latch
                  (cpu_last_data) to the last byte fetched, as the table reads do
drivecpu.c        includes 6510core_drive.c; zero page, stack and RAM ($0000-$07FF) loads and stores of
                  the 1540/1541/1541-II go straight to drive_ram, setting the latch as the handlers do,
                  when no monitor watchpoints are on; G-idle: whole passes of the DOS idle loop that are
                  proven to repeat are skipped up to the next alarm or the end of the slice (idea from
                  Frodo, Christian Bauer; exact here, see the notes at GIDLE_C)

A third argument makes a test build of G-idle (stats, shadow, shadowplant): see tools/phase2/gidle.

A pattern that is not found exactly once stops the build: KVICE changed, and this needs looking at."""
import os
import sys

args = sys.argv[1:]
up = None   # --up <dir>: upstream.py's patched copies, read in place of KVICE's files they cover
if "--up" in args:
    i = args.index("--up")
    up = args[i + 1]
    del args[i:i + 2]
    if not os.path.isdir(up):
        sys.exit("fast1541.py: --up %s: no such folder (run upstream.py first)" % up)
kv, out = args[0], args[1]
os.makedirs(out, exist_ok=True)
# test builds only: "stats" counts the G-idle skips; "shadow" never skips but works out each skip and
# checks it against the passes run for real; "shadowplant" is shadow with a planted fault in the skip
mode = args[2] if len(args) > 2 else ""
if mode not in ("", "stats", "shadow", "shadowplant"):
    raise SystemExit("fast1541.py: unknown test mode " + mode)


def rd(p):
    base = up if up is not None and os.path.exists(os.path.join(up, p)) else kv
    return open(os.path.join(base, p), encoding="utf-8", errors="surrogateescape").read().replace("\r\n", "\n")


def wr(name, s):
    p = os.path.join(out, name)
    old = None
    if os.path.exists(p):
        old = open(p, encoding="utf-8", errors="surrogateescape").read()
    if old != s:   # unchanged copies keep their time stamp: no rebuild at every configure
        open(p, "w", encoding="utf-8", errors="surrogateescape", newline="\n").write(s)


def rep(s, old, new, count=1):
    n = s.count(old)
    if n != count:
        raise SystemExit(f"fast1541.py: pattern found {n}x, wanted {count}x: {old[:70]!r}")
    return s.replace(old, new)


HEAD = "/* AmiC64: patched copy of KVICE's %s, made by tools/phase2/fast1541.py at configure time */\n"

# ---- rotation.c ----
s = rd("drive/rotation.c")

# .g64 path: 30000 * 3200000 / rpm, cached per drive
s = rep(s, """    tmp *= clk_ref_per_rev;
    tmp /= dptr->rpm;
    clk_ref_per_rev = (int)tmp + dptr->wobble_factor;
""", """    {
        static int cached_rpm[NUM_DISK_UNITS] = { -1, -1, -1, -1 };
        static int cached_ref[NUM_DISK_UNITS];
        if (dptr->rpm != cached_rpm[dnr]) {
            tmp *= clk_ref_per_rev;
            tmp /= dptr->rpm;
            cached_ref[dnr] = (int)tmp;
            cached_rpm[dnr] = dptr->rpm;
        }
        clk_ref_per_rev = cached_ref[dnr] + dptr->wobble_factor;
    }
""")

# .g64 path, read mode: the loop state in locals, written back once
start = """    if (dptr->read_write_mode) {
        /* emulate the number of reference clocks requested */
        while (ref_cycles > 0) {"""
i = s.index(start)
j = s.index("    } else {\n        /* emulate the number of reference clocks requested */", i)
b = s[i:j]
for f in ["accum", "ue7_counter", "ue7_dcba", "uf4_counter", "fr_randcount", "so_delay", "last_read_data",
          "last_write_data", "write_flux", "bit_counter", "cycle_index", "filter_counter", "filter_state",
          "filter_last_state"]:
    b = b.replace("rptr->" + f, f)
for f in ["filter_counter", "filter_state", "filter_last_state"]:
    b = b.replace("rotation[dnr]." + f, f)
b = b.replace("((RANDOM_nextUInt(rptr) >> 16)", "((XS_NEXT() >> 16)")
b = b.replace("if ((dptr->byte_ready_active & BRA_BYTE_READY) != 0) {", "if (bra) {")
if "rptr->" in b or "rotation[dnr]" in b:
    raise SystemExit("fast1541.py: rotation state left in memory in the read loop")
b = rep(b, start, """    if (dptr->read_write_mode) {
        uint32_t accum = rptr->accum;
        int ue7_counter = rptr->ue7_counter, ue7_dcba = rptr->ue7_dcba, uf4_counter = rptr->uf4_counter;
        uint32_t fr_randcount = rptr->fr_randcount, xs = rptr->xorShift32, cycle_index = rptr->cycle_index;
        int filter_counter = rptr->filter_counter, filter_state = rptr->filter_state;
        int filter_last_state = rptr->filter_last_state, so_delay = rptr->so_delay, bit_counter = rptr->bit_counter;
        unsigned int last_read_data = rptr->last_read_data;
        uint8_t last_write_data = rptr->last_write_data;
        int write_flux = rptr->write_flux;
        const int bra = (dptr->byte_ready_active & BRA_BYTE_READY) != 0;
        /* emulate the number of reference clocks requested */
        while (ref_cycles > 0) {""")
b = rep(b, """            cycle_index += todo;
            ref_cycles -= todo;
        }
""", """            cycle_index += todo;
            ref_cycles -= todo;
        }
        rptr->accum = accum; rptr->ue7_counter = ue7_counter; rptr->uf4_counter = uf4_counter;
        rptr->fr_randcount = fr_randcount; rptr->xorShift32 = xs; rptr->cycle_index = cycle_index;
        rptr->filter_counter = filter_counter; rptr->filter_state = filter_state;
        rptr->filter_last_state = filter_last_state; rptr->so_delay = so_delay; rptr->bit_counter = bit_counter;
        rptr->last_read_data = last_read_data; rptr->last_write_data = last_write_data; rptr->write_flux = write_flux;
""")
s = s[:i] + b + s[j:]

# the xorshift on the local copy, as RANDOM_nextUInt() does it on rptr->xorShift32
s = rep(s, "inline static uint32_t RANDOM_nextUInt(rotation_t *rptr)",
        "#define XS_NEXT() (xs ^= (xs << 13), xs ^= (xs >> 17), xs ^= (xs << 5))\n\n"
        "inline static uint32_t RANDOM_nextUInt(rotation_t *rptr)")

# simple path: rpm scale cached per (rpm, wobble_factor)
s = rep(s, """    tmp += ((long)dptr->wobble_factor * 1000000L) / 3200000L;
    tmp *= 30000UL;
    tmp /= dptr->rpm;
    rpmscale = (unsigned long)(tmp);
""", """    {
        static int c_rpm[NUM_DISK_UNITS] = { -1, -1, -1, -1 }, c_wob[NUM_DISK_UNITS];
        static unsigned long c_scale[NUM_DISK_UNITS];
        unsigned int u = dptr->diskunit->mynumber;
        if (dptr->rpm != c_rpm[u] || dptr->wobble_factor != c_wob[u]) {
            tmp += ((long)dptr->wobble_factor * 1000000L) / 3200000L;
            tmp *= 30000UL;
            tmp /= dptr->rpm;
            c_scale[u] = (unsigned long)(tmp);
            c_rpm[u] = dptr->rpm;
            c_wob[u] = dptr->wobble_factor;
        }
        rpmscale = c_scale[u];
    }
""")

# AMIGA_M68K wobble: the phase step from a table (cycle counts below 256), same truncation
s = rep(s, """    rot->wobble_phase += (uint32_t)(((uint64_t)cpu_cycles
                                     * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);""",
        """    {
        static uint32_t step[256];
        static int step_freq = -1;
        if (cpu_cycles < 256) {
            if (dptr->wobble_frequency != step_freq) {
                for (i = 0; i < 256; i++) {
                    step[i] = (uint32_t)(((uint64_t)i * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);
                }
                step_freq = dptr->wobble_frequency;
            }
            rot->wobble_phase += step[cpu_cycles];
        } else {
            rot->wobble_phase += (uint32_t)(((uint64_t)cpu_cycles
                                             * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);
        }
    }""")
if mode.startswith("shadow"):
    s += """
/* AmiC64 G-idle shadow test build: the rotation state, for the full drive state compare */
void *fast1541_rotation_state(unsigned int dnr, unsigned int *size)
{
    *size = sizeof(rotation_t);
    return &rotation[dnr];
}
"""
wr("rotation.c", HEAD % "drive/rotation.c" + s)

# ---- memiec.c: fetch limits for the 1541 family's RAM and ROM pages ----
m = rd("drive/iec/memiec.c")
i = m.index("    case DRIVE_TYPE_1541II:\n        drv->cpu->pageone")
j = m.index("    case DRIVE_TYPE_1570:", i)
blk = m[i:j]
blk = rep(blk, "drive_peek_1541ram, &drv->drive_ram[0x0100], 0);",
          "drive_peek_1541ram, &drv->drive_ram[0x0100], 0x010007fd);")
blk = rep(blk, "drivemem_set_func(cpud, 0x80, 0xa0, drive_read_rom, NULL, drive_peek_rom, drv->trap_rom, 0);",
          "drivemem_set_func(cpud, 0x80, 0xa0, drive_read_rom, NULL, drive_peek_rom, drv->trap_rom, 0x80009ffd);")
blk = rep(blk, "drivemem_set_func(cpud, 0xa0, 0xc0, drive_read_rom, NULL, drive_peek_rom, &drv->trap_rom[0x2000], 0);",
          "drivemem_set_func(cpud, 0xa0, 0xc0, drive_read_rom, NULL, drive_peek_rom, &drv->trap_rom[0x2000], 0xa000bffd);")
blk = rep(blk, "drivemem_set_func(cpud, 0xc0, 0x100, drive_read_rom, NULL, drive_peek_rom, &drv->trap_rom[0x4000], 0);",
          "drivemem_set_func(cpud, 0xc0, 0x100, drive_read_rom, NULL, drive_peek_rom, &drv->trap_rom[0x4000], 0xc000fffd);")
wr("memiec.c", HEAD % "drive/iec/memiec.c" + m[:i] + blk + m[j:])

# ---- 6510core_drive.c: the direct opcode fetch keeps the open-bus latch ----
c = rd("6510core.c")
c = rep(c, """        if (((int)reg_pc) < bank_limit) {                      \\
            o = (*((uint32_t *)(bank_base + reg_pc)) & 0xffffff); \\
            CLK_ADD(CLK, 2 + fetch_tab[o & 0xff]);             \\
        } else {""", """        if (((int)reg_pc) < bank_limit) {                      \\
            o = (*((uint32_t *)(bank_base + reg_pc)) & 0xffffff); \\
            CLK_ADD(CLK, 2 + fetch_tab[o & 0xff]);             \\
            DRIVE_FETCH_LAST((uint8_t)(o >> (fetch_tab[o & 0xff] ? 16 : 8))); \\
        } else {""")
c = rep(c, """            (o).op.op16 = (*(bank_base + reg_pc + 1) | (*(bank_base + reg_pc + 2) << 8)); \\
            /* 2 or 3 cycles: no branch */                                                \\
            CLK_ADD(CLK, 2 + fetch_tab[(o).ins]);                                         \\
        } else {""", """            (o).op.op16 = (*(bank_base + reg_pc + 1) | (*(bank_base + reg_pc + 2) << 8)); \\
            /* 2 or 3 cycles: no branch */                                                \\
            CLK_ADD(CLK, 2 + fetch_tab[(o).ins]);                                         \\
            DRIVE_FETCH_LAST(*(bank_base + reg_pc + 1 + fetch_tab[(o).ins]));             \\
        } else {""")
# G-idle hooks: a JMP abs reports where it came from; an alarm dispatched, an interrupt taken or a reset
# counts as an event (the idle passes measured for G-idle must have none)
# G-idle 3 hook: after a BNE only (the ATN-service wait's back branch), so the drive's other branches,
# above all the BVC byte waits of fast loaders, pay nothing
c = rep(c, """            case 0xd0:          /* BNE $nnnn */
                BRANCH(!LOCAL_ZERO(), p1);
                break;""", """            case 0xd0:          /* BNE $nnnn */
                BRANCH(!LOCAL_ZERO(), p1);
                DRIVE_BRANCH_HOOK();
                break;""")
c = rep(c, """            case 0x4c:          /* JMP $nnnn */
                JMP(p2);
                break;""", """            case 0x4c:          /* JMP $nnnn */
                {
                    unsigned int jmp_from = reg_pc;
                    JMP(p2);
                    DRIVE_JMP_HOOK(jmp_from);
                }
                break;""")
c = rep(c, """        alarm_context_dispatch(ALARM_CONTEXT, CLK);                \\
        CPU_DELAY_CLK                                              \\""", """        alarm_context_dispatch(ALARM_CONTEXT, CLK);                \\
        DRIVE_EVENT();                                             \\
        CPU_DELAY_CLK                                              \\""")
c = rep(c, """                LOCAL_SET_BREAK(0);                                                            \\""",
        """                DRIVE_EVENT();                                                                 \\
                LOCAL_SET_BREAK(0);                                                            \\""")
c = rep(c, """                cpu_reset();                                                                   \\""",
        """                DRIVE_EVENT();                                                                 \\
                cpu_reset();                                                                   \\""")
wr("6510core_drive.c", HEAD % "6510core.c" + "#ifndef DRIVE_FETCH_LAST\n#define DRIVE_FETCH_LAST(b)\n#endif\n"
   "#ifndef DRIVE_JMP_HOOK\n#define DRIVE_JMP_HOOK(from)\n#endif\n#ifndef DRIVE_BRANCH_HOOK\n#define DRIVE_BRANCH_HOOK()\n#endif\n#ifndef DRIVE_EVENT\n#define DRIVE_EVENT()\n#endif\n" + c)

# ---- drivecpu.c: direct RAM for the 1541 family, the drive's own core copy ----
d = rd("drive/drivecpu.c")
d = rep(d, '#include "6510core.c"', '#include "6510core_drive.c"')
d = rep(d, """#define LOAD(a)           (*drv->cpud->read_func_ptr[(a) >> 8])(drv, (uint16_t)(a))
#define LOAD_ZERO(a)      (*drv->cpud->read_func_ptr[0])(drv, (uint16_t)(a))""",
        """/* AmiC64: zero page, stack and RAM straight from drive_ram (1540/1541/1541-II, no watchpoints).
   The address is worked out once, before the data latch is set: the indexed modes have a dummy read
   in the address expression, and that read comes first, as in the table version. Anything else, or
   any address past $07FF, goes through the tables as before. */
static inline uint8_t fd_load(diskunit_context_t *drv, drivecpu_context_t *cpu, int ram_direct, unsigned int a)
{
    if (ram_direct && a < 0x800) {
        return cpu->cpu_last_data = drv->drive_ram[a];
    }
    return (*drv->cpud->read_func_ptr[a >> 8])(drv, (uint16_t)a);
}
static inline void fd_store(diskunit_context_t *drv, drivecpu_context_t *cpu, int ram_direct, unsigned int a, uint8_t b)
{
    if (ram_direct && a < 0x800) {
        drv->drive_ram[a] = cpu->cpu_last_data = b;
    } else {
        (*drv->cpud->store_func_ptr[a >> 8])(drv, (uint16_t)a, b);
    }
}
static inline uint8_t fd_load_zero(diskunit_context_t *drv, drivecpu_context_t *cpu, int ram_direct, unsigned int a)
{
    if (ram_direct) {
        return cpu->cpu_last_data = drv->drive_ram[a & 0xff];
    }
    return (*drv->cpud->read_func_ptr[0])(drv, (uint16_t)a);
}
static inline void fd_store_zero(diskunit_context_t *drv, drivecpu_context_t *cpu, int ram_direct, unsigned int a, uint8_t b)
{
    if (ram_direct) {
        drv->drive_ram[a & 0xff] = cpu->cpu_last_data = b;
    } else {
        (*drv->cpud->store_func_ptr[0])(drv, (uint16_t)a, b);
    }
}
#define LOAD(a)           fd_load(drv, cpu, ram_direct, (unsigned int)(a))
#define LOAD_ZERO(a)      fd_load_zero(drv, cpu, ram_direct, (unsigned int)(a))""")
d = rep(d, """#define STORE(a, b)       (*drv->cpud->store_func_ptr[(a) >> 8])(drv, (uint16_t)(a), (uint8_t)(b))
#define STORE_ZERO(a, b)  (*drv->cpud->store_func_ptr[0])(drv, (uint16_t)(a), (uint8_t)(b))""",
        """#define STORE(a, b)       fd_store(drv, cpu, ram_direct, (unsigned int)(a), (uint8_t)(b))
#define STORE_ZERO(a, b)  fd_store_zero(drv, cpu, ram_direct, (unsigned int)(a), (uint8_t)(b))""")
d = rep(d, """    cpu = drv->cpu;

    drivecpu_wake_up(drv);""", """    cpu = drv->cpu;

    const int ram_direct = (drv->type == DRIVE_TYPE_1541 || drv->type == DRIVE_TYPE_1541II
                            || drv->type == DRIVE_TYPE_1540)
                           && drv->cpud->read_func_ptr == drv->cpud->read_tab[0]
                           && drv->cpud->store_func_ptr == drv->cpud->store_tab[0];
#define DRIVE_FETCH_LAST(b) (cpu->cpu_last_data = (b))

    drivecpu_wake_up(drv);""")
GIDLE_C = r'''/* ---- AmiC64 G-idle (fast1541.py): exact skipping of the 1541's idle DOS loop ---- */
#include <stddef.h>
#include "via.h"
#include "iecbus.h"

/* FNV-1a of the loop $EBFF-$EC9D (the ATN jump target at $EC05/6 left out: it differs between the
   1541 and 1541-II ROMs, and is not taken while $7C is 0) and of its subroutine $DF93-$DF9D */
#define GIDLE_ROM_HASH 0xcc0fdda3u

/* G-idle 2: the record holds only what a pass can read or what can differ after it, so one arrival
   costs well under 1 KB of compares (G-idle 1 copied and compared ~163 KB: the whole interrupt status
   with its 2 x 10007 DMA clock arrays, and all 2 KB of RAM, through the byte-wise libnix memcmp).

   A pass is $EBFF-$EC9B with $7C = 0 and $026C = 0 (both checked) and without JSR $D313 (checked with
   gidle_closes()). Its reads, from the ROM disassembly (1541 -05 and 1541-II -03 are the same here):
     RAM   $7C, $026C, $022B-$0239 (channel table), $82 -> $A7+ch / $AE+ch (ch <= $3F: $A7-$ED),
           $025B+x (x <= $BF: $025B-$031A), $00-$04 (job codes), $7F, $1C/$1D (only with $6F/$70 > 0);
           $72, $6F, $70, $82, $86 and the stack bytes it pulls are written earlier in the same pass
     I/O   VIA2 port B ($1C00), read once and written once
     CPU   only what the next instruction uses: the registers, flags and the opcode bookkeeping
   The RAM blocks below cover those reads, rounded out to whole longwords. VIA2 and drive_t are
   compared whole (less the clocks a pass moves along); a port B read also takes the SYNC bit from the
   rotation state, so that bit is kept in the record too. */
static const uint16_t gidle_ram_blk[5][2] = {
    { 0x000, 0x008 }, { 0x01c, 0x020 }, { 0x07c, 0x080 }, { 0x0a4, 0x0f0 }, { 0x228, 0x31c }
};
#define GIDLE_RAM_BYTES (0x008 + 0x004 + 0x004 + 0x04c + 0x0f4)

#define GIDLE_R4(n) (((n) + 3u) & ~3u)
#define GIDLE_D0 offsetof(drive_t, led_last_change_clk)      /* drive_t up to the LED clocks */
#define GIDLE_D1 offsetof(drive_t, current_half_track)       /* and from after them */
#define GIDLE_DN (sizeof(drive_t) - GIDLE_D1)
#define GIDLE_V0 offsetof(via_context_t, read_clk)           /* VIA2 up to its read clock */
#define GIDLE_V1 offsetof(via_context_t, read_offset)        /* and from after it */
#define GIDLE_VN (sizeof(via_context_t) - GIDLE_V1)
#define GIDLE_BULK (GIDLE_RAM_BYTES + GIDLE_R4(GIDLE_D0) + GIDLE_R4(GIDLE_DN) + GIDLE_R4(GIDLE_V0) + GIDLE_R4(GIDLE_VN))

typedef struct gidle_rec_s {
    CLOCK clk;
    CLOCK next_alarm;
    unsigned long events;
    CLOCK v2_read_clk, led_change_clk;  /* the clocks a pass moves along: checked apart */
    /* compared */
    uint8_t *bank_base;
    unsigned int pc, opinfo, opaddr, bank_start, bank_limit;
    int rmw;
    uint8_t a, x, y, sp, p, n, z, last_data, sync, pad[3];
    uint32_t bulk[GIDLE_BULK / 4];
} gidle_rec_t;

static gidle_rec_t gidle_rec[NUM_DISK_UNITS];
static int gidle_have[NUM_DISK_UNITS];      /* the record is usable */
static unsigned long gidle_events[NUM_DISK_UNITS];
static uint8_t gidle_romok[NUM_DISK_UNITS];    /* 0 not checked yet, 1 the stock loop, 2 something else */
static unsigned int gidle_romtype[NUM_DISK_UNITS];
static int gatn_have[NUM_DISK_UNITS];        /* G-idle 3 (the ATN-service wait): the record is usable */
static uint8_t gatn_romok[NUM_DISK_UNITS];

#ifdef GIDLE_STATS
#include <stdlib.h>
static unsigned long gidle_nskips[NUM_DISK_UNITS], gidle_narrivals[NUM_DISK_UNITS], gidle_ncompares[NUM_DISK_UNITS];
static unsigned long long gidle_nskipped[NUM_DISK_UNITS];
/* idle passes not looked at: motor on, LED flashing, ATN pending, $D313 to come, disk change, interrupt, other */
static unsigned long gidle_why[NUM_DISK_UNITS][7];
static int gidle_registered;
#ifdef GIDLE_SHADOW
static unsigned long gidle_ok[NUM_DISK_UNITS], gidle_bad[NUM_DISK_UNITS];
void *fast1541_rotation_state(unsigned int dnr, unsigned int *size);
typedef struct gidle_full_s {
    CLOCK clk;
    diskunit_context_t unit;
    drive_t d;
    drivecpu_context_t cpu;
    interrupt_cpu_status_t ist;
    via_context_t v1, v2;
    alarm_context_t alarms;
    uint8_t rot[1024];
} gidle_full_t;
static gidle_full_t gidle_pred[NUM_DISK_UNITS], gidle_keep[NUM_DISK_UNITS], gidle_live[NUM_DISK_UNITS];
static int gidle_armed[NUM_DISK_UNITS];
/* the skip build keeps its record moved on by the skip: it must match the record of the state really reached */
static gidle_rec_t gidle_shifted[NUM_DISK_UNITS], gidle_check;
static CLOCK gidle_target[NUM_DISK_UNITS];
#endif
static void gidle_report(void)
{
    unsigned int u;
    for (u = 0; u < NUM_DISK_UNITS; u++) {
        if (gidle_narrivals[u]) {
            fprintf(stderr, "gidle: unit %u: %lu idle passes seen, %lu skips, %llu cycles skipped",
                    u + 8, gidle_narrivals[u], gidle_nskips[u], gidle_nskipped[u]);
            fprintf(stderr, " (passes not looked at: motor %lu, LED %lu, ATN %lu, wp %lu, disk change %lu, int %lu, other %lu)",
                    gidle_why[u][0], gidle_why[u][1], gidle_why[u][2], gidle_why[u][3], gidle_why[u][4],
                    gidle_why[u][5], gidle_why[u][6]);
            fprintf(stderr, ", %lu compares of %u bytes", gidle_ncompares[u], (unsigned int)(sizeof(gidle_rec_t)
                    - offsetof(gidle_rec_t, bank_base)));
#ifdef GIDLE_SHADOW
            fprintf(stderr, ", shadow checks %lu ok, %lu bad%s", gidle_ok[u], gidle_bad[u],
                    gidle_armed[u] ? " (one still open)" : "");
#endif
            fprintf(stderr, "\n");
        }
    }
}
#endif

#ifdef GIDLE_SHADOW
static void gidle_full_take(gidle_full_t *f, diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    unsigned int n;
    void *rot = fast1541_rotation_state(drv->mynumber, &n);

    f->clk = *(drv->clk_ptr);
    memcpy(&f->unit, drv, sizeof(diskunit_context_t));
    memcpy(&f->d, drv->drives[0], sizeof(drive_t));
    memcpy(&f->cpu, cpu, sizeof(drivecpu_context_t));
    memcpy(&f->ist, cpu->int_status, sizeof(interrupt_cpu_status_t));
    memcpy(&f->v1, drv->via1d1541, sizeof(via_context_t));
    memcpy(&f->v2, drv->via2, sizeof(via_context_t));
    memcpy(&f->alarms, cpu->alarm_context, sizeof(alarm_context_t));
    memcpy(f->rot, rot, n < sizeof(f->rot) ? n : sizeof(f->rot));
}

static void gidle_full_put(gidle_full_t *f, diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    unsigned int n;
    void *rot = fast1541_rotation_state(drv->mynumber, &n);

    *(drv->clk_ptr) = f->clk;
    memcpy(drv->drives[0], &f->d, sizeof(drive_t));
    memcpy(cpu, &f->cpu, sizeof(drivecpu_context_t));
    memcpy(cpu->int_status, &f->ist, sizeof(interrupt_cpu_status_t));
    memcpy(drv->via1d1541, &f->v1, sizeof(via_context_t));
    memcpy(drv->via2, &f->v2, sizeof(via_context_t));
    memcpy(cpu->alarm_context, &f->alarms, sizeof(alarm_context_t));
    memcpy(rot, f->rot, n < sizeof(f->rot) ? n : sizeof(f->rot));
    memcpy(drv, &f->unit, sizeof(diskunit_context_t));
}

static int gidle_full_same(const gidle_full_t *a, const gidle_full_t *b)
{
    return a->clk == b->clk
           && memcmp(&a->unit, &b->unit, sizeof(a->unit)) == 0
           && memcmp(&a->d, &b->d, sizeof(a->d)) == 0
           && memcmp(&a->cpu, &b->cpu, sizeof(a->cpu)) == 0
           && memcmp(&a->ist, &b->ist, sizeof(a->ist)) == 0
           && memcmp(&a->v1, &b->v1, sizeof(a->v1)) == 0
           && memcmp(&a->v2, &b->v2, sizeof(a->v2)) == 0
           && memcmp(&a->alarms, &b->alarms, sizeof(a->alarms)) == 0
           && memcmp(a->rot, b->rot, sizeof(a->rot)) == 0;
}
#endif

/* a drive reset (by the C64, a ROM change or a type change) or a snapshot load: start again, and check
   the ROM again */
static void gidle_forget(diskunit_context_t *drv)
{
    gidle_have[drv->mynumber] = 0;
    gidle_romok[drv->mynumber] = 0;
    gatn_have[drv->mynumber] = 0;
    gatn_romok[drv->mynumber] = 0;
#ifdef GIDLE_SHADOW
    if (gidle_armed[drv->mynumber]) {   /* a predicted pass that never came */
        gidle_armed[drv->mynumber] = 0;
        gidle_bad[drv->mynumber]++;
        if (gidle_bad[drv->mynumber] <= 10) {
            fprintf(stderr, "gidle shadow: unit %u reset before the predicted pass\n", drv->mynumber + 8);
        }
    }
#endif
}

static int gidle_rom_ok(diskunit_context_t *drv)
{
    uint32_t h = 0x811c9dc5u;
    unsigned int a;

    for (a = 0xebff; a <= 0xec9d; a++) {
        uint8_t b = (a == 0xec05 || a == 0xec06) ? 0 : drv->trap_rom[a & 0x7fff];
        h = (h ^ b) * 0x01000193u;
    }
    for (a = 0xdf93; a <= 0xdf9d; a++) {
        h = (h ^ drv->trap_rom[a & 0x7fff]) * 0x01000193u;
    }
    return h == GIDLE_ROM_HASH;
}

/* Would the next pass call $D313 (close the channels after a write protect change, at $EC55/$EC66)?
   The ROM's own count at $EC07-$EC3C, done here on the same RAM bytes: open channels (from the channel
   table, the buffer's $A7/$AE entry and the drive number at $025B) and jobs (bit 7 of $00-$04), per drive
   number 0/1 into $6F/$70. Only when $1C or $1D is set; that is rare. */
static int gidle_closes(const uint8_t *ram)
{
    unsigned int n0 = 0, n1 = 0, i;

    if ((ram[0x1c] | ram[0x1d]) == 0) {
        return 0;
    }
    for (i = 0; i <= 14; i++) {
        unsigned int c = ram[0x22b + i], v;
        if (c == 0xff) {
            continue;
        }
        c &= 0x3f;
        v = ram[0xa7 + c];
        if (v & 0x80) {
            v = ram[0xae + c];
        }
        v &= 0xbf;
        if (ram[0x25b + v] & 1) {
            n1++;
        } else {
            n0++;
        }
    }
    for (i = 0; i <= 4; i++) {
        if (ram[i] & 0x80) {
            if (ram[i] & 1) {
                n1++;
            } else {
                n0++;
            }
        }
    }
    return (n0 != 0 && ram[0x1c] != 0) || (n1 != 0 && ram[0x1d] != 0);
}

/* compares n bytes at src with the record's copy, and stores them there: non-zero if they differed.
   Longword loads at any address (the 68020+ and x86 allow them; the source is at least 2-aligned on the
   68k), so the loop stays at a load, a compare and a store per longword. */
typedef uint32_t __attribute__((may_alias, aligned(1))) gidle_u32_t;
static uint32_t gidle_cs(uint32_t *rec, const uint8_t *src, unsigned int n)
{
    const gidle_u32_t *s = (const gidle_u32_t *)src;
    uint32_t df = 0, v;
    unsigned int i;

    for (i = n / 4; i != 0; i--) {
        v = *s++;
        df |= v ^ *rec;
        *rec++ = v;
    }
    if (n & 3) {
        const uint8_t *b = (const uint8_t *)s;
        v = 0;
        for (i = 0; i < (n & 3); i++) {
            v |= (uint32_t)b[i] << (8 * i);
        }
        df |= v ^ *rec;
        *rec = v;
    }
    return df;
}

/* the state a pass depends on, compared with the record of the last arrival and stored in its place */
static uint32_t gidle_take(gidle_rec_t *r, diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    const drive_t *d = drv->drives[0];
    const uint8_t *v2 = (const uint8_t *)drv->via2;
    const mos6510_regs_t *g = &cpu->cpu_regs;
    uint32_t df, *w = r->bulk;
    uint8_t sync = rotation_sync_found(drv->drives[0]);
    unsigned int i;

    df = (uint32_t)(r->bank_base != cpu->d_bank_base);
    r->bank_base = cpu->d_bank_base;
#define GIDLE_CS1(f, val) do { df |= (uint32_t)(r->f ^ (val)); r->f = (val); } while (0)
    GIDLE_CS1(pc, g->pc);
    GIDLE_CS1(opinfo, cpu->last_opcode_info);
    GIDLE_CS1(opaddr, cpu->last_opcode_addr);
    GIDLE_CS1(bank_start, cpu->d_bank_start);
    GIDLE_CS1(bank_limit, cpu->d_bank_limit);
    GIDLE_CS1(rmw, cpu->rmw_flag);
    GIDLE_CS1(a, g->a);
    GIDLE_CS1(x, g->x);
    GIDLE_CS1(y, g->y);
    GIDLE_CS1(sp, g->sp);
    GIDLE_CS1(p, g->p);
    GIDLE_CS1(n, g->n);
    GIDLE_CS1(z, g->z);
    GIDLE_CS1(last_data, cpu->cpu_last_data);
    GIDLE_CS1(sync, sync);
#undef GIDLE_CS1
    for (i = 0; i < 5; i++) {
        unsigned int n = gidle_ram_blk[i][1] - gidle_ram_blk[i][0];
        df |= gidle_cs(w, drv->drive_ram + gidle_ram_blk[i][0], n);
        w += n / 4;
    }
    df |= gidle_cs(w, (const uint8_t *)d, GIDLE_D0);
    w += GIDLE_R4(GIDLE_D0) / 4;
    df |= gidle_cs(w, (const uint8_t *)d + GIDLE_D1, GIDLE_DN);
    w += GIDLE_R4(GIDLE_DN) / 4;
    df |= gidle_cs(w, v2, GIDLE_V0);
    w += GIDLE_R4(GIDLE_V0) / 4;
    df |= gidle_cs(w, v2 + GIDLE_V1, GIDLE_VN);
    return df;
}

/* kept out of the CPU core: called only at the JMP $EBFF at $EC9B */
static void __attribute__((noinline)) gidle_arrival(diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    unsigned int u = drv->mynumber;
    drive_t *d = drv->drives[0];
    gidle_rec_t *r = &gidle_rec[u];
    const uint8_t *ram = drv->drive_ram;
    CLOCK clk = *(drv->clk_ptr), p, limit, k, kp, na, v2r, led;
    unsigned long ev;
    uint32_t df;
    int ok, mv2, mled;

#ifdef GIDLE_STATS
    if (!gidle_registered) {
        gidle_registered = 1;
        atexit(gidle_report);
    }
    gidle_narrivals[u]++;
#endif
#ifdef GIDLE_SHADOW
    if (gidle_armed[u] && clk >= gidle_target[u]) {
        gidle_armed[u] = 0;
        gidle_full_take(&gidle_live[u], drv, cpu);
        memset(&gidle_check, 0, sizeof(gidle_check));
        gidle_take(&gidle_check, drv, cpu);
        gidle_check.clk = clk;
        gidle_check.next_alarm = alarm_context_next_pending_clk(cpu->alarm_context);
        gidle_check.events = gidle_events[u];
        gidle_check.v2_read_clk = drv->via2->read_clk;
        gidle_check.led_change_clk = d->led_last_change_clk;
        if (clk == gidle_target[u] && gidle_full_same(&gidle_live[u], &gidle_pred[u])
            && memcmp(&gidle_check, &gidle_shifted[u], sizeof(gidle_rec_t)) == 0) {
            gidle_ok[u]++;
        } else if (++gidle_bad[u] <= 10) {
            fprintf(stderr, "gidle shadow: unit %u MISMATCH at clk %llu (target %llu)\n", u + 8,
                    (unsigned long long)clk, (unsigned long long)gidle_target[u]);
        }
    }
#endif

    /* the loop pass is pure: motor off, no disk change under way, no error LED flashing ($026C), no
       ATN pending ($7C), nothing pending, no watchpoints, the stock loop in the ROM, no JSR $D313 */
    if (!(drv->type == DRIVE_TYPE_1541 || drv->type == DRIVE_TYPE_1541II || drv->type == DRIVE_TYPE_1540)
        || (d->byte_ready_active & BRA_MOTOR_ON) != 0
        || d->attach_clk != 0 || d->detach_clk != 0 || d->attach_detach_clk != 0
        || ram[0x26c] != 0 || ram[0x7c] != 0
        || cpu->int_status->global_pending_int != IK_NONE
        || cpu->is_jammed
        || drv->cpud->read_func_ptr != drv->cpud->read_tab[0]
        || drv->cpud->store_func_ptr != drv->cpud->store_tab[0]) {
#ifdef GIDLE_STATS
        gidle_why[u][(d->byte_ready_active & BRA_MOTOR_ON) ? 0 : ram[0x26c] ? 1 : ram[0x7c] ? 2
                     : (d->attach_clk | d->detach_clk | d->attach_detach_clk) ? 4
                     : cpu->int_status->global_pending_int != IK_NONE ? 5 : 6]++;
#endif
        gidle_have[u] = 0;
        return;
    }
    if (gidle_romok[u] == 0 || gidle_romtype[u] != drv->type) {   /* once per reset, type or snapshot */
        gidle_romok[u] = gidle_rom_ok(drv) ? 1 : 2;
        gidle_romtype[u] = drv->type;
    }
    if (gidle_romok[u] != 1 || gidle_closes(ram)) {
#ifdef GIDLE_STATS
        gidle_why[u][gidle_romok[u] != 1 ? 6 : 3]++;
#endif
        gidle_have[u] = 0;
        return;
    }

    /* the same state as one pass ago, with no alarm or interrupt in between */
#ifdef GIDLE_STATS
    gidle_ncompares[u]++;
#endif
    na = alarm_context_next_pending_clk(cpu->alarm_context);
    ev = gidle_events[u];
    v2r = drv->via2->read_clk;
    led = d->led_last_change_clk;
    df = gidle_take(r, drv, cpu);
    p = clk - r->clk;
    mv2 = v2r != r->v2_read_clk;
    mled = led != r->led_change_clk;
    ok = gidle_have[u] && df == 0 && clk > r->clk && ev == r->events && na == r->next_alarm && na > clk
         && (!mv2 || v2r - r->v2_read_clk == p) && (!mled || led - r->led_change_clk == p);
    r->clk = clk;
    r->next_alarm = na;
    r->events = ev;
    r->v2_read_clk = v2r;
    r->led_change_clk = led;
    gidle_have[u] = 1;
    if (!ok) {
        return;
    }

    /* whole passes, up to the next alarm or the end of the slice */
    limit = na < cpu->stop_clk ? na : cpu->stop_clk;
    if (limit <= clk) {
        return;
    }
    k = (limit - clk) / p;
    if (k == 0) {
        return;
    }
    kp = k * p;

#ifdef GIDLE_SHADOW
    if (gidle_armed[u]) {
        return;
    }
    gidle_full_take(&gidle_keep[u], drv, cpu);
#endif
    *(drv->clk_ptr) = clk + kp;
#ifndef GIDLE_PLANT   /* shadow test: a skip that forgets one clock must be caught */
    if (mv2) {
        drv->via2->read_clk += kp;
    }
#endif
    if (mled) {
        d->led_last_change_clk += kp;
        if (d->led_status) {
            d->led_active_ticks += kp;
        }
    }
#ifdef GIDLE_STATS
    gidle_nskips[u]++;
    gidle_nskipped[u] += kp;
    if (getenv("GIDLE_TRACE") != NULL && gidle_nskips[u] % 200 == 0) {
        fprintf(stderr, "gidle trace: clk %llu P %llu k %llu alarm +%lld stop +%lld\n", (unsigned long long)clk,
                (unsigned long long)p, (unsigned long long)k, (long long)(na - clk),
                (long long)(cpu->stop_clk - clk));
    }
#endif
    /* the state now is the record moved on by k passes: keep it so, and the next pass can be checked
       against it and the next stretch skipped without two fresh passes */
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_pred[u], drv, cpu);
    gidle_full_put(&gidle_keep[u], drv, cpu);
    gidle_armed[u] = 1;
    gidle_target[u] = clk + kp;
    gidle_shifted[u] = *r;
    r = &gidle_shifted[u];
#endif
    r->clk += kp;
    if (mv2) {
        r->v2_read_clk += kp;
    }
    if (mled) {
        r->led_change_clk += kp;
    }
}

/* ---- G-idle 3: the 1541's ATN-service wait, $E87B-$E882 ----
   E87B LDA $1800 / BPL $E8D7 / AND #$04 / BNE $E87B, after the SEI at $E85B: the drive waits for the C64 to
   let go of CLK while ATN is held. Games that leave ATN asserted after their loader (Bounder) keep the drive
   here all game, 11 cycles a pass, a VIA1 read each. A pass reads only VIA1 port B, whose value comes from
   VIA1's own registers and the IEC bus as the drive sees it (iecbus->drv_port, changed only by a C64 $DD00
   write, which first brings the drive up to the C64's clock, or by the drive's own writes, which this loop
   makes none of). The read also clears VIA1's CB1/CB2 flags (the same after the first pass) and moves the
   VIA1 read clock along; it would update the VIA's IRQ line only with CB1/CB2 interrupts enabled (checked).
   Same proof as G-idle 1/2: two arrivals from the BNE at $E882, exactly 11 cycles apart, the same state in
   all a pass reads (CPU, VIA1, drive_t, the bus byte, the interrupt lines) and no alarm or interrupt in
   between: every further pass is the same one, up to the next alarm or the end of the slice. An IRQ
   pending is allowed only while the I flag is set (the CPU does not look at it then). */
static const uint8_t gatn_rom[9] = { 0xad, 0x00, 0x18, 0x10, 0x57, 0x29, 0x04, 0xd0, 0xf7 };
#define GATN_BULK (GIDLE_R4(GIDLE_D0) + GIDLE_R4(GIDLE_DN) + GIDLE_R4(GIDLE_V0) + GIDLE_R4(GIDLE_VN))
typedef struct gatn_rec_s {
    CLOCK clk;
    CLOCK next_alarm;
    unsigned long events;
    CLOCK v1_read_clk, led_change_clk;
    /* compared */
    uint8_t *bank_base;
    unsigned int pc, opinfo, opaddr, bank_start, bank_limit;
    int rmw;
    uint8_t a, x, y, sp, p, n, z, last_data, port, gpi, pad[2];
    uint32_t bulk[GATN_BULK / 4];
} gatn_rec_t;
static gatn_rec_t gatn_rec[NUM_DISK_UNITS];
#ifdef GIDLE_STATS
static unsigned long gatn_narr[NUM_DISK_UNITS], gatn_nskips[NUM_DISK_UNITS], gatn_ncmp[NUM_DISK_UNITS];
static unsigned long long gatn_nskipped[NUM_DISK_UNITS];
static unsigned long gatn_why[NUM_DISK_UNITS][6];   /* disk change, interrupt, CB IRQ enabled, ROM, period, other */
static void gatn_report(void)
{
    unsigned int u;
    for (u = 0; u < NUM_DISK_UNITS; u++) {
        if (gatn_narr[u]) {
            fprintf(stderr, "gatn: unit %u: %lu ATN-wait passes seen, %lu skips, %llu cycles skipped (not looked at: disk change %lu, int %lu, CB irq %lu, ROM %lu, period %lu, other %lu), %lu compares\n",
                    u + 8, gatn_narr[u], gatn_nskips[u], gatn_nskipped[u], gatn_why[u][0], gatn_why[u][1],
                    gatn_why[u][2], gatn_why[u][3], gatn_why[u][4], gatn_why[u][5], gatn_ncmp[u]);
        }
    }
}
#define GATN_WHY(u, i) (gatn_why[u][i]++)
#else
#define GATN_WHY(u, i)
#endif

static void __attribute__((noinline)) gatn_arrival(diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    unsigned int u = drv->mynumber;
    drive_t *d = drv->drives[0];
    gatn_rec_t *r = &gatn_rec[u];
    const mos6510_regs_t *g = &cpu->cpu_regs;
    via_context_t *v1 = drv->via1d1541;
    const uint8_t *v1b = (const uint8_t *)v1;
    CLOCK clk = *(drv->clk_ptr), p, limit, k, kp, na, v1r, led;
    unsigned long ev;
    unsigned int gpi, i;
    uint32_t df, *w;
    uint8_t port;
    int ok, mled;

#ifdef GIDLE_STATS
    if (!gidle_registered) {
        gidle_registered = 1;
        atexit(gidle_report);
    }
    if (gatn_narr[u]++ == 0) {
        atexit(gatn_report);
    }
#endif
#ifdef GIDLE_SHADOW
    if (gidle_armed[u] && clk >= gidle_target[u]) {
        gidle_armed[u] = 0;
        gidle_full_take(&gidle_live[u], drv, cpu);
        if (clk == gidle_target[u] && gidle_full_same(&gidle_live[u], &gidle_pred[u])) {
            gidle_ok[u]++;
        } else if (++gidle_bad[u] <= 10) {
            fprintf(stderr, "gatn shadow: unit %u MISMATCH at clk %llu (target %llu)\n", u + 8,
                    (unsigned long long)clk, (unsigned long long)gidle_target[u]);
        }
    }
#endif
    gpi = cpu->int_status->global_pending_int;
    /* the motor may run (Bounder's loader leaves it on): nothing in a pass calls the disk model (VIA1 port
       B on a 1541 never does, and no instruction of the loop reads the V flag), and the model catches up
       lazily from its own clock at the next VIA2 read or V-flag use, over the same span skipped or not */
    if (!(drv->type == DRIVE_TYPE_1541 || drv->type == DRIVE_TYPE_1541II || drv->type == DRIVE_TYPE_1540)
        || d->attach_clk != 0 || d->detach_clk != 0 || d->attach_detach_clk != 0
        || (gpi != IK_NONE && (!(g->p & P_INTERRUPT) || (gpi & ~(IK_IRQ | IK_IRQPEND)) != 0))
        || (v1->ier & (VIA_IM_CB1 | VIA_IM_CB2)) != 0
        || cpu->is_jammed
        || drv->cpud->read_func_ptr != drv->cpud->read_tab[0]
        || drv->cpud->store_func_ptr != drv->cpud->store_tab[0]) {
#ifdef GIDLE_STATS
        GATN_WHY(u, (d->attach_clk | d->detach_clk | d->attach_detach_clk) ? 0 : gpi != IK_NONE ? 1
                    : (v1->ier & (VIA_IM_CB1 | VIA_IM_CB2)) ? 2 : 5);
#endif
        gatn_have[u] = 0;
        return;
    }
    if (gatn_romok[u] == 0) {   /* once per reset or snapshot load */
        gatn_romok[u] = memcmp(&drv->trap_rom[0xe87b & 0x7fff], gatn_rom, sizeof(gatn_rom)) == 0 ? 1 : 2;
    }
    if (gatn_romok[u] != 1) {
        GATN_WHY(u, 3);
        gatn_have[u] = 0;
        return;
    }
#ifdef GIDLE_STATS
    gatn_ncmp[u]++;
#endif
    na = alarm_context_next_pending_clk(cpu->alarm_context);
    ev = gidle_events[u];
    v1r = v1->read_clk;
    led = d->led_last_change_clk;
    port = iecbus.drv_port;   /* what read_prb ORs in: on the C64 the drive's bus pointer is &iecbus */

    df = (uint32_t)(r->bank_base != cpu->d_bank_base);
    r->bank_base = cpu->d_bank_base;
#define GATN_CS1(f, val) do { df |= (uint32_t)(r->f ^ (val)); r->f = (val); } while (0)
    GATN_CS1(pc, g->pc);
    GATN_CS1(opinfo, cpu->last_opcode_info);
    GATN_CS1(opaddr, cpu->last_opcode_addr);
    GATN_CS1(bank_start, cpu->d_bank_start);
    GATN_CS1(bank_limit, cpu->d_bank_limit);
    GATN_CS1(rmw, cpu->rmw_flag);
    GATN_CS1(a, g->a);
    GATN_CS1(x, g->x);
    GATN_CS1(y, g->y);
    GATN_CS1(sp, g->sp);
    GATN_CS1(p, g->p);
    GATN_CS1(n, g->n);
    GATN_CS1(z, g->z);
    GATN_CS1(last_data, cpu->cpu_last_data);
    GATN_CS1(port, port);
    GATN_CS1(gpi, (uint8_t)gpi);
#undef GATN_CS1
    w = r->bulk;
    df |= gidle_cs(w, (const uint8_t *)d, GIDLE_D0);
    w += GIDLE_R4(GIDLE_D0) / 4;
    df |= gidle_cs(w, (const uint8_t *)d + GIDLE_D1, GIDLE_DN);
    w += GIDLE_R4(GIDLE_DN) / 4;
    df |= gidle_cs(w, v1b, GIDLE_V0);
    w += GIDLE_R4(GIDLE_V0) / 4;
    df |= gidle_cs(w, v1b + GIDLE_V1, GIDLE_VN);

    p = clk - r->clk;
    mled = led != r->led_change_clk;
    ok = gatn_have[u] && df == 0 && p == 11 && ev == r->events && na == r->next_alarm && na > clk
         && v1r - r->v1_read_clk == p && (!mled || led - r->led_change_clk == p);
    if (gatn_have[u] && df == 0 && p != 11 && clk > r->clk) {
        GATN_WHY(u, 4);
    }
    r->clk = clk;
    r->next_alarm = na;
    r->events = ev;
    r->v1_read_clk = v1r;
    r->led_change_clk = led;
    gatn_have[u] = 1;
    if (!ok) {
        return;
    }
    limit = na < cpu->stop_clk ? na : cpu->stop_clk;
    if (limit <= clk) {
        return;
    }
    k = (limit - clk) / p;
    if (k == 0) {
        return;
    }
    kp = k * p;
#ifdef GIDLE_SHADOW
    if (gidle_armed[u]) {
        return;
    }
    gidle_full_take(&gidle_keep[u], drv, cpu);
#endif
    *(drv->clk_ptr) = clk + kp;
#ifndef GIDLE_PLANT
    v1->read_clk += kp;
#endif
    if (mled) {
        d->led_last_change_clk += kp;
        if (d->led_status) {
            d->led_active_ticks += kp;
        }
    }
#ifdef GIDLE_STATS
    gatn_nskips[u]++;
    gatn_nskipped[u] += kp;
#endif
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_pred[u], drv, cpu);
    gidle_full_put(&gidle_keep[u], drv, cpu);
    gidle_armed[u] = 1;
    gidle_target[u] = clk + kp;
    r->clk = clk;   /* the real passes run on: the record stays at this arrival */
    (void)i;
    return;
#endif
    r->clk += kp;
    r->v1_read_clk += kp;
    if (mled) {
        r->led_change_clk += kp;
    }
    (void)i;
}
'''

# ---- drivecpu.c: G-idle, exact skipping of the 1541's idle DOS loop ----
# Idea from Frodo (Christian Bauer): the 1541 is idle at the end of its DOS main loop, at the JMP $EBFF at
# $EC9B, when no error LED is flashing ($026C) and no ATN is pending ($7C). Frodo stops the drive CPU
# there until an interrupt; that moves the drive's timing. Here nothing is guessed: a pass of the loop
# ($EBFF-$EC9B) reads only RAM, the ROM and VIA2 port B, and with the motor off and no disk change under
# way port B reads the same at any time. So when two passes in a row start from the same state in all a
# pass can read (CPU, the RAM bytes the loop reads, VIA2, drive_t, next alarm; G-idle 2, see GIDLE_C) with
# no alarm or interrupt in between, every further pass is the same one again, P cycles long. The drive clock then moves on by whole passes,
# never past the next alarm (VIA timers, the controller IRQ) or the end of the slice the C64 gave the
# drive (any C64 IEC change or ATN edge comes after that), and the passes after it run normally. The
# few values a pass moves along (VIA read clocks, LED clocks) move on by the same whole passes.
d = rep(d, "void drivecpu_reset_clk(diskunit_context_t *drv)\n{",
        GIDLE_C + "\nvoid drivecpu_reset_clk(diskunit_context_t *drv)\n{")
d = rep(d, """#define DRIVE_FETCH_LAST(b) (cpu->cpu_last_data = (b))
""", """#define DRIVE_FETCH_LAST(b) (cpu->cpu_last_data = (b))
#define DRIVE_JMP_HOOK(from) do { if (__builtin_expect((from) == 0xec9b && reg_pc == 0xebff, 0)) { gidle_arrival(drv, cpu); } } while (0)
#define DRIVE_EVENT() (gidle_events[drv->mynumber]++)
#define DRIVE_BRANCH_HOOK() do { if (__builtin_expect(reg_pc == 0xe87b, 0)) { gatn_arrival(drv, cpu); } } while (0)
""")
d = rep(d, """static void cpu_reset(diskunit_context_t *drv)
{
    int preserve_monitor;
""", """static void gidle_forget(diskunit_context_t *drv);

static void cpu_reset(diskunit_context_t *drv)
{
    int preserve_monitor;

    gidle_forget(drv);   /* a reset from the C64 or a ROM change: start again */
""")
d = rep(d, """void drivecpu_reset(diskunit_context_t *drv)
{
    int preserve_monitor;
""", """void drivecpu_reset(diskunit_context_t *drv)
{
    int preserve_monitor;

    gidle_forget(drv);
""")
if mode:
    d = "#define GIDLE_STATS 1\n" + d
if mode.startswith("shadow"):
    d = "#define GIDLE_SHADOW 1\n" + d
if mode == "shadowplant":
    d = "#define GIDLE_PLANT 1\n" + d
wr("drivecpu.c", HEAD % "drive/drivecpu.c" + d)
