"""fast1541.py [--up <dir>] <VICE src dir> <out dir> [test mode]: AmiC64's faster True 1541, as patched copies of four KVICE files.

KVICE itself is never changed: this writes copies into the build dir, and fast1541.cmake swaps them in.
Every change gives the same emulation, bit for bit (checked with the frame hash on the drive regression
set, tools/phase2/drive_regress.sh):

rotation.c        the .g64 read-circuit loop keeps its state in locals for the whole call and works out whole
                  bit cells in one go where VICE takes 6-7 passes (lockstep-proven, fast1541_lockstep.sh); the 300 RPM
                  reference count (a 64-bit division by the RPM) is cached per drive and worked out
                  again only when the RPM changes; the simple (.d64) path's rpm scale likewise; the
                  AMIGA_M68K wobble step comes from a table of the same truncated values (no 64-bit
                  division in libgcc at every rotation call); rotation_quick(): the usual .d64 read call in
                  32-bit sums with its state in locals (lockstep-proven, the synclock mode)
memiec.c          the 1540/1541/1541-II RAM and ROM pages get fetch limits, so the drive CPU reads its
                  opcodes straight from memory instead of through 2-3 table calls an instruction
6510core_drive.c  6510core.c for the drive only: that direct fetch sets the open-bus latch
                  (cpu_last_data) to the last byte fetched, as the table reads do
drivecpu.c        includes 6510core_drive.c; zero page, stack and RAM ($0000-$07FF) loads and stores of
                  the 1540/1541/1541-II go straight to drive_ram, setting the latch as the handlers do,
                  when no monitor watchpoints are on; G-idle: whole passes of the DOS idle loop that are
                  proven to repeat are skipped up to the next alarm or the end of the slice (idea from
                  Frodo, Christian Bauer; exact here, see the notes at GIDLE_C); G-idle 4: the same for any
                  loop that only waits for the C64 or an interrupt (glp_try()); G-idle 5: the same for loops
                  that wait for a sync mark on a .d64 (the disk turns as before, rotation_sync_wait())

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
# checks it against the passes run for real; "shadowplant" is shadow with a planted fault in the skip;
# "lockstep" runs the .g64 read loop both ways at every call and compares (fast1541_lockstep.sh),
# "lockplant" is lockstep with a planted fault in the whole bit cells (must be caught);
# "synclock" does each sync wait of G-idle 5 both ways and compares, "syncplant" has a planted fault in it;
# "digest" hashes the drive's state after every slice of its CPU, "digestold" the same with KVICE's own CPU loop
# (the hashes must be equal), "digestplant" has a planted fault (they must differ): drvloop_test.sh; "oldloop" is KVICE's loop alone, for timing
mode = args[2] if len(args) > 2 else ""
if mode not in ("", "stats", "shadow", "shadowplant", "lockstep", "lockplant", "synclock", "syncplant",
                "digest", "digestold", "digestplant", "oldloop"):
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

# .g64 read loop, whole bit cells: the loop below takes one pass per event (the next bit cell, UE7 carry, flux
# filter time, random flux reversal, SO delay or the end of the request, whichever is nearest), 6-7 passes a
# bit cell, each with the whole min-chain and all the updates. Every rule of a pass is the same whatever the
# pass lengths are (each event lands on the last cycle of its pass), except one: a random flux reversal
# (fr_randcount running out) reloads UE7 and then adds the whole pass length to it. So a span with no random
# flux reversal in it can be worked out in one go, from the cycle counts alone:
# - the next bit cell is the first cycle k with accum + k * cyc_sum_frv >= count_new_bitcell
#   (q + (accum < r) right after a bit cell, with q, r = count_new_bitcell / cyc_sum_frv, % once a call)
# - a 1 read at the bit cell before sets the flux filter to 39, so the filter's flux reversal comes at the
#   first cycle (reloading UE7, UF4 and the random count, then counting that cycle): nothing else can be
#   pending then; otherwise the filter has nothing to do and fr_randcount must outlast the span
# - UE7 carries come every 16 - dcba cycles from 16 - ue7; the shifter moves at the carries where UF4 & 3
#   becomes 2, with the same code as the loop (a byte's SO delay from that carry's cycle_index); a pending
#   SO delay fires if it runs out by then, as the loop's pass order has it
# The span stops at the bit cell (which is then read, as the loop does) or at the end of the request. Spans
# that do not qualify (a random flux reversal due, a bit cell over 255 cycles away, odd state) run the
# loop's own passes. Proof: fast1541_lockstep.sh (each call run both ways, the whole state compared).
s = rep(s, """        const int bra = (dptr->byte_ready_active & BRA_BYTE_READY) != 0;
""", """        const int bra = (dptr->byte_ready_active & BRA_BYTE_READY) != 0;
        const uint32_t cell_q = count_new_bitcell / cyc_sum_frv, cell_r = count_new_bitcell % cyc_sum_frv;
        const int cell_p = 16 - ue7_dcba;
""")
s = rep(s, """            /* calculate how much cycles can we do in one single pass */
            todo = 1;
            delta = count_new_bitcell - accum;""", """            /* AmiC64 (fast1541.py): the span up to the next bit cell (or the end of the request) in one go */
            if (FAST1541_CELL && accum < count_new_bitcell && so_delay >= 0 && ue7_counter >= 0 && ue7_counter < 16
                && cell_p > 0 && (filter_last_state == filter_state ? fr_randcount != 0 : filter_counter == 39)) {
                uint32_t cl, sp;
                cl = accum < cyc_sum_frv ? cell_q + (accum < cell_r)
                     : (count_new_bitcell - accum + cyc_sum_frv - 1) / cyc_sum_frv;
                sp = ref_cycles < (CLOCK)cl ? (uint32_t)ref_cycles : cl;
                if (cl <= 255 && (filter_last_state != filter_state || fr_randcount > sp)) {
                    int u, f, k, j, so_t = 0;
                    if (filter_last_state != filter_state) {
                        /* the filter's flux reversal at the first cycle */
                        filter_last_state = filter_state;
                        u = ue7_dcba;
                        uf4_counter = 0;
                        fr_randcount = ((XS_NEXT() >> 16) % 31) + 289 - (sp - 1);
                        filter_counter = 39 + (int)sp;
                    } else {
                        u = ue7_counter;
                        fr_randcount -= sp;
                        filter_counter += (int)sp;
                    }
                    f = 16 - u;
                    k = (int)sp >= f ? 1 + ((int)sp - f) / cell_p : 0;
                    for (j = ((1 - uf4_counter) & 3) + 1; j <= k; j += 4) {
                        const int uf4 = (uf4_counter + j) & 0xf;
                        last_read_data = ((last_read_data << 1) & 0x3fe) | (((uf4 + 0x1c) >> 4) & 0x01);
                        write_flux = last_write_data & 0x80;
                        last_write_data <<= 1;
                        if (last_read_data == 0x3ff) {
                            bit_counter = 0;
                        } else if (++bit_counter == 8) {
                            bit_counter = 0;
                            dptr->GCR_read = (uint8_t) last_read_data;
                            last_write_data = dptr->GCR_read;
                            if (bra) {
                                const int tc = f + (j - 1) * cell_p;
                                if (so_delay && so_t + so_delay <= tc) {
                                    dptr->byte_ready_edge = 1;
                                    dptr->byte_ready_level = 1;
                                }
                                so_delay = 16 - ((cycle_index + (uint32_t)(tc - 1)) & 15);
                                if (so_delay < 10) {
                                    so_delay += 16;
                                }
                                so_t = tc;
                            }
                        }
                    }
                    if (k) {
                        uf4_counter = (uf4_counter + k) & 0xf;
                        ue7_counter = ue7_dcba + ((int)sp - f - (k - 1) * cell_p);
                    } else {
                        ue7_counter = u + (int)sp;
                    }
                    if (so_delay) {
                        if (so_t + so_delay <= (int)sp) {
                            so_delay = 0;
                            dptr->byte_ready_edge = 1;
                            dptr->byte_ready_level = 1;
                        } else {
                            so_delay = so_t + so_delay - (int)sp;
                        }
                    }
                    accum += cyc_sum_frv * sp;
                    if (sp == cl) {
                        accum -= count_new_bitcell;
                        if (read_next_bit(dptr)) {
                            filter_counter = 39;
                            filter_state = filter_state ^ 1;
                        }
                    }
                    cycle_index += sp;
                    ref_cycles -= sp;
                    continue;
                }
            }
            /* calculate how much cycles can we do in one single pass */
            todo = 1;
            delta = count_new_bitcell - accum;""")
if mode == "lockplant":
    s = rep(s, "                        ue7_counter = u + (int)sp;\n", "                        ue7_counter = u + (int)sp + (sp == 7);\n")
if mode in ("lockstep", "lockplant"):
    # every call of the read loop run twice from the same state, VICE's passes and the whole bit cells; the
    # whole rotation state and drive_t must come out the same (the passes' result is the one kept)
    s = rep(s, "static void rotation_1541_gcr(drive_t *dptr, CLOCK ref_cycles)\n{",
            "static int fast1541_cell_on = 1;\n#define FAST1541_CELL fast1541_cell_on\n"
            "static void rotation_1541_gcr_inner(drive_t *dptr, CLOCK ref_cycles)\n{")
    s = rep(s, "static void rotation_1541_gcr_cycle(drive_t *dptr)\n{", """#include <stdio.h>
