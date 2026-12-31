#!/usr/bin/env python3
"""fastcia.py [--up <dir>] <vice src> <out dir> [stats|probe]: a build-dir copy of KVICE's core/ciacore.c in which
timer B leaves out its idle underflow alarms, as VICE already does for timer A. KVICE stays untouched.

Why: some games start a CIA timer with a tiny period and its interrupt enabled and never read the ICR
(the RESTORE lock on CIA2: the NMI line stays low, so RESTORE can't fire). VICE then runs timer B's
alarm on every underflow (Defender of the Crown: every ~5 cycles, 40% of the emulator's work) although
nothing a program can see changes: the TB flag is set, the interrupt line is already asserted, and
both stay so until the ICR is read or written.

The change, exact to the cycle:
- ciacore_inttb doesn't set the next alarm while the TB flag, the IR bit and the interrupt line are
  all set already, no ICR read or acknowledge is still in the IFR pipeline, and PB7 isn't a timer
  output. It marks the CIA as "timer B idle" instead.
- Every path that can see or change timer B's state goes through cia_update_tb first (register reads
  and writes, ICR, CRB, latches, PB6/7, snapshots). There, an idle timer B is caught up: underflows up
  to FASTCIA_WINDOW cycles back in one step (their only effects, the TB flag and the interrupt line,
  are set already: setting them again changes nothing), then the alarm is set again and the last
  FASTCIA_WINDOW cycles run through VICE's own alarm code at their own cycles, as without the change.
  The window is far longer than the IFR pipeline (4 cycles), so what the access sees is the same.
- The 6526 timer B bug flag (an underflow the cycle after an ICR read) can't come from the one-step
  part: those underflows are long after the last ICR read (which sets the alarm again).
- CIA reset and snapshot loading clear the idle mark (they set the timers up anew).

Timer A (The Way of the Exploding Fist: timer A every 9 cycles, its interrupt masked, only to count
timer B down; 6.3 M alarms a minute, 39% of the PC's instructions), also exact to the cycle:
- When VICE keeps timer A's alarm only for timer B's steps (CRB counts TA) or an idle shift register
  in output mode (no byte in or queued, CNT settled), and not for its own interrupt or PB6, the next
  alarm is set FASTCIA_TA_MARGIN underflows before the one that takes timer B to 0, or (timer B not
  counting TA) not at all. Only while timer B is settled: a step in hand, nothing else in its pipeline.
- The underflows in between change timer B's count (one step each, done within 3 cycles, and timer
  A's period is at least 4), timer A's flag (masked, set again) and the toggle bit (kept as a count).
  At the planned alarm they are done in one go; any access goes through cia_update_ta first (timer A
  and B registers, ICR, CRA, CRB, PB6/7, snapshots, and now an SDR write in output mode), which does
  them up to FASTCIA_WINDOW cycles back and lets the last cycles run as without the change.
- stats mode counts any step done in one go while timer B wasn't settled as "bad" (none in 250 games)
  and can trace CIA1 between two clocks: FASTCIA_TRACE=from,to.

A timer running with latch 0 (Lykia, VVVVV, Grand Prix Circuit: 8 of 60 games looked at; the RESTORE lock
again) underflows on every cycle, and ciat_update (core/ciatimer.h) walked it cycle by cycle: 35 68k
instructions for each of a frame's 19656 cycles. Once settled, a step leaves the timer's state as it was and
counts one underflow, so all of them are done in one go, as VICE does for latch 1. The patched ciatimer.h is
written beside ciacore.c, which includes it. timerlock mode runs VICE's own loop beside it on a copy and
compares the state, count, clock and underflows at every call; timerplant gets one count wrong on purpose
(the check must stop).

Modes: none = the change; stats = the change + counts of alarms set and left out, printed at exit;
probe = stock behaviour, prints both CIAs' registers once a timer alarm has run 2,000,000 times;
census = stock behaviour, counts each CIA's timer alarms by the reason the next one is set, at exit.
"""
import os
import sys

args = sys.argv[1:]
up = None   # --up <dir>: upstream.py's patched copies, read in place of KVICE's files they cover
if "--up" in args:
    i = args.index("--up")
    up = args[i + 1]
    del args[i:i + 2]
    if not os.path.isdir(up):
        sys.exit("fastcia.py: --up %s: no such folder (run upstream.py first)" % up)
