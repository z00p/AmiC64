#!/usr/bin/env python3
"""upstream.py <vice src> <out dir>: fixes from VICE trunk after 3.10 (24 Dec 2025), ported to KVICE's sources
as patched copies in <out dir>, at the source tree's relative paths (core/ciacore.c, drive/iec/via1d1541.c,
drive/rotation.c). KVICE stays untouched. fastcia.py and fast1541.py read these copies instead of KVICE's
(their --up <out dir> option), so the upstream fixes come first and their own changes go on top.

Each fix is the upstream change line for line; each pattern must be found exactly once, or nothing is
written and the script stops (KVICE changed, or the fix arrived there already).

CIA (core/ciacore.c, read in SourceForge's web view, 16 Dec 2026):
- r45952 + r45957 (rhialto, Jan 2026, Dag Lem's patch for bug #1219): strange_extra_sdr_flags() sets the
  SDR interrupt for a byte still being shifted when the mode switches, and uses the CNT history every
  CIA model shows (the old 6526 case was the 4485's).
- r46306 (rhialto, Oct 2026, bug 2267): ciacore_async_interrupt() moves the idle alarm to the next cycle
  also when it was due sooner (FLAG, CNT or SP interrupts could be lost).
- r46480 (ikorb, Dec 2026): the TOD alarm is set from the cycle it was due, not the cycle it ran: the TOD
  ran 50-100 ppm slow.
- r46510 (ikorb, Dec 2026): an SDR or TOD flag set after another alarm of the same CIA ran the IFR
  pipeline in that cycle no longer waits for the next CIA event (up to 5000 cycles) to interrupt.
- Not taken: r46529/r46530 (CIA snapshot module 2.6): older AmiC64 builds could not load the states.

1541:
- r45982 (gpz, Feb 2026): VIA1 port B reads honour DDRB; inputs not driven read high (viavarious 10-14).
- r46463 (ikorb, Dec 2026): a drive snapshot restores the read circuit's filter_last_state from its own
  saved value (it took filter_state).
- Not needed: r46440 (rotation reset with the drive clock): KVICE resets the rotation in cpu_reset() and
  rotation_rotate_disk() restarts from the current clock when the drive clock went back.

KVICE's own (23 Dec 2026; upstream VICE has no event clock):
- interrupt.c: interrupt_cpu_status_reset() cleared cs->event_clk with the rest of the struct, and the main CPU
  sets it only once, before its first reset. So interrupt_event_wake() did nothing, and an interrupt raised by a
  register write (not by an alarm) waited for the next alarm. The pointer is now kept. Against VICE's own tests
  before every opcode: 358 OneLoad64 carts, 1503 frames each, all equal; without the fix 5 of them differ
  (Glider Rider, Blackwyche, Deathscape, Miner 2049'er, Out Run).

AmiC64's own (25 Dec 2026):
- joyport/joystick.c: joystick_process_latch() held every stick change back by a random 1 to 19656 cycles (~10 ms on
  average, up to a frame), so that changes don't all come at the same point of a frame. AmiC64 reads the pad once a
  frame, so the wait was only lag, and a C64 sees its stick at once: now the shortest wait VICE could pick, 1 cycle.
"""
import os
import sys

src, out = sys.argv[1], sys.argv[2]


def load(rel):
    return open(os.path.join(src, rel), encoding="utf-8", errors="surrogateescape", newline="").read()


