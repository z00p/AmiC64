/* ppcsid: stands in for tools/phase2/resid_tables_hook.h on the PPC: the filter's tables are copied from the 68k's reSID, which has
 * them unpacked already (the same numbers in the same byte order). */
#ifndef RESID_TABLES_HOOK_H
#define RESID_TABLES_HOOK_H
#include "resid_tables_format.h"
#include "ppcsid.h"
extern "C" { extern struct ps_shared *ppc_mbox; extern int ppc_tables_bad; }
template <class MF> static bool amic64_resid_load(MF *mf, unsigned short *kvg, unsigned short *ids, int *n_snake, int *n_param, int *nvgt)
{
    static const unsigned char size[3] = { 2, 4, 8 };
    struct ps_shared *m = ppc_mbox;
    rt_walk t;
    int i;

    rt_begin(&t, mf, kvg, ids, n_snake, n_param, nvgt);
    ppc_tables_bad = (int)m->nseg != t.ns;
    for (i = 0; i < t.ns && !ppc_tables_bad; i++) ppc_tables_bad = m->seg[i].bytes != t.s[i].n * size[t.s[i].kind];
    for (i = 0; i < t.ns && !ppc_tables_bad; i++) memcpy(t.s[i].p, (const void *)m->seg[i].p, m->seg[i].bytes);
    return true;                    /* never work them out here: EV_INIT says no instead */
}
template <class MF> static void amic64_resid_built(MF *, unsigned short *, unsigned short *, int *, int *, int *) {}
#endif