src, out = args[0], args[1]
mode = args[2] if len(args) > 2 else ""
if mode not in ("", "stats", "probe", "census", "timerlock", "timerplant"):
    sys.exit("fastcia.py: unknown mode " + mode)
tmode, mode = (mode, "") if mode.startswith("timer") else ("", mode)
os.makedirs(out, exist_ok=True)
cia_base = up if up is not None and os.path.exists(os.path.join(up, "core", "ciacore.c")) else src
c = open(os.path.join(cia_base, "core", "ciacore.c"), newline="").read()
NL = "\r\n" if "\r\n" in c else "\n"


def rep(s, a, b):
    a, b = a.replace("\n", NL), b.replace("\n", NL)
    if s.count(a) != 1:
        sys.exit("fastcia.py: KVICE's ciacore.c changed: %r found %d times" % (a[:60], s.count(a)))
    return s.replace(a, b)


head = """
/* AmiC64 fastcia.py (mode: %s): timer B's idle underflow alarms left out, exact to the cycle */
#include <stdio.h>
#include <stdlib.h>
#define FASTCIA_WINDOW 32
#define FASTCIA_TB_IDLE(c) ((((c)->irqflags & (CIA_IM_SET | CIA_IM_TB)) == (CIA_IM_SET | CIA_IM_TB)) \\
    && (c)->irq_enabled && (c)->ack_irqflags == 0 && !((c)->c_cia[CIA_CRB] & CIA_CR_PBON) \\
    && !((c)->ifr_delay & (CIA_IRQ_ACK1 | CIA_IRQ_ACK0 | CIA_IRQ_ACK_1 | CIA_IRQ_ACK_2 \\
                           | CIA_IRQ_READ0 | CIA_IRQ_READ1 | CIA_IRQ_READ2)))
#define FASTCIA_TA_MARGIN 3                  /* timer A alarms run as without the change before timer B's underflow */
static int fastcia_noskip = 0;               /* catching up: every alarm runs */
static unsigned long fastcia_run, fastcia_skip, fastcia_catchup;
static unsigned long fastcia_ta_ahead, fastcia_ta_off, fastcia_ta_steps, fastcia_ta_catchup, fastcia_ta_bad;
static unsigned long fastcia_ta_why[8];
static CLOCK fastcia_mark_clk;               /* stats: where the last timer A mark was set, and how */
static const char *fastcia_mark_how = "";
static const char *fastcia_where = "";
     /* stats: why timer A's next alarm stayed as it was */
static int fastcia_flags[8][2];              /* per CIA: [0] timer B's next alarm left out, [1] timer A's */
static int *fastcia_flag(void *ctx, int which)
{
    static void *who[8];
    int i;

    for (i = 0; i < 8 && who[i] != NULL && who[i] != ctx; i++) {
    }
    if (i == 8) {
        abort();
    }
    who[i] = ctx;
    return &fastcia_flags[i][which];
}
#define fastcia_idle(ctx) fastcia_flag((ctx), 0)
#define fastcia_ta_idle(ctx) fastcia_flag((ctx), 1)
static int fastcia_ta_any = 0;               /* CIAs with timer A's mark set: none, no lookup */
static void fastcia_ta_mark(void *ctx)
{
    int *f = fastcia_ta_idle(ctx);
    if (!*f) {
        *f = 1;
        fastcia_ta_any++;
    }
}
static int fastcia_ta_take(void *ctx)        /* the mark, cleared */
{
    int *f;
    if (fastcia_ta_any == 0) {
        return 0;
    }
    f = fastcia_ta_idle(ctx);
    if (!*f) {
        return 0;
    }
    *f = 0;
    fastcia_ta_any--;
    return 1;
}
""" % (mode or "plain")