def save(rel, s):
    p = os.path.join(out, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    old = open(p, encoding="utf-8", errors="surrogateescape", newline="").read() if os.path.exists(p) else None
    if old != s:   # unchanged copies keep their time stamp
        open(p, "w", encoding="utf-8", errors="surrogateescape", newline="").write(s)


def patcher(rel, s):
    nl = "\r\n" if "\r\n" in s else "\n"

    def rep(t, a, b):
        a, b = a.replace("\n", nl), b.replace("\n", nl)
        if t.count(a) != 1:
            sys.exit("upstream.py: %s: pattern found %d times, wanted once: %r" % (rel, t.count(a), a[:70]))
        return t.replace(a, b)
    return rep


HEAD = "/* AmiC64: KVICE's %s with fixes from VICE trunk after 3.10 (tools/phase2/upstream.py) */\n"

# ---- core/ciacore.c ----
rel = "core/ciacore.c"
c = load(rel)
rep = patcher(rel, c)
# r45952 + r45957
c = rep(c, """static inline void strange_extra_sdr_flags(cia_context_t *cia_context, CLOCK rclk, uint8_t byte)
{
    if ((byte & CIA_CRA_SPMODE_OUT) == CIA_CRA_SPMODE_IN) {
""", """static inline void strange_extra_sdr_flags(cia_context_t *cia_context, CLOCK rclk, uint8_t byte)
{
    if ((cia_context->sr_bits > 1 && cia_context->sr_bits < 15) ||
        (cia_context->sr_bits == 15 && !(cia_context->sdr_delay & CIA_SDR_CNT2))) {
        schedule_sdr_alarm(cia_context, rclk, CIA_SDR_SET_SDR_IRQ2);
    }

    if ((byte & CIA_CRA_SPMODE_OUT) == CIA_CRA_SPMODE_IN) {
""")
c = rep(c, """        if (cia_context->model == CIA_MODEL_6526) {
            cnt_wanted = (CIA_SDR_CNT0 | CIA_SDR_CNT1 | CIA_SDR_CNT2);
        } else {
            cnt_wanted = (               CIA_SDR_CNT1 | CIA_SDR_CNT2);
""", """        /* if (cia_context->model == CIA_MODEL_6526_4485) {
            cnt_wanted = (CIA_SDR_CNT0 | CIA_SDR_CNT1 | CIA_SDR_CNT2);
        } else */ {
            cnt_wanted = (               CIA_SDR_CNT1 | CIA_SDR_CNT2);
""")
# r46306
c = rep(c, """    if (idleclk > rclk + 1) {
        /*
         * If not already scheduled for the near future, re-schedule
         * it sooner. We could schedule it for rclk+0 if we could be
         * sure it won't be scheduled twice then (but we can't).
         */
        alarm_set(cia_context->idle_alarm, rclk + 1);
    } else {
        DBG(("ciacore_async_interrupt: idleclk == rclk + %ld", (long)(idleclk - rclk)));
    }
""", """    if (idleclk != rclk + 1) {
        /*
         * If not already scheduled for the next cycle, re-schedule it
         * there. We could schedule it for rclk+0 if we could be sure it
         * won't be scheduled twice then (but we can't).
         * Also when it is due sooner: an idle alarm at or before rclk
         * that has not run yet would run with a clock older than
         * ifr_clock, which cia_set_irq_flag() just caught up to rclk, so
         * ciacore_idle() would skip cia_ifr_current() and the new flag
         * would raise no interrupt until the next one.
         */
        alarm_set(cia_context->idle_alarm, rclk + 1);
    }
""")
# r46480 (the TOD alarm handler; the reset path sets todclk the old way, rightly)
c = rep(c, """    cia_context->todclk = *(cia_context->clk_ptr) + cia_context->todticks;
    alarm_set(cia_context->tod_alarm, cia_context->todclk);

    if (!(cia_context->todstopped)) {
""", """    /* schedule relative to when this tick was due */
    cia_context->todclk = rclk + cia_context->todticks;
    alarm_set(cia_context->tod_alarm, cia_context->todclk);

    if (!(cia_context->todstopped)) {
""")
# r46510
for who, note in (("intsdr", """            /*
             * Another alarm of this CIA (timer A/B, idle) has already run the
             * IFR delay line for this cycle, before the SDR flag was set. Make
             * sure the next cycle is run soon, or the new flag would only be
             * seen at the next CIA event (up to CIA_MAX_IDLE_CYCLES later).
             * See ciacore_inttod_entry().
             */
"""), ("inttod", """            /*
             * Another alarm of this CIA (timer A/B) has already run the IFR
             * delay line for this cycle, before the TOD alarm flag was set.
             * Make sure the next cycle is run soon, or the new flag would only
             * be seen at the next CIA event (up to CIA_MAX_IDLE_CYCLES later).
             */
""")):
    old = """    ciacore_%s(offset, data);

    cia_ifr_catchup(cia_context, rclk);
    if (cia_context->ifr_clock == rclk) { /* don't call it twice */
        cia_ifr_current(cia_context, rclk, CIA_IFR_CUR_NXT);
    }
""" % who
    c = rep(c, old, old[:-6] + "    } else if (cia_context->new_irqflags) {\n" + note.replace("            ", "        ")
            + """        CLOCK idleclk = alarm_clk(cia_context->idle_alarm);
        if (idleclk == 0 || idleclk > cia_context->ifr_clock) {
            alarm_set(cia_context->idle_alarm, cia_context->ifr_clock);
        }
    }
""")
cia = c

# ---- drive/iec/via1d1541.c ----
rel = "drive/iec/via1d1541.c"
v = load(rel)
rep = patcher(rel, v)
# r45982
v = rep(v, """static uint8_t read_prb(via_context_t *via_context)
{
    uint8_t byte;
    uint8_t orval;
    drivevia1_context_t *via1p;

    via1p = (drivevia1_context_t *)(via_context->prv);

    /* 0 for drive0, 0x20 for drive 1 */
    orval = (via1p->number << 5);

    if (iecbus != NULL) {
        byte = (((via_context->via[VIA_PRB] & 0x1a)
                 | iecbus->drv_port) ^ 0x85) | orval;
    } else {
        byte = (((via_context->via[VIA_PRB] & 0x1a)
                 | iec_drive_read(via1p->number)) ^ 0x85) | orval;
    }
""", """/*
   Bit  7   |   ATN IN
   Bits 6-5 |   Device address preset switches IN
            |     00 = #8, 01 = #9, 10 = #10, 11 = #11
   Bit  4   |   ATN acknowledge OUT
   Bit  3   |   CLOCK OUT
   Bit  2   |   CLOCK IN
   Bit  1   |   DATA OUT
   Bit  0   |   DATA IN

   IN mask:     1110 0101   0xe5
   OUT mask:    0001 1010   0x1a
*/
static uint8_t read_prb(via_context_t *via_context)
{
    uint8_t byte;
    uint8_t driveid;
    drivevia1_context_t *via1p;

    via1p = (drivevia1_context_t *)(via_context->prv);

    driveid = (via1p->number << 5) & 0x60;

    if (iecbus != NULL) {
        uint8_t tmp = (iecbus->drv_port ^ 0x85) | 0x1a | driveid ;
        byte = ((via_context->via[VIA_PRB] & via_context->via[VIA_DDRB])
                | (tmp & ~(via_context->via[VIA_DDRB])));
    } else {
        uint8_t tmp = (iec_drive_read(via1p->number) ^ 0x85) | 0x1a | driveid;
        byte = ((via_context->via[VIA_PRB] & via_context->via[VIA_DDRB])
                | (tmp & ~(via_context->via[VIA_DDRB])));
    }
""")

# ---- interrupt.c ----
rel = "interrupt.c"
q = load(rel)
rep = patcher(rel, q)
q = rep(q, """    char **int_name;

    num_ints = cs->num_ints;
""", """    char **int_name;
    CLOCK *event_clk = cs->event_clk;

    num_ints = cs->num_ints;
""")
q = rep(q, """    cs->last_opcode_info_ptr = last_opcode_info_ptr;

    cs->num_last_stolen_cycles = 0;
""", """    cs->last_opcode_info_ptr = last_opcode_info_ptr;
    cs->event_clk = event_clk;  /* AmiC64: kept, the CPU loop sets it only once */
    interrupt_event_wake(cs);

    cs->num_last_stolen_cycles = 0;
""")

# ---- drive/rotation.c ----
rel = "drive/rotation.c"
r = load(rel)
rep = patcher(rel, r)
# r46463
r = rep(r, "        rotation[dnr].filter_last_state = drive->snap_filter_state;\n",
        "        rotation[dnr].filter_last_state = drive->snap_filter_last_state;\n")

# ---- joyport/joystick.c ----
rel = "joyport/joystick.c"
j = load(rel)
rep = patcher(rel, j)
j = rep(j, "    CLOCK delay = lib_unsigned_rand(1, (unsigned int)machine_get_cycles_per_frame());\n",
        "    CLOCK delay = 1;            /* AmiC64: at once, as on a C64 (VICE: a random part of a frame) */\n")

for rel, s in (("joyport/joystick.c", j), ("core/ciacore.c", cia), ("drive/iec/via1d1541.c", v), ("drive/rotation.c", r), ("interrupt.c", q)):
    nl = "\r\n" if "\r\n" in s else "\n"
    save(rel, (HEAD % rel).replace("\n", nl) + s)
print("upstream.py: joystick.c, ciacore.c, via1d1541.c, rotation.c, interrupt.c written to", out)
