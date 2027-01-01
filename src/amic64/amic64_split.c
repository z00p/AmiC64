/* amic64_split.c: where VICE's frame goes on the A1200, by alarm (AMIC64_SPLIT=1, a test aid; 20 Dec 2026).
 *
 * VICE's frame is its CPU loop plus the alarm callbacks it dispatches (VIC-II raster and fetch, CIA timers,
 * SID, drive...). alarm_new is wrapped at link time (-Wl,--wrap=alarm_new): each alarm's callback goes
 * through a trampoline that times one call in 16 with Emu68's ARM counter (MOVEC $0E1 through exec's
 * Supervisor(), ~3 us a read: every call would bury what it measures). Also here, not a test aid: the
 * sound_flush wrap that runs the SID in slices of a frame (see "Sound in bigger slices"). At quit the log gets each alarm's
 * calls a frame and its estimated us a frame; the CPU core is what the alarms leave of VICE's frame.
 * A sample in which a frame ended (the raster alarm that calls vsync: sound, display and the wait) is
 * left out. tick_now and sound_flush (KVICE calls them every 16 lines) are timed too. Caution: the
 * raster alarms run once a line and sound_flush every 16th, so one-in-16 sampling of them can alias. Emu68 only: elsewhere the MOVEC is illegal, so the trampoline is off unless AMIC64_SPLIT is set.
 */
#include <stdlib.h>
#include <string.h>

#include "vice.h"
#include "alarm.h"

void Sys_Log(const char *fmt, ...);

unsigned long amic64_split_frames;           /* counted by amic64_host.c at the end of each paced frame */

#define SLOTS 256
static struct slot {
    const char *name;
    alarm_callback_t cb;
    void *data;
    unsigned long calls, timed, ticks;
} slots[SLOTS];
static int nslots, split_wanted = -1;
static unsigned long pair_ticks, pair_n;    /* what an empty timed pair reads: taken off each sample */
static unsigned long cpu_t, cpu_ticks, cpu_n, all_calls;   /* the CPU's stretches between two alarms */
static int cpu_pending;

unsigned long emu68_cnt(void);
__asm__(
    "    .text\n"
    "    .even\n"
    "split_sv: .short 0x4E7A,0x00E1\n"        /* movec CNTVALLO,d0 (Emu68: the ARM counter, 54 MHz) */
    "    rte\n"
    "    .globl _emu68_cnt\n"
    "_emu68_cnt: move.l a5,-(sp)\n move.l a6,-(sp)\n move.l 4.w,a6\n lea split_sv(pc),a5\n"
    "    jsr -30(a6)\n move.l (sp)+,a6\n move.l (sp)+,a5\n rts\n");

static void tramp(CLOCK offset, void *data)
{
    struct slot *s = data;

    all_calls++;
    if (cpu_pending) {                       /* the stretch since the last timed alarm: the CPU's (one read late) */
        unsigned long t = emu68_cnt();

        cpu_ticks += t - cpu_t;
        cpu_n++;
        cpu_pending = 0;
    }
    if ((++s->calls & 15) == 0) {
        unsigned long f = amic64_split_frames, t0 = emu68_cnt(), t1;

        s->cb(offset, s->data);
        t1 = emu68_cnt();
        if (f == amic64_split_frames) {
            s->ticks += t1 - t0;
            s->timed++;
            cpu_t = emu68_cnt();
            cpu_pending = 1;
        }
        if ((s->calls & 1023) == 0) {        /* now and then: what the reads cost by themselves */
            t0 = emu68_cnt();
            t1 = emu68_cnt();
            pair_ticks += t1 - t0;
            pair_n++;
        }
        return;
    }
    s->cb(offset, s->data);
}

alarm_t *__real_alarm_new(alarm_context_t *context, const char *name, alarm_callback_t callback, void *data);

alarm_t *__wrap_alarm_new(alarm_context_t *context, const char *name, alarm_callback_t callback, void *data)
{
    if (split_wanted < 0) {
        split_wanted = getenv("AMIC64_SPLIT") != NULL;
    }
    if (split_wanted && nslots < SLOTS) {
        struct slot *s = &slots[nslots++];

        s->name = name;
        s->cb = callback;
        s->data = data;
        return __real_alarm_new(context, name, tramp, s);
    }
    return __real_alarm_new(context, name, callback, data);
}

