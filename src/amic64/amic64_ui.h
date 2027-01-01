/* AmiC64's front end (amic64_ui.c) and the host calls it uses (amic64_host.c). GPL-2.0-or-later. */
#ifndef AMIC64_UI_H
#define AMIC64_UI_H

struct SysMenu;
extern struct SysMenu amic64_menu;           /* the settings and media (amiga_sys.h) */
extern int amic64_onegame;                   /* ONEGAME: Help quits (Lupa) */
extern int amic64_sid2x;                     /* 4 high quality, 0 plain (resid2x_engine.c), 5 exact on the PPC (src/ppcsid), -1 AMIC64_SID2X */

int  amic64_ui_start(int argc, char **argv, char **av, int n, int *rc);   /* main: the start; -1 = quit with *rc */
void amic64_ui_first_frame(void);            /* the first C64 frame: Power ON, or the menu first */
void amic64_menu_run(void);                  /* Help: the menu, then back to the C64 */
int  amic64_drive_roms(void);                /* the 1541 ROMs are there (true drive) */
void amic64_disk_step(int dir);              /* Amiga + F5 / F6: the previous / next disk of the set */
void amic64_state_request(int slot, int load);   /* save or load state <slot> at the next instruction (a CPU trap) */

/* amic64_host.c */
void amic64_host_suspend(void);              /* before the menu: sound and the emulation screen closed */
int  amic64_host_resume(void);               /* after it: opened again with the settings; 0 = no display */
void amic64_quit(int rc);
void amic64_fastboot_arm(void);              /* amic64_autostart.c: fast first load with the True 1541 */
void amic64_fastboot_poll(void);
void amic64_autodrive_wait(void);            /* Drive 8 Automatic: the virtual drive answers, the true 1541 waits */
int  amic64_autodrive_waiting(void);
void amic64_autodrive_handover(void);        /* the true 1541 answers */
void amic64_tape_reset(void);              /* amic64_status.c: Power ON forgets the last tape */
void amic64_fasttape_reset(void);          /* amic64_host.c: Power ON ends fast tape */
int  amic64_tape_moving(void);              /* amic64_status.c: the tape is playing (fast tape) */
void amic64_host_keys_reset(void);           /* every key and the joystick let go */
void amic64_swap_quiet(void);                /* a disk or tape swap in the game: fade the sound out first */
void amic64_swap_done(void);                 /* and after it: pacing from now, the sound fades back in */
void amic64_host_state_done(void);           /* after a state: keys let go, pacing from now */
extern int amic64_hold_display;              /* the menu stays up: the emulation screen stays shut */
void amic64_ui_no_display(void);             /* the game's screen didn't open: a message, before the menu */
int  amic64_ui_state_back(void);             /* a state saved or loaded from the menu: 1 = menu again */
int  amic64_screenshot(char *name);          /* the last picture as PROGDIR:Screenshots/AmiC64-n.png; name gets it */

#endif
