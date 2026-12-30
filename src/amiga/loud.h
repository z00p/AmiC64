/* loud.h: Sound > Louder (30 Dec 2026; amiga_audio.c): twice the level (+6 dB), as z00p picked by ear.
 *
 * VICE's sound swings at most 16384 either side here, all that Paula can play, but most tunes stay well below half of
 * that. So it is doubled, and what would then land in the top quarter is rounded off (tanh) instead of cut flat: in
 * the loudest tune measured (Arkanoid) under half a percent of the samples would have gone over. AHI has 16 bits, so
 * there it is only doubled. No Amiga calls in here: tools/loudtest checks it on the PC. */
#ifndef LOUD_H
#define LOUD_H

#define LOUD_KNEE 6144         /* from here on (12288 of 16384 once doubled) the curve */

/* 12288 + 4096 * tanh((2 * v - 12288) / 4096) for v = LOUD_KNEE + 64 * i */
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

/* Paula: a sample of -16384..16384 or a little more, to -16383..16383 */
static long loud_paula(long v)
{
	long a = v < 0 ? -v : v, i, f;

	if (a <= LOUD_KNEE) return 2 * v;
	a -= LOUD_KNEE;
	i = a >> 6;
	f = a & 63;
	a = i >= 161 ? 16383 : loud_curve[i] + (((loud_curve[i + 1] - loud_curve[i]) * f + 32) >> 6);
	return v < 0 ? -a : a;
}

/* AHI: 16 bits */
static long loud_ahi(long v)
{
	v *= 2;
	return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

#endif
