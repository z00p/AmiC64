/* AmiC64: VICE's reSID run at twice the output rate, then brought down 2:1.
 * reSID's fast mode aliases badly at 22 kHz (treble hash), and is clean at 44.1 kHz, but Paula
 * can't play 44.1 kHz in normal screen modes. So for the high-quality option reSID runs at 2x the
 * output rate and each pair of samples is filtered down to one.
 * Wraps VICE's own engine (resid2x_inner.cc builds sid/resid.cc as vice_resid_hooks) and takes
 * its place as resid_hooks, so -sidengine 1 and -residsamp behave as usual.
 * Test-build switch, environment variable AMIC64_SID2X:
 *   unset or 0  plain VICE reSID at the output rate
 *   1           2x, pairs averaged
 *   2           2x, 7-tap half-band filter (the one chosen: as close as VICE's interpolate)
 *   3           2x, 11-tap half-band filter
 *   4           2x, each voice averaged over the step (sidbox.py) and a 27-tap filter that also makes up
 *               the treble the averaging and Paula lose: the high quality option since 25 Dec 2026
 */

#include "vice.h"

#include <stdlib.h>
#include <string.h>

#include "lib.h"
#include "log.h"
#include "sid/sid.h"
#include "resid.h"
#include "sid-snapshot.h"
#include "types.h"

extern log_t sound_log;
extern sid_engine_t vice_resid_hooks;

/* half-band filters, scaled to 1 << SHIFT; the zero taps are skipped */
#define SHIFT 9
static const int box[2] = { 256, 256 };
static const int hb7[7] = { -16, 0, 144, 256, 144, 0, -16 };
static const int hb11[11] = { 3, 0, -25, 0, 150, 256, 150, 0, -25, 0, 3 };
/* Mode 4, scaled to 1 << SHIFT27. Up to 10 kHz: 1 / (Paula holding each sample * the averaging over a step),
 * with a gentle fall (one pole at 21 kHz: -0.7 dB at 8 kHz) that puts it level with recordings of three real
 * 6581s; from 12.3 kHz: down. Fitted to 4 tunes, checked on 2 others (tools/sid/fir27.py
 * makes it). The largest gain is 1.33 times, at 10 kHz; the clamp below catches the rest. */
#define SHIFT27 12
#define NT27 27
static const short eq27[NT27 / 2 + 1] = { 49, 12, -92, -19, 140, 22, -219, -40, 339, 72, -588, -214, 1400, 2372 };
#ifdef AMIC64_SIDBOX
extern int amic64_sid_box;      /* resid/wave.cc as sidbox.py writes it */
#else
static int amic64_sid_box;      /* a build with VICE's own reSID: nothing to turn on */
#endif

struct sound_s {
    struct sound_s *inner;  /* VICE's reSID state (its own struct sound_s, opaque here) */
    int mode;               /* 0 off, 1-4 as above */
    const int *taps;
    int ntaps;
    short *w;               /* 2x samples not yet used, history first */
    int wn, wlen;
};

typedef struct sound_s sound_t;

static int sid2x_mode(void)
{
    const char *e = getenv("AMIC64_SID2X");
#ifdef AMIC64_APP
    extern int amic64_sid2x;         /* the Sound menu's SID quality (amic64_ui.c): 4 high, 0 fast */
    int m = amic64_sid2x >= 0 ? amic64_sid2x : e && *e ? atoi(e) : 4;   /* high quality by default (15 Dec 2026) */
#else
    int m = e ? atoi(e) : 0;
#endif

    return (m >= 0 && m <= 4) ? m : 0;
}

/* AmiC64's start-up trace, where there is one (weak: the PC builds have none) */
extern void amic64_trace(const char *what) __attribute__((weak));
#define R2TRACE(s) do { if (amic64_trace) amic64_trace(s); } while (0)

static sound_t *r2_open(uint8_t *sidstate)
{
    sound_t *psid = lib_calloc(1, sizeof(sound_t));

    R2TRACE("sid: open");
    psid->inner = vice_resid_hooks.open(sidstate);
    R2TRACE("sid: opened");
    if (psid->inner == NULL) {
        lib_free(psid);
        return NULL;
    }
    return psid;
}

