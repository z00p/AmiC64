/* AmiC64 - Drive 8: Automatic (amic64_autodrive.c, amic64_autostart.c) */
#ifndef AMIC64_AUTODRIVE_H
#define AMIC64_AUTODRIVE_H

#include "types.h"

void amic64_autodrive_wait(void);            /* the traps answer and the true 1541 waits (it must be on) */
int amic64_autodrive_waiting(void);
void amic64_autodrive_handover(void);        /* the true 1541 answers from now on */
void amic64_autodrive_release(void);         /* DATA let go of, if the virtual drive was listening */
int amic64_autodrive_custom(const uint8_t *b, unsigned int n);   /* a command only a real 1541 can do */

#endif
