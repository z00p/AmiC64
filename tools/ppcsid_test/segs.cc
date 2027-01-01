/* prints the sizes of reSID's filter tables in rt_begin's order, for host.cc */
#include <stdio.h>
#include <new>
#include "resid_tables_format.h"
#define RESID_TABLES_HOOK_H
static rt_walk T;
template <class MF> static bool amic64_resid_load(MF *mf, unsigned short *k, unsigned short *i, int *a, int *b, int *c) { rt_begin(&T, mf, k, i, a, b, c); return true; }
template <class MF> static void amic64_resid_built(MF *, unsigned short *, unsigned short *, int *, int *, int *) {}
#include "filter8580new_amic64.cc"
int main() { static char z[sizeof(reSID::Filter)]; new (z) reSID::Filter; for (int i = 0; i < T.ns; i++) printf("{%lu},", T.s[i].n * (2u << T.s[i].kind)); }
