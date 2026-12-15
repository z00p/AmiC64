/* AmiC64: VICE SID engine on resid-68k (K-P Koljonen's 68k assembler port of reSID 0.16, GPL v2).
 * Built in place of sid/resid.cc (same resid_hooks symbol), so -sidengine 1 selects it and
 * SidResidSampling (-residsamp) picks the resid-68k method:
 *   0 fast16          nearest SID sample, 16-bit
 *   1 interpolate14   resid-68k's interpolating mode (14-bit Paula pair, joined back to 16-bit here)
 *   2 oversample 2x   two SID samples averaged per output sample
 *   3 oversample 4x   four averaged
 * The oversampling is done here, on resid-68k's fast16 run at 2x or 4x the rate: its own
 * oversample routines drop the sub-samples of a part-done output sample at the end of every
 * call (their caller in testCycles.s always asks for whole frames), so VICE's variable calls
 * lost ~2-3% of the sound and drifted out of time.
 * The 68k routines are reached through resid68k_glue.s.
 */

#include "vice.h"

#include <string.h>

#include "lib.h"
#include "log.h"
#include "sid/sid.h"
#include "resid.h"
#include "resources.h"
#include "sid-snapshot.h"
#include "types.h"

extern log_t sound_log;

long r68k_size(void);
void r68k_construct(void *obj);
void *r68k_configure(void *obj, long chip_model, long method, long rate, long clock_hz);
void r68k_write(void *obj, long reg, long value);
long r68k_read_osc3(void *obj);
long r68k_read_env3(void *obj);
long r68k_clock(void *routine, void *obj, long cycles, long limit, void *buf, void *buf2);
void r68k_reset(void *obj);

enum { M_FAST16 = 2, M_INTERP14 = 3, M_OS2X16 = 7, M_OS4X16 = 9 };

struct sound_s {
    int factor;
    void *obj;          /* resid-68k data block, r68k_size() bytes */
    void *routine;      /* clock routine of the chosen method */
    int method;
    uint8_t regs[0x20]; /* last values written, for reads of write-only registers */
    int os;             /* 1, or the oversampling factor (fast16 runs at os x the output rate) */
    short carry[64];    /* oversampling: sub-samples left over from the last call */
    int carry_n;
};

typedef struct sound_s sound_t;

static uint8_t *hi_buf = NULL, *lo_buf = NULL;
static int lohi_len = 0;

static sound_t *resid_open(uint8_t *sidstate)
{
    sound_t *psid = lib_calloc(1, sizeof(sound_t));

    int i;

    psid->obj = lib_calloc(1, (size_t)r68k_size());
    r68k_construct(psid->obj);
    for (i = 0; i <= 0x18; i++) {
        psid->regs[i] = sidstate[i];
        r68k_write(psid->obj, i, sidstate[i]);
    }
    return psid;
}

static int resid_init(sound_t *psid, int speed, int cycles_per_sec, int factor)
{
    int model, sampling;
    static const int methods[4] = { M_FAST16, M_INTERP14, M_FAST16, M_FAST16 };
    static const int factors[4] = { 1, 1, 2, 4 };
    static const char *names[4] = { "fast16", "interpolate14", "oversample 2x", "oversample 4x" };

    if (resources_get_int("SidModel", &model) < 0 || resources_get_int("SidResidSampling", &sampling) < 0) {
        return 0;
    }
    if (sampling < 0 || sampling > 3) {
        sampling = 0;
    }
    psid->factor = factor;
    psid->method = methods[sampling];
    psid->os = factors[sampling];
    psid->routine = r68k_configure(psid->obj, (model == 1 || model == 2) ? 1 : 0, psid->method,
                                   (long)speed * psid->os, cycles_per_sec);
    if (psid->routine == NULL) {
        log_warning(sound_log, "resid-68k: sampling method %s refused", names[sampling]);
        return 0;
    }
    psid->carry_n = 0;
    log_message(sound_log, "resid-68k: %s, sampling rate %dHz - %s",
                (model == 1 || model == 2) ? "MOS8580" : "MOS6581", speed, names[sampling]);
    return 1;
}

static void resid_close(sound_t *psid)
{
    lib_free(psid->obj);
    lib_free(psid);
    lib_free(hi_buf);
    lib_free(lo_buf);
    hi_buf = lo_buf = NULL;
    lohi_len = 0;
}