#include <string.h>
static unsigned long fast1541_calls, fast1541_bad;
static void fast1541_report(void)
{
    fprintf(stderr, "fast1541 lockstep: %lu calls, %lu mismatches\\n", fast1541_calls, fast1541_bad);
}
static void rotation_1541_gcr(drive_t *dptr, CLOCK ref_cycles)
{
    unsigned int dnr = dptr->diskunit->mynumber;
    rotation_t r0, r1;
    drive_t d0, d1;

    if (!dptr->read_write_mode) {
        rotation_1541_gcr_inner(dptr, ref_cycles);
        return;
    }
    if (fast1541_calls++ == 0) {
        atexit(fast1541_report);
    }
    memcpy(&r0, &rotation[dnr], sizeof r0);
    memcpy(&d0, dptr, sizeof d0);
    fast1541_cell_on = 0;
    rotation_1541_gcr_inner(dptr, ref_cycles);
    memcpy(&r1, &rotation[dnr], sizeof r1);
    memcpy(&d1, dptr, sizeof d1);
    memcpy(&rotation[dnr], &r0, sizeof r0);
    memcpy(dptr, &d0, sizeof d0);
    fast1541_cell_on = 1;
    rotation_1541_gcr_inner(dptr, ref_cycles);
    if (memcmp(&rotation[dnr], &r1, sizeof r1) != 0 || memcmp(dptr, &d1, sizeof d1) != 0) {
        if (fast1541_bad++ < 10) {
            fprintf(stderr, "fast1541 lockstep MISMATCH at call %lu (ref_cycles %lu)\\n",
                    fast1541_calls, (unsigned long)ref_cycles);
        }
    }
    memcpy(&rotation[dnr], &r1, sizeof r1);    /* go on with the passes' result */
    memcpy(dptr, &d1, sizeof d1);
}

static void rotation_1541_gcr_cycle(drive_t *dptr)
{""")
else:
    # AMIC64_CELL_SWITCH (AMIC64_ROTX2 test builds): AMIC64_CELL=0 runs VICE's passes, for A/B timing
    s = rep(s, "static void rotation_1541_gcr(drive_t *dptr, CLOCK ref_cycles)\n{",
            "#ifdef AMIC64_CELL_SWITCH\nextern int amic64_cell_on;\n#define FAST1541_CELL amic64_cell_on\n"
            "#else\n#define FAST1541_CELL 1\n#endif\n"
            "static void rotation_1541_gcr(drive_t *dptr, CLOCK ref_cycles)\n{")

# simple path: rpm scale cached per (rpm, wobble_factor)
s = rep(s, """    tmp += ((long)dptr->wobble_factor * 1000000L) / 3200000L;
    tmp *= 30000UL;
    tmp /= dptr->rpm;
    rpmscale = (unsigned long)(tmp);
""", """    rpmscale = simple_rpmscale(dptr);
""")
s = rep(s, "    uint64_t tmp = 1000000UL;\n    unsigned long rpmscale;\n", "    unsigned long rpmscale;\n")
s = rep(s, """/*******************************************************************************
 * very simple and fast emulation for perfect images like those coming from
""", """static inline unsigned long simple_rpmscale(drive_t *dptr)
{
    static int c_rpm[NUM_DISK_UNITS] = { -1, -1, -1, -1 }, c_wob[NUM_DISK_UNITS];
    static unsigned long c_scale[NUM_DISK_UNITS];
    unsigned int u = dptr->diskunit->mynumber;

    if (dptr->rpm != c_rpm[u] || dptr->wobble_factor != c_wob[u]) {
        uint64_t tmp = 1000000UL;

        tmp += ((long)dptr->wobble_factor * 1000000L) / 3200000L;
        tmp *= 30000UL;
        tmp /= dptr->rpm;
        c_scale[u] = (unsigned long)(tmp);
        c_rpm[u] = dptr->rpm;
        c_wob[u] = dptr->wobble_factor;
    }
    return c_scale[u];
}

/*******************************************************************************
 * very simple and fast emulation for perfect images like those coming from
""")

# AMIGA_M68K wobble: the phase step from a table (cycle counts below 256), same truncation
s = rep(s, """    rot->wobble_phase += (uint32_t)(((uint64_t)cpu_cycles
                                     * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);""",
        """    if (cpu_cycles < 256) {
        if (dptr->wobble_frequency != wobble_step_freq) {
            for (i = 0; i < 256; i++) {
                wobble_step[i] = (uint32_t)(((uint64_t)i * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);
            }
            wobble_step_freq = dptr->wobble_frequency;
        }
        rot->wobble_phase += wobble_step[cpu_cycles];
    } else {
        rot->wobble_phase += (uint32_t)(((uint64_t)cpu_cycles
                                         * (uint32_t)dptr->wobble_frequency * 4294967UL) / 1000000UL);
    }""")
s = rep(s, "static int wobble_sine_ready = 0;\n", "static int wobble_sine_ready = 0;\n"
        "static uint32_t wobble_step[256];          /* AmiC64: the phase step of 0-255 cycles, for one frequency */\n"
        "static int wobble_step_freq = -1;\n")

# simple path, reading, less than 256 cycles since the last call (nearly every call): the wobble step and the bits in one
# go with 32-bit sums and the state in locals. Everything else takes VICE's way. synclock checks each call both ways.
s = rep(s, """/*******************************************************************************
 * Rotate the disk according to the current value of `drive_clk[]'.
""", """static inline int rotation_quick(drive_t *dptr, rotation_t *rptr)
{
    const CLOCK clk = *(dptr->diskunit->clk_ptr);
    const uint32_t delta = (uint32_t)clk - (uint32_t)rptr->rotation_last_clk;
    const uint8_t *trk = dptr->GCR_track_start_ptr;
    uint32_t accum, scale;

    if (delta >= 256 || clk - rptr->rotation_last_clk != delta || dptr->complicated_image_loaded || dptr->read_write_mode == 0
        || dptr->GCR_image_loaded == 0 || trk == NULL
#ifdef AMIGA_M68K
        || dptr->wobble_frequency != wobble_step_freq || dptr->wobble_frequency == 0 || dptr->wobble_amplitude == 0
#endif
        || dptr->rpm < 10000) {
        return 0;
    }
#ifdef AMIGA_M68K
    rptr->wobble_phase += wobble_step[delta];
    dptr->wobble_factor = (int)(((int32_t)wobble_sine[rptr->wobble_phase >> (32 - WOBBLE_SINE_BITS)]
                                 * ((int32_t)dptr->wobble_amplitude * 32 / 3) + 16384) >> 15);
#else
    rotation_do_wobble(dptr);
#endif
    scale = (uint32_t)simple_rpmscale(dptr);
    rptr->rotation_last_clk = clk;
    dptr->req_ref_cycles = 0;
    accum = rptr->accum + (uint32_t)rot_speed_bps[rptr->frequency][rptr->speed_zone] * delta;
    if (accum >= scale) {
        unsigned int lr = rptr->last_read_data, bc = (unsigned int)rptr->bit_counter, lw = rptr->last_write_data;
        int off = dptr->GCR_head_offset;
        unsigned int byte = (unsigned int)trk[off >> 3] << (off & 7);

        do {
            accum -= scale;
            byte <<= 1;
            if (!(++off & 7)) {
                if ((off >> 3) >= (int)dptr->GCR_current_track_size) {
                    off = 0;
                }
                byte = trk[off >> 3];
            }
            lr = (lr << 1) | ((byte >> 7) & 1);
            lw <<= 1;
            if (~lr & 0x3ff) {
                if (++bc == 8) {
                    bc = 0;
                    lw = lr & 0xff;
                    dptr->GCR_read = (uint8_t)lw;
                    if ((dptr->byte_ready_active & BRA_BYTE_READY) != 0) {
                        dptr->byte_ready_edge = 1;
                        dptr->byte_ready_level = 1;
                    }
                }
            } else {
                bc = 0;
            }
        } while (accum >= scale);
        rptr->last_read_data = lr & 0x3ff;
        rptr->last_write_data = (uint8_t)lw;
        rptr->bit_counter = (int)bc;
        dptr->GCR_head_offset = off;
    }
    rptr->accum = accum;
    if (dptr->GCR_read == 0) {
        dptr->GCR_read = 0x11;
    }
    return 1;
}

/*******************************************************************************
 * Rotate the disk according to the current value of `drive_clk[]'.
""")
if mode in ("synclock", "syncplant"):
    s = rep(s, "void rotation_rotate_disk(drive_t *dptr)\n{", "#define rotation_turn_ref rotation_rotate_disk_ref\nstatic void rotation_rotate_disk_ref(drive_t *dptr)\n{")
    s = rep(s, """/* Return non-zero if the Sync mark is found.""", """#include <stdio.h>
#include <string.h>
static unsigned long ql_calls, ql_quick, ql_bad;
static void ql_report(void)
{
    fprintf(stderr, "synclock: %lu turns, %lu quick, %lu quick mismatches\\n", ql_calls, ql_quick, ql_bad);
}
void rotation_rotate_disk(drive_t *dptr)
{
    rotation_t *rptr = &rotation[dptr->diskunit->mynumber], r0, r1;
    drive_t d0, d1;

    if ((dptr->byte_ready_active & BRA_MOTOR_ON) == 0) {
        rotation_rotate_disk_ref(dptr);
        return;
    }
    if (ql_calls++ == 0) {
        atexit(ql_report);
    }
    memcpy(&r0, rptr, sizeof r0);
    memcpy(&d0, dptr, sizeof d0);
    if (rotation_quick(dptr, rptr)) {
        ql_quick++;
        memcpy(&r1, rptr, sizeof r1);
        memcpy(&d1, dptr, sizeof d1);
        memcpy(rptr, &r0, sizeof r0);
        memcpy(dptr, &d0, sizeof d0);
        rotation_rotate_disk_ref(dptr);
        r1.accum += QUICK_PLANT;
        if (memcmp(rptr, &r1, sizeof r1) != 0 || memcmp(dptr, &d1, sizeof d1) != 0) {
            if (ql_bad++ < 10) {
                fprintf(stderr, "synclock MISMATCH at turn %lu\\n", ql_calls);
            }
        }
    } else {
        rotation_rotate_disk_ref(dptr);
    }
}

/* Return non-zero if the Sync mark is found.""".replace("QUICK_PLANT", "ql_calls % 100000 == 0" if mode == "syncplant" else "0"))
else:
    s = rep(s, """    rotation_do_wobble(dptr);

    if (dptr->complicated_image_loaded) {""", """    if (rotation_quick(dptr, rptr)) {
        return;
    }
    rotation_do_wobble(dptr);

    if (dptr->complicated_image_loaded) {""")
    s = rep(s, "void rotation_rotate_disk(drive_t *dptr)\n{", "#define rotation_turn_ref rotation_rotate_disk\nvoid rotation_rotate_disk(drive_t *dptr)\n{")

