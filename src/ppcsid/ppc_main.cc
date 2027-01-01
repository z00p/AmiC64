/* AmiC64's exact SID: the PowerPC's side, a program with no library under it. RunPPC calls ppc_start, which works through the
 * 68k's events (ppcsid.h) until EV_QUIT. Everything it needs, memory and a few C functions, is here. GPL-2.0-or-later, as reSID. */
#include <stddef.h>
#define protected public        /* sample_offset and cycles_per_sample, for ahead() */
#include "sid.h"
#undef protected
#include "ppcsid.h"
#include "ps_state.h"
using namespace reSID;

extern "C" {
struct ps_shared *ppc_mbox = (struct ps_shared *)4;     /* the loader puts the address here (not 0, or it lands in bss) */
int ppc_tables_bad;

static char heap[1 << 20] __attribute__((aligned(16)));     /* one SID and the resampler's table */
static size_t heap_at;

void *memcpy(void *d, const void *s, size_t n)
{
    char *a = (char *)d; const char *b = (const char *)s;
    if (!(((u32)a | (u32)b) & 3)) for (; n >= 4; n -= 4, a += 4, b += 4) *(u32 *)a = *(const u32 *)b;      /* the filter's tables are 21 MB */
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, size_t n) { char *a = (char *)d; while (n--) *a++ = (char)c; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    char *a = (char *)d; const char *b = (const char *)s;
    if (a < b) while (n--) *a++ = *b++; else while (n--) a[n] = b[n];
    return d;
}
void abort(void) { for (;;) ; }

/* glibc's own read the thread's memory through r2, which is the library's here. Only the resampler's table and the volume
 * ramps are made with these: good to about 1e-15, and the hashes say whether that is enough. */
double floor(double x) { double i = (double)(int)x; return i > x ? i - 1 : i; }     /* small numbers only */
double ceil(double x) { return -floor(-x); }
double sqrt(double x)
{
    union { double d; u32 w[2]; } u;
    int i;
    if (x <= 0) return 0;
    u.d = x; u.w[0] = (u.w[0] >> 1) + 0x1ff80000u;
    for (i = 0; i < 5; i++) u.d = 0.5 * (u.d + x / u.d);
    return u.d;
}
double sin(double x)
{
    double n = floor(x / 3.14159265358979323846 + 0.5), r, t, s;
    int i;
    r = (x - n * 3.140625) - n * 9.67653589793116e-4;
    for (s = t = r, i = 2; i < 24; i += 2) { t *= -r * r / (i * (i + 1)); s += t; }
    return ((int)n & 1) ? -s : s;
}
double log(double x)
{
    union { double d; u32 w[2]; } u;
    double y, y2, t, s = 0;
    int e, i;
    u.d = x; e = (int)(u.w[0] >> 20) - 1022; u.w[0] = (u.w[0] & 0xfffff) | 0x3fe00000u;      /* x = d * 2^e, d from 0.5 to 1 */
    y = (u.d - 1) / (u.d + 1); y2 = y * y;
    for (t = y, i = 1; i < 60; i += 2) { s += t / i; t *= y2; }
    return 2 * s + e * 0.69314718055994530942;
}
double log10(double x) { return log(x) / 2.30258509299404568402; }
double trunc(double x) { return (double)(int)x; }
void __cxa_pure_virtual(void) { abort(); }

/* reSID fills a noise table with rand(): the same on every start */
int rand(void) { static u32 d = 12345; d = d * 1103515245U + 12345U; return (int)((d >> 1) & 0x7fffffff); }
}

static inline u32 ticks(void) { u32 t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }
static inline u32 lwarx(volatile u32 *p) { u32 v; __asm__ volatile("lwarx %0,0,%1" : "=r"(v) : "r"(p) : "memory"); return v; }
#define SYNC() __asm__ volatile("sync" ::: "memory")

/* From reSID's samples to Paula's, 27 taps, symmetrical, scaled to 4096. Both make up for Paula holding each sample (up to 10 kHz)
 * with the same gentle fall as resid2x_engine.c's eq27, so Exact and High have the same tone. From tools/sid/fir27.py's fit
 * without the averaging term: half[0] for twice the output rate, which also takes out what is above 12.3 kHz; half[1] for reSID's own
 * resampler, already at the output rate. half[2] is High's own, eq27. */
#define NT 27
static const short half[3][NT / 2 + 1] = {
    { 44, 11, -83, -16, 127, 18, -198, -31, 308, 54, -540, -157, 1371, 2283 },
    { 1, -2, 2, -3, 3, -3, 2, 0, -4, 12, -31, 81, -280, 4537 },
    { 49, 12, -92, -19, 140, 22, -219, -40, 339, 72, -588, -214, 1400, 2372 }
};
static SID *sid;
static const short *taps;
static int step;                /* reSID's samples for one of Paula's */
static short w[1024];           /* reSID's samples not used up yet, the filter's past first */
static int wn;
static int high;                /* method 3 */
static cycle_count owed;        /* High: cycles not run yet */

/* High: reSID's fast way goes a sample at a time, and where a stretch ends in the middle of one the result depends on it. The 68k
 * only ends a stretch where a game touches the SID and at the end of a frame. So what comes in between is done up to the last whole
 * sample and the rest is owed until then: the same steps as on the 68k, the same samples. How many are whole (SID::clock_fast's sums): */
static int ahead(void)
{
    cycle_count so = sid->sample_offset, d = owed, t;
    int n = 0;

    for (;; n++) {
        cycle_count next = so + sid->cycles_per_sample + (1 << (SID::FIXP_SHIFT - 1));
        if ((t = next >> SID::FIXP_SHIFT) >= d) return n;
        d -= t;
        so = (next & SID::FIXP_MASK) - (1 << (SID::FIXP_SHIFT - 1));
    }
}