static uint8_t resid_read(sound_t *psid, uint16_t addr)
{
    addr &= 0x1f;
    switch (addr) {
        case 0x19:
        case 0x1a:
            return 0xff;
        case 0x1b:
            return (uint8_t)r68k_read_osc3(psid->obj);
        case 0x1c:
            return (uint8_t)r68k_read_env3(psid->obj);
        default:
            return psid->regs[addr];
    }
}

static void resid_store(sound_t *psid, uint16_t addr, uint8_t byte)
{
    addr &= 0x1f;
    psid->regs[addr] = byte;
    r68k_write(psid->obj, addr, byte);
}

static void resid_reset(sound_t *psid, CLOCK cpu_clk)
{
    r68k_reset(psid->obj);
}

static int resid_calculate_samples(sound_t *psid, short *pbuf, int nr, int interleave, CLOCK *delta_t)
{
    long cycles = (long)*delta_t;
    long got, i;

    if (psid->factor != 1000) {
        cycles = cycles * 1000 / psid->factor;
    }
    if (psid->method == M_INTERP14) {
        if (lohi_len < nr) {
            lib_free(hi_buf);
            lib_free(lo_buf);
            hi_buf = lib_malloc((size_t)nr);
            lo_buf = lib_malloc((size_t)nr);
            lohi_len = nr;
        }
        got = r68k_clock(psid->routine, psid->obj, cycles, nr, hi_buf, lo_buf);
        for (i = 0; i < got; i++) {
            pbuf[i * interleave] = (short)(((int)(int8_t)hi_buf[i] << 8) | ((int)lo_buf[i] << 2));
        }
    } else if (psid->os == 1 && interleave == 1) {
        got = r68k_clock(psid->routine, psid->obj, cycles, nr, pbuf, NULL);
    } else {
        /* fast16 into a work buffer (at os x the rate), then a box average of os samples per
           output sample; sub-samples that don't fill an output sample wait for the next call */
        static short *sub = NULL;
        static long sub_len = 0;
        long want = (long)(nr + 2) * psid->os + 4, n, k, j;

        if (sub_len < want) {
            lib_free(sub);
            sub = lib_malloc((size_t)want * sizeof(short));
            sub_len = want;
        }
        for (j = 0; j < psid->carry_n; j++) {
            sub[j] = psid->carry[j];
        }
        n = psid->carry_n + r68k_clock(psid->routine, psid->obj, cycles, want - psid->carry_n,
                                       sub + psid->carry_n, NULL);
        got = n / psid->os;
        if (got > nr) {
            got = nr;
        }
        for (i = 0, k = 0; i < got; i++) {
            long acc = 0;

            for (j = 0; j < psid->os; j++) {
                acc += sub[k++];
            }
            pbuf[i * interleave] = (short)(acc / psid->os);
        }
        psid->carry_n = (int)(n - k);
        if (psid->carry_n > (int)(sizeof(psid->carry) / sizeof(psid->carry[0]))) {
            psid->carry_n = (int)(sizeof(psid->carry) / sizeof(psid->carry[0]));   /* VICE asked for far fewer samples than the cycles give: drop the excess */
        }
        for (j = 0; j < psid->carry_n; j++) {
            psid->carry[j] = sub[k + j];
        }
    }
    *delta_t = 0;
    return (int)got;
}

static char *resid_dump_state(sound_t *psid)
{
    return lib_strdup("resid-68k: no state dump\n");
}

/* snapshots: the registers only for now (oscillator and envelope positions restart from the
   register values); the rest of the snapshot block is zeroed so it holds no stack garbage */
static void resid_state_read(sound_t *psid, struct sid_snapshot_state_s *sid_state)
{
    memset(sid_state, 0, sizeof(*sid_state));
    memcpy(sid_state->sid_register, psid->regs, sizeof(sid_state->sid_register));
}

static void resid_state_write(sound_t *psid, struct sid_snapshot_state_s *sid_state)
{
    int i;

    for (i = 0; i <= 0x18; i++) {
        resid_store(psid, (uint16_t)i, sid_state->sid_register[i]);
    }
}

sid_engine_t resid_hooks =
{
    resid_open,
    resid_init,
    resid_close,
    resid_read,
    resid_store,
    resid_reset,
    resid_calculate_samples,
    resid_dump_state,
    resid_state_read,
    resid_state_write
};
