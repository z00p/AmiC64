/* AmiC64: VICE's autostart looked at once a raster line instead of after every C64 instruction.
 * GPL-2.0-or-later, as VICE.
 *
 * While a program autostarts, VICE calls autostart_advance() after every instruction the C64 runs
 * (maincpu.c, the attention flag), until READY. shows. Each call reads screen memory and the cursor
 * position; through a KERNAL load from the True 1541 that was about a fifth of all the work.
 * Wrapped at link time (-Wl,--wrap=autostart_advance), VICE unchanged: the real function runs at most
 * once every 63 cycles (one PAL raster line). The C64 and the drive are emulated exactly as before;
 * the only difference is that RUN is typed up to 62 cycles later than it would have been. */

#include "vice.h"

#include "maincpu.h"
#include "types.h"

void __real_autostart_advance(void);
void __wrap_autostart_advance(void)
{
    static CLOCK last;

    if (maincpu_clk >= last && maincpu_clk - last < 63) {
        return;
    }
    last = maincpu_clk;
    __real_autostart_advance();
}