# G-idle 5 (glp_try() in drivecpu.c): the drive waits for a sync mark, reading VIA2 port B every step cycles. This turns
# the disk as those reads would: the same steps of rotation_rotate_disk() -> rotation_1541_simple(), one for each read
# (and one a cycle later if the BIT clears V), with the state in locals and 32-bit sums. Not all in one go: the wobble's
# phase step is truncated and its factor changes at each call, so the calls can't be added up.
# synclock (test mode): each wait is done both ways from the same state, the real calls and this, and compared.
s += """
/* The disk under a loop that reads VIA2 port B at clock first, first + step, ... (max times, step < 256) until it sees a
   sync mark; again: the read is a BIT that clears V, so the disk is turned and the byte-ready edge cleared a cycle later.
   Returns the number of reads without a sync. The read that saw it (if fewer than max) has turned the disk already: the
   CPU does that read again at the same clock, which turns it by nothing. ~0: not a disk this can do. */
static unsigned int rotation_sync_wait_fast(drive_t *dptr, CLOCK first, unsigned int step, int again, unsigned int max)
{
    rotation_t *rptr = &rotation[dptr->diskunit->mynumber];
    const uint32_t bps = rot_speed_bps[rptr->frequency][rptr->speed_zone];
    const uint8_t *trk = dptr->GCR_image_loaded == 0 ? NULL : dptr->GCR_track_start_ptr;
    const int bra = (dptr->byte_ready_active & BRA_BYTE_READY) != 0;
    const int off_end = (int)dptr->GCR_current_track_size << 3;
    uint32_t accum = rptr->accum, scale = 0, now = (uint32_t)first, last = (uint32_t)rptr->rotation_last_clk;
    unsigned int lr = rptr->last_read_data, bc = (unsigned int)rptr->bit_counter, lw = rptr->last_write_data;
    unsigned int gr = dptr->GCR_read, i = 0, byte;
    int off = dptr->GCR_head_offset, second = 0;
#ifdef AMIGA_M68K
    const int wob = dptr->wobble_frequency != 0 && dptr->wobble_amplitude != 0;
    uint32_t phase = rptr->wobble_phase, at = ~(uint32_t)0;
#endif

    byte = trk == NULL ? 0 : (unsigned int)trk[off >> 3] << (off & 7);
#ifdef AMIGA_M68K
    if (!wob) {
        dptr->wobble_factor = 0;
        scale = (uint32_t)simple_rpmscale(dptr);
    }
#endif
    for (;;) {
        const uint32_t delta = now - last;

#ifdef AMIGA_M68K
        if (wob) {
            phase += wobble_step[delta];
            if (phase >> (32 - WOBBLE_SINE_BITS) != at) {
                at = phase >> (32 - WOBBLE_SINE_BITS);
                dptr->wobble_factor = (int)(((int32_t)wobble_sine[at] * ((int32_t)dptr->wobble_amplitude * 32 / 3)
                                             + 16384) >> 15);
                scale = (uint32_t)simple_rpmscale(dptr);
            }
        }
#else
        *(dptr->diskunit->clk_ptr) = first + (now - (uint32_t)first);
        rptr->rotation_last_clk = *(dptr->diskunit->clk_ptr) - delta;
        rotation_do_wobble(dptr);
        scale = (uint32_t)simple_rpmscale(dptr);
#endif
        last = now;
        accum += bps * delta;
        while (accum >= scale) {
            accum -= scale;
            byte <<= 1;
            if (!(++off & 7)) {
                if (off >= off_end) {
                    off = 0;
                }
                byte = trk == NULL ? 0 : trk[off >> 3];
            }
            lr = (lr << 1) | ((byte >> 7) & 1);
            lw <<= 1;
            if (~lr & 0x3ff) {
                if (++bc == 8) {
                    bc = 0;
                    lw = gr = lr & 0xff;
                    if (bra) {
                        dptr->byte_ready_edge = 1;
                        dptr->byte_ready_level = 1;
                    }
                }
            } else {
                bc = 0;
            }
        }
        if (gr == 0) {
            gr = 0x11;
        }
        if (second) {
            dptr->byte_ready_edge = 0;
            second = 0;
            now += step - 1;
        } else {
            if ((lr & 0x3ff) == 0x3ff) {
                break;
            }
            dptr->byte_ready_level = 0;
            if (again) {
                second = 1;
                now++;
                continue;
            }
            now += step;
        }
        if (++i == max) {
            break;
        }
    }
    rptr->accum = accum;
    rptr->last_read_data = lr & 0x3ff;
    rptr->last_write_data = (uint8_t)lw;
    rptr->bit_counter = (int)bc;
    rptr->rotation_last_clk = first + (last - (uint32_t)first);
#ifdef AMIGA_M68K
    rptr->wobble_phase = phase;
#endif
    dptr->GCR_read = (uint8_t)gr;
    dptr->GCR_head_offset = off;
    dptr->req_ref_cycles = 0;
    return i;
}

/* The disk turned n times, at clock first, first + step, ..., the byte-ready edge cleared after each: what a BIT that
   clears V does to it, n times over with nothing else looking at the disk. The clock sums go call by call (the wobble,
   as above), the bits that pass under the head all at the end. */
static void rotation_turns_fast(drive_t *dptr, CLOCK first, unsigned int step, unsigned int n)
{
    rotation_t *rptr = &rotation[dptr->diskunit->mynumber];
    const uint8_t *trk = dptr->GCR_image_loaded == 0 ? NULL : dptr->GCR_track_start_ptr;
    const int off_end = (int)dptr->GCR_current_track_size << 3;
    uint32_t accum = rptr->accum, scale, bits = 0, delta = (uint32_t)(first - rptr->rotation_last_clk);
    const uint32_t bps = rot_speed_bps[rptr->frequency][rptr->speed_zone];
    unsigned int lr = rptr->last_read_data, bc = (unsigned int)rptr->bit_counter, lw = rptr->last_write_data;
    unsigned int gr = dptr->GCR_read, i, byte, ready = 0;
    int off = dptr->GCR_head_offset;

#ifdef AMIGA_M68K
    if (dptr->wobble_frequency != 0 && dptr->wobble_amplitude != 0) {
        const uint32_t inc = bps * step, winc = wobble_step[step];
        uint32_t phase = rptr->wobble_phase + wobble_step[delta], at = ~(uint32_t)0;

        accum += bps * delta;
        for (i = n; ; ) {
            if (phase >> (32 - WOBBLE_SINE_BITS) != at) {
                at = phase >> (32 - WOBBLE_SINE_BITS);
                dptr->wobble_factor = (int)(((int32_t)wobble_sine[at] * ((int32_t)dptr->wobble_amplitude * 32 / 3)
                                             + 16384) >> 15);
                scale = (uint32_t)simple_rpmscale(dptr);
            }
            while (accum >= scale) {
                accum -= scale;
                bits++;
            }
            if (--i == 0) {
                break;
            }
            phase += winc;
            accum += inc;
        }
        rptr->wobble_phase = phase;
        rptr->rotation_last_clk = first + (CLOCK)(n - 1) * step;
    } else
#endif
    for (i = 0; i < n; i++) {
        *(dptr->diskunit->clk_ptr) = first + (CLOCK)i * step;
        rotation_do_wobble(dptr);
        rptr->rotation_last_clk = *(dptr->diskunit->clk_ptr);
        scale = (uint32_t)simple_rpmscale(dptr);
        accum += bps * delta;
        while (accum >= scale) {
            accum -= scale;
            bits++;
        }
        delta = step;
    }

    byte = trk == NULL ? 0 : (unsigned int)trk[off >> 3] << (off & 7);
    while (bits-- != 0) {
        byte <<= 1;
        if (!(++off & 7)) {
            if (off >= off_end) {
                off = 0;
            }
            byte = trk == NULL ? 0 : trk[off >> 3];
        }
        lr = (lr << 1) | ((byte >> 7) & 1);
        lw <<= 1;
        if (~lr & 0x3ff) {
            if (++bc == 8) {
                bc = 0;
                lw = gr = lr & 0xff;
                ready = 1;
            }
        } else {
            bc = 0;
        }
    }
    if (ready && (dptr->byte_ready_active & BRA_BYTE_READY) != 0) {
        dptr->byte_ready_level = 1;
    }
    dptr->byte_ready_edge = 0;
    rptr->accum = accum;
    rptr->last_read_data = lr & 0x3ff;
    rptr->last_write_data = (uint8_t)lw;
    rptr->bit_counter = (int)bc;
    dptr->GCR_read = (uint8_t)(gr ? gr : 0x11);
    dptr->GCR_head_offset = off;
    dptr->req_ref_cycles = 0;
}

static void rotation_turns_real(drive_t *dptr, CLOCK first, unsigned int step, unsigned int n)
{
    unsigned int i;

    for (i = 0; i < n; i++) {
        *(dptr->diskunit->clk_ptr) = first + (CLOCK)i * step;
        rotation_turn_ref(dptr);
        dptr->byte_ready_edge = 0;
    }
}

static int rotation_fast_ok(drive_t *dptr, CLOCK first, unsigned int step)
{
    const rotation_t *rptr = &rotation[dptr->diskunit->mynumber];

    return !dptr->complicated_image_loaded && !dptr->P64_image_loaded && dptr->read_write_mode != 0
           && (dptr->byte_ready_active & BRA_MOTOR_ON) != 0 && step < 256 && first >= rptr->rotation_last_clk
           && first - rptr->rotation_last_clk < 256 && dptr->rpm > 10000
#ifdef AMIGA_M68K
           && wobble_sine_ready && (dptr->wobble_frequency == wobble_step_freq || dptr->wobble_frequency == 0)
#endif
           && dptr->GCR_current_track_size != 0;
}

static int rotation_sync_wait_ok(drive_t *dptr, CLOCK first, unsigned int step)
{
    return rotation_fast_ok(dptr, first, step) && rotation[dptr->diskunit->mynumber].last_read_data != 0x3ff;
}
"""
if mode in ("synclock", "syncplant"):
    s += """
#include <stdio.h>
#include <string.h>
static unsigned long sl_calls, sl_reads, sl_again, sl_bad, sl_tcalls, sl_turns;
static void sl_report(void)
{
    fprintf(stderr, "synclock: %lu waits (%lu with the second turn), %lu reads, %lu timer waits, %lu turns, %lu mismatches\\n",
            sl_calls, sl_again, sl_reads, sl_tcalls, sl_turns, sl_bad);
}
void rotation_turns(drive_t *dptr, CLOCK first, unsigned int step, unsigned int n)
{
    rotation_t *rptr = &rotation[dptr->diskunit->mynumber], r0, r1;
    CLOCK clk = *(dptr->diskunit->clk_ptr);
    drive_t d0, d1;

    if (sl_calls + sl_tcalls++ == 0) {
        atexit(sl_report);
    }
    sl_turns += n;
    memcpy(&r0, rptr, sizeof r0);
    memcpy(&d0, dptr, sizeof d0);
    rotation_turns_real(dptr, first, step, n);
    memcpy(&r1, rptr, sizeof r1);
    memcpy(&d1, dptr, sizeof d1);
    memcpy(rptr, &r0, sizeof r0);
    memcpy(dptr, &d0, sizeof d0);
    if (rotation_fast_ok(dptr, first, step)) {
        rotation_turns_fast(dptr, first, step TURN_PLANT, n);
        if (memcmp(rptr, &r1, sizeof r1) != 0 || memcmp(dptr, &d1, sizeof d1) != 0) {
            if (sl_bad++ < 10) {
                fprintf(stderr, "synclock MISMATCH at timer wait %lu: %u turns\\n", sl_tcalls, n);
            }
        }
    }
    memcpy(rptr, &r1, sizeof r1);
    memcpy(dptr, &d1, sizeof d1);
    *(dptr->diskunit->clk_ptr) = clk;
}
unsigned int rotation_sync_wait(drive_t *dptr, CLOCK first, unsigned int step, int again, unsigned int max)
{
    rotation_t *rptr = &rotation[dptr->diskunit->mynumber], r0, r1;
    CLOCK *const clkp = dptr->diskunit->clk_ptr, clk = *clkp;
    drive_t d0, d1;
    unsigned int i, n;

    if (!rotation_sync_wait_ok(dptr, first, step)) {
        return ~0u;
    }
    if (sl_calls++ + sl_tcalls == 0) {
        atexit(sl_report);
    }
    sl_again += again != 0;
    memcpy(&r0, rptr, sizeof r0);
    memcpy(&d0, dptr, sizeof d0);
    for (i = 0; i < max; i++) {         /* as read_prb() and LOCAL_SET_OVERFLOW(0) do */
        *clkp = first + (CLOCK)i * step;
        dptr->req_ref_cycles = BUS_READ_DELAY;
        rotation_turn_ref(dptr);
        if (rptr->last_read_data == 0x3ff) {
            break;
        }
        dptr->byte_ready_level = 0;
        if (again) {
            ++*clkp;
            rotation_turn_ref(dptr);
            dptr->byte_ready_edge = 0;
        }
    }
    sl_reads += i;
    memcpy(&r1, rptr, sizeof r1);
    memcpy(&d1, dptr, sizeof d1);
    memcpy(rptr, &r0, sizeof r0);
    memcpy(dptr, &d0, sizeof d0);
    n = rotation_sync_wait_fast(dptr, first, step SYNC_PLANT, again, max);
    *clkp = clk;
    if (n != i || memcmp(rptr, &r1, sizeof r1) != 0 || memcmp(dptr, &d1, sizeof d1) != 0) {
        if (sl_bad++ < 10) {
            fprintf(stderr, "synclock MISMATCH at wait %lu: %u/%u reads\\n", sl_calls, i, n);
        }
    }
    memcpy(rptr, &r1, sizeof r1);       /* go on with the real calls' result */
    memcpy(dptr, &d1, sizeof d1);
    return i;
}
""".replace(" SYNC_PLANT", " + (sl_calls % 1000 == 0)" if mode == "syncplant" else "").replace(
        " TURN_PLANT", " + (sl_tcalls % 1000 == 0)" if mode == "syncplant" else "")
