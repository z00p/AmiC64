/* drive_state_test.c - test only (PC, x64-drvtest): the True 1541's disk file around save states.
 * DST_SCRIPT = steps "frame:what[:argument]" with ; between; run it with drive_state_test.sh.
 *   type:TEXT  typed at the C64's prompt (_ = Return, ' = a quote)     save:FILE   a state, as AmiC64 saves one
 *   load:FILE  the state, no rejoin (AmiC64 1.2.1)                     load1:FILE  and amic64_drive_rejoin(1)
 *   load0:FILE and amic64_drive_rejoin(0)                              back        amic64_drive_writeback(), as the menu
 *   wait       Drive 8 Automatic: the virtual drive answers and the true 1541 waits (amic64_autodrive.c)
 *   loadw:FILE the state and amic64_drive_rejoin(1), then waiting again, as a state saved while waiting is loaded
 *   swap:FILE  another disk in drive 8 (the game goes on)
 *   cart:FILE  in, with a 512K REU             eject:N     cartridge_detach_image(N): what's left
 *   copy:FILE  the disk image as it is on the PC's disk now            quit */
#include "vice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "archdep.h"
#include "attach.h"
#include "c64cartsystem.h"
#include "cartridge.h"
#include "drive.h"
#include "interrupt.h"
#include "kbdbuf.h"
#include "machine.h"
#include "resources.h"

#include "amic64_drive.h"
#include "amic64_autodrive.h"

struct video_canvas_s;
void amic64_fastboot_cancel(void);
void __real_kvice_frame_canvas(struct video_canvas_s *c);

static char steps[2048], *next;
static long frame;
static char what[16], arg[256];

static void copy_image(const char *to)
{
    const char *from = getenv("DST_IMAGE");
    FILE *a = fopen(from, "rb"), *b = fopen(to, "wb");
    int c;
    while (a != NULL && b != NULL && (c = getc(a)) != EOF) putc(c, b);
    if (a) fclose(a);
    if (b) fclose(b);
}

static void trap(uint16_t addr, void *data)
{
    (void)addr; (void)data;
    if (!strcmp(what, "save")) {
        int r = machine_write_snapshot(arg, 0, 1, 0);
        printf("dst: frame %ld save %s: %d, joined %d%s\n", frame, arg, r, amic64_drive_joined(),
               diskunit_context[0]->drives[0]->read_write_mode ? "" : ", writing");
    } else if (!strncmp(what, "load", 4)) {
        int r, j = -1;
        if (what[4] == 'w') amic64_drive_writeback();   /* as amic64_ui.c does first */
        r = machine_read_snapshot(arg, 0);
        if (what[4]) j = amic64_drive_rejoin(what[4] == '1' || what[4] == 'w');
        amic64_fastboot_cancel();
        resources_set_int("TrapDevice8", 0);
        if (what[4] == 'w') amic64_autodrive_wait();
        printf("dst: frame %ld %s %s: %d, rejoin %d, joined %d, waiting %d\n", frame, what, arg, r, j, amic64_drive_joined(),
               amic64_autodrive_waiting());
    } else if (!strcmp(what, "wait")) {
        amic64_autodrive_wait();
        printf("dst: frame %ld wait: %d\n", frame, amic64_autodrive_waiting());
    } else if (!strcmp(what, "swap")) {
        printf("dst: frame %ld swap: %d, waiting %d\n", frame, file_system_attach_disk(8, 0, arg), amic64_autodrive_waiting());
    }
}

void __wrap_kvice_frame_canvas(struct video_canvas_s *c)
{
    static int started;
    char *p;
    __real_kvice_frame_canvas(c);
    if (!started) {
        started = 1;
        if (getenv("DST_SCRIPT")) snprintf(steps, sizeof steps, "%s", getenv("DST_SCRIPT"));
        next = steps;
        setvbuf(stdout, NULL, _IOLBF, 0);
    }
    frame++;
    if (next == NULL || !*next || atol(next) > frame) return;
    p = strchr(next, ':') + 1;
    next = strchr(p, ';');
    if (next != NULL) *next++ = 0;
    arg[0] = 0;
    { char *q = strchr(p, ':'); if (q) { *q = 0; snprintf(arg, sizeof arg, "%s", q + 1); } }
    snprintf(what, sizeof what, "%s", p);
    if (!strcmp(what, "type")) {
        for (p = arg; *p; p++) *p = *p == '_' ? '\r' : *p == '\'' ? '"' : *p >= 'a' && *p <= 'z' ? *p - 32 : *p;   /* PETSCII */
        kbdbuf_feed(arg);
    } else if (!strcmp(what, "back")) {
        printf("dst: frame %ld writeback: %d\n", frame, amic64_drive_writeback());
        fflush(NULL);
    } else if (!strcmp(what, "copy")) {
        fflush(NULL);
        copy_image(arg);
    } else if (!strcmp(what, "cart")) {      /* a cartridge in, with the RAM expansion on */
        int r;
        resources_set_int("REUsize", 512);
        resources_set_int("REU", 1);
        r = cartridge_attach_image(CARTRIDGE_CRT, arg);
        printf("dst: frame %ld cart: %d\n", frame, r);
    } else if (!strcmp(what, "eject")) {     /* cartridge_detach_image(argument) */
        int reu = -1;
        cartridge_detach_image(atoi(arg));
        resources_get_int("REU", &reu);
        printf("dst: frame %ld eject %s: slot %d, REU %d\n", frame, arg, cart_getid_slotmain(), reu);
    } else if (!strcmp(what, "quit")) {
        printf("dst: frame %ld quit\n", frame);
        archdep_vice_exit(0);
    } else interrupt_maincpu_trigger_trap(trap, NULL);
}