static int r2_init(sound_t *psid, int speed, int cycles_per_sec, int factor)
{
    psid->mode = sid2x_mode();
    switch (psid->mode) {
        case 1: psid->taps = box; psid->ntaps = 2; break;
        case 2: psid->taps = hb7; psid->ntaps = 7; break;
        case 3: psid->taps = hb11; psid->ntaps = 11; break;
        case 4: psid->taps = NULL; psid->ntaps = NT27; break;
        default: psid->taps = NULL; psid->ntaps = 0; break;
    }
    amic64_sid_box = psid->mode == 4;
    psid->wn = 0;
    R2TRACE("sid: init");
    if (psid->mode == 0) {
        int r = vice_resid_hooks.init(psid->inner, speed, cycles_per_sec, factor);
        R2TRACE("sid: init done");
        return r;
    }
    log_message(sound_log, "AmiC64: reSID at %dHz%s, %d-tap filter down to %dHz", speed * 2,
                psid->mode == 4 ? ", voices averaged" : "", psid->ntaps, speed);
    {
        int r = vice_resid_hooks.init(psid->inner, speed * 2, cycles_per_sec, factor);
        R2TRACE("sid: init done (2x)");
        return r;
    }
}

static void r2_close(sound_t *psid)
{
    vice_resid_hooks.close(psid->inner);
    lib_free(psid->w);
    lib_free(psid);
}

static uint8_t r2_read(sound_t *psid, uint16_t addr)
{
    return vice_resid_hooks.read(psid->inner, addr);
}

static void r2_store(sound_t *psid, uint16_t addr, uint8_t byte)
{
    vice_resid_hooks.store(psid->inner, addr, byte);
}

static void r2_reset(sound_t *psid, CLOCK cpu_clk)
{
    vice_resid_hooks.reset(psid->inner, cpu_clk);
}

static int r2_calculate_samples(sound_t *psid, short *pbuf, int nr, int interleave, CLOCK *delta_t)
{
    int need, got, i, k;
    const int *h = psid->taps;
    int nt = psid->ntaps;

    if (psid->mode == 0) {
        return vice_resid_hooks.calculate_samples(psid->inner, pbuf, nr, interleave, delta_t);
    }
    /* room for nr outputs: 2 new samples each, plus the filter's history */
    need = nr * 2 + nt;
    if (psid->wlen < need) {
        short *nw = lib_malloc((size_t)need * sizeof(short));

        if (psid->wn) {
            memcpy(nw, psid->w, (size_t)psid->wn * sizeof(short));
        }
        lib_free(psid->w);
        psid->w = nw;
        psid->wlen = need;
    }
    if (psid->wn == 0 && nt > 2) {
        /* first call: start the history at silence */
        memset(psid->w, 0, (size_t)(nt - 2) * sizeof(short));
        psid->wn = nt - 2;
    }
    if (need > psid->wn) {
        psid->wn += vice_resid_hooks.calculate_samples(psid->inner, psid->w + psid->wn, need - psid->wn, 1, delta_t);
    }
    got = 0;
    i = 0;
    if (psid->mode == 4) {
        for (; got < nr && i + NT27 <= psid->wn; got++, i += 2) {
            const short *a = psid->w + i, *b = a + NT27 - 1, *t = eq27;
            long acc = 1L << (SHIFT27 - 1);

            /* symmetric: the pairs first, then the middle one (the sums stay under 2^28) */
            for (k = 0; k < NT27 / 2; k++) {
                acc += (long)*t++ * ((int)*a++ + *b--);
            }
            acc += (long)*t * *a;
            acc >>= SHIFT27;
            pbuf[got * interleave] = (short)(acc > 32767 ? 32767 : (acc < -32768 ? -32768 : acc));
        }
    }
    for (; psid->mode != 4 && got < nr && i + nt <= psid->wn; got++, i += 2) {
        long acc = 0;

        for (k = 0; k < nt; k++) {
            if (h[k]) {
                acc += (long)h[k] * psid->w[i + k];
            }
        }
        acc >>= SHIFT;
        pbuf[got * interleave] = (short)(acc > 32767 ? 32767 : (acc < -32768 ? -32768 : acc));
    }
    /* keep what the next output needs */
    psid->wn -= i;
    if (psid->wn > 0) {
        memmove(psid->w, psid->w + i, (size_t)psid->wn * sizeof(short));
    }
    return got;
}

static char *r2_dump_state(sound_t *psid)
{
    return vice_resid_hooks.dump_state(psid->inner);
}

static void r2_state_read(sound_t *psid, struct sid_snapshot_state_s *sid_state)
{
    vice_resid_hooks.state_read(psid->inner, sid_state);
}

static void r2_state_write(sound_t *psid, struct sid_snapshot_state_s *sid_state)
{
    vice_resid_hooks.state_write(psid->inner, sid_state);
}

sid_engine_t resid_hooks =
{
    r2_open,
    r2_init,
    r2_close,
    r2_read,
    r2_store,
    r2_reset,
    r2_calculate_samples,
    r2_dump_state,
    r2_state_read,
    r2_state_write
};