else:
    s += """
void rotation_turns(drive_t *dptr, CLOCK first, unsigned int step, unsigned int n)
{
    CLOCK clk = *(dptr->diskunit->clk_ptr);

    if (rotation_fast_ok(dptr, first, step)) {
        rotation_turns_fast(dptr, first, step, n);
    } else {
        rotation_turns_real(dptr, first, step, n);
    }
    *(dptr->diskunit->clk_ptr) = clk;
}

unsigned int rotation_sync_wait(drive_t *dptr, CLOCK first, unsigned int step, int again, unsigned int max)
{
    CLOCK clk = *(dptr->diskunit->clk_ptr);
    unsigned int n;

    if (!rotation_sync_wait_ok(dptr, first, step)) {
        return ~0u;
    }
    n = rotation_sync_wait_fast(dptr, first, step, again, max);
    *(dptr->diskunit->clk_ptr) = clk;
    return n;
}
"""
s += """
/* AmiC64 test aids: the rotation state, for the G-idle shadow build's full drive state compare and the
   AMIC64_ROTX2 build (amic64_rotx2.c); unused otherwise */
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
# G-idle 4 hook: after a branch or a JMP backwards that was taken (a loop that only waits, glp_try()). Not after
# BVC/BVS: the byte waits of fast loaders pay nothing
for name, cond in (("BPL", "!LOCAL_SIGN()"), ("BMI", "LOCAL_SIGN()"), ("BCC", "!LOCAL_CARRY()"),
                   ("BCS", "LOCAL_CARRY()"), ("BNE", "!LOCAL_ZERO()"), ("BEQ", "LOCAL_ZERO()")):
    c = rep(c, """          /* %s $nnnn */
                BRANCH(%s, p1);
                break;""" % (name, cond), """          /* %s $nnnn */
                {
                    unsigned int branch_from = reg_pc;
                    BRANCH(%s, p1);
                    DRIVE_LOOP_HOOK(branch_from);
                }
                break;""" % (name, cond))
c = rep(c, """            case 0x4c:          /* JMP $nnnn */
                JMP(p2);
                break;""", """            case 0x4c:          /* JMP $nnnn */
                {
                    unsigned int jmp_from = reg_pc;
                    JMP(p2);
                    DRIVE_JMP_HOOK(jmp_from);
                    DRIVE_LOOP_HOOK(jmp_from);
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
core = (HEAD % "6510core.c" + "#ifndef DRIVE_FETCH_LAST\n#define DRIVE_FETCH_LAST(b)\n#endif\n"
   "#ifndef DRIVE_JMP_HOOK\n#define DRIVE_JMP_HOOK(from)\n#endif\n#ifndef DRIVE_LOOP_HOOK\n#define DRIVE_LOOP_HOOK(from)\n#endif\n#ifndef DRIVE_EVENT\n#define DRIVE_EVENT()\n#endif\n" + c)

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

/* ---- G-idle 4: any 1541 loop that only waits ----
   Fast loaders keep the drive in a few instructions that look at VIA1 port B (the bus) until the C64 has the next
   order: Lykia, Hessian, Maniac Mansion... all game long, one slice a frame. The same for the DOS's own ATN-service
   wait at $E87B (Bounder) and for loops that wait for an interrupt to change a byte in RAM.
   DRIVE_LOOP_HOOK (6510core_drive.c) comes here from a branch or a JMP backwards that was taken twice in a row with
   the same registers. Nothing is taken on trust from that: glp_try() works one pass out from the loop's own bytes. It
   goes on only if every instruction of the pass is on the list below, and if the pass comes back to the same place
   by the same branch with the same registers and flags. The list has no writes, nothing of the stack, no change of the
   I flag, and only these reads:
     RAM $0000-$07FF, and the loop's own bytes in RAM or ROM: nothing changes them in between
     VIA1 port B: VIA1's own registers and the bus as the drive sees it (iecbus.drv_port), which only a C64 $DD00
       write changes, after it has brought the drive up to the C64's clock (the end of a slice), or a drive write
   BIT with bit 6 clear also calls the disk model: allowed with the motor off, when it does nothing.
     VIA2 port B, once a pass (G-idle 5): the write protect sense (no disk change is under way), output bits and the
       sync bit. With the motor on the disk turns at each read, so this can't be a pass that repeats: the skip then has
       rotation.c turn the disk read by read, as the passes would (rotation_sync_wait()), and stops before the pass
       whose read sees the sync mark. That pass runs for real; its read finds the disk turned to its own clock already
       and turns it by nothing. Only .d64 images (VICE's simple disk model), and only waits for a sync to come.
   So with no alarm or interrupt in between every further pass is the same one, P cycles long. What a pass leaves behind
   besides the registers is checked to be there already: the last opcode and byte fetched (the same closing branch),
   and VIA1's last read (its clock, its value, the CB1/CB2 flags it clears). The skip then moves the drive's clock, and
   VIA1's read clock if a pass reads it, by whole passes: up to the next alarm or the end of the slice, never past it.
   An IRQ may be pending only while the I flag is set (the CPU does not look at it then).
   Returns 1 if the loop can't be worked out at all: the hook then leaves it alone for the rest of the slice. */
#ifdef GIDLE_STATS
static unsigned long glp_ncalls[NUM_DISK_UNITS], glp_nskips[NUM_DISK_UNITS], glp_nmoved[NUM_DISK_UNITS];
static unsigned long long glp_nskipped[NUM_DISK_UNITS];
static struct glp_where_s { unsigned int pc, at, op; unsigned long n; unsigned long long cyc; } glp_where[64];
static void glp_note(unsigned int pc, unsigned int at, unsigned int op, unsigned long cyc)
{
    unsigned int i;
    for (i = 0; i < 64; i++) {
        struct glp_where_s *w = &glp_where[i];
        if (w->n == 0 || (w->pc == pc && w->at == at && w->op == op)) {
            w->pc = pc;
            w->at = at;
            w->op = op;
            w->n++;
            w->cyc += cyc;
            return;
        }
    }
}
static void glp_report(void)
{
    unsigned int u, i;
    for (u = 0; u < NUM_DISK_UNITS; u++) {
        if (glp_ncalls[u]) {
            fprintf(stderr, "gloop: unit %u: %lu looks, %lu skips, %llu cycles skipped, %lu passes that changed something\n",
                    u + 8, glp_ncalls[u], glp_nskips[u], glp_nskipped[u], glp_nmoved[u]);
        }
    }
    for (i = 0; i < 64 && glp_where[i].n; i++) {
        if (glp_where[i].op == 0x100) {
            fprintf(stderr, "gloop: skipped $%04x, %u cycles a pass: %lu times, %llu cycles\n", glp_where[i].pc,
                    glp_where[i].at, glp_where[i].n, glp_where[i].cyc);
        } else {
            fprintf(stderr, "gloop: refused $%04x at $%04x, opcode %02x: %lu times\n", glp_where[i].pc,
                    glp_where[i].at, glp_where[i].op, glp_where[i].n);
        }
    }
}
#define GLP_BAD(op) do { glp_note(g->pc, pc, (op), 0); return 1; } while (0)
#else
#define GLP_BAD(op) return 1
#endif

unsigned int rotation_sync_wait(drive_t *dptr, CLOCK first, unsigned int step, int again, unsigned int max);
void rotation_turns(drive_t *dptr, CLOCK first, unsigned int step, unsigned int n);

/* G-idle 5: BIT $1805 or $1C05 / BMI back to it, 7 cycles a pass: the wait for bit 7 of a VIA's timer 1 to go (Lykia's
   loader, while the disk turns). The timer goes down by 1 a cycle, so each pass's read is known: as long as bits 7 and 6
   stay as they are every pass does the same but for Z and the VIA's last read. With bit 6 clear the BIT clears V, and
   that turns the disk (LOCAL_SET_OVERFLOW(0)): rotation_turns() does it at the same clocks. The last pass before the
   change, the next alarm or the slice's end is left to the CPU, which sets the flags and the VIA's last read by itself;
   they are kept right in the drive context all the same, for the shadow build's check. */
static int glp_timer(diskunit_context_t *drv, drivecpu_context_t *cpu, via_context_t *v)
{
    drive_t *d = drv->drives[0];
    mos6510_regs_t *g = &cpu->cpu_regs;
    const CLOCK clk = *(drv->clk_ptr), na = alarm_context_next_pending_clk(cpu->alarm_context);
    const CLOCK limit = na < cpu->stop_clk ? na : cpu->stop_clk;
    unsigned int t1, n, k;

    if (limit <= clk || limit - clk > 0x7fffffff || cpu->last_opcode_addr != g->pc + 3 || !(g->n & 0x80)
        || v->read_offset != 0 || v->read_clk + 4 != clk) {
        return 0;
    }
    /* the counter at the next read (clk + 3), as viacore_t1() has it */
    if (clk + 3 < v->t1reload) {
        t1 = (unsigned int)(v->t1reload - (clk + 3) - 2) & 0xffff;
    } else {
        t1 = (v->tal - (unsigned int)((clk + 3 - v->t1reload) % (v->tal + 2))) & 0xffff;
    }
    if (!(t1 & 0x8000) || t1 == 0xffff || (v->last_read & 0xc0) != ((t1 >> 8) & 0xc0)) {
        return 0;
    }
    if (((t1 & 0x4000) != 0) != ((g->p & P_OVERFLOW) != 0)) {
        return 0;
    }
    n = (t1 & 0x3fff) / 7 + 1;                  /* reads with the same bits 7 and 6 */
    k = (unsigned int)(limit - clk) / 7;        /* whole passes */
    if (k < n) {
        n = k;
    }
    if (n < 2) {
        return 0;
    }
    n--;
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_keep[drv->mynumber], drv, cpu);
#endif
    if (!(t1 & 0x4000)) {
        if (d->byte_ready_active & BRA_MOTOR_ON) {
            rotation_turns(d, clk + 4, 7, n);
        } else if (d->byte_ready_edge != 0 || d->req_ref_cycles != 0) {
            return 0;
        }
    }
    *(drv->clk_ptr) = clk + n * 7;
#ifndef GIDLE_PLANT
    v->read_clk += n * 7;
#endif
    v->last_read = (uint8_t)((t1 - (n - 1) * 7) >> 8);
    g->z = (v->last_read & g->a) != 0;
#ifdef GIDLE_STATS
    glp_nskips[drv->mynumber]++;
    glp_nskipped[drv->mynumber] += n * 7;
    glp_note(g->pc, 7, 0x100, n * 7);
#endif
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_pred[drv->mynumber], drv, cpu);
    gidle_full_put(&gidle_keep[drv->mynumber], drv, cpu);
    gidle_armed[drv->mynumber] = 1;
    gidle_target[drv->mynumber] = clk + n * 7;