/* the host clock and the sound flush, which KVICE calls every 16 raster lines (vsync.c): calls and time */
typedef unsigned long tick_t_;
tick_t_ __real_tick_now(void);
int __real_sound_flush(void);
static unsigned long tk_calls, tk_timed, tk_ticks, sf_calls, sf_timed, sf_ticks;

tick_t_ __wrap_tick_now(void)
{
    if (split_wanted > 0 && (++tk_calls & 7) == 0) {
        unsigned long t0 = emu68_cnt(), t1;
        tick_t_ r = __real_tick_now();

        t1 = emu68_cnt();
        tk_ticks += t1 - t0;
        tk_timed++;
        return r;
    }
    return __real_tick_now();
}

/* Sound in bigger slices (20 Dec 2026): KVICE's vsync line hook flushes the sound every 16 raster lines.
   AmiC64 only needs it once a frame (the host's own flush in vsyncarch_postsync, amic64_flush_host, which
   always runs), and in between the SID is still caught up at every SID register read or write (VICE's
   sound_store/sound_read). Leaving the line hook's flushes out lets reSID run in slices of a frame instead
   of 16 lines, between which its code and tables fell out of the caches: on the A1200 0.2 ms a frame off
   bnop, 0.44 ms off Commando, the rest of the emulation faster too. VICE's buffer (60 ms) holds a frame.
   Not the same output sample for sample, but as accurate: Commando rendered on the PC with the same
   sample grid, 16-line, 32, 64 and frame slices differ by -50 dB and are equally close to reSID's exact
   resampling (within 0.1 dB in every band). Recordings of two A1200 runs differ more (-14 dB, all treble):
   the sound starts a fraction of a sample later, which moves reSID's sample grid, nothing worse.
   AMIC64_FLUSHN=n: every n-th line-hook flush through (1: as before). */
int amic64_flush_host;
#ifdef AMIC64_PPC
extern int amic64_ppc_on;   /* the SID is on the PPC: every 16 lines it gets its cycles, so it works along with the 68k */
#else
#define amic64_ppc_on 0
#endif
static int flush_n = -1, flush_k, flush_last = 1;

int __wrap_sound_flush(void)
{
    if (flush_n < 0) {
        const char *e = getenv("AMIC64_FLUSHN");

        flush_n = e != NULL && atoi(e) > 0 ? atoi(e) : 0;
    }
    if (!amic64_flush_host && !amic64_ppc_on && (flush_n == 0 || (++flush_k % flush_n) != 0)) {
        return flush_last;
    }
    if (split_wanted > 0 && (++sf_calls & 3) == 0) {
        unsigned long t0 = emu68_cnt(), t1;
        int r = __real_sound_flush();

        t1 = emu68_cnt();
        sf_ticks += t1 - t0;
        sf_timed++;
        return flush_last = r;
    }
    return flush_last = __real_sound_flush();
}

#ifdef AMIC64_DRIVESPLIT
/* AMIC64_DRIVESPLIT test builds (CMake option, 21 Dec 2026): the True 1541's share on the A1200. Wrapped at link
   time: drivecpu_execute (the drive CPU's catch-up, one call in 4 timed) and rotation_rotate_disk (the read
   circuit, called at every BVC/BVS/PHP and VIA2 access; one call in 32 timed, never inside a timed drive call,
   so the two samples don't nest). The drive's time includes the rotation calls made from it. */
struct diskunit_context_s;
struct drive_s;
void __real_drivecpu_execute(struct diskunit_context_s *drv, CLOCK clk_value);
void __real_rotation_rotate_disk(struct drive_s *dptr);
static unsigned long dx_calls, dx_timed, dx_ticks, rt_calls, rt_timed, rt_ticks;
static int dx_in;

void __wrap_drivecpu_execute(struct diskunit_context_s *drv, CLOCK clk_value)
{
    if (split_wanted > 0 && (++dx_calls & 3) == 0) {
        unsigned long f = amic64_split_frames, t0, t1;

        dx_in = 1;
        t0 = emu68_cnt();
        __real_drivecpu_execute(drv, clk_value);
        t1 = emu68_cnt();
        dx_in = 0;
        if (f == amic64_split_frames) {
            dx_ticks += t1 - t0;
            dx_timed++;
        }
        return;
    }
    __real_drivecpu_execute(drv, clk_value);
}

