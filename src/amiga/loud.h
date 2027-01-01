/* loud.h: Sound > Louder (30 Dec 2026; amiga_audio.c): the sound's level up by LOUD_DB, as z00p picked by ear (+6 dB then,
 * more since 1 Jan 2027).
 *
 * VICE's sound swings at most 16384 either side here, all that Paula can play, but most tunes stay well below half of
 * that. So it is made louder, and what would then land in the top quarter is rounded off (tanh) instead of cut flat. AHI
 * has 16 bits, twice Paula's swing, and gets the same curve with one more bit kept. No Amiga calls in here:
 * tools/loudtest checks it on the PC. */
#ifndef LOUD_H
#define LOUD_H

#include "loud_db.h"
#define LOUD_KNEE 12288        /* of 16384, once louder: from here on the curve */

/* 12288 + 4096 * tanh((u - 12288) / 4096) for u = LOUD_KNEE + 128 * i */
static const short loud_curve[162] = {
	12288, 12416, 12544, 12671, 12797, 12923, 13047, 13170, 13291, 13411, 13528, 13643,
	13756, 13866, 13974, 14079, 14181, 14280, 14376, 14469, 14560, 14647, 14731, 14812,
	14890, 14964, 15036, 15105, 15171, 15234, 15295, 15352, 15407, 15460, 15510, 15558,
	15603, 15646, 15687, 15726, 15763, 15798, 15831, 15862, 15892, 15920, 15947, 15972,
	15995, 16018, 16039, 16059, 16078, 16096, 16113, 16129, 16144, 16158, 16171, 16184,
	16196, 16207, 16217, 16227, 16237, 16245, 16254, 16261, 16269, 16276, 16282, 16288,
	16294, 16299, 16304, 16309, 16314, 16318, 16322, 16326, 16329, 16332, 16336, 16338,
	16341, 16344, 16346, 16349, 16351, 16353, 16355, 16356, 16358, 16360, 16361, 16362,
	16364, 16365, 16366, 16367, 16368, 16369, 16370, 16371, 16372, 16372, 16373, 16374,
	16374, 16375, 16376, 16376, 16377, 16377, 16377, 16378, 16378, 16379, 16379, 16379,
	16379, 16380, 16380, 16380, 16380, 16381, 16381, 16381, 16381, 16381, 16382, 16382,
	16382, 16382, 16382, 16382, 16382, 16382, 16383, 16383, 16383, 16383, 16383, 16383,
	16383, 16383, 16383, 16383, 16383, 16383, 16383, 16383, 16383, 16383, 16383, 16383,
	16383, 16383, 16383, 16383, 16383, 16383
};

/* a sample of -16384..16384 or a little more, to -32767..32767: twice what Paula gets */
static long loud_x2(long v)
{
	long a = ((v < 0 ? -v : v) * LOUD_GAIN + 64) >> 7, i, f;   /* made louder, x 2 */

	if (a > 2 * LOUD_KNEE) {
		a -= 2 * LOUD_KNEE;
		i = a >> 8;
		f = a & 255;
		a = i >= 161 ? 32767 : 2 * loud_curve[i] + (((loud_curve[i + 1] - loud_curve[i]) * f + 64) >> 7);
	}
	return v < 0 ? -a : a;
}

static long loud_ahi(long v) { return loud_x2(v); }
static long loud_paula(long v) { return v < 0 ? -(loud_x2(-v) >> 1) : loud_x2(v) >> 1; }

#endif