if mode == "stats":
    head += """static void fastcia_report(void)
{
    fprintf(stderr, "fastcia: timer B alarms set %lu, left out %lu, catch-ups %lu\\n",
            fastcia_run, fastcia_skip, fastcia_catchup);
    fprintf(stderr, "fastcia: timer A ahead %lu, off %lu, timer B steps in one go %lu, catch-ups %lu, bad %lu\\n",
            fastcia_ta_ahead, fastcia_ta_off, fastcia_ta_steps, fastcia_ta_catchup, fastcia_ta_bad);
    fprintf(stderr, "fastcia: timer A kept: irq %lu pb6 %lu sr %lu latch %lu noalarm %lu nostep %lu near %lu\\n",
            fastcia_ta_why[0], fastcia_ta_why[1], fastcia_ta_why[2], fastcia_ta_why[3], fastcia_ta_why[4],
            fastcia_ta_why[5], fastcia_ta_why[6]);
}
static int fastcia_reg = 0;
static int fastcia_tron(CLOCK clk)           /* stats: trace window from FASTCIA_TRACE=from,to */
{
    static int init = 0;
    static unsigned long a = 0, b = 0;
    if (!init) {
        const char *e = getenv("FASTCIA_TRACE");
        init = 1;
        if (e != NULL) {
            sscanf(e, "%lu,%lu", &a, &b);
        }
    }
    return clk >= a && clk <= b && b != 0;
}
#define FASTCIA_TRACE(fc_c, fc_clk, ...) do { if (fastcia_tron(fc_clk) && (fc_c)->myname[3] == '1') { \\
    fprintf(stderr, "trace %lu: ", (unsigned long)(fc_clk)); fprintf(stderr, __VA_ARGS__); \\
    fprintf(stderr, " | TA st %04x cnt %u al %lu, TB st %04x cnt %u lat %u, CRB %02x\\n", (fc_c)->ta->state, (fc_c)->ta->cnt, \\
            (unsigned long)(fc_c)->ta->alarmclk, (fc_c)->tb->state, (fc_c)->tb->cnt, (fc_c)->tb->latch, (fc_c)->c_cia[CIA_CRB]); } } while (0)
#define FASTCIA_COUNT(x) do { if (!fastcia_reg) { fastcia_reg = 1; atexit(fastcia_report); } x; } while (0)
#define FASTCIA_BADLOG(fc_c, fc_what, fc_clk, fc_k) do { static int nlog = 0; if (nlog++ < 6) \\
    fprintf(stderr, "fastcia bad: %s (%s, mark %s at %lu) at %lu k %u: TA state %04x cnt %u latch %u clk %lu, TB state %04x cnt %u latch %u clk %lu, CRB %02x\\n", \\
            fc_what, fastcia_where, fastcia_mark_how, (unsigned long)fastcia_mark_clk, (unsigned long)(fc_clk), (unsigned)(fc_k), (fc_c)->ta->state, (fc_c)->ta->cnt, (fc_c)->ta->latch, (unsigned long)(fc_c)->ta->clk, \\
            (fc_c)->tb->state, (fc_c)->tb->cnt, (fc_c)->tb->latch, (unsigned long)(fc_c)->tb->clk, (fc_c)->c_cia[CIA_CRB]); } while (0)
"""
else:
    head += "#define FASTCIA_COUNT(x) do { } while (0)\n#define FASTCIA_BADLOG(c, what, clk, k) do { } while (0)\n#define FASTCIA_TRACE(c, clk, ...) do { } while (0)\n"

