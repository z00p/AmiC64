/* AmiC64's status bar (15 Dec 2026): in place of VICE's headless arch/headless/uistatusbar.c, whose
 * functions do nothing. VICE's drive and tape code report here what a status bar would show; AmiC64
 * has no status bar, but it lights the drive light (Sys_SetLight, src/amiga/amiga_sys.c) from:
 *   ui_display_drive_led         drive 8's LED, every frame (drive_vsync_hook); only with the true
 *                                1541 (the virtual drive has no LED)
 *   ui_display_tape_motor_status the datasette motor, while a tape is attached (ui_set_tape_status)
 *   ui_display_drive_track       drive 8's track, drawn beside its light while lit (16 Dec 2026)
 * Everything else stays a no-op, as in the headless file.
 *
 * GPL-2.0-or-later, as VICE. */

#include "vice.h"

#include <stdbool.h>
#include <stdint.h>

#include "uiapi.h"

#include <proto/dos.h>

#include "amiga_sys.h"

void ui_display_event_time(unsigned int current, unsigned int total) { (void)current; (void)total; }
void ui_display_playback(int playback_status, char *version) { (void)playback_status; (void)version; }
void ui_display_recording(int recording_status) { (void)recording_status; }
void ui_display_statustext(const char *text, bool fadeout) { (void)text; (void)fadeout; }
void ui_display_volume(int vol) { (void)vol; }
void ui_display_joyport(uint16_t *joyport) { (void)joyport; }
void ui_display_tape_control_status(int port, int control) { (void)port; (void)control; }
void ui_display_tape_counter(int port, int counter) { (void)port; (void)counter; }
/* The tape light shows the datasette motor only while a tape is attached (16 Dec 2026): many games
   switch the C64's motor line with no tape in (Bounder, Maniac Mansion), and a lit light costs a copy
   of its rows every frame (osd_compose). */
static int tape_in, tape_motor;

void ui_set_tape_status(int port, int tape_status)
{
    if (port != 0) return;
    tape_in = tape_status != 0;
    Sys_SetLight(SYS_LIGHT_TAPE, tape_in && tape_motor);
}
void ui_display_tape_current_image(int port, const char *image) { (void)port; (void)image; }
void ui_display_drive_track(unsigned int drive_number, unsigned int drive_base,
                            unsigned int half_track_number, unsigned int drive_side)
{
    (void)drive_base; (void)drive_side;
    if (drive_number == 0) Sys_SetTrack((int)half_track_number);   /* shown beside the lit drive light */
}
void ui_display_drive_current_image(unsigned int unit_number, unsigned int drive_number, const char *image)
{
    (void)unit_number; (void)drive_number; (void)image;
}
void ui_display_reset(int device, int mode) { (void)device; (void)mode; }

/* led_pwm1: the LED's brightness this frame, 0-1000 (VICE averages the time it was on); led_pwm2:
 * a second LED (dual drives). Lit when either was on at all this frame. */
void ui_display_drive_led(unsigned int drive_number, unsigned int drive_base,
                          unsigned int led_pwm1, unsigned int led_pwm2)
{
    (void)drive_base;
    if (drive_number == 0) Sys_SetLight(SYS_LIGHT_DISK, led_pwm1 > 0 || led_pwm2 > 0);
}

/* the drives VICE emulates closely enough to have an LED; one going out of that list (back to the
 * virtual drive) puts its light out */
void ui_enable_drive_status(ui_drive_enable_t state, int *drive_led_color)
{
    (void)drive_led_color;
    if (!(state & 1)) Sys_SetLight(SYS_LIGHT_DISK, 0);
}

void ui_display_tape_motor_status(int port, int motor)
{
    if (port != 0) return;
    tape_motor = motor != 0;
    Sys_SetLight(SYS_LIGHT_TAPE, tape_in && tape_motor);
}
