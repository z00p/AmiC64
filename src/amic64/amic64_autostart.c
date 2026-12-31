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

#include <stdio.h>
#include <stdlib.h>

static int fastboot_auto;                    /* Automatic: the true 1541 goes on waiting after the first file */
void __real_autostart_advance(void);
void amic64_fastboot_arm(void);
void amic64_autodrive_wait(void);
void amic64_autodrive_release(void);
int amic64_fastboot_step(void);
void __wrap_autostart_advance(void)
{
    static CLOCK last;
#ifndef AMIC64_APP
    static int fb_checked;                   /* the PC test build: AMIC64_FASTBOOT=1 arms the fast first load */

    if (!fb_checked) {
        fb_checked = 1;
        if (getenv("AMIC64_FASTBOOT") != NULL && atoi(getenv("AMIC64_FASTBOOT")) > 0) {
            if (atoi(getenv("AMIC64_FASTBOOT")) == 2) amic64_autodrive_wait();   /* =2: Automatic (amic64_autodrive.c) */
            else amic64_fastboot_arm();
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

#include "attach.h"
#include "autostart.h"
#include "drive.h"
#include "log.h"
#include "resources.h"
#include "rotation.h"
#include "serial.h"
#include "vdrive.h"
#include "via.h"
#include "vdrive-bam.h"
#include "amic64_drive.h"

static int fastboot_pending;

/* drive_set_last_read() puts the head on its track, but the 1541's port still says what the DOS left there: the
 * stepper's coils for another track (the next write moves the head off to where they pull it) and another zone's
 * speed. A drive that had read that track itself has both right. Edge of Disgrace gives the drive read jobs in
 * its first command, and they looked for track 18 on 19 for ever (30 Dec 2026). */
static void head_settled(diskunit_context_t *u)
{
    via_context_t *v = u->via2;
    int ht = u->drives[0]->current_half_track, t = ht / 2;
    int zone = t < 18 ? 3 : t < 25 ? 2 : t < 31 ? 1 : 0;
    uint8_t bits = (uint8_t)(((ht - 2) & 3) | (zone << 5));

    rotation_rotate_disk(u->drives[0]);
    v->via[VIA_PRB] = (v->via[VIA_PRB] & ~0x63) | bits;
    v->oldpb = (v->oldpb & ~0x63) | bits;
    rotation_speed_zone_set((unsigned int)zone, 0);
}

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
        head_settled(diskunit_context[0]);
    }
    log_message(LOG_DEFAULT, "AmiC64: fast first load: the true 1541 takes over (%s, last read %u/%u)", why, track, sector);
}

int amic64_autodrive_waiting(void)
{
    return fastboot_pending && fastboot_auto;
}

void amic64_autodrive_handover(void)
{
    fastboot_finish("the game's own drive code");
}

void amic64_autodrive_wait(void)
{
    if (!amic64_autodrive_waiting()) {       /* the true 1541 may have written to the disk (Reset, or a state from before
                                                it took over): the virtual drive's block map is an old one */
        vdrive_t *v = file_system_get_vdrive(8);
        amic64_drive_writeback();
        if (v != NULL && v->image != NULL) {
            int i;
            for (i = 0; i < VDRIVE_BAM_MAX_STATES; i++) v->bam_state[i] = -1;   /* not read yet */
            vdrive_bam_read_bam(v);
        }
    }
    resources_set_int("TrapDevice8", 1);
    serial_trap_truedrive_set(8, 0);
    fastboot_pending = 1;
    fastboot_auto = 1;
}

/* before the autostart of a disk, with the true drive on */
void amic64_fastboot_arm(void)
{
    resources_set_int("TrapDevice8", 1);
    serial_trap_truedrive_set(8, 0);
    fastboot_pending = 1;
    fastboot_auto = 0;
}

/* from the autostart's every-instruction hook: 1 while armed (no throttle then); hands over as it ends */
int amic64_fastboot_step(void)
{
    if (!fastboot_pending) {
        return 0;
    }
    __real_autostart_advance();
    if (!autostart_in_progress()) {
        if (!fastboot_auto) {
            fastboot_finish("autostart over");
        } else {                             /* VICE's autostart put the traps back as the true drive wants them */
            amic64_autodrive_wait();
        }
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
    amic64_autodrive_release();
    resources_get_int("Drive8TrueEmulation", &tde);
    resources_set_int("TrapDevice8", !tde);
    serial_trap_truedrive_set(8, tde ? 1 : 0);
    log_message(LOG_DEFAULT, "AmiC64: fast first load: called off");
}

/* once a frame: an autostart that ended where the hook can't see it (Reset, other media) */
void amic64_fastboot_poll(void)
{
    int traps = 1;

    if (!fastboot_pending || autostart_in_progress()) {
        return;
    }
    if (!fastboot_auto) {
        fastboot_finish("frame check");
    } else if (resources_get_int("TrapDevice8", &traps) == 0 && !traps) {
        amic64_autodrive_wait();             /* that autostart's end turned them off */
    }
}

#ifndef AMIC64_APP
/* the PC test build has no AmiC64 frame hook: VICE's own end of frame (-Wl,--wrap=vsync_do_vsync) */
#include "joystick.h"
#include "kbdbuf.h"
#include "keyboard.h"
#include "mem.h"
struct video_canvas_s;
void __real_vsync_do_vsync(struct video_canvas_s *c);
void mouse_move(float dx, float dy);
void paddles_button_left(int pressed);
void mouse_1351_button_left(int pressed);
void mouse_1351_button_right(int pressed);
#ifdef AMIC64_CARTSAVE
#include "machine.h"
#include "interrupt.h"
#include "archdep_exit.h"
static void state_job(uint16_t addr, void *data)
{
    const char *j = data;
    if (j[0] == 'q') archdep_vice_exit(0);   /* a state loaded winds the clock -limitcycles counts back */
    int r = j[0] == 'w' ? machine_write_snapshot(j + 2, 0, 1, 0) : machine_read_snapshot((char *)j + 2, 0);
    (void)addr;
    fprintf(stderr, "state test: %s: %d\n", j, r);
}
#endif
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
    {   /* AMIC64_FIRE=<frame>: from there on, fire in both ports for 10 frames every 150, and a space or
           return 75 frames after each: past the title and into the next load */
        static long fire = -1;
        if (fire < 0) fire = getenv("AMIC64_FIRE") != NULL ? atol(getenv("AMIC64_FIRE")) : 0;
        if (fire && frame >= fire) {
            long t = (frame - fire) % 150;
            if (t == 0 || t == 10) {
                joystick_set_value_absolute(1, t == 0 ? 16 : 0);
                joystick_set_value_absolute(0, t == 0 ? 16 : 0);
            }
            if (t == 75) kbdbuf_feed(((frame - fire) / 150) & 1 ? "\r" : " ");
        }
    }
    {   /* AMIC64_DUMP=<frame>:<file>: the C64's and the 1541's registers and RAM at that frame (which loop is it in?) */
        static const char *dump;
        static int tried;
        if (!tried) { tried = 1; dump = getenv("AMIC64_DUMP"); }
        if (dump != NULL && frame == atol(dump) && strchr(dump, ':') != NULL) {
            FILE *f = fopen(strchr(dump, ':') + 1, "wb");
            diskunit_context_t *u = diskunit_context[0];
            if (f != NULL) {
                fprintf(f, "C64 pc %04x a %02x x %02x y %02x sp %02x port %02x %02x dd00 %02x | 1541 pc %04x a %02x x %02x y %02x sp %02x waiting %d head %d\n",
                        maincpu_regs.pc, maincpu_regs.a, maincpu_regs.x, maincpu_regs.y, maincpu_regs.sp, mem_ram[0], mem_ram[1],
                        mem_bank_peek(0, 0xdd00, NULL), u->cpu->cpu_regs.pc, u->cpu->cpu_regs.a, u->cpu->cpu_regs.x, u->cpu->cpu_regs.y,
                        u->cpu->cpu_regs.sp, amic64_autodrive_waiting(), u->drives[0]->current_half_track);
                fwrite(mem_ram, 1, 65536, f); fwrite(u->drive_ram, 1, 2048, f);
                fclose(f);
            }
        }
    }
    {   /* AMIC64_FEED=<frame>:<key>,...: that key (A to Z, 0 to 9, space) held for 6 frames from there on */
        static const char matrix[] = "~~~~~~~~3WA4ZSE~5RD6CFTX7YG8BHUV9IJ0MKON~PL~~~~~~~~~~~~~1~~2 ~Q~";   /* rows of 8 */
        static const char *feed;
        static int tried, held = -1;
        static long until;
        if (!tried) { tried = 1; feed = getenv("AMIC64_FEED"); }
        if (held >= 0 && frame >= until) {
            keyboard_set_keyarr(held >> 3, held & 7, 0);
            held = -1;
        }
        if (feed != NULL && *feed && held < 0 && frame >= atol(feed)) {
            const char *k = strchr(feed, ':'), *at = k != NULL && k[1] && k[1] != '~' ? strchr(matrix, k[1]) : NULL;
            if (at != NULL) {
                held = at - matrix;
                until = frame + 6;
                keyboard_set_keyarr(held >> 3, held & 7, 1);
            }
            feed = strchr(feed, ',');
            if (feed != NULL) feed++;
        }
    }
    amic64_fastboot_poll();
#ifdef AMIC64_CARTSAVE
    {   /* AMIC64_STATE=<frame>:<w, r or q>:<file>[,...]: a save state written or read there, or quit (cartsave_test.sh) */
        static const char *st;
        static int tried;
        if (!tried) { tried = 1; st = getenv("AMIC64_STATE"); }
        if (st != NULL && *st && frame >= atol(st)) {
            static char job[300];
            const char *k = strchr(st, ':');
            if (k != NULL) {
                snprintf(job, sizeof job, "%.*s", (int)strcspn(k + 1, ","), k + 1);
                interrupt_maincpu_trigger_trap(state_job, job);
            }
            st = strchr(st, ',');
            if (st != NULL) st++;
        }
    }
    {
        extern void amic64_cartsave_poll(void);
        amic64_cartsave_poll();
    }
#endif
    __real_vsync_do_vsync(c);
}

/* AMIC64_FHASH=<file>: every frame's own hash, a line each (tools/phase2/autodrive_test.py) */
#include "video.h"
void __real_kvice_frame_checksum(const struct draw_buffer_s *db);
void __wrap_kvice_frame_checksum(const struct draw_buffer_s *db)
{
    static FILE *f;
    static int tried;
    if (!tried) {
        tried = 1;
        if (getenv("AMIC64_FHASH") != NULL) f = fopen(getenv("AMIC64_FHASH"), "w");
    }
    if (f != NULL && db != NULL && db->draw_buffer != NULL) {
        uint64_t h = 14695981039346656037ULL;
        unsigned int y, x;
        for (y = 0; y < db->draw_buffer_height; y++) {
            const uint8_t *p = db->draw_buffer + y * db->draw_buffer_pitch;
            for (x = 0; x < db->draw_buffer_width; x++) h = (h ^ p[x]) * 1099511628211ULL;
        }
        fprintf(f, "%016llx\n", (unsigned long long)h);
    }
    __real_kvice_frame_checksum(db);
}
#endif