#endif
    return 0;
}

static int __attribute__((noinline)) glp_try(diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    drive_t *d = drv->drives[0];
    const mos6510_regs_t *g = &cpu->cpu_regs;
    via_context_t *v1 = drv->via1d1541;
    const uint8_t *ram = drv->drive_ram, *m;
    const unsigned int gpi = cpu->int_status->global_pending_int;
    CLOCK clk = *(drv->clk_ptr), limit, na;
    via_context_t *v2 = drv->via2;
    unsigned int pc = g->pc, from, op, v, t, i, cyc = 0, read_at = 0, port = 0, kp, port2 = 0, read2_at = 0;
    const int motor = (d->byte_ready_active & BRA_MOTOR_ON) != 0;
    int again = 0, disk;
    unsigned int a = g->a, x = g->x, y = g->y, c = g->p & P_CARRY, n = g->n & 0x80, z = g->z == 0;

#ifdef GIDLE_STATS
    if (!gidle_registered) {
        gidle_registered = 1;
        atexit(gidle_report);
    }
    if (glp_ncalls[0] + glp_ncalls[1] + glp_ncalls[2] + glp_ncalls[3] == 0) {
        atexit(glp_report);
    }
    glp_ncalls[drv->mynumber]++;
#endif
#ifdef GIDLE_SHADOW
    {
        unsigned int u = drv->mynumber;
        if (gidle_armed[u] && clk >= gidle_target[u]) {
            gidle_armed[u] = 0;
            gidle_full_take(&gidle_live[u], drv, cpu);
            if (clk == gidle_target[u] && gidle_full_same(&gidle_live[u], &gidle_pred[u])) {
                gidle_ok[u]++;
            } else if (++gidle_bad[u] <= 10) {
                fprintf(stderr, "gloop shadow: unit %u MISMATCH at clk %llu (target %llu)\n", u + 8,
                        (unsigned long long)clk, (unsigned long long)gidle_target[u]);
            }
        }
        if (gidle_armed[u]) {
            return 0;
        }
    }
#endif
    if (!(drv->type == DRIVE_TYPE_1541 || drv->type == DRIVE_TYPE_1541II || drv->type == DRIVE_TYPE_1540)
        || d->attach_clk != 0 || d->detach_clk != 0 || d->attach_detach_clk != 0
        || (gpi != IK_NONE && (!(g->p & P_INTERRUPT) || (gpi & ~(IK_IRQ | IK_IRQPEND)) != 0))
        || cpu->is_jammed
        || drv->cpud->read_func_ptr != drv->cpud->read_tab[0]
        || drv->cpud->store_func_ptr != drv->cpud->store_tab[0]) {
        return 0;
    }

    for (i = 0; ; i++) {
        if (i == 24) {
            GLP_BAD(0x101);
        }
        if (pc <= 0x7fd) {
            m = ram + pc;
        } else if (pc >= 0xc000 && pc <= 0xfffd) {
            m = drv->trap_rom + (pc & 0x7fff);
        } else {
            GLP_BAD(0x102);
        }
        from = pc;
        op = m[0];
        disk = 0;
        if (op == 0x2c && i == 0 && m[1] == 0x05 && (m[2] == 0x18 || m[2] == 0x1c) && (pc & 0xff) <= 0xfa
            && m[3] == 0x30 && m[4] == 0xfb) {
            return glp_timer(drv, cpu, m[2] == 0x18 ? v1 : v2);
        }
        switch (op) {
            /* branches: 2 cycles, 3 taken, 4 taken to another page */
            case 0x10: t = !n; goto branch;     /* BPL */
            case 0x30: t = n; goto branch;      /* BMI */
            case 0x90: t = !c; goto branch;     /* BCC */
            case 0xb0: t = c; goto branch;      /* BCS */
            case 0xd0: t = !z; goto branch;     /* BNE */
            case 0xf0: t = z;                   /* BEQ */
branch:
                pc += 2;
                cyc += 2;
                if (t) {
                    t = (pc + (signed char)m[1]) & 0xffff;
                    cyc += ((pc ^ t) & 0xff00) ? 2 : 1;
                    pc = t;
                    if (pc == g->pc) {
                        goto closed;
                    }
                }
                continue;
            case 0x4c:                          /* JMP */
                pc = m[1] | m[2] << 8;
                cyc += 3;
                if (pc == g->pc) {
                    goto closed;
                }
                continue;

            /* the ones that read a byte */
            case 0xa9: case 0xa2: case 0xa0: case 0x29: case 0x09: case 0x49: case 0xc9: case 0xe0: case 0xc0:
                v = m[1];
                pc += 2;
                cyc += 2;
                break;
            case 0xa5: case 0xa6: case 0xa4: case 0x25: case 0x05: case 0x45: case 0xc5: case 0xe4: case 0xc4: case 0x24:
                v = ram[m[1]];
                pc += 2;
                cyc += 3;
                break;
            case 0xb5: case 0xb4: case 0x35: case 0x15: case 0x55: case 0xd5:       /* $nn,X */
                v = ram[(m[1] + x) & 0xff];
                pc += 2;
                cyc += 4;
                break;
            case 0xad: case 0xae: case 0xac: case 0x2d: case 0x0d: case 0x4d: case 0xcd: case 0xec: case 0xcc: case 0x2c:
                t = m[1] | m[2] << 8;
                if (t < 0x800) {
                    v = ram[t];
                } else if ((t & 0xfc0f) == 0x1800 && !(v1->ier & (VIA_IM_CB1 | VIA_IM_CB2))
                           && !(v1->via[VIA_ACR] & (0x80 | 0x02))) {    /* no timer on PB7, no latch */
                    v = ((v1->read_prb)(v1) & ~v1->via[VIA_DDRB] & 0xff) | (v1->via[VIA_PRB] & v1->via[VIA_DDRB]);
                    port = 0x100 | v;
                    read_at = cyc + 3;
                } else if ((t & 0xfc0f) == 0x1c00 && port2 == 0 && !(v2->ier & (VIA_IM_CB1 | VIA_IM_CB2))
                           && !(v2->via[VIA_ACR] & (0x80 | 0x02)) && !(v2->via[VIA_DDRB] & 0x80)
                           && (v2->last_read & 0x80) && (!motor || (!d->complicated_image_loaded
                               && !d->P64_image_loaded && d->read_write_mode != 0))) {
                    v = v2->last_read;      /* the pass before read it: checked below */
                    port2 = 0x100 | v;
                    read2_at = cyc + 3;
                    disk = 1;
                } else {
                    GLP_BAD(op);
                }
                pc += 3;
                cyc += 4;
                break;

            /* one byte, 2 cycles */
            case 0x0a: c = a >> 7; a = (a << 1) & 0xff; v = a; goto one;                        /* ASL A */
            case 0x4a: c = a & 1; a >>= 1; v = a; goto one;                                     /* LSR A */
            case 0x2a: t = c; c = a >> 7; a = ((a << 1) & 0xff) | t; v = a; goto one;           /* ROL A */
            case 0x6a: t = c; c = a & 1; a = (a >> 1) | t << 7; v = a; goto one;                /* ROR A */
            case 0xaa: x = v = a; goto one;                                                     /* TAX */
            case 0xa8: y = v = a; goto one;                                                     /* TAY */
            case 0x8a: a = v = x; goto one;                                                     /* TXA */
            case 0x98: a = v = y; goto one;                                                     /* TYA */
            case 0xe8: x = v = (x + 1) & 0xff; goto one;                                        /* INX */
            case 0xca: x = v = (x - 1) & 0xff; goto one;                                        /* DEX */
            case 0xc8: y = v = (y + 1) & 0xff; goto one;                                        /* INY */
            case 0x88: y = v = (y - 1) & 0xff;                                                  /* DEY */
one:
                n = v & 0x80;
                z = v == 0;
                pc++;
                cyc += 2;
                continue;
            case 0x18: c = 0; pc++; cyc += 2; continue;     /* CLC */
            case 0x38: c = 1; pc++; cyc += 2; continue;     /* SEC */
            case 0xea: pc++; cyc += 2; continue;            /* NOP */
            default:
                GLP_BAD(op);
        }
        /* v is the byte read */
        switch (op) {
            case 0xa9: case 0xa5: case 0xb5: case 0xad: a = v; break;
            case 0xa2: case 0xa6: case 0xae: x = v; break;
            case 0xa0: case 0xa4: case 0xb4: case 0xac: y = v; break;
            case 0x29: case 0x25: case 0x35: case 0x2d: a = v = a & v; break;
            case 0x09: case 0x05: case 0x15: case 0x0d: a = v = a | v; break;
            case 0x49: case 0x45: case 0x55: case 0x4d: a = v = a ^ v; break;
            case 0xc9: case 0xc5: case 0xd5: case 0xcd: c = a >= v; v = (a - v) & 0xff; break;
            case 0xe0: case 0xe4: case 0xec: c = x >= v; v = (x - v) & 0xff; break;
            case 0xc0: case 0xc4: case 0xcc: c = y >= v; v = (y - v) & 0xff; break;
            default:    /* BIT */
                if (v & 0x40) {
                    if (!(g->p & P_OVERFLOW)) {
                        return 0;   /* V is set from the next pass on */
                    }
                } else if (motor && disk) {
                    if ((g->p & P_OVERFLOW) || d->byte_ready_edge != 0 || d->req_ref_cycles != 0) {
                        return 0;
                    }
                    again = 1;
                } else if (motor) {
                    GLP_BAD(op);
                } else if ((g->p & P_OVERFLOW) || d->byte_ready_edge != 0 || d->req_ref_cycles != 0) {
                    return 0;
                }
                n = v & 0x80;
                z = (v & a) == 0;
                continue;
        }
        n = v & 0x80;
        z = v == 0;
    }
closed:
    if (a != g->a || x != g->x || y != g->y || c != (unsigned int)(g->p & P_CARRY) || n != (unsigned int)(g->n & 0x80)
        || z != (g->z == 0) || from != cpu->last_opcode_addr
        || (port != 0 && ((v1->ifr & (VIA_IM_CB1 | VIA_IM_CB2)) != 0 || v1->last_read != (uint8_t)port
                          || v1->read_offset != 0 || v1->read_clk + (cyc - read_at) != clk))
        || (port2 != 0 && ((v2->ifr & (VIA_IM_CB1 | VIA_IM_CB2)) != 0 || v2->last_read != (uint8_t)port2
                           || v2->read_offset != 0 || v2->read_clk + (cyc - read2_at) != clk))) {
#ifdef GIDLE_STATS
        glp_nmoved[drv->mynumber]++;
#endif
        return 0;
    }

    /* whole passes, up to the next alarm or the end of the slice */
    na = alarm_context_next_pending_clk(cpu->alarm_context);
    limit = na < cpu->stop_clk ? na : cpu->stop_clk;
    if (limit <= clk || limit - clk > 0x7fffffff) {
        return 0;
    }
    kp = (unsigned int)(limit - clk);
    kp -= kp % cyc;
    if (kp == 0) {
        return 0;
    }
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_keep[drv->mynumber], drv, cpu);
#endif
    if (port2 != 0 && motor) {
        unsigned int k = rotation_sync_wait(d, clk + read2_at, cyc, again, kp / cyc);

        if (k == ~0u) {
            return 0;
        }
#ifdef GIDLE_SHADOW   /* the state as it is before the pass that sees the sync */
        if (k < kp / cyc) {
            gidle_full_put(&gidle_keep[drv->mynumber], drv, cpu);
            if (k != 0) {
                rotation_sync_wait(d, clk + read2_at, cyc, again, k);
            }
        }
#endif
        kp = k * cyc;
        if (kp == 0) {
            return 0;
        }
    }
    *(drv->clk_ptr) = clk + kp;
