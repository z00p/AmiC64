/* the PC's stand-in for the Amiga in src/ppcsid/ppcsid_68k.c: PowerPC Linux under qemu-ppc, a thread for the PPC */
#include <sched.h>
#include <time.h>
static inline unsigned long TICKS(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long)((unsigned long long)t.tv_sec * 54000000ULL + (unsigned long long)t.tv_nsec * 54 / 1000); }
#define BARRIER() __sync_synchronize()
