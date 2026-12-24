/* amic64_rotx2.c: what the True 1541's read circuit really costs on the A1200 (AMIC64_ROTX2 test builds, 21 Dec 2026).
 *
 * Timing rotation_rotate_disk with Emu68's counter goes through Supervisor() at every sample, which costs more
 * than the read pair taken off it (AMIC64_DRIVESPLIT's figures came out inflated). This measures it by
 * difference instead: rotation_rotate_disk is wrapped at link time (-Wl,--wrap=rotation_rotate_disk) and the
 * environment variable AMIC64_ROTX2 picks what each call does:
 *   unset or 0  the call as it is (only the wrapper's own call in the way)
 *   s           the drive's and the read circuit's state saved and put back, then the call (the copy's cost)
 *   2           the state saved, the call, the state put back, the call again: the same emulation, with the
 *               read circuit's work done twice
 * The read circuit's cost a frame = work avg with 2 minus work avg with s. The read circuit changes nothing but
 * its own state (rotation_t), the drive's (drive_t) and, in write mode, bits of the track, which the second call
 * writes again with the same values. Exactness: the frame hash of each mode equals the plain build's on the PC.
 *
 * AMIC64_CELL=0 also turns off fast1541.py's whole bit cells in the .g64 read loop (VICE's passes only), so one
 * binary times both read loops (the build defines AMIC64_CELL_SWITCH for fast1541's rotation.c).
 */
#include <stdlib.h>
#include <string.h>

#include "vice.h"
#include "drive.h"

void __real_rotation_rotate_disk(drive_t *dptr);
void *fast1541_rotation_state(unsigned int dnr, unsigned int *size);

static int rotx2_mode = -1;
int amic64_cell_on = 1;   /* fast1541.py's rotation.c, AMIC64_CELL_SWITCH */

void __wrap_rotation_rotate_disk(drive_t *dptr)
{
    if (rotx2_mode < 0) {
        const char *e = getenv("AMIC64_ROTX2");

        rotx2_mode = e == NULL ? 0 : e[0] == 's' ? 1 : e[0] == '2' ? 2 : 0;
        e = getenv("AMIC64_CELL");
        amic64_cell_on = !(e != NULL && e[0] == '0');
    }
    if (rotx2_mode) {
        unsigned int n;
        void *rot = fast1541_rotation_state(dptr->diskunit->mynumber, &n);
        static drive_t dsave;
        static unsigned char rsave[512];

        if (n <= sizeof(rsave)) {
            memcpy(&dsave, dptr, sizeof(dsave));
            memcpy(rsave, rot, n);
            if (rotx2_mode == 2) {
                __real_rotation_rotate_disk(dptr);
            }
            memcpy(dptr, &dsave, sizeof(dsave));
            memcpy(rot, rsave, n);
        }
    }
    __real_rotation_rotate_disk(dptr);
}