if mode in ("", "stats"):
    head += """
/* timer B counting timer A's underflows: k steps in one go. Only while timer B is settled (each step is
   done within 3 cycles, timer A's period is 4 or more) and k steps can't reach its underflow; then the
   k steps change nothing but the count. 0: not so (a bug: counted in stats as bad). */
static int fastcia_tb_steps(cia_context_t *c, CLOCK clk, unsigned int k)
{
    ciat_t *tb = c->tb;

    if ((c->c_cia[CIA_CRB] & (CIA_CRB_INMODE_TA | CIA_CR_START)) != (CIA_CRB_INMODE_TA | CIA_CR_START)) {
        return 1;                            /* VICE wouldn't step timer B */
    }
    if (ciat_update(tb, clk) != 0) {
        FASTCIA_BADLOG(c, "steps: timer B underflowed", clk, k);
        return 0;
    }
    if (!(tb->state & CIAT_CR_START)) {
        return 1;                            /* stopped: a step changes nothing */
    }
    if ((tb->state & (CIAT_STEP | CIAT_COUNT2 | CIAT_COUNT3 | CIAT_COUNT | CIAT_LOAD1 | CIAT_LOAD
                      | CIAT_CR_FLOAD | CIAT_OUT | CIAT_PHI2IN)) || tb->cnt <= k) {
        FASTCIA_BADLOG(c, "steps: timer B not settled or too near", clk, k);
        return 0;
    }
    tb->cnt -= (uint16_t)k;
    FASTCIA_COUNT(fastcia_ta_steps += k);
    return 1;
}

/* after a timer A alarm that VICE keeps only for timer B's steps or the idle shift register: the next
   alarm a few underflows before timer B's (timer B stepping), or none (nothing else needs one) */
static void fastcia_ta_plan(cia_context_t *c)
{
    ciat_t *ta = c->ta, *tb = c->tb;

    int why = ((c->c_cia[CIA_ICR] & CIA_IM_TA) && !(c->irqflags & CIA_IM_SET)) ? 0   /* timer A's own interrupt */
              : (c->c_cia[CIA_CRA] & CIA_CR_PBON) ? 1                                /* PB6 */
              : (c->sr_bits != 0 || c->sdr_valid                                     /* the shift register busy */
                 || (c->sdr_delay & ~ALL_SDR_CNT)                                    /* (the CNT output history */
                 || ((c->sdr_delay & ALL_SDR_CNT) != 0                               /*  settled is idle) */
                     && (c->sdr_delay & ALL_SDR_CNT) != ALL_SDR_CNT)) ? 2
              : ta->latch < 3 ? 3 : ta->alarmclk == CLOCK_MAX ? 4 : -1;

    if (why >= 0) {
        FASTCIA_COUNT(fastcia_ta_why[why]++);
        return;
    }
    if ((c->c_cia[CIA_CRB] & (CIA_CRB_INMODE_TA | CIA_CR_START)) == (CIA_CRB_INMODE_TA | CIA_CR_START)
        && (tb->state & CIAT_CR_START)) {
        unsigned int m;

        /* a step is in hand (count not yet down); timer B underflows at the step that takes it to 0 */
        if (!(tb->state & CIAT_STEP) || tb->cnt < FASTCIA_TA_MARGIN + 3
            || (tb->state & (CIAT_COUNT2 | CIAT_COUNT3 | CIAT_COUNT | CIAT_LOAD1 | CIAT_LOAD
                             | CIAT_CR_FLOAD | CIAT_OUT | CIAT_PHI2IN))) {
            FASTCIA_COUNT(fastcia_ta_why[(tb->state & CIAT_STEP) ? 6 : 5]++);
            return;
        }
        m = (unsigned int)tb->cnt - 1 - FASTCIA_TA_MARGIN;      /* the m-th next underflow, m >= 2 */
        FASTCIA_TRACE(c, ta->clk, "plan m %u from alarm %lu", m, (unsigned long)ta->alarmclk);
        ta->alarmclk += (CLOCK)(m - 1) * ((CLOCK)ta->latch + 1);
        alarm_set(ta->alarm, ta->alarmclk);
        FASTCIA_COUNT(fastcia_ta_ahead++; fastcia_mark_how = "ahead"; fastcia_mark_clk = ta->clk);
    } else {
        alarm_unset(ta->alarm);              /* timer B not stepped: as VICE does without a reason to keep it */
        ta->alarmclk = CLOCK_MAX;
        FASTCIA_COUNT(fastcia_ta_off++; fastcia_mark_how = "off"; fastcia_mark_clk = ta->clk);
    }
    fastcia_ta_mark(c);
}
"""

if mode == "probe":
    head += """
static void fastcia_probe(cia_context_t *cia_context, const char *who)
{
    static unsigned long n = 0;
    if (++n == 2000000) {
        fprintf(stderr, "fastcia probe (%s, %s): CRA %02x CRB %02x ICR mask %02x irqflags %02x "
                "TA latch %04x TB latch %04x ifr_delay %08x\\n", who, cia_context->myname,
                cia_context->c_cia[CIA_CRA], cia_context->c_cia[CIA_CRB], cia_context->c_cia[CIA_ICR],
                (unsigned)cia_context->irqflags, (unsigned)cia_context->ta->latch,
                (unsigned)cia_context->tb->latch, (unsigned)cia_context->ifr_delay);
    }
}
"""

