/* AmiC64 (15 Dec 2026): reSID's filter tables (filter8580new.cc, NEW_8580_FILTER=1) as a stream of
 * 16-bit words, the same on the PC (resid_tables_gen.cc writes it at build time) and the Amiga (the
 * filter's constructor reads it back instead of working the tables out: 8 seconds of every start on
 * an A1200 with a PiStorm). Order: for each chip model its eight ints, vo_N16 (a double, four words),
 * then opamp_rev, summer, gain, resonance, mixer and f0_dac; then vcr_kVg, vcr_n_Ids_term, n_snake,
 * n_param and nVgt. Ints and doubles go most significant word first. Packed, each word is stored as
 * its difference from the word before (mostly 0 or 1) and the lot deflated. Templates, so the
 * filter's own constructor can hand over its private model_filter_t. GPL-2.0-or-later, as reSID. */
#ifndef RESID_TABLES_FORMAT_H
#define RESID_TABLES_FORMAT_H

#include <stdint.h>
#include <string.h>

struct rt_seg {
    void *p;
    unsigned long n;    /* entries */
    int kind;           /* 0 unsigned short, 1 int (2 words), 2 double (4 words) */
};

struct rt_walk {
    rt_seg s[40];
    int ns, i, w;
    unsigned long j;
    uint64_t acc;
};

template <class MF> static void rt_begin(rt_walk *t, MF *mf, unsigned short *kvg, unsigned short *ids,
                                         int *n_snake, int *n_param, int *nvgt)
{
    int k = 0;
#define RT_SEG(ptr, count, kd) do { t->s[k].p = (void *)(ptr); t->s[k].n = (count); t->s[k].kind = (kd); k++; } while (0)
#define RT_U16(a) RT_SEG(a, sizeof(a) / 2, 0)
    for (int m = 0; m < 2; m++) {
        MF &f = mf[m];
        RT_SEG(&f.kVddt, 1, 1); RT_SEG(&f.voice_scale_s14, 1, 1); RT_SEG(&f.voice_DC, 1, 1);
        RT_SEG(&f.ak, 1, 1); RT_SEG(&f.bk, 1, 1); RT_SEG(&f.vc_min, 1, 1); RT_SEG(&f.vc_max, 1, 1);
        RT_SEG(&f.filterGain, 1, 1);
        RT_SEG(&f.vo_N16, 1, 2);
        RT_U16(f.opamp_rev); RT_U16(f.summer); RT_U16(f.gain); RT_U16(f.resonance); RT_U16(f.mixer); RT_U16(f.f0_dac);
    }
    RT_SEG(kvg, 1 << 16, 0);
    RT_SEG(ids, 1 << 16, 0);
    RT_SEG(n_snake, 1, 1); RT_SEG(n_param, 1, 1); RT_SEG(nvgt, 1, 1);
#undef RT_U16
#undef RT_SEG
    t->ns = k; t->i = 0; t->j = 0; t->w = 0; t->acc = 0;
}

static int rt_words(int kind)
{
    return kind == 0 ? 1 : kind == 1 ? 2 : 4;
}

/* the next word of the tables; 0 at the end */
static int rt_get(rt_walk *t, unsigned short *out)
{
    while (t->i < t->ns) {
        rt_seg *s = &t->s[t->i];
        int nw = rt_words(s->kind);
        uint64_t v;
        if (t->j >= s->n) { t->i++; t->j = 0; continue; }
        if (s->kind == 0) v = ((unsigned short *)s->p)[t->j];
        else if (s->kind == 1) v = (uint32_t)*(int *)s->p;
        else memcpy(&v, s->p, 8);
        *out = (unsigned short)(v >> (16 * (nw - 1 - t->w)));
        if (++t->w == nw) { t->w = 0; t->j++; }
        return 1;
    }
    return 0;
}

/* store the next word into the tables; 0 if there is no room left */
static int rt_put(rt_walk *t, unsigned short word)
{
    while (t->i < t->ns) {
        rt_seg *s = &t->s[t->i];
        int nw = rt_words(s->kind);
        if (t->j >= s->n) { t->i++; t->j = 0; continue; }
        t->acc = (t->acc << 16) | word;
        if (++t->w == nw) {
            if (s->kind == 0) ((unsigned short *)s->p)[t->j] = (unsigned short)t->acc;
            else if (s->kind == 1) *(int *)s->p = (int)(uint32_t)t->acc;
            else memcpy(s->p, &t->acc, 8);
            t->w = 0; t->acc = 0; t->j++;
        }
        return 1;
    }
    return 0;
}

/* all filled (the last segment's last entry stored) */
static int rt_done(rt_walk *t)
{
    while (t->i < t->ns && t->j >= t->s[t->i].n) { t->i++; t->j = 0; }
    return t->i == t->ns && t->w == 0;
}

#endif
