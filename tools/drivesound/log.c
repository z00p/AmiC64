/* log.c: x64-resid2x-rec with AMIC64_DRVLOG=file notes each motor switch and head step of drive 8, for render.c:
 * "drive clock, C64 clock, m 1|0" or "..., h half-track direction". Linked with --wrap. */
#include "vice.h"
#include <stdio.h>
#include <stdlib.h>
#include "drive.h"
#include "drive-sound.h"
#include "maincpu.h"
#include "types.h"

void __real_drive_sound_update(int i, int unit);
void __real_drive_sound_head(int track, int dir, int unit);

static FILE *out(void)
{
    static FILE *f;
    static int tried;

    if (!tried) {
        const char *n = getenv("AMIC64_DRVLOG");

        tried = 1;
        if (n != NULL && (f = fopen(n, "w")) != NULL) {
            setvbuf(f, NULL, _IOLBF, 0);
        }
    }
    return f;
}

void __wrap_drive_sound_update(int i, int unit)
{
    if (unit == 0 && out()) {
        fprintf(out(), "%llu %llu m %d 0\n", (unsigned long long)diskunit_clk[0], (unsigned long long)maincpu_clk, i == DRIVE_SOUND_MOTOR_ON);
    }
    __real_drive_sound_update(i, unit);
}

void __wrap_drive_sound_head(int track, int dir, int unit)
{
    if (unit == 0 && out()) {
        fprintf(out(), "%llu %llu h %d %d\n", (unsigned long long)diskunit_clk[0], (unsigned long long)maincpu_clk, track, dir);
    }
    __real_drive_sound_head(track, dir, unit);
}
