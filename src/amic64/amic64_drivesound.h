/* amic64_drivesound.h: the 1541's own noises (Sound > Drive sound) */
#ifndef AMIC64_DRIVESOUND_H
#define AMIC64_DRIVESOUND_H

#include <stdint.h>

#define AMIC64_DRVSND_MAX 1024               /* the most samples of one call */

extern int amic64_drivesound;                /* 1: on */

/* This frame's drive sound, n samples (16-bit mono, VICE's scale) at rate Hz: 0 if there is none (out isn't touched) */
int amic64_drivesound_frame(int16_t *out, int n, int rate);

#endif
