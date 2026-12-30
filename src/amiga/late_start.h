/* late_start.h: when an AGA frame starts (30 Dec 2026; amiga_sys.c, the frame lead).
 *
 * With a fixed lead a 9 ms frame is ready long before its picture can go up and waits there, and the stick reading it
 * was made from gets that much older. So the lead follows the work: the slowest frame of the last AL_WIN but for the
 * AL_ODD slowest, plus a margin, before the line the picture goes up at. The lead goes down (below 0: the frame
 * starts after the frame before went up) by at most AL_STEP a frame, and up at once.
 * The odd slow frame (a flash, a new screen) is not covered: its picture is one refresh late, and the next one is
 * left out, so the game is back on time at once (lead_drop.h, now). More of them than that and the lead grows to
 * cover them; where even the full lead can't, for more than AL_HITCH of them, the game is late steadily and
 * lead_drop.h's slow rule holds.
 * No Amiga calls in here: tools/leadsim runs it on the PC. */
#ifndef LATE_START_H
#define LATE_START_H

#define AL_WIN 250             /* 5 s */
#define AL_ODD 2               /* slow frames in AL_WIN that are not covered */
#define AL_HITCH 4             /* and ones too slow even for the full lead: still back on time at once */
#define AL_FEW 50              /* frames before it judges */
#define AL_STEP 200            /* us */
#define AL_LEAST (-15000)

typedef struct {
	unsigned long work[AL_WIN], n;
	long lead;
	int on, fits;                          /* fits: the full lead covers the game's usual work */
	long min_lead, frames, odd; long long sum;     /* for the log */
} LateStart;

/* after a pause, the menu or a restart: measure again */
static void late_start_reset(LateStart *a) { a->n = 0; a->on = 0; a->fits = 0; }

/* The lead (us before the picture before goes up) for the frame about to start. full: the most it can be;
 * late: the frame just made missed its refresh; work: how long it took (0: not known); frame: the display's period;
 * margin: 0 = no late start. */
static long late_start_step(LateStart *a, long full, int late, unsigned long work, long frame, long margin)
{
	long tgt = full;

	if (margin <= 0) return full;
	if (!a->on) { a->on = 1; a->lead = full; }
	if (work) a->work[a->n++ % AL_WIN] = work;
	if (a->n >= AL_FEW) {
		unsigned long top[AL_HITCH + 1] = { 0 };
		int i, k, n = a->n < AL_WIN ? (int)a->n : AL_WIN;

		for (i = 0; i < n; i++) {
			unsigned long w = a->work[i];
			for (k = 0; k <= AL_HITCH; k++) if (w > top[k]) { unsigned long t = top[k]; top[k] = w; w = t; }
		}
		tgt = (long)top[AL_ODD] + margin - frame;
		a->fits = (long)top[AL_HITCH] + 1000 - frame <= full;
		if (tgt < AL_LEAST) tgt = AL_LEAST;
		if (tgt > full) tgt = full;
	}
	if (late && a->fits) a->odd++;
	if (tgt < a->lead - AL_STEP) tgt = a->lead - AL_STEP;
	a->lead = tgt;
	if (tgt < a->min_lead) a->min_lead = tgt;
	a->sum += tgt;
	a->frames++;
	return tgt;
}

#endif
