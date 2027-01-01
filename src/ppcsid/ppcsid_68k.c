/* AmiC64's exact SID on Emu68's PowerPC: the 68k's side (ppcsid.h says how the two work together). Starts the PPC program through
 * Emu68's own powerpc.library, then only talks to it through memory. The PC test builds this same file for PowerPC Linux, with a
 * thread for the PPC (PPCSID_HOST). GPL-2.0-or-later. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ppcsid_68k.h"
#include "ps_state.h"
#include "sid/sid-snapshot.h"

int amic64_ppc_on;
static struct ps_shared *m;
static int dead;                            /* it stopped answering: never tried again this time */
static unsigned long st_frames, st_busy, st_busy_max, st_wait, st_wait_max, st_reads, st_read;
static u32 busy_at;

int ph_there(void);
struct ps_shared *ph_start(void);           /* the program running and in its loop, or NULL */
void ph_stop(void);
void Sys_Log(const char *fmt, ...);

#ifdef PPCSID_HOST
#include "ppcsid_host.h"
#else
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
unsigned long emu68_cnt(void);              /* amic64_split.c: 54 MHz; only on Emu68, and so is this PPC */
#define TICKS() emu68_cnt()
#define BARRIER() __asm__ volatile("nop" ::: "memory")      /* Emu68: a full barrier */

__asm__("    .data\n    .even\n    .globl _amic64_ppc_blob\n_amic64_ppc_blob:\n    .incbin \"" PPCSID_BLOB "\"\n    .even\n    .text\n");
extern const struct ps_blob amic64_ppc_blob;
struct amic64_rt_seg amic64_rt_seg[SEG_N];  /* filled by tools/phase2/resid_tables_hook.h: where reSID's filter tables are */
int amic64_rt_nseg;

