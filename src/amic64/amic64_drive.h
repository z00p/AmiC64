/* AmiC64 - the True 1541's disk and its image file (amic64_drive.c) */
#ifndef AMIC64_DRIVE_H
#define AMIC64_DRIVE_H

#define AMIC64_DRIVE_NOTHING 0   /* no True 1541, no disk in it, or it never lost its image */
#define AMIC64_DRIVE_SAME 1      /* joined to the file again: the same data */
#define AMIC64_DRIVE_FILE 2      /* the file is newer: read into the drive */
#define AMIC64_DRIVE_ALONE 3     /* the state's own disk: what the game writes stays in memory (and in states) */

int amic64_drive_rejoin(int use_file);
int amic64_drive_joined(void);
int amic64_drive_writeback(void);   /* 0: in the middle of a write, not written */

#endif