void __wrap_rotation_rotate_disk(struct drive_s *dptr)
{
    if (split_wanted > 0 && (++rt_calls & 31) == 0 && !dx_in) {
        unsigned long t0 = emu68_cnt(), t1;

        __real_rotation_rotate_disk(dptr);
        t1 = emu68_cnt();
        rt_ticks += t1 - t0;
        rt_timed++;
        return;
    }
    __real_rotation_rotate_disk(dptr);
}

static void drivesplit_report(unsigned long frames, unsigned long pair)
{
    if (dx_timed) {
        unsigned long ns = dx_ticks / dx_timed > pair ? (dx_ticks / dx_timed - pair) * 1000 / 54 : 0;
        Sys_Log("split: drivecpu_execute %lu calls/frame, %lu ns a call = %lu us a frame (rotation inside)",
                dx_calls / frames, ns, (unsigned long)((unsigned long long)ns * dx_calls / frames / 1000));
    }
    if (rt_timed) {
        unsigned long ns = rt_ticks / rt_timed > pair ? (rt_ticks / rt_timed - pair) * 1000 / 54 : 0;
        Sys_Log("split: rotation_rotate_disk %lu calls/frame, %lu ns a call = %lu us a frame (%lu timed)",
                rt_calls / frames, ns, (unsigned long)((unsigned long long)ns * rt_calls / frames / 1000), rt_timed);
    }
}
#endif

void amic64_split_report(unsigned long frames, unsigned long vice_us)
{
    int i;
    unsigned long pair = pair_n ? pair_ticks / pair_n : 0, sum = 0;   /* libnix's printf: no %f */

    Sys_Log("split: %d alarms wrapped (wanted %d), %lu frames", nslots, split_wanted, frames);
    if (!split_wanted || frames == 0) {
        return;
    }
    Sys_Log("split: alarms (one call in 16 timed, %lu ns a read pair taken off):", pair * 1000 / 54);
    for (i = 0; i < nslots; i++) {
        struct slot *s = &slots[i];
        unsigned long ns = 0, us;            /* ns a call, us a frame */

        if (s->calls == 0) {
            continue;
        }
        if (s->timed && s->ticks / s->timed > pair) {
            ns = (s->ticks / s->timed - pair) * 1000 / 54;
        }
        us = (unsigned long)((unsigned long long)ns * s->calls / frames / 1000);
        sum += us;
        Sys_Log("split:   %-24s %6lu calls/frame  %6lu ns a call  %5lu us/frame", s->name, s->calls / frames, ns, us);
    }
    Sys_Log("split: alarms %lu us a frame; the rest of VICE's %lu: %ld us", sum, vice_us, (long)vice_us - (long)sum);
    if (tk_timed) {
        unsigned long ns = tk_ticks / tk_timed > pair ? (tk_ticks / tk_timed - pair) * 1000 / 54 : 0;
        Sys_Log("split: tick_now %lu calls/frame, %lu ns a call = %lu us a frame", tk_calls / frames, ns,
                (unsigned long)((unsigned long long)ns * tk_calls / frames / 1000));
    }
    if (sf_timed) {
        unsigned long ns = sf_ticks / sf_timed > pair ? (sf_ticks / sf_timed - pair) * 1000 / 54 : 0;
        Sys_Log("split: sound_flush %lu calls/frame, %lu ns a call = %lu us a frame", sf_calls / frames, ns,
                (unsigned long)((unsigned long long)ns * sf_calls / frames / 1000));
    }
#ifdef AMIC64_DRIVESPLIT
    drivesplit_report(frames, pair);
#endif
    if (cpu_n) {
        unsigned long seg = cpu_ticks / cpu_n > pair ? (cpu_ticks / cpu_n - pair) * 1000 / 54 : 0;   /* ns */

        Sys_Log("split: the CPU between alarms: %lu stretches/frame of %lu ns = %lu us a frame (%lu timed)",
                all_calls / frames, seg, (unsigned long)((unsigned long long)seg * all_calls / frames / 1000), cpu_n);
    }
}