if mode == "census":
    head += """
static unsigned long fcc[2][6];              /* CIA1/CIA2 x: TA irq, TA sr, TA cascade, TA none, TB set, TB none */
static void fastcia_census(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        fprintf(stderr, "fastcia census CIA%d: TA irq %lu sr %lu cascade %lu off %lu, TB set %lu off %lu\\n", i + 1,
                fcc[i][0], fcc[i][1], fcc[i][2], fcc[i][3], fcc[i][4], fcc[i][5]);
    }
}
static void fcc_count(cia_context_t *c, int k)
{
    static int reg = 0;
    if (!reg) {
        reg = 1;
        atexit(fastcia_census);
    }
    fcc[c->myname[3] == '2'][k]++;
}
"""
c = rep(c, "static void ciacore_intta(CLOCK offset, void *data);\n",
        head + "static void ciacore_intta(CLOCK offset, void *data);\n")

if mode == "census":
    c = rep(c, """        if (((cia_context->c_cia[CIA_ICR] & CIA_IM_TA) &&
             (!(cia_context->irqflags & CIA_IM_SET)))
            || (cia_context->c_cia[CIA_CRA] & (CIA_CRA_SPMODE|CIA_CRA_INMODE)) /* != CIA_CRA_SPMODE_IN|CIA_CRA_INMODE_PHI2 */
            || (cia_context->c_cia[CIA_CRB] & CIA_CRB_INMODE_TA)) {
            ciat_set_alarm(cia_context->ta, rclk);
        }""", """        if (((cia_context->c_cia[CIA_ICR] & CIA_IM_TA) &&
             (!(cia_context->irqflags & CIA_IM_SET)))
            || (cia_context->c_cia[CIA_CRA] & (CIA_CRA_SPMODE|CIA_CRA_INMODE)) /* != CIA_CRA_SPMODE_IN|CIA_CRA_INMODE_PHI2 */
            || (cia_context->c_cia[CIA_CRB] & CIA_CRB_INMODE_TA)) {
            ciat_set_alarm(cia_context->ta, rclk);
            fcc_count(cia_context, ((cia_context->c_cia[CIA_ICR] & CIA_IM_TA) && (!(cia_context->irqflags & CIA_IM_SET))) ? 0
                      : (cia_context->c_cia[CIA_CRB] & CIA_CRB_INMODE_TA) ? 2 : 1);
        } else {
            fcc_count(cia_context, 3);
        }""")
    c = rep(c, """        if (cia_context->c_cia[CIA_ICR] & CIA_IM_TB) {
            ciat_set_alarm(cia_context->tb, rclk);
        }""", """        if (cia_context->c_cia[CIA_ICR] & CIA_IM_TB) {
            ciat_set_alarm(cia_context->tb, rclk);
            fcc_count(cia_context, 4);
        } else {
            fcc_count(cia_context, 5);
        }""")
elif mode == "probe":
    c = rep(c, "    cia_do_update_ta(cia_context, rclk); /* may set CIA_IM_TA */\n",
            "    cia_do_update_ta(cia_context, rclk); /* may set CIA_IM_TA */\n    fastcia_probe(cia_context, \"TA\");\n")
    c = rep(c, "    cia_do_update_tb(cia_context, rclk);\n\n    ciat_ack_alarm(cia_context->tb, rclk);",
            "    cia_do_update_tb(cia_context, rclk);\n    fastcia_probe(cia_context, \"TB\");\n\n    ciat_ack_alarm(cia_context->tb, rclk);")