struct PPCArgs { APTR code; LONG off; ULONG flags; APTR stack; ULONG stacksize; ULONG regs[15]; double fregs[8]; };
static struct Library *pbase;
static struct PPCArgs pa;
static APTR shared_mem, prog_mem;
static LONG pcall(int lvo)                  /* -30 RunPPC, -36 WaitForPPC */
{
    register struct Library *a6 __asm__("a6") = pbase;
    register struct PPCArgs *a0 __asm__("a0") = &pa;
    register LONG d0 __asm__("d0");
    if (lvo == -30) __asm__ volatile("jsr a6@(-30:W)" : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    else __asm__ volatile("jsr a6@(-36:W)" : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    return d0;
}
static ULONG getcpu(void)
{
    register struct Library *a6 __asm__("a6") = pbase;
    register ULONG d0 __asm__("d0");
    __asm__ volatile("jsr a6@(-42:W)" : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

/* Only a powerpc.library that is in memory already: Emu68 has its own in ROM. One on disk belongs to a real PPC card, and opening it
 * would start that up for nothing. GetCPU's bit 28 is Emu68's. */
int ph_there(void)
{
    struct Node *n;

    Forbid();
    n = FindName(&SysBase->LibList, (CONST_STRPTR)"powerpc.library");
    Permit();
    if (!n && !FindResident((CONST_STRPTR)"powerpc.library")) return 0;
    if (!(pbase = OpenLibrary((CONST_STRPTR)"powerpc.library", 0))) return 0;
    if (getcpu() & (1UL << 28)) {
        Sys_Log("ppc: Emu68's, powerpc.library %ld.%ld", (long)pbase->lib_Version, (long)pbase->lib_Revision);
        return 1;
    }
    Sys_Log("ppc: powerpc.library %ld.%ld isn't Emu68's: not used", (long)pbase->lib_Version, (long)pbase->lib_Revision);
    CloseLibrary(pbase);
    pbase = NULL;
    return 0;
}

struct ps_shared *ph_start(void)
{
    const struct ps_blob *b = &amic64_ppc_blob;
    const char *img = (const char *)(b + 1);
    const u32 *r = (const u32 *)(img + b->image);
    struct ps_shared *s;
    unsigned long t0;
    char *base;
    u32 i;

    if (b->magic != BLOB_MAGIC || amic64_rt_nseg <= 0) return NULL;
    shared_mem = AllocVec(sizeof *s + 128, MEMF_PUBLIC | MEMF_CLEAR);
    prog_mem = AllocVec(b->image + b->bss + 65536, MEMF_PUBLIC);
    if (!shared_mem || !prog_mem) {
        Sys_Log("ppc: no memory (%lu KB)", (unsigned long)((b->image + b->bss) >> 10) + 64);
        FreeVec(shared_mem); FreeVec(prog_mem);
        shared_mem = prog_mem = NULL;
        return NULL;
    }
    s = (struct ps_shared *)(((ULONG)shared_mem + 127) & ~127UL);
    s->nseg = amic64_rt_nseg;
    for (i = 0; i < (u32)amic64_rt_nseg; i++) { s->seg[i].p = (u32)amic64_rt_seg[i].p; s->seg[i].bytes = amic64_rt_seg[i].bytes; }
    /* linked at 0 and put at a 64 KB boundary: the low halves of addresses are right already, words and high halves get the base */
    base = (char *)(((ULONG)prog_mem + 65535) & ~65535UL);
    memcpy(base, img, b->image);
    memset(base + b->image, 0, b->bss);
    for (i = 0; i < b->n32; i++) *(u32 *)(base + *r++) += (u32)base;
    for (i = 0; i < b->nha; i++) *(unsigned short *)(base + *r++) += (unsigned short)((ULONG)base >> 16);
    *(u32 *)(base + b->mboxp) = (u32)s;
    CacheClearU();
    BARRIER();
    pa.code = base + b->entry;
    pa.flags = 1;                           /* PPF_ASYNC: RunPPC comes straight back */
    i = pcall(-30);
    for (t0 = TICKS(); !s->alive; Delay(1)) {
        if (TICKS() - t0 > 5 * 54000000UL) {
            Sys_Log("ppc: RunPPC said %ld, but the program never started", (long)i);
            return NULL;                    /* its memory stays: it may start yet */
        }
    }
    Sys_Log("ppc: started, %lu us", (TICKS() - t0) / 54);
    return s;
}

void ph_stop(void)                          /* only after EV_QUIT was answered */
{
    pcall(-36);
    CloseLibrary(pbase);
    pbase = NULL;
    FreeVec(prog_mem);
    FreeVec(shared_mem);
}
#endif

int amic64_ppc_there(void)
{
    static int there = -1;

    if (there < 0) there = ph_there();
    return there && !dead;
}

int amic64_ppc_room(void)                   /* High goes to the PPC unasked, so only where its 23 MB are easily spared */
{
#ifdef PPCSID_HOST
    return 1;
#else
    return m != NULL || AvailMem(MEMF_FAST) >= 64UL << 20;
#endif
}

static int drained(unsigned long ms)        /* wait until the PPC has done all there is */
{
    unsigned long n = 0, t0 = 0;

    while (m->tail != m->head) {
        if ((++n & 255) == 0) {
            unsigned long t = TICKS();

            if (!t0) t0 = t | 1;
            else if (t - t0 > ms * 54000UL) {
                dead = 1;
                amic64_ppc_on = 0;
                Sys_Log("ppc: no answer in %lu ms (event %u of %u): the SID goes on without it", ms, m->tail, m->head);
                return 0;
            }
        }
    }
    BARRIER();
    return 1;
}

static int post(u32 what, u32 cycles)
{
    u32 h;

    if (!m || dead) return 0;
    h = m->head;
    if (h - m->tail >= EV_N && !drained(1000)) return 0;
    m->ev[h & (EV_N - 1)].what = what;
    m->ev[h & (EV_N - 1)].cycles = cycles;
    BARRIER();
    m->head = h + 1;
    return 1;
}

int ppcsid_init(const struct ps_init *p)
{
    amic64_ppc_on = 0;
    if (!amic64_ppc_there()) return 0;
    if (!m) {
        if (!(m = ph_start())) { dead = 1; return 0; }
        atexit(ppcsid_end);
    }
    if (!drained(1000)) return 0;
    m->init = *p;
    m->out_tail = m->out_head;
    if (!post(EV_INIT << 24, 0) || !drained(5000) || !m->ok) {
        Sys_Log("ppc: the SID didn't start (%s)", dead ? "no answer" : "refused");
        return 0;
    }
    busy_at = m->busy;
    return amic64_ppc_on = 1;
}

int ppcsid_run(u32 cycles, short *buf, int room, int step, int frame_end)
{
    unsigned long t0, t;
    u32 at;
    int n, i;

    if ((cycles || frame_end) && !post(EV_RUN << 24 | (frame_end ? 1 : 0), cycles)) return -1;
    if (!frame_end) return 0;
    t0 = TICKS();
    if (!drained(1000)) return -1;
    t = TICKS() - t0;
    st_frames++; st_wait += t / 54;
    if (t / 54 > st_wait_max) st_wait_max = t / 54;
    t = (u32)(m->busy - busy_at) / 54;
    busy_at = m->busy;
    st_busy += t;
    if (t > st_busy_max) st_busy_max = t;
    at = m->out_tail;
    n = (int)(m->out_head - at);
    if (n > room) n = room;
    for (i = 0; i < n; i++) buf[i * step] = m->out[at++ & (OUT_N - 1)];
    BARRIER();
    m->out_tail = at;
    return n;
}

int ppcsid_write(int reg, int value) { return post(EV_WRITE << 24 | (reg & 0x1f) << 8 | (value & 0xff), 0) ? 0 : -1; }
int ppcsid_reset(void) { return post(EV_RESET << 24, 0) ? 0 : -1; }

int ppcsid_read(int reg)
{
    unsigned long t0 = TICKS();

    if (!post(EV_READ << 24 | (reg & 0x1f) << 8, 0) || !drained(1000)) return -1;
    st_reads++; st_read += TICKS() - t0;
    return (int)m->reply;
}

int ppcsid_get_state(struct sid_snapshot_state_s *s)
{
    const volatile u32 *o;
    int i;

    if (!post(EV_GETSTATE << 24, 0) || !drained(1000)) return 0;
    o = m->state;
    for (i = 0; i < 0x20; i++) s->sid_register[i] = (uint8_t)*o++;
#define P(f) s->f = *o++;
#define P3(f) for (i = 0; i < 3; i++) s->f[i] = *o++;
    PS_STATE(P, P3)
#undef P
#undef P3
    return 1;
}

int ppcsid_set_state(const struct sid_snapshot_state_s *s)
{
    volatile u32 *o;
    int i;

    if (!m || dead || !drained(1000)) return 0;
    o = m->state;
    for (i = 0; i < 0x20; i++) *o++ = s->sid_register[i];
#define P(f) *o++ = s->f;
#define P3(f) for (i = 0; i < 3; i++) *o++ = s->f[i];
    PS_STATE(P, P3)
#undef P
#undef P3
    return post(EV_SETSTATE << 24, 0) && drained(1000);
}

void ppcsid_off(void) { amic64_ppc_on = 0; }

void ppcsid_end(void)
{
    amic64_ppc_on = 0;
    if (m && !dead && post(EV_QUIT << 24, 0) && drained(2000)) ph_stop();
    m = NULL;                               /* if it never answered, its memory is left alone */
}

void ppcsid_log(void)
{
    if (st_frames) {
        Sys_Log("ppc: %lu frames with the SID on the PPC: its work avg %lu us, max %lu us a frame; the 68k waited avg %lu us, max %lu us",
                st_frames, st_busy / st_frames, st_busy_max, st_wait / st_frames, st_wait_max);
        Sys_Log("ppc: SID reads %lu, %lu us in all", st_reads, st_read / 54);
    }
}