#ifndef GIDLE_PLANT   /* shadow test: a skip that forgets one clock must be caught */
    if (port != 0) {
        v1->read_clk += kp;
    }
    if (port2 != 0) {
        v2->read_clk += kp;
    }
#endif
#ifdef GIDLE_STATS
    glp_nskips[drv->mynumber]++;
    glp_nskipped[drv->mynumber] += kp;
    glp_note(g->pc, cyc, 0x100, kp);
#endif
#ifdef GIDLE_SHADOW
    gidle_full_take(&gidle_pred[drv->mynumber], drv, cpu);
    gidle_full_put(&gidle_keep[drv->mynumber], drv, cpu);
    gidle_armed[drv->mynumber] = 1;
    gidle_target[drv->mynumber] = clk + kp;
#endif
    return 0;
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
# ---- drivecpu.c + 6510core_drive.c: the 1541's CPU loop the way KVICE runs the main CPU ----
# KVICE's main CPU does one test before each opcode (CPU_EVENT_CLK) and keeps its registers in locals and N/Z in
# one variable (CPU_FLAG_NZ_MERGED); its drive CPU still tests the slice end, the next alarm (64-bit clocks, both)
# and the pending interrupts before each opcode, with every register in memory. Here the drive runs KVICE's one-test
# path too. The event clock is the sooner of the next alarm and the slice end, 0 while an interrupt is pending or
# the CPU is jammed; it is worked out at the start of every slice, and alarm.h / interrupt.h lower it.
# P stays in memory: the disk side sets V from inside a VIA2 access (drivecpu_set_overflow()). The other registers
# and the opcode bank go back to the drive context at the end of a slice and wherever other code looks at them
# (EXPORT/IMPORT_REGISTERS: resets, JAM, traps, monitor, G-idle). "digestold" builds KVICE's loop, for the tests.
if mode not in ("digestold", "oldloop"):
    core = rep(core, """#define IMPORT_REGISTERS()
#define EXPORT_REGISTERS()
""", """#define IMPORT_REGISTERS() DRIVE_IMPORT()
#define EXPORT_REGISTERS() DRIVE_EXPORT()
""")
    core = rep(core, """    if (CLK >= CPU_EVENT_CLK) {
""", """    if (CLK >= CPU_EVENT_CLK) {
        if (CLK >= cpu->stop_clk) {     /* the end of the slice comes before the alarms, as in drivecpu.c's loop */
            break;
        }
""")
    core = rep(core, """            CPU_EVENT_CLK = alarm_context_next_pending_clk(ALARM_CONTEXT);
""", """            CPU_EVENT_CLK = drive_next_event(cpu);
""")

    d = rep(d, """#define reg_a   (cpu->cpu_regs.a)
#define reg_x   (cpu->cpu_regs.x)
#define reg_y   (cpu->cpu_regs.y)
#define reg_pc  (cpu->cpu_regs.pc)
#define reg_sp  (cpu->cpu_regs.sp)
#define reg_p   (cpu->cpu_regs.p)
#define flag_z  (cpu->cpu_regs.z)
#define flag_n  (cpu->cpu_regs.n)
""", """#define reg_p   (cpu->cpu_regs.p)
#define GLOBAL_REGS (cpu->cpu_regs)
#define CPU_FLAG_NZ_MERGED
#define DRIVE_EXPORT()                   \\
    do {                                 \\
        cpu->cpu_regs.pc = reg_pc;       \\
        cpu->cpu_regs.a = reg_a;         \\
        cpu->cpu_regs.x = reg_x;         \\
        cpu->cpu_regs.y = reg_y;         \\
        cpu->cpu_regs.sp = reg_sp;       \\
        EXPORT_FLAGS_NZ();               \\
        cpu->d_bank_base = bank_base;    \\
        cpu->d_bank_start = bank_start;  \\
        cpu->d_bank_limit = bank_limit;  \\
    } while (0)
#define DRIVE_IMPORT()                   \\
    do {                                 \\
        reg_pc = cpu->cpu_regs.pc;       \\
        reg_a = cpu->cpu_regs.a;         \\
        reg_x = cpu->cpu_regs.x;         \\
        reg_y = cpu->cpu_regs.y;         \\
        reg_sp = cpu->cpu_regs.sp;       \\
        IMPORT_FLAGS_NZ();               \\
        bank_base = cpu->d_bank_base;    \\
        bank_start = cpu->d_bank_start;  \\
        bank_limit = cpu->d_bank_limit;  \\
        CPU_EVENT_WAKE();                \\
    } while (0)
""")
    d = rep(d, """        if (reg_pc >= cpu->d_bank_limit || reg_pc < cpu->d_bank_start) {   \\
            uint8_t *p = drv->cpud->read_base_tab_ptr[reg_pc >> 8];           \\
            cpu->d_bank_base = p;                                          \\
""", """        if (reg_pc >= bank_limit || reg_pc < bank_start) {                 \\
            uint8_t *p = drv->cpud->read_base_tab_ptr[reg_pc >> 8];           \\
            bank_base = p;                                                 \\
""")
    d = rep(d, """                cpu->d_bank_limit = limits & 0xffff;                       \\
                cpu->d_bank_start = limits >> 16;                          \\
            } else {                                                       \\
                cpu->d_bank_start = 0;                                     \\
                cpu->d_bank_limit = 0;                                     \\
""", """                bank_limit = limits & 0xffff;                              \\
                bank_start = limits >> 16;                                 \\
            } else {                                                       \\
                bank_start = 0;                                            \\
                bank_limit = 0;                                            \\
""")
    d = rep(d, """void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)
{
""", """/* AmiC64: the event clock, see fast1541.py */
static CLOCK drive_event_clk[NUM_DISK_UNITS];

static inline CLOCK drive_next_event(const drivecpu_context_t *cpu)
{
    CLOCK next = cpu->alarm_context->next_pending_alarm_clk;

    return next < cpu->stop_clk ? next : cpu->stop_clk;
}

void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)
{
""")
    d = rep(d, """    while (*drv->clk_ptr < cpu->stop_clk) {
""", """    CLOCK *const clkp = drv->clk_ptr;
    {
    CLOCK *const evp = &drive_event_clk[drv->mynumber];
    unsigned int reg_pc, bank_start, bank_limit, flag_nz;
    uint8_t *bank_base;
    uint8_t reg_a, reg_x, reg_y, reg_sp;

#define CPU_EVENT_CLK (*evp)
#define CPU_EVENT_WAKE() (*evp = 0)
#define CPU_ATTENTION (cpu->is_jammed)
    reg_pc = cpu->cpu_regs.pc;
    reg_a = cpu->cpu_regs.a;
    reg_x = cpu->cpu_regs.x;
    reg_y = cpu->cpu_regs.y;
    reg_sp = cpu->cpu_regs.sp;
    flag_nz = cpu->cpu_regs.n & 0x80;    /* FLAG_NZ_ENCODE, not defined yet here */
    flag_nz = cpu->cpu_regs.z ? (flag_nz ? flag_nz : 1) : flag_nz << 8;
    bank_base = cpu->d_bank_base;
    bank_start = cpu->d_bank_start;
    bank_limit = cpu->d_bank_limit;
#define DRIVE_EVENT_ATTACH()                     \\
    do {                                         \\
        cpu->int_status->event_clk = evp;        \\
        cpu->alarm_context->event_clk = evp;     \\
    } while (0)
    DRIVE_EVENT_ATTACH();
    *evp = (cpu->int_status->global_pending_int != IK_NONE || cpu->is_jammed) ? 0 : drive_next_event(cpu);
    for (;;) {
""")
    d = rep(d, "#define CLK (*(drv->clk_ptr))", "#define CLK (*clkp)")
    d = rep(d, "#define JAM() drivecpu_jam(drv)", "#define JAM() do { DRIVE_EXPORT(); drivecpu_jam(drv); DRIVE_IMPORT(); } while (0)")
    d = rep(d, "#define cpu_reset() (cpu_reset)(drv)\n", """/* a reset clears the interrupt status, KVICE's event clock pointer with it */
#define cpu_reset() do { DRIVE_EXPORT(); (cpu_reset)(drv); DRIVE_EVENT_ATTACH(); DRIVE_IMPORT(); } while (0)
""")
    d = rep(d, """#define bank_limit (cpu->d_bank_limit)
#define bank_start (cpu->d_bank_start)
#define bank_base (cpu->d_bank_base)

#include "6510core_drive.c"
    }
""", """
#include "6510core_drive.c"
    }
    DRIVE_EXPORT();
    }
#undef CLK
#define CLK (*(drv->clk_ptr))
/* for the functions below: the registers in the drive context */
#define reg_pc (cpu->cpu_regs.pc)
#define bank_limit (cpu->d_bank_limit)
#define bank_start (cpu->d_bank_start)
#define bank_base (cpu->d_bank_base)
""")
    d = rep(d, "reg_pc == 0xebff, 0)) { gidle_arrival(drv, cpu); }", "reg_pc == 0xebff, 0)) { DRIVE_EXPORT(); gidle_arrival(drv, cpu); }")
    # G-idle 4's hook: a loop closed twice in a row with the same registers, with more than 48 cycles to go to the next
    # alarm or the slice's end (short slices, a C64 polling $DD00, stop here). lp_key: where the loop starts and the
    # registers in one word (two loops with the same word only cost a look); lp_bad: a loop glp_try() can't work out.
    d = rep(d, "#define CPU_ATTENTION (cpu->is_jammed)\n", """#define CPU_ATTENTION (cpu->is_jammed)
    uint32_t lp_key = 0;
    unsigned int lp_bad = 0x10000;
#ifdef GIDLE_SHADOW   /* the check has to see every pass */
#define DRIVE_LOOP_ROOM() 1
#else
#define DRIVE_LOOP_ROOM() ((int32_t)((uint32_t)*evp - (uint32_t)CLK) > 48)
#endif
#define DRIVE_LOOP_HOOK(from)                                                                          \\
    do {                                                                                               \\
        if (reg_pc <= (from)) {                                                                        \\
            uint32_t key = (((((uint32_t)reg_a << 8) ^ reg_x) << 8) ^ reg_y) << 8 ^ reg_pc;            \\
            if (key != lp_key) {                                                                       \\
                lp_key = key;                                                                          \\
            } else if (DRIVE_LOOP_ROOM() && reg_pc != lp_bad) {                                        \\
                DRIVE_EXPORT();                                                                        \\
                if (glp_try(drv, cpu)) {                                                               \\
                    lp_bad = reg_pc;                                                                   \\
                }                                                                                      \\
            }                                                                                          \\
        }                                                                                              \\
    } while (0)
""")
    # The C64 brings the drive up to date at every $DD00 access, ~2000 times a frame in the KERNAL's loads and mostly
    # for 4 or 11 cycles, so the way in counts: the clock sums in 32 bits (the 64-bit way for the rest: a gap over
    # 10000 cycles, a clock gone back), and the CPU loop's frame and registers only when the drive has cycles to run.
    head = """    drivecpu_wake_up(drv);

    /* Calculate number of main CPU clocks to emulate */
"""
    tail = "    /* Run drive CPU emulation until the stop_clk clock has been reached. */\n"
    a, z = d.index(head), d.index(tail)
    sums = d[a:z]
    d = d[:a] + d[z:]
    d = rep(d, """void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)
{
    CLOCK cycles;
    CLOCK tcycles;
""", """static __attribute__((noinline)) void drive_run(diskunit_context_t *drv)
{
""")
    d = rep(d, """
    cpu->last_clk = clk_value;
    drivecpu_sleep(drv);
}
""", """}

static __attribute__((noinline)) void drive_sums(diskunit_context_t *drv, drivecpu_context_t *cpu, CLOCK clk_value)
{
    CLOCK cycles;
    CLOCK tcycles;

""" + sums.rstrip() + """
}

void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)
{
    drivecpu_context_t *cpu = drv->cpu;
    const CLOCK last_clk = cpu->last_clk;
    const uint32_t last = (uint32_t)last_clk, cycles = (uint32_t)clk_value - last;
    const uint32_t hi = (uint32_t)(last_clk >> 32);

    if (__builtin_expect(cycles <= 10000 && (uint32_t)maincpu_clk - last <= 0xffffff
                         && (uint32_t)(clk_value >> 32) == hi && (uint32_t)(maincpu_clk >> 32) == hi
                         && (unsigned int)drv->cpud->sync_factor < 0x60000, 1)) {
        /* sync_factor * 10000 + 0xffff < 2^32 */
        uint32_t accum = (uint32_t)cpu->cycle_accum + (uint32_t)drv->cpud->sync_factor * cycles;

        cpu->stop_clk += accum >> 16;
        cpu->cycle_accum = accum & 0xffff;
    } else {
        drive_sums(drv, cpu, clk_value);
    }
    if (*(drv->clk_ptr) < cpu->stop_clk) {
        drive_run(drv);
    }

    cpu->last_clk = clk_value;
    drivecpu_sleep(drv);
}
""")
wr("6510core_drive.c", core)
if mode == "digestplant":   # the test must catch a skipped event: an interrupt no longer looked at at once
    d = rep(d, "|| cpu->is_jammed) ? 0 : drive_next_event(cpu);", "|| cpu->is_jammed) ? cpu->stop_clk : drive_next_event(cpu);")
