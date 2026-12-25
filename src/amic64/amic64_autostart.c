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

#include <stdlib.h>

void __real_autostart_advance(void);
void amic64_fastboot_arm(void);
int amic64_fastboot_step(void);
void __wrap_autostart_advance(void)
{
    static CLOCK last;
#ifndef AMIC64_APP
    static int fb_checked;                   /* the PC test build: AMIC64_FASTBOOT=1 arms the fast first load */

    if (!fb_checked) {
        fb_checked = 1;
        if (getenv("AMIC64_FASTBOOT") != NULL && atoi(getenv("AMIC64_FASTBOOT")) > 0) {
            amic64_fastboot_arm();
        }
    }
#endif
    if (amic64_fastboot_step()) {            /* fast first load: every instruction until the handover */
        return;
    }

    if (maincpu_clk >= last && maincpu_clk - last < 63) {
        return;
    }
    last = maincpu_clk;
    __real_autostart_advance();
}

/* Fast first load with the True 1541 (17 Dec 2026, AmiC64 1.2). The KERNAL load of a game's first file
 * through the true drive runs at the real 1541's speed (Maniac Mansion: 1-2 C64 minutes of LOADING).
 * amic64_fastboot_arm(), just before the autostart, leaves the true 1541 running (it starts up with the
 * C64, as a real one does) but lets the virtual drive's traps answer the C64's KERNAL for drive 8, so
 * the first file comes in at once while the real drive sits idle: with traps nothing goes over the bus.
 * The moment VICE's autostart ends (the last byte is in, or the loaded program took over before the
 * load returned, as Times of Lore's does), the traps go off and the waiting 1541 answers from the next
 * instruction on, with the virtual drive's last track, sector and buffer copied into it (as VICE's own
 * autostart did before 3.x). Switching the true drive itself on or off mid-load hangs the KERNAL (it
 * resets the 1541); here it never changes. VICE is unchanged: serial_trap_truedrive_set() is its own
 * switch between the two for a unit. */

#include "autostart.h"
#include "drive.h"
#include "log.h"
#include "resources.h"
#include "serial.h"
#include "vdrive.h"
#include "vdrive-bam.h"

static int fastboot_pending;

static void fastboot_finish(const char *why)
{
    uint8_t id[2], *buffer = NULL;
    unsigned int track = 0, sector = 0;

    fastboot_pending = 0;
    if (vdrive_bam_get_disk_id(8, 0, id) == 0) {
        vdrive_get_last_read(&track, &sector, &buffer);
    }
    resources_set_int("TrapDevice8", 0);
    serial_trap_truedrive_set(8, 1);
    if (buffer != NULL) {
        drive_set_disk_memory(id, track, sector, diskunit_context[0]);
        drive_set_last_read(track, sector, buffer, diskunit_context[0]);
    }
    log_message(LOG_DEFAULT, "AmiC64: fast first load: the true 1541 takes over (%s, last read %u/%u)", why, track, sector);
}

/* before the autostart of a disk, with the true drive on */
void amic64_fastboot_arm(void)
{
    resources_set_int("TrapDevice8", 1);
    serial_trap_truedrive_set(8, 0);
    fastboot_pending = 1;
}

/* from the autostart's every-instruction hook: 1 while armed (no throttle then); hands over as it ends */
int amic64_fastboot_step(void)
{
    if (!fastboot_pending) {
        return 0;
    }
    __real_autostart_advance();
    if (!autostart_in_progress()) {
        fastboot_finish("autostart over");
    }
    return 1;
}

/* another Power ON, another drive type or a state load while armed: no hand-over then, only the traps back as
 * the drive type wants them (24 Dec 2026: it stayed armed, and its end turned drive 8 off under a virtual
 * drive, or wrote over the drive memory a state had just put back) */
void amic64_fastboot_cancel(void)
{
    int tde = 0;

    if (!fastboot_pending) {
        return;
    }
    fastboot_pending = 0;
    resources_get_int("Drive8TrueEmulation", &tde);
    resources_set_int("TrapDevice8", !tde);
    serial_trap_truedrive_set(8, tde ? 1 : 0);
    log_message(LOG_DEFAULT, "AmiC64: fast first load: called off");
}

/* once a frame: an autostart that ended where the hook can't see it (Reset, other media) */
void amic64_fastboot_poll(void)
{
    if (fastboot_pending && !autostart_in_progress()) {
        fastboot_finish("frame check");
    }
}

#ifndef AMIC64_APP
/* the PC test build has no AmiC64 frame hook: VICE's own end of frame (-Wl,--wrap=vsync_do_vsync) */
struct video_canvas_s;
void __real_vsync_do_vsync(struct video_canvas_s *c);
void mouse_move(float dx, float dy);
void paddles_button_left(int pressed);
void mouse_1351_button_left(int pressed);
void mouse_1351_button_right(int pressed);
void __wrap_vsync_do_vsync(struct video_canvas_s *c)
{
    static long frame;
    static int ptest = -1, mtest = -1;

    if (ptest < 0) {                         /* AMIC64_PADDLETEST=1: mouse moves for the paddle test */
        ptest = getenv("AMIC64_PADDLETEST") != NULL;
        const char *e = getenv("AMIC64_MOUSETEST");  /* =1, or the frame to start at (default 300) */
        mtest = e ? (atoi(e) > 1 ? atoi(e) : 300) : 0;
    }
    frame++;
    if (ptest) {                             /* Arkanoid: fire past the title, P, fire; then right, left, right */
        if (frame >= 3800 && frame < 4000) mouse_move(3.0f, 0.0f);
        else if (frame >= 4000 && frame < 4400) mouse_move(-3.0f, 0.0f);
        else if (frame >= 4400 && frame < 4700) mouse_move(3.0f, 0.0f);
        if (frame == 2950 || frame == 3300 || frame == 3600) paddles_button_left(1);
        if (frame == 2960 || frame == 3310 || frame == 3610) paddles_button_left(0);
    }
    if (mtest) {                             /* AMIC64_MOUSETEST=1 (with -mouse -controlport1device 3): a 1351 */
        long t = frame - mtest + 300;        /* the steps below are for a start at frame 300 */
        if (t >= 300 && t < 340) mouse_move(2.0f, 0.0f);       /* right */
        else if (t >= 400 && t < 440) mouse_move(0.0f, 2.0f);  /* down (screen moves, as from Intuition) */
        if (t == 500) mouse_1351_button_left(1);
        if (t == 540) mouse_1351_button_left(0);
        if (t == 600) mouse_1351_button_right(1);
        if (t == 640) mouse_1351_button_right(0);
    }
    amic64_fastboot_poll();
    __real_vsync_do_vsync(c);
}
#endif
