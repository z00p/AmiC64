/* AmiC64: the SID quality "Exact (PowerPC)". Takes resid2x_engine.c's place in front of it: with Exact picked the SID goes to the PPC
 * (ppcsid_68k.c), otherwise every call goes on to resid2x_engine.c as it was. That file and its speed profile stay untouched: its
 * hooks are swapped at the start instead. If the PPC isn't there, or stops answering, the SID goes on as High on the 68k.
 * amic64_sid2x: 5 Exact (reSID's interpolation at twice the rate), 6 the same with reSID's own resampler (test switch), 7 High on the
 * PPC: the 68k's High sample for sample, and the 68k free of it.
 * GPL-2.0-or-later. */
#include "vice.h"
#ifdef AMIC64_SIDSUM
#include <stdio.h>
#include <stdlib.h>
#include "maincpu.h"
#endif
#include <string.h>
#include "resources.h"
#include "sid/sid.h"
#include "resid.h"
#include "sid-snapshot.h"
#include "types.h"
#include "ppcsid_68k.h"

void Sys_Log(const char *fmt, ...);
extern int amic64_sid2x, amic64_flush_host;

static sid_engine_t r2;                     /* resid2x_engine.c's */
static sound_t *own;                        /* the SID that is on the PPC, if any (one only) */
static uint8_t regs[32];                    /* what was written to it, in case the 68k must take over */
static int i_speed, i_cycles, i_factor;

static int init_68k(sound_t *psid)
{
    int was = amic64_sid2x, r;

    if (was > 4) amic64_sid2x = 4;
    r = r2.init(psid, i_speed, i_cycles, i_factor);
    amic64_sid2x = was;
    return r;
}

static void fall_back(void)
{
    sound_t *psid = own;
    int i;

    own = NULL;
    ppcsid_off();
    init_68k(psid);
    for (i = 0; i <= 0x18; i++) r2.store(psid, (uint16_t)i, regs[i]);
    Sys_Log("sid: back to High on the 68k");
}

#ifdef AMIC64_SIDSUM            /* test builds: a checksum of the SID's samples, and at the end all of them (sid.s16) and the writes with their
                                 * cycles (sid.log: clock, register << 8 | value) in the current drawer, to compare the 68k's with the PPC's */
static u32 sum = 2166136261u;
static unsigned long sum_n;
static short *sd_b;
static u32 *sd_w;
static unsigned long sd_bn, sd_wn;
#define SD_B 900000UL
#define SD_W 200000UL
static void sd_end(void)
{
    FILE *f;

    if (sd_b && (f = fopen("sid.s16", "wb"))) { fwrite(sd_b, 2, sd_bn, f); fclose(f); }
    if (sd_w && (f = fopen("sid.log", "wb"))) { fwrite(sd_w, 8, sd_wn, f); fclose(f); }
}
static void sd_write(unsigned r, unsigned v)
{
    if (sd_w && sd_wn < SD_W) { sd_w[2 * sd_wn] = (u32)maincpu_clk; sd_w[2 * sd_wn++ + 1] = r << 8 | v; }
}
static int summed(const short *b, int n, int step)
{
    int i;

    if (!sd_b) { sd_b = malloc(SD_B * 2); sd_w = malloc(SD_W * 8); atexit(sd_end); }
    if (n > 0 && sd_bn == 0) sd_write(0x1f, 0);             /* where the first samples came */
    for (i = 0; i < n; i++) {
        sum = (sum ^ (unsigned short)b[i * step]) * 16777619u;
        if (sd_b && sd_bn < SD_B) sd_b[sd_bn++] = b[i * step];
    }
    if (sum_n / 22255 != (sum_n + n) / 22255) Sys_Log("sid: sum %08lx to sample %lu", (unsigned long)sum, sum_n + n);
    sum_n += n;
    return n;
}
#else
#define summed(b, n, step) (n)
#define sd_write(r, v) ((void)0)
#endif

static sound_t *pe_open(uint8_t *sidstate)
{
    memcpy(regs, sidstate, 0x19);
    return r2.open(sidstate);
}