if mode.startswith("digest"):   # a hash of the drive's state after every slice: must be the same with either loop
    d = rep(d, """    cpu->last_clk = clk_value;
    drivecpu_sleep(drv);
""", """    cpu->last_clk = clk_value;
    drivecpu_sleep(drv);
    drive_digest(drv, cpu);
""")
    d = rep(d, "/* AmiC64: the event clock, see fast1541.py */\n" if mode != "digestold" else
            "void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)\n{\n", """#include <stdlib.h>
static unsigned long long drive_dig = 0xcbf29ce484222325ull, drive_dig_calls, drive_dig_ops, drive_dig_ram, drive_dig_jam;
static void drive_digest_report(void)
{
    fprintf(stderr, "drivecpu digest: %llu slices, %llu run, %llu in RAM code, %llu jammed, hash %016llx\\n", drive_dig_calls, drive_dig_ops,
            drive_dig_ram, drive_dig_jam, drive_dig);
}
static void drive_digest(diskunit_context_t *drv, drivecpu_context_t *cpu)
{
    static CLOCK last;
    unsigned int i;
    const mos6510_regs_t *g = &cpu->cpu_regs;
#define DIG(v) (drive_dig = (drive_dig ^ (unsigned long long)(v)) * 0x100000001b3ull)
    if (drive_dig_calls++ == 0) {
        atexit(drive_digest_report);
    }
    drive_dig_ops += last != *(drv->clk_ptr);
    last = *(drv->clk_ptr);
    drive_dig_ram += g->pc < 0x800;
    drive_dig_jam += cpu->is_jammed != 0;
    DIG(last); DIG(cpu->stop_clk); DIG(cpu->cycle_accum); DIG(g->pc);
    DIG(g->a | g->x << 8 | g->y << 16 | (unsigned int)g->sp << 24); DIG(MOS6510_REGS_GET_STATUS(g));
    DIG(cpu->last_opcode_info); DIG(cpu->last_opcode_addr); DIG(cpu->cpu_last_data); DIG(cpu->rmw_flag);
    DIG(cpu->is_jammed); DIG(cpu->d_bank_start); DIG(cpu->d_bank_limit);
    DIG(cpu->int_status->global_pending_int); DIG(cpu->int_status->irq_clk); DIG(cpu->int_status->nirq);
    DIG(cpu->alarm_context->next_pending_alarm_clk);
    for (i = 0; i < 16; i++) {
        DIG(drv->via1d1541->via[i] | drv->via2->via[i] << 8);
    }
    DIG(drv->via1d1541->ifr | drv->via2->ifr << 8); DIG(drv->via2->read_clk); DIG(drv->via1d1541->read_clk);
    DIG(drv->drives[0]->GCR_read | drv->drives[0]->byte_ready_edge << 8 | drv->drives[0]->current_half_track << 16);
    if ((drive_dig_calls & 1023) == 0) {
        for (i = 0; i < 0x800; i++) {
            DIG(drv->drive_ram[i]);
        }
    }
#undef DIG
}

""" + ("/* AmiC64: the event clock, see fast1541.py */\n" if mode != "digestold" else
       "void drivecpu_execute(diskunit_context_t *drv, CLOCK clk_value)\n{\n"))
if mode in ("stats", "shadow", "shadowplant"):
    d = "#define GIDLE_STATS 1\n" + d
if mode.startswith("shadow"):
    d = "#define GIDLE_SHADOW 1\n" + d
if mode == "shadowplant":
    d = "#define GIDLE_PLANT 1\n" + d
wr("drivecpu.c", HEAD % "drive/drivecpu.c" + d)
