/* What a game saves on its cartridge: amic64_cartsave.c */
#ifndef AMIC64_CARTSAVE_H
#define AMIC64_CARTSAVE_H
void amic64_cartsave_poll(void);        /* once a frame */
int amic64_cartsave_flush(void);        /* write now; 0: it couldn't be written */
extern int amic64_cartsave_warn;        /* it couldn't, and nobody has been told yet */
#endif
