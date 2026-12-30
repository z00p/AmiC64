/* leadsim.c: the AGA frame lead (amiga_sys.c: lead_wait, lead_flip_wait) on a model clock, as 1.2.4 did it and with
 * late_start.h and lead_drop.h as they are now. cc -O2 -Wall -I../../src/amiga leadsim.c -o leadsim && ./leadsim
 * For each kind of game: pictures shown for two refreshes (held), pictures left out or replaced before they showed,
 * and the time from a frame's start (the pad is read) to its picture going up. */
#include <stdio.h>
#include "lead_drop.h"
#include "late_start.h"

#define VB 20000L
#define LEAD 4000L
#define KINDS 16
#ifndef MARGIN
#define MARGIN 3000L
#endif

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
	case 8: return 8000 + rnd(3000) + (f % 200 == 150 ? 6000 : 0);      /* 8-11 ms, and 6 ms more every 4 s */
	case 9: return (f / 500 % 2 ? 15000 : 6000) + j;            /* light and heavy scenes, 10 s each */
	case 10: return (f == 575 ? 42000 : 6500) + j;              /* one 42 ms frame (the A1200, 29 Dec 2026) */
	case 11: return (f == 575 ? 42000 : f == 591 ? 40000 : 6500) + j;   /* and another soon after */
	case 12: return (f % 2 ? 25500 : 14000) + j;                /* just short of keeping up */
	case 13: return (f == 575 ? 90000 : 13000) + j;             /* a long one in a heavier game */
	case 14: return (f % 21 == 3 ? 23000 : 6500) + j;           /* a flash every 0.4 s (lat.prg, 29 Dec 2026) */
	case 15: return (f % 150 == 3 ? 23000 : 6500) + j;          /* and every 3 s */
	default: return 0;
	}
}
static const char *name[KINDS] = { "never late", "one late frame", "late every 0.8 s", "late every 1.4 s", "every other frame",
	"19 ms each", "late every 30 s", "3 ms each", "a peak every 4 s", "scenes",
	"one 42 ms frame", "42 and 40 ms", "just too slow", "one 90 ms frame", "flash every 0.4 s", "flash every 3 s" };

/* mode 0: as 1.2.4 (no late start); 1: with late_start.h. up_at: how long after the start of the refresh the pacing
 * counts by the picture is really picked up: 2700 for 1.2.4, which went by the VBlank, 0 when it goes by that line
 * (then the full lead is that much more, so a frame has as long). */
int main(void)
{
	int kind, mode, bad = 0;
	(void)late_start_reset;
	for (kind = 0; kind < KINDS; kind++) for (mode = 0; mode < 2; mode++) {
#ifdef OLD
		long up_at = 2700, full = LEAD, margin = mode ? 4000 : 0;
#else
		long up_at = mode ? 0 : 2700, full = LEAD + 2700 - up_at, margin = mode ? MARGIN : 0;
#endif
		LateStart ls = { { 0 } };
		LeadDrop d = { 0 };
		long lead = full, began = 0, t = 100, tgt = 0, flip_vb = -1, last_up = -1, last_lat = 0, lat = 0, lat_n = 0;
		int f, late = 0, held = 0, lost = 0, latef = 0, N = 6000;
		rnd_s = 1;
		for (f = 0; f < N; f++) {
			long start = t, vb, rem, up;
			int waits;
			began = work(kind, f);
			t += began;
			vb = t / VB;
			waits = vb == flip_vb;
			if (lead_drop_step(&d, late, waits)) lost++;
			else {
				if (waits) { t = (vb + 1) * VB + 60; vb++; }
				flip_vb = vb;
				up = t % VB < up_at ? vb : vb + 1;
				if (last_up >= 0) {
					if (up < last_up) bad++;
					else if (up == last_up) { lost++; lat -= last_lat; lat_n--; }   /* the one before never showed */
					else held += (int)(up - last_up - 1);
				}
				last_up = up;
				last_lat = up * VB + up_at - start;
				lat += last_lat; lat_n++;
			}
			vb = t / VB;
			late = 0;
			if (tgt && vb - tgt > 10) { tgt = vb + 2; late = 1; latef++; continue; }
			if (!tgt || tgt - vb > 2) tgt = vb + 1;
			rem = tgt * VB - t;
			tgt++;
#ifdef OLD
			if (mode && rem < 0 && ls.on && ls.lead < full) d.now = 1;
			lead = late_start_step(&ls, full, rem < 0, (unsigned long)began, VB, margin);
#else
			lead = late_start_step(&ls, full, rem < 0, (unsigned long)began, VB, margin);
			if (rem < 0 && ls.fits) d.now = 1;
#endif
			if (rem < 0) { late = 1; latef++; }
			else if (rem - lead > 500) t += rem - lead;
		}
		printf("%-18s %-8s late %4d  held %4d  never shown %4d  pad to picture %4.1f ms\n", name[kind],
			mode ?
#ifdef OLD
			"Preview"
#else
			"now"
#endif
			: "1.2.4", latef, held, lost, lat / 1000.0 / lat_n);
	}
	printf(bad ? "BAD: %d pictures out of order\n" : "every picture went up in order\n", bad);
	return bad != 0;
}