static int pe_init(sound_t *psid, int speed, int cycles_per_sec, int factor)
{
    static const char *const names[2][3] = { { "SidResidPassband", "SidResidGain", "SidResidFilterBias" },
                                             { "SidResid8580Passband", "SidResid8580Gain", "SidResid8580FilterBias" } };
    struct ps_init p;
    int i, v[6];

    i_speed = speed; i_cycles = cycles_per_sec; i_factor = factor;
    if (own == psid) own = NULL;
    if (amic64_sid2x < 5 || own != NULL || factor != 1000) return init_68k(psid);
    if (resources_get_int("SidFilters", &v[0]) < 0 || resources_get_int("SidModel", &v[1]) < 0 || resources_get_int("SidResidEnableRawOutput", &v[2]) < 0) return 0;
    for (i = 0; i < 3; i++) if (resources_get_int(names[v[1] == 1 || v[1] == 2][i], &v[3 + i]) < 0) return 0;
    memset(&p, 0, sizeof p);
    p.filters = v[0]; p.model = v[1] == 1 || v[1] == 2 ? v[1] : 0; p.raw = v[2];
    p.passband = v[3]; p.gain = v[4]; p.bias_mv = v[5];
    p.clock_hz = cycles_per_sec; p.speed = speed; p.method = amic64_sid2x == 7 ? 3 : amic64_sid2x == 6 ? 2 : 1;
    for (i = 0; i <= 0x18; i++) p.regs[i] = regs[i];
    if (!ppcsid_init(&p)) return init_68k(psid);
    own = psid;
    Sys_Log("sid: %s, on the PPC (%s, %s)", p.method == 3 ? "high" : "exact", p.model ? "8580" : "6581", p.method == 3 ? "voices averaged" : p.method == 2 ? "resampled" : "interpolated");
    return 1;
}

static void pe_close(sound_t *psid)
{
    if (psid == own) { own = NULL; ppcsid_off(); }
    r2.close(psid);
}

static uint8_t pe_read(sound_t *psid, uint16_t addr)
{
    if (psid == own) {
        int v = ppcsid_read(addr);

        if (v >= 0) return (uint8_t)v;
        fall_back();
    }
    return r2.read(psid, addr);
}

static void pe_store(sound_t *psid, uint16_t addr, uint8_t byte)
{
    sd_write(addr & 0x1f, byte);
    if (psid == own) {
        regs[addr & 0x1f] = byte;
        if (ppcsid_write(addr, byte) == 0) return;
        fall_back();
    }
    r2.store(psid, addr, byte);
}

static void pe_reset(sound_t *psid, CLOCK cpu_clk)
{
    if (psid == own) {
        memset(regs, 0, sizeof regs);
        if (ppcsid_reset() == 0) return;
        fall_back();
    }
    r2.reset(psid, cpu_clk);
}

/* VICE asks at every SID register write, every 16 lines and at the end of each frame. Only the last one waits for the samples. */
static int pe_calculate_samples(sound_t *psid, short *pbuf, int nr, int interleave, CLOCK *delta_t)
{
    if (psid == own) {
        int n = ppcsid_run(*delta_t > 200000 ? 200000 : (u32)*delta_t, pbuf, nr, interleave, amic64_flush_host);

        if (n >= 0) {
            *delta_t = 0;
            return summed(pbuf, n, interleave);
        }
        fall_back();
    }
    {
        int n = r2.calculate_samples(psid, pbuf, nr, interleave, delta_t);

        return summed(pbuf, n, interleave);
    }
}

static char *pe_dump_state(sound_t *psid) { return r2.dump_state(psid); }

static void pe_state_read(sound_t *psid, struct sid_snapshot_state_s *s)
{
    if (psid != NULL && psid == own) {
        if (ppcsid_get_state(s)) return;
        fall_back();
    }
    r2.state_read(psid, s);
}

static void pe_state_write(sound_t *psid, struct sid_snapshot_state_s *s)
{
    if (psid != NULL && psid == own) {
        memcpy(regs, s->sid_register, 0x19);
        if (ppcsid_set_state(s)) return;
        fall_back();
    }
    r2.state_write(psid, s);
}

void amic64_ppc_hook(void)
{
    static const sid_engine_t mine = { pe_open, pe_init, pe_close, pe_read, pe_store, pe_reset, pe_calculate_samples, pe_dump_state, pe_state_read, pe_state_write };

    if (r2.open != NULL || !amic64_ppc_there()) return;     /* no PPC: nothing changes at all */
    r2 = resid_hooks;
    resid_hooks = mine;
}