static void run(struct ps_shared *m, cycle_count &dt, int whole)
{
    while (dt > 0) {
        u32 h = m->out_head;
        int i = 0, room = (int)(sizeof w / sizeof w[0]) - wn, n;

        if (whole >= 0) {
            if (whole == 0) return;
            if (room > whole) room = whole;
        }
        n = sid->clock(dt, w + wn, room, 1);
        wn += n;
        if (whole >= 0) whole -= n;
        for (; i + NT <= wn; i += step) {
            const short *a = w + i, *b = a + NT - 1, *t = taps;
            int acc = 1 << 11, k;

            for (k = 0; k < NT / 2; k++) acc += *t++ * (*a++ + *b--);
            acc = (acc + *t * *a) >> 12;
            if (h - m->out_tail < OUT_N) m->out[h++ & (OUT_N - 1)] = (short)(acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc);
        }
        wn -= i;
        memmove(w, w + i, wn * sizeof w[0]);
        SYNC();
        m->out_head = h;
    }
}

/* as VICE's resid_open and resid_init (sid/resid.cc) */
static u32 init(const struct ps_init *p)
{
    int i, twice = p->method != 2;
    double rate = (double)(p->speed << twice);

    high = p->method == 3;
    amic64_sid_box = high;
    owed = 0;
    heap_at = 0;
    memset(heap, 0, sizeof(SID) + 64);
    sid = new SID;
    if (ppc_tables_bad) return 0;
    for (i = 0; i <= 0x18; i++) sid->write(i, p->regs[i]);
    sid->set_chip_model(p->model ? MOS8580 : MOS6581);
    sid->set_voice_mask(p->model == 2 ? 0x0f : 0x07);
    sid->input(p->model == 2 ? -32768 : 0);
    sid->enable_filter(p->filters != 0);
    sid->adjust_filter_bias(p->bias_mv / 1000.0);
    sid->enable_external_filter(p->filters != 0);
    if (!sid->set_sampling_parameters(p->clock_hz, high ? SAMPLE_FAST : twice ? SAMPLE_INTERPOLATE : SAMPLE_RESAMPLE, rate, rate * p->passband / 200.0, p->gain / 100.0)) return 0;
    sid->enable_raw_debug_output(p->raw != 0);
    taps = half[p->method - 1];
    step = twice ? 2 : 1;
    memset(w, 0, sizeof w);
    wn = NT - 2;
    return 1;
}

static void get_state(u32 *o)
{
    SID::State s = sid->read_state();
    int i;

    for (i = 0; i < 0x20; i++) *o++ = (unsigned char)s.sid_register[i];
#define P(f) *o++ = (u32)s.f;
#define P3(f) for (i = 0; i < 3; i++) *o++ = (u32)s.f[i];
    PS_STATE(P, P3)
#undef P
#undef P3
}

template <class T> static void put(T &d, u32 v) { d = (T)v; }
static void set_state(const u32 *o)
{
    SID::State s, was;
    int i;

    for (i = 0; i < 0x20; i++) s.sid_register[i] = (char)*o++;
#define P(f) put(s.f, *o++);
#define P3(f) for (i = 0; i < 3; i++) put(s.f[i], *o++);
    PS_STATE(P, P3)
#undef P
#undef P3
    for (i = 0; i < 3; i++) {       /* as VICE: an old state may have no periods in it */
        if (!s.rate_counter_period[i]) s.rate_counter_period[i] = was.rate_counter_period[i];
        if (!s.exponential_counter_period[i]) s.exponential_counter_period[i] = was.exponential_counter_period[i];
    }
    sid->write_state(s);
}

extern "C" int ppc_serve(void)
{
    struct ps_shared *m = ppc_mbox;
    u32 at = m->tail, op = 0;

    SYNC();
    m->alive = 1;
    while (op != EV_QUIT) {
        u32 what, cycles, t0;

        while (lwarx(&m->head) == at) __asm__ volatile(".long 0x7c20007c" ::: "memory");   /* waitrsv: Emu68 makes it a wfe, woken by the 68k's store */
        SYNC();
        t0 = ticks();
        what = m->ev[at & (EV_N - 1)].what;
        cycles = m->ev[at & (EV_N - 1)].cycles;
        op = what >> 24;
        if (op == EV_INIT) m->ok = init(&m->init);
        else if (sid && m->ok) {
            owed += (cycle_count)cycles;
            if (!high || op != EV_RUN || (what & 1)) run(m, owed, -1);
            else run(m, owed, ahead());
            switch (op) {
            case EV_WRITE: sid->write((what >> 8) & 0xff, what & 0xff); break;
            case EV_READ: m->reply = sid->read((what >> 8) & 0xff); break;
            case EV_RESET: sid->reset(); break;
            case EV_GETSTATE: get_state(m->state); break;
            case EV_SETSTATE: set_state(m->state); break;
            }
        }
        m->busy += ticks() - t0;
        SYNC();
        m->tail = ++at;
    }
    SYNC();
    m->alive = 2;
    return 0;
}

void *operator new(size_t n) { void *p; n = (n + 15) & ~(size_t)15; if (heap_at + n > sizeof heap) abort(); p = heap + heap_at; heap_at += n; return p; }
void *operator new[](size_t n) { return operator new(n); }
void operator delete(void *) noexcept {}
void operator delete[](void *) noexcept {}
void operator delete(void *, size_t) noexcept {}
void operator delete[](void *, size_t) noexcept {}
