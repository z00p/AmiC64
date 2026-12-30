/* lead_drop.h: when an AGA picture is left out to get back on time (29 Dec 2026; amiga_sys.c, the frame lead).
 *
 * A frame that misses its VBlank is flipped just after it, so the next flip has to wait for the next VBlank,
 * and that wait uses up the time the next frame had gained: every frame after one late one is late too, with
 * the picture most of a frame later after the pad is read than it need be. Only leaving out a picture ends it.
 * But a game with a late frame every few would then lose a picture each time, and being late steadily is
 * smoother than that. So: only after LEAD_DROP_MIN frames in a row that were late and still had time to spare;
 * and when it goes late again soon after, twice as many the next time (up to LEAD_DROP_MAX).
 * A 40 ms frame (a disk, another program) leaves it two pictures behind, and leaving out one gains one: still late
 * straight after, the next goes too, up to LEAD_DROP_MORE of them (before 30 Dec 2026 it could stay late for half a minute).
 * No Amiga calls in here: tools/leadsim runs it on the PC. */
#ifndef LEAD_DROP_H
#define LEAD_DROP_H

#define LEAD_DROP_MIN  50      /* 1 s */
#define LEAD_DROP_MAX  1600    /* 32 s */
#define LEAD_DROP_MORE 3
#define LEAD_DROP_SOON 10      /* frames */
#define LEAD_DROP_CALM 500     /* on time this long after a drop: LEAD_DROP_MIN again */

typedef struct {
	int run;               /* late frames in a row that had to wait to flip */
	int need;              /* how many of them it takes (0: not set yet) */
	int since;             /* frames since the last drop (-1: none to judge) */
	int now;               /* an odd slow frame in a game that fits (late_start.h): don't wait, drop */
	int more, soon;        /* still late after a drop: this many more at once, within so many frames */
} LeadDrop;

/* once a frame, before its flip. late: the frame before missed its VBlank; waits: this flip has to wait.
 * 1: leave this picture out. */
static int lead_drop_step(LeadDrop *d, int late, int waits)
{
	if (d->need == 0) { d->need = LEAD_DROP_MIN; d->since = -1; }
	if (d->since >= 0 && ++d->since > LEAD_DROP_CALM) { d->need = LEAD_DROP_MIN; d->since = -1; }
	if (!late) d->more = 0;                 /* back on time */
	else if (d->more && --d->soon < 0) d->more = 0;
	if (!late || !waits) { d->run = 0; d->now = 0; return 0; }
	if (d->now) { d->now = 0; d->run = 0; d->more = LEAD_DROP_MORE; d->soon = LEAD_DROP_SOON; return 1; }
	if (d->more) { d->more--; d->run = 0; return 1; }
	if (++d->run == 1 && d->since >= 0) {   /* late again soon after a drop */
		if (d->need < LEAD_DROP_MAX) d->need *= 2;
		d->since = -1;
	}
	if (d->run < d->need) return 0;
	d->run = 0;
	d->since = 0;
	d->more = LEAD_DROP_MORE;
	d->soon = LEAD_DROP_SOON;
	return 1;
}

#endif