else:
    # the alarm handler: leave the next alarm out while nothing visible can change
    c = rep(c, """        /* if no interrupt flag we can safely skip alarms */
        if (cia_context->c_cia[CIA_ICR] & CIA_IM_TB) {
            ciat_set_alarm(cia_context->tb, rclk);
        }""", """        /* if no interrupt flag we can safely skip alarms; AmiC64 fastcia.py: also while the TB
           flag, the IR bit and the line are set already (cia_update_tb catches up) */
        if (cia_context->c_cia[CIA_ICR] & CIA_IM_TB) {
            if (fastcia_noskip == 0 && FASTCIA_TB_IDLE(cia_context)) {
                *fastcia_idle(cia_context) = 1;
                FASTCIA_COUNT(fastcia_skip++);
            } else {
                ciat_set_alarm(cia_context->tb, rclk);
                FASTCIA_COUNT(fastcia_run++);
            }
        }""")
    c = rep(c, """    rclk = *(cia_context->clk_ptr) - offset;

    CIAT_LOGIN(("ciaTimerB int_myciatb: myclk=%lu, rclk=%lu",""",
            """    rclk = *(cia_context->clk_ptr) - offset;
    *fastcia_idle(cia_context) = 0;          /* AmiC64 fastcia.py: set again below if left out */

    CIAT_LOGIN(("ciaTimerB int_myciatb: myclk=%lu, rclk=%lu",""")
    # the catch-up, before anything looks at timer B
    c = rep(c, """    if ((cia_context->c_cia[CIA_CRB] & (CIA_CRB_INMODE_TA|CIA_CR_START))
            == (CIA_CRB_INMODE_TA|CIA_CR_START)) {
        cia_update_ta(cia_context, rclk);
    }

    /*""", """    int *fc_idle = fastcia_idle(cia_context), fc_catchup = 0;

    if ((cia_context->c_cia[CIA_CRB] & (CIA_CRB_INMODE_TA|CIA_CR_START))
            == (CIA_CRB_INMODE_TA|CIA_CR_START)) {
        cia_update_ta(cia_context, rclk);
    }

    /* AmiC64 fastcia.py: timer B's alarms were left out: up to FASTCIA_WINDOW cycles back in one step
       (nothing visible changes there), then the alarm again, so the alarms of the last cycles run as
       without the change (below) */
    if (*fc_idle) {
        *fc_idle = 0;
        fc_catchup = 1;
        fastcia_noskip++;
        FASTCIA_COUNT(fastcia_catchup++);
        if (rclk > FASTCIA_WINDOW && cia_context->tb->clk < rclk - FASTCIA_WINDOW) {
            CLOCK rdi = cia_context->rdi;

            cia_context->rdi = rclk - FASTCIA_WINDOW;   /* long after the last ICR read: no TB bug */
            cia_do_update_tb(cia_context, rclk - FASTCIA_WINDOW);
            cia_context->rdi = rdi;
        }
        ciat_set_alarm(cia_context->tb, rclk);
    }

    /*""")
    c = rep(c, """    while (tmp <= rclk) {
        ciacore_inttb(*(cia_context->clk_ptr) - tmp, (void *)cia_context);
        last_tmp = tmp;
        tmp = ciat_alarm_clk(cia_context->tb);
    }

    if (last_tmp != rclk) {
        cia_do_update_tb(cia_context, rclk);
    }
}""", """    while (tmp <= rclk) {
        ciacore_inttb(*(cia_context->clk_ptr) - tmp, (void *)cia_context);
        last_tmp = tmp;
        tmp = ciat_alarm_clk(cia_context->tb);
    }

    if (last_tmp != rclk) {
        cia_do_update_tb(cia_context, rclk);
    }
    if (fc_catchup) {
        fastcia_noskip--;
    }
}""")
    # reset and snapshot loading set the timers up anew
    c = rep(c, "    ciat_reset(cia_context->tb, *(cia_context->clk_ptr));\n",
            "    ciat_reset(cia_context->tb, *(cia_context->clk_ptr));\n    *fastcia_idle(cia_context) = 0;\n"
            "    (void)fastcia_ta_take(cia_context);\n")
    c = rep(c, "    ciat_load_snapshot(cia_context->tb, rclk, cia_tbc, cia_tbl,",
            "    *fastcia_idle(cia_context) = 0;\n    (void)fastcia_ta_take(cia_context);\n"
            "    ciat_load_snapshot(cia_context->tb, rclk, cia_tbc, cia_tbl,")

    # ---- timer A: alarms kept only to step timer B (or for an idle shift register) ----
    # the alarm handler: the skipped underflows' steps in one go, then the next alarm planned
    c = rep(c, """    rclk = *(cia_context->clk_ptr) - offset;

    CIAT_LOGIN(("ciaTimerA ciacore_intta: myclk=%lu rclk=%lu",""",
            """    rclk = *(cia_context->clk_ptr) - offset;
    int fc_ahead = fastcia_ta_take(cia_context), fc_arm = 0, fc_n;   /* AmiC64 fastcia.py */
    FASTCIA_TRACE(cia_context, rclk, "intta ahead %d noskip %d", fc_ahead, fastcia_noskip);

    CIAT_LOGIN(("ciaTimerA ciacore_intta: myclk=%lu rclk=%lu",""")
    c = rep(c, """    cia_do_update_ta(cia_context, rclk); /* may set CIA_IM_TA */
""", """    /* cia_do_update_ta, with the count of underflows kept: more than one only after alarms planned ahead */
    if ((fc_n = ciat_update(cia_context->ta, rclk))) {
        cia_set_irq_flag(cia_context, rclk, CIA_IM_TA);
        cia_context->tat = (cia_context->tat + fc_n) & 1;
    }
    if (fc_ahead && (fc_n < 1 || !(cia_context->ta->state & CIAT_OUT))) {
        FASTCIA_BADLOG(cia_context, "planned alarm not on an underflow", rclk, fc_n);
    }
    FASTCIA_COUNT(fastcia_where = "alarm");
    if (fc_ahead && (fc_n < 1 || !(cia_context->ta->state & CIAT_OUT)
                     || (fc_n > 1 && !fastcia_tb_steps(cia_context, rclk, (unsigned int)fc_n - 1)))) {
        FASTCIA_COUNT(fastcia_ta_bad++);     /* the planned alarm wasn't on an underflow, or timer B wasn't settled */
    }
""")
    c = rep(c, """            || (cia_context->c_cia[CIA_CRB] & CIA_CRB_INMODE_TA)) {
            ciat_set_alarm(cia_context->ta, rclk);
        }""", """            || (cia_context->c_cia[CIA_CRB] & CIA_CRB_INMODE_TA)) {
            fc_arm = 1;                      /* AmiC64 fastcia.py: set at the end, after timer B's step */
        }""")
    c = rep(c, """        cia_update_tb(cia_context, rclk);
        cia_do_step_tb(cia_context, rclk);
    }

    CIAT_LOGOUT((""));
}""", """        cia_update_tb(cia_context, rclk);
        cia_do_step_tb(cia_context, rclk);
    }

    if (fc_arm) {
        ciat_set_alarm(cia_context->ta, rclk);
        if (fastcia_noskip == 0) {
            fastcia_ta_plan(cia_context);
        }
    }

    CIAT_LOGOUT((""));
}""")
    # the catch-up, before anything looks at timer A (and so timer B, which updates timer A first)
    c = rep(c, """static void cia_update_ta(cia_context_t *cia_context PARAMREG(a0), CLOCK rclk PARAMREG(d0))
{
    CLOCK tmp, last_tmp;
""", """static void cia_update_ta(cia_context_t *cia_context PARAMREG(a0), CLOCK rclk PARAMREG(d0))
{
    CLOCK tmp, last_tmp;
    int fc_catchup = 0;

    /* AmiC64 fastcia.py: timer A's alarms were left out or planned ahead: its underflows (and timer B's
       steps) up to FASTCIA_WINDOW cycles back in one go, then the alarm again, so the last cycles run
       as without the change (below) */
    if (fastcia_ta_take(cia_context)) {
        fc_catchup = 1;
        fastcia_noskip++;
        FASTCIA_COUNT(fastcia_ta_catchup++);
        FASTCIA_TRACE(cia_context, rclk, "catch-up");
        if (rclk > FASTCIA_WINDOW && cia_context->ta->clk < rclk - FASTCIA_WINDOW) {
            CLOCK c0 = rclk - FASTCIA_WINDOW;
            int n = ciat_update(cia_context->ta, c0);

            if (n) {
                cia_set_irq_flag(cia_context, c0, CIA_IM_TA);
                cia_context->tat = (cia_context->tat + n) & 1;
                FASTCIA_COUNT(fastcia_where = "catch-up");
                if (!fastcia_tb_steps(cia_context, c0, (unsigned int)n)) {
                    FASTCIA_COUNT(fastcia_ta_bad++);
                }
            }
        }
        ciat_set_alarm(cia_context->ta, rclk);
    }
""")
    c = rep(c, """    if (last_tmp != rclk) {
        cia_do_update_ta(cia_context, rclk);
    }

}""", """    if (last_tmp != rclk) {
        cia_do_update_ta(cia_context, rclk);
    }
    if (fc_catchup) {
        fastcia_noskip--;    FASTCIA_TRACE(cia_context, rclk, "catch-up done");
    }
}""")
    # a byte for the shift register: it shifts on timer A's underflows, so timer A's alarms first
    c = rep(c, """                schedule_sdr_alarm(cia_context, rclk, CIA_SDR_SET1);
            }
            DBG(("write SDR(2)""", """                if (fastcia_ta_any && *fastcia_ta_idle(cia_context)) {
                    cia_update_ta(cia_context, rclk);   /* AmiC64 fastcia.py */
                }
                schedule_sdr_alarm(cia_context, rclk, CIA_SDR_SET1);
            }
            DBG(("write SDR(2)""")

