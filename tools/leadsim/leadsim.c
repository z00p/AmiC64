/* leadsim.c: the AGA frame lead (amiga_sys.c: lead_wait, lead_flip_wait) on a model clock, with and without
 * lead_drop.h. cc -O2 -Wall -I../../src/amiga leadsim.c -o leadsim && ./leadsim
 * For each kind of game: pictures shown for two VBlanks (held), pictures left out, and the time from a frame's
 * start (the pad is read) to its picture going up, mean and over the last 200 frames. */
#include <stdio.h>
#include "lead_drop.h"

#define VB 20000L
#define LEAD 4000L

static unsigned rnd_s;
static long rnd(long n) { rnd_s = rnd_s * 1103515245u + 12345u; return (long)((rnd_s >> 8) % (unsigned)n); }

static long work(int kind, int f)
{
	long j = rnd(600);
	switch (kind) {
	case 0: return 9000 + j;                                    /* never late */
	case 1: return (f == 3 ? 29000 : 14000) + j;                /* one late frame at the start (Bounder) */
	case 2: return (f % 40 == 3 ? 29000 : 14000) + j;           /* one every 0.8 s */
	case 3: return (f % 70 == 3 ? 29000 : 14000) + j;           /* one every 1.4 s */
	case 4: return (f % 2 ? 26000 : 12000) + j;                 /* every other frame */
	case 5: return 19000 + j;                                   /* full, but it fits */
	case 6: return (f % 1500 == 3 ? 29000 : 14000) + j;         /* one every 30 s */
	case 7: return 2500 + j;                                    /* so quick that the flip waits when on time */
	default: return 0;
	}
}
static const char *name[8] = { "never late", "one late frame", "late every 0.8 s", "late every 1.4 s", "every other frame",
	"19 ms each", "late every 30 s", "3 ms each" };

int main(void)
{
	int kind, drop, bad = 0;
	for (kind = 0; kind < 8; kind++) for (drop = 0; drop < 2; drop++) {
		LeadDrop d = { 0, 0, 0 };
		long t = 100, tgt = 0, flip_vb = -1, last_up = -1, lat = 0, lat_n = 0, end = 0, end_n = 0;
		int f, late = 0, held = 0, out = 0, latef = 0, N = 6000;
		rnd_s = 1;
		for (f = 0; f < N; f++) {
			long start = t, vb, rem, up;
			int waits;
			t += work(kind, f);
			vb = t / VB;
			waits = vb == flip_vb;
			if (lead_drop_step(&d, late, waits) && drop) out++;
			else {
				if (waits) { t = (vb + 1) * VB + 60; vb++; }
				flip_vb = vb;
				up = vb + 1;
				if (last_up >= 0 && up <= last_up) bad++;            /* two pictures for one VBlank */
				if (last_up >= 0) held += (int)(up - last_up - 1);
				last_up = up;
				lat += up * VB - start; lat_n++;
				if (f >= N - 200) { end += up * VB - start; end_n++; }
			}
			/* lead_wait */
			vb = t / VB;
			late = 0;
			if (tgt && vb - tgt > 10) { tgt = vb + 2; late = 1; latef++; continue; }
			if (!tgt || tgt - vb > 2) tgt = vb + 1;
			rem = tgt * VB - t;
			tgt++;
			if (rem < 0) { late = 1; latef++; }
			else if (rem - LEAD > 500) t += rem - LEAD;
		}
		printf("%-18s %-7s late %4d  held %4d  left out %4d  pad to picture %4.1f ms, at the end %4.1f ms\n", name[kind],
			drop ? "new" : "before", latef, held, out, lat / 1000.0 / lat_n, end_n ? end / 1000.0 / end_n : 0.0);
	}
	printf(bad ? "BAD: %d flips for a VBlank already taken\n" : "every flip had its own VBlank\n", bad);
	return bad != 0;
}
