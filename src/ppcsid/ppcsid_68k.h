/* AmiC64's exact SID on Emu68's PowerPC: what resid2x_engine.c and the menu call. Every wait has a limit; -1 (or 0 from the yes/no
 * ones) means the PPC isn't there or stopped answering, and the caller goes on with the SID on the 68k. */
#ifndef AMIC64_PPCSID_68K_H
#define AMIC64_PPCSID_68K_H
#include "ppcsid.h"
struct sid_snapshot_state_s;
int amic64_ppc_there(void);                 /* is there an Emu68 PPC? Looked for once */
extern int amic64_ppc_on;                   /* the SID is on the PPC now: amic64_split.c then lets the 16-line flushes through */
int ppcsid_init(const struct ps_init *p);   /* starts the PPC program the first time; 1 if the SID is up */
int ppcsid_run(u32 cycles, short *buf, int room, int step, int frame_end);      /* samples, only when frame_end */
int ppcsid_write(int reg, int value);
int ppcsid_read(int reg);
int ppcsid_reset(void);
int ppcsid_get_state(struct sid_snapshot_state_s *s);
int ppcsid_set_state(const struct sid_snapshot_state_s *s);
void ppcsid_off(void);                      /* the SID goes back to the 68k; the PPC sleeps */
void ppcsid_end(void);                      /* at exit */
void ppcsid_log(void);                      /* how it went, into the log */
void amic64_ppc_hook(void);                 /* ppcsid_engine.c: once, before VICE starts */
struct amic64_rt_seg { void *p; unsigned long bytes; };
#endif
