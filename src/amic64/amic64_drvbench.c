/* amic64_drvbench.c: what the 1541's CPU costs on the A1200, by the visit and by the cycle (AMIC64_DRVBENCH test
 * builds, 23 Dec 2026).
 *
 * The C64 brings the drive up to date at every $DD00 access: while the KERNAL waits for a byte that is ~1900
 * visits a frame of 4 or 11 cycles, one to three 6502 instructions each. drive_cpu_execute_all is wrapped at link
 * time; when the C64's clock passes frame AMIC64_DRVBENCH=n, the drive runs on by itself from wherever the game's
 * load has got to, in slices of 0, 4, 11, 63, 1000 and 19656 cycles, each lot timed as a whole with Emu68's ARM
 * counter (54 MHz). Then the log gets the figures and the program ends: the C64 is not run any further.
 *   ns a visit at length n = visit cost + n * cycle cost: the 0 and 19656 rows give the two.
 */
#include <stdio.h>
#include <stdlib.h>

#include "vice.h"
#include "drive.h"
#include "maincpu.h"
#include "archdep_exit.h"

void Sys_Log(const char *fmt, ...);
unsigned long emu68_cnt(void);      /* amic64_split.c */
void __real_drive_cpu_execute_all(CLOCK clk_value);

void __wrap_drive_cpu_execute_all(CLOCK clk_value)
{
    static long at = -1;

    if (at < 0) {
        const char *e = getenv("AMIC64_DRVBENCH");

        at = e != NULL ? atol(e) : 0;
    }
    __real_drive_cpu_execute_all(clk_value);
    if (at > 0 && clk_value > (CLOCK)at * 19656) {
        static const unsigned int len[6] = { 0, 4, 11, 63, 1000, 19656 };
        static const unsigned long num[6] = { 100000, 100000, 60000, 20000, 1500, 80 };
        int round, i;

        for (round = 0; round < 3; round++) {
            for (i = 0; i < 6; i++) {
                unsigned long n, t = emu68_cnt();

                for (n = num[i]; n != 0; n--) {
                    maincpu_clk += len[i];
                    __real_drive_cpu_execute_all(maincpu_clk);
                }
                t = emu68_cnt() - t;
                Sys_Log("drvbench %d: %5u cycles: %lu ns a visit, %lu us a frame of cycles\n", round, len[i],
                        (unsigned long)((unsigned long long)t * 1000 / 54 / num[i]),
                        len[i] ? (unsigned long)((unsigned long long)t * 19656 / 54 / num[i] / len[i]) : 0);
            }
        }
        archdep_vice_exit(0);   /* as AMIC64_FRAMES ends a run: screen and sound closed */
    }
}
