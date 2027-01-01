/* src/ppcsid on the PC (qemu-ppc): the real blob, the real loader sums and the real 68k side, fed a game's SID log as AmiC64 would:
 * writes as they come, a run every 1,008 cycles (16 lines), samples at the end of each frame, a few reads, and a state saved and
 * loaded half way. Writes the samples, the reads and the states; ref.cc does the same with plain reSID.
 *   host <sid.ppc> <resid_tables.raw> <log> <model> <method> <frames> <out> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
extern "C" {
#include "ppcsid_68k.h"
#include "sid/sid-snapshot.h"
}
#include "play.h"
static const char *blobf, *rawf;
static pthread_t th; static int stall;
static void *slurp(const char *n) { FILE *f = fopen(n, "rb"); long l; void *p; if (!f) exit(3); fseek(f, 0, 2); l = ftell(f); rewind(f); p = malloc(l + 8); if (fread(p, 1, l, f) != (size_t)l) exit(3); return p; }
static void *thread(void *e) { ((int (*)(void))e)(); return NULL; }
extern "C" void Sys_Log(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
extern "C" int ph_there(void) { return 1; }
extern "C" void ph_stop(void) { pthread_join(th, NULL); fprintf(stderr, "ppc: left\n"); }
extern "C" struct ps_shared *ph_start(void)
{
    struct ps_blob *b = (struct ps_blob *)slurp(blobf); const char *img = (const char *)(b + 1); const u32 *r = (const u32 *)(img + b->image);
    char *base = (char *)mmap(NULL, b->image + b->bss + 65536, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    struct ps_shared *s = (struct ps_shared *)aligned_alloc(128, (sizeof *s + 127) & ~127); char *raw = (char *)slurp(rawf);
    /* the tables in resid_tables.raw: the same order and bytes as in reSID */
    static const unsigned seg[][2] = { SEGS };
    u32 i, o = 0;
    memset(s, 0, sizeof *s);
    for (i = 0; i < sizeof seg / sizeof seg[0]; i++) { s->seg[i].p = (u32)(raw + o); s->seg[i].bytes = seg[i][0]; o += seg[i][0]; }
    s->nseg = i;
    base = (char *)(((u32)base + 65535) & ~65535u);
    memcpy(base, img, b->image);
    for (i = 0; i < b->n32; i++) *(u32 *)(base + *r++) += (u32)base;
    for (i = 0; i < b->nha; i++) *(unsigned short *)(base + *r++) += (unsigned short)((u32)base >> 16);
    *(u32 *)(base + b->mboxp) = (u32)s;
    for (i = 0, o = 0; i < b->image; i += 4) if (*(u32 *)(base + i) == 0x7c20007c) { *(u32 *)(base + i) = 0x60000000; o++; }      /* qemu has no waitrsv */
    if (o != 1) exit(7);
    if (stall) return s;
    pthread_create(&th, NULL, thread, base + b->entry);
    while (!s->alive) sched_yield();
    return s;
}
static void d_init(int model, int method) { struct ps_init p; memset(&p, 0, sizeof p); p.model = model; p.filters = 1; p.bias_mv = model ? 0 : 500; p.clock_hz = 985248; p.speed = 22255; p.passband = 90; p.gain = 97; p.method = method; if (!ppcsid_init(&p)) { fprintf(stderr, "init failed\n"); exit(4); } }
static void d_reset(void) { if (ppcsid_reset() < 0) exit(5); }
static void d_write(int r, int v) { if (ppcsid_write(r, v) < 0) exit(5); }
static int d_read(int r) { int v = ppcsid_read(r); if (v < 0) exit(5); return v; }
static int d_run(int c, short *b, int room, int end) { int n = ppcsid_run(c, b, room, 1, end); if (n < 0) exit(5); return n; }
static void d_get(unsigned char *o) { sid_snapshot_state_t s; memset(&s, 0, sizeof s); if (!ppcsid_get_state(&s)) exit(6); state_bytes(&s, o); }
static void d_cycle_state(int model, int method) { sid_snapshot_state_t s; if (!ppcsid_get_state(&s)) exit(6); d_init(model, method); if (!ppcsid_set_state(&s)) exit(6); }
int main(int c, char **v)
{
    blobf = v[1]; rawf = v[2];
    if (c > 8) {            /* a PPC that never answers: every call must come back with "no" in about a second */
        struct ps_init p; memset(&p, 0, sizeof p); stall = 1;
        int i = ppcsid_init(&p); fprintf(stderr, "stalled: init %d, write %d, read %d, run %d, there %d\n", i, ppcsid_write(4, 1), ppcsid_read(27), ppcsid_run(100, NULL, 0, 1, 1), amic64_ppc_there());
        return 0;
    }
    int r = play(v[3], atoi(v[4]), atoi(v[5]), atoi(v[6]), v[7]);
    ppcsid_log();
    return r;
}
