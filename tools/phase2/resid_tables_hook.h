/* AmiC64 (15 Dec 2026): the two calls resid_patch.cmake puts into reSID's Filter constructor
 * (filter8580new.cc): amic64_resid_load() before it works the filter tables out, and
 * amic64_resid_built() after. Three builds:
 *   RESID_TABLES_GEN        the PC generator: load does nothing, built writes the packed tables
 *   AMIC64_NO_RESID_TABLES  no packed tables (the generator could not be built): reSID as it was
 *   otherwise (AmiC64)      load unpacks the tables compiled in (resid_tables.c), checks their
 *                           CRC and falls back to working them out if anything is wrong; with
 *                           AMIC64_RESIDDUMP=<file> set it works them out and writes them to <file>
 *                           instead, to compare with the PC's (resid_tables_gen's out.raw).
 * GPL-2.0-or-later, as reSID. */
#ifndef RESID_TABLES_HOOK_H
#define RESID_TABLES_HOOK_H

#include <stdio.h>
#include <stdlib.h>
#include "resid_tables_format.h"

/* the dump/raw file: the words big-endian, not packed */
static int rt_write_raw(rt_walk *t, const char *path, unsigned long *bytes)
{
    static unsigned char buf[16384];
    FILE *f = fopen(path, "wb");
    size_t n = 0;
    unsigned short w;
    int ok = f != NULL;

    *bytes = 0;
    while (ok && rt_get(t, &w)) {
        buf[n++] = (unsigned char)(w >> 8);
        buf[n++] = (unsigned char)w;
        if (n == sizeof buf) { ok = fwrite(buf, 1, n, f) == n; *bytes += n; n = 0; }
    }
    if (ok && n) { ok = fwrite(buf, 1, n, f) == n; *bytes += n; }
    if (f && fclose(f) != 0) ok = 0;
    return ok;
}

#ifdef RESID_TABLES_GEN

extern const char *rt_gen_c, *rt_gen_raw;
int rt_gen_write(rt_walk *t);   /* resid_tables_gen.cc */

template <class MF> static bool amic64_resid_load(MF *, unsigned short *, unsigned short *, int *, int *, int *)
{
    return false;
}

template <class MF> static void amic64_resid_built(MF *mf, unsigned short *kvg, unsigned short *ids,
                                                   int *n_snake, int *n_param, int *nvgt)
{
    rt_walk t;
    rt_begin(&t, mf, kvg, ids, n_snake, n_param, nvgt);
    if (!rt_gen_write(&t)) exit(5);
}

#else

extern "C" void amic64_trace(const char *what) __attribute__((weak));
#define RT_TRACE(s) do { if (amic64_trace) amic64_trace(s); } while (0)

#ifndef AMIC64_NO_RESID_TABLES
#include <zlib.h>
extern "C" const unsigned char amic64_resid_tables_z[];
extern "C" const unsigned long amic64_resid_tables_zlen;
#endif

#ifdef AMIC64_PPC
/* the exact SID on the PPC (src/ppcsid) copies the tables from here */
extern "C" { extern struct amic64_rt_seg { void *p; unsigned long bytes; } amic64_rt_seg[]; extern int amic64_rt_nseg; }
static void rt_note(const rt_walk *t)
{
    for (int i = 0; i < t->ns; i++) { amic64_rt_seg[i].p = t->s[i].p; amic64_rt_seg[i].bytes = t->s[i].n * 2 * rt_words(t->s[i].kind); }
    amic64_rt_nseg = t->ns;
}
#else
#define rt_note(t) ((void)0)
#endif

template <class MF> static bool amic64_resid_load(MF *mf, unsigned short *kvg, unsigned short *ids,
                                                  int *n_snake, int *n_param, int *nvgt)
{
#ifdef AMIC64_NO_RESID_TABLES
    (void)mf; (void)kvg; (void)ids; (void)n_snake; (void)n_param; (void)nvgt;
    return false;
#else
    /* each table is inflated straight into its own memory, then the deltas are added up in place
     * (reading the two bytes of a word before writing it back as a number: any byte order);
     * zlib checks the stream's own Adler-32 at its end */
    rt_walk t;
    z_stream z;
    unsigned short prev = 0;
    int r = Z_OK, i, ended = 0;

    if (getenv("AMIC64_RESIDDUMP")) {
        return false;
    }
    rt_begin(&t, mf, kvg, ids, n_snake, n_param, nvgt);
    memset(&z, 0, sizeof z);
    if (inflateInit(&z) != Z_OK) {
        return false;
    }
    z.next_in = (Bytef *)amic64_resid_tables_z;
    z.avail_in = (uInt)amic64_resid_tables_zlen;
    for (i = 0; i < t.ns; i++) {
        rt_seg *sg = &t.s[i];
        unsigned char small[8];
        unsigned long words = (unsigned long)rt_words(sg->kind) * sg->n, k;
        unsigned char *p = sg->kind == 0 ? (unsigned char *)sg->p : small;

        z.next_out = p;
        z.avail_out = (uInt)(words * 2);
        while (z.avail_out && !ended) {
            r = inflate(&z, Z_NO_FLUSH);
            if (r == Z_STREAM_END) ended = 1;
            else if (r != Z_OK) break;
        }
        if (z.avail_out) {
            break;
        }
        if (sg->kind == 0) {
            unsigned short *a = (unsigned short *)sg->p;
            for (k = 0; k < words; k++) {
                prev = (unsigned short)(prev + ((p[2 * k] << 8) | p[2 * k + 1]));
                a[k] = prev;
            }
        } else {
            uint64_t v = 0;
            for (k = 0; k < words; k++) {
                prev = (unsigned short)(prev + ((p[2 * k] << 8) | p[2 * k + 1]));
                v = (v << 16) | prev;
            }
            if (sg->kind == 1) *(int *)sg->p = (int)(uint32_t)v;
            else memcpy(sg->p, &v, 8);
        }
    }
    if (i == t.ns && !ended) {               /* all filled: the stream must end here (Adler-32) */
        unsigned char spare;
        z.next_out = &spare;
        z.avail_out = 1;
        r = inflate(&z, Z_NO_FLUSH);
        ended = r == Z_STREAM_END && z.avail_out == 1;
    }
    if (i != t.ns || !ended) {
        char m[120];
        snprintf(m, sizeof m, "sid: filter tables bad (table %d of %d, zlib %d %s), working them out",
                 i, t.ns, r, z.msg ? z.msg : "-");
        RT_TRACE(m);
        inflateEnd(&z);
        return false;
    }
    inflateEnd(&z);
    RT_TRACE("sid: filter tables unpacked");
    rt_note(&t);
    return true;
#endif
}

template <class MF> static void amic64_resid_built(MF *mf, unsigned short *kvg, unsigned short *ids,
                                                   int *n_snake, int *n_param, int *nvgt)
{
    const char *path = getenv("AMIC64_RESIDDUMP");
    RT_TRACE("sid: filter tables worked out");
    {
        rt_walk n;
        rt_begin(&n, mf, kvg, ids, n_snake, n_param, nvgt);
        rt_note(&n);
    }
    if (path && *path) {
        rt_walk t;
        unsigned long bytes;
        rt_begin(&t, mf, kvg, ids, n_snake, n_param, nvgt);
        RT_TRACE(rt_write_raw(&t, path, &bytes) ? "sid: filter tables dumped" : "sid: filter table dump failed");
    }
}

#endif

#endif