open(os.path.join(out, "ciacore.c"), "w", newline="").write(c)

# ---- a timer with latch 0: every cycle an underflow, done in one go ----
hp = os.path.join(up, "core", "ciatimer.h") if up is not None else ""
h = open(hp if hp and os.path.exists(hp) else os.path.join(src, "core", "ciatimer.h"), newline="").read()
NL = "\r\n" if "\r\n" in h else "\n"
if mode in ("", "stats"):
    a = "_CIAT_FUNC int ciat_update(ciat_t *state, CLOCK cclk)"
    e = "/*\n * Timer operations\n */".replace("\n", NL)
    if h.count(a) != 1 or h.count(e) != 1:
        sys.exit("fastcia.py: KVICE's ciatimer.h changed")
    old = h[h.index(a):h.index(e)]           # VICE's own, for timerlock
    h = rep(h, """        } else {
            /* inc */
            if (state->cnt && (t & CIAT_COUNT3)) {
                state->cnt--;
            }
            t = ciat_table[t];
            state->clk++;
        }
""", """        } else
        if (t == (CIAT_OUT | CIAT_LOAD | CIAT_PHI2IN | CIAT_COUNT2 | CIAT_CR_START)
            && state->cnt == 0
            && state->latch == 0) {
            /* AmiC64 fastcia.py: latch=0, settled: each cycle underflows and leaves the state as it is */
            n += (int)(cclk - state->clk)%s;
            state->clk = cclk;
        } else {
            /* inc */
            if (state->cnt && (t & CIAT_COUNT3)) {
                state->cnt--;
            }
            t = ciat_table[t];
            state->clk++;
        }
""" % (" + (cclk > 20000000 ? 1 : 0)" if tmode == "timerplant" else ""))
    if tmode:
        h = h.replace(a, "_CIAT_FUNC int ciat_update_new(ciat_t *state, CLOCK cclk)")
        h = h.replace(e, old.replace("int ciat_update(", "int ciat_update_old(") + """#include <stdio.h>
#include <stdlib.h>
static unsigned long tl_calls, tl_zero;
static void tl_report(void)
{
    fprintf(stderr, "timerlock: %lu calls the same, %lu with latch 0\\n", tl_calls, tl_zero);
}
_CIAT_FUNC int ciat_update(ciat_t *state, CLOCK cclk)
{
    ciat_t o = *state;
    int zero = state->latch == 0 && state->clk < cclk && (state->state & CIAT_CR_START);
    int a = ciat_update_old(&o, cclk), b = ciat_update_new(state, cclk);

    if (tl_calls++ == 0) {
        atexit(tl_report);
    }
    tl_zero += zero;
    if (a != b || o.state != state->state || o.cnt != state->cnt || o.clk != state->clk || o.latch != state->latch) {
        fprintf(stderr, "timerlock: DIFFERENT at %lu: n %d/%d state %04x/%04x cnt %u/%u\\n", (unsigned long)cclk,
                a, b, o.state, state->state, o.cnt, state->cnt);
        abort();
    }
    return b;
}

""".replace("\n", NL) + e)
open(os.path.join(out, "ciatimer.h"), "w", newline="").write(h)
print("fastcia.py: wrote " + os.path.join(out, "ciacore.c") + (" (" + mode + ")" if mode else ""))
