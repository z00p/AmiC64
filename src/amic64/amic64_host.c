/* AmiC64: the host side of VICE's C64 on AmigaOS. Replaces arch/headless video.c and vsyncarch.c,
 * and registers the sound device. The screen, Paula/AHI sound, joystick and pacing are Arnold's
 * Amiga layer (src/amiga, through amiga_sys.h); this file only connects VICE to it.
 *
 * Frame timing (as Arnold, emu-dev-docs chapters 04 and 12): AmiC64 paces the frames itself in
 * vsyncarch_postsync (Sys_WaitFrame), once per C64 frame. VICE does not sleep: the sound device says
 * it is the timing source and its write never blocks. Sound is collected per C64 frame and handed
 * to Paula as one block of AUD_SAMPLES, as Arnold does.
 * - 50 Hz display: one C64 frame per Amiga VBlank, Paula fed from the VBlank (period 160). The C64
 *   then runs at the Amiga's 49.92 Hz instead of 50.12 Hz (0.4% slow).
 * - any other display (NTSC, RTG): frames on the E-clock, Paula on its own interrupt, the period
 *   chosen so a block lasts one C64 frame.
 *
 * GPL-2.0-or-later, as VICE. */

#include "vice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "archdep.h"
#include "cmdline.h"
#include "keyboard.h"
#include "joystick.h"
#include "maincpu.h"
#include "joyport.h"
#include "mouse.h"
#include "mouse_paddle.h"
#include "mouse_1351.h"
#include "lib.h"
#include "log.h"
#include "machine.h"
#include "palette.h"
#include "resources.h"
#include "sound.h"
#include "videoarch.h"
#include "video.h"
#include "viewport.h"
#include "vsync.h"
#include "vsyncapi.h"

#include <proto/dos.h>

#include "amiga_sys.h"
#include "screenshot.h"
#include "amic64_ui.h"
#include "keymaplogic.h"

void amic64_trace(const char *what);
extern int amic64_disks_warn;                /* amic64_diskcache.c: a disk couldn't be written back */
#include "amic64_cartsave.h"

#define AUD_SAMPLES   444          /* samples per PAL C64 frame handed to Paula (Arnold's block; the most) */
#define AUD_PERIOD    160          /* PAL Paula period: 444 samples last one 50 Hz VBlank */
#define SOUND_RATE    22255        /* VICE's rate (amic64_main.c) */
static int aud_n = AUD_SAMPLES;              /* this model's samples a frame: PAL 444, NTSC 372 */
static unsigned long c64_frame_us = 19950;   /* PAL: 312 x 63 cycles at 985248 Hz; NTSC 263 x 65 at 1022727 */
#define C64_FRAME_US  ((int)c64_frame_us)
#define FIFO_N        4096         /* mono samples waiting for the next frame's block */

/* ---- display ---- */

static video_canvas_t *amic64_canvas = NULL;
static int disp_open = 0, disp_failed = 0;
int amic64_hold_display = 0;
static int disp_w = 0, disp_h = 0;           /* the visible C64 picture (Arnold's chunky size) */
static int org_x = -1, org_y = -1;           /* draw buffer coordinates of the picture's top left */
static int pal_n = 0;
static unsigned char pal_rgb[256][3];

/* ---- sound ---- */

static int16_t fifo[FIFO_N];
static int fifo_n = 0;
static int16_t last_sample = 0;
static int fade_in = 0;                      /* after a disk swap: samples left of the fade back in */
static int audio_open = 0;
static unsigned long aud_underruns = 0, aud_overflows = 0;
static unsigned char block[AUD_SAMPLES * 4];  /* 16-bit stereo, native order (Sys_AudioQueue) */

/* ---- input ---- */

static unsigned joy_prev = 0xffff, joy1_prev = 0xffff;
static unsigned key_joy = 0;                 /* Keyboard as joystick: the bits the keys hold down */
static int help_pressed = 0;
static int amiga_held[2];                    /* Left / Right Amiga down: with F1-F4 they are the save state keys */
static int state_req = 0;                    /* a save state key: the slot, + 0x100 to load (done in presync) */
static int disk_req = 0;                     /* Amiga + F5 / F6: -1 / +1, the disk swap (done in presync) */
static int ffwd_key = 0, ffwd_on = 0;        /* F9 held: fast-forward (VICE's warp) */
static long ffwd_f0;
/* Pacing restart a few frames after a start (Power ON, the menu, a state): the first frames after one are
   slow (sound and screen opening, VICE settling), and a restart then would leave the loop a whole VBlank
   behind for good, each frame waiting for the last picture's flip (+20 ms of lag). The warp's end already
   restarted it at a settled moment; these now do the same. */
#define PACE_SETTLE 5
static int pace_restart_in = 0;
static unsigned long ffwd_t0;
static int synth_shift = 0;                  /* cursor up/left, F2/F4/F6/F8: the C64's left shift held for them */
static int real_lshift = 0;

static unsigned long busy_t0 = 0, busy_sum = 0, busy_n = 0, busy_max = 0;   /* paced frames' work, us */
static long busy_max_f = 0;                  /* the frame the worst one was */
static unsigned long busy_over = 0;          /* frames whose work was over the 19.95 ms budget */
#define BUSY_LONG_US 40000                   /* a long frame: twice the budget, logged at quit */
#define BUSY_LONG_N 12
static long busy_long_f[BUSY_LONG_N];
static unsigned long busy_long_us[BUSY_LONG_N];
static int busy_long_n = 0;
/* AMIC64_SPLIT=1: the paced frames' work in three parts, logged at quit (two more clock reads a frame) */
static int split_on = -1;
static unsigned long split_t1, split_emu, split_snd, split_show, split_n;
static unsigned long split_t0, split_vice, split_in, split_mid, split_out;
extern unsigned long amic64_split_frames;
extern int amic64_flush_host;                /* amic64_split.c: the frame-end flush always runs */   /* amic64_split.c: VICE's frame by alarm */
void amic64_split_report(unsigned long frames, unsigned long vice_us);

static int rec_used = 0;                     /* a recording was made: save it at quit */

static void amic64_close(void)
{
    amic64_trace("close");
    if (rec_used) {                          /* first: the log is still open */
        const char *b = getenv("AMIC64_RECNAME");

        Sys_AudioRecSave(b != NULL && *b ? b : "PROGDIR:rec");
        rec_used = 0;
    }
    if (audio_open) {
        Sys_AudioClose();
        audio_open = 0;
    }
    amic64_trace("close: sound closed");
    if (disp_open) {
        Sys_CloseDisplay();
        disp_open = 0;
    }
    amic64_trace("close: display closed");
    if (busy_n) {
        int i;

        Sys_Log("speed: %lu paced frames, work avg %lu us, max %lu us (of %d)", busy_n, busy_sum / busy_n, busy_max, C64_FRAME_US);
        Sys_Log("speed: %lu frames over %d us, the worst at frame %ld", busy_over, C64_FRAME_US, busy_max_f);
        if (split_n) {
            Sys_Log("split: emulation %lu us, sound (SID) %lu us, display %lu us a frame (%lu frames)",
                    split_emu / split_n, split_snd / split_n, split_show / split_n, split_n);
            Sys_Log("split: of the emulation, VICE's frame %lu us, input (presync) %lu us, presync to sound %lu us",
                    split_vice / split_n, split_in / split_n, split_mid / split_n);
            Sys_Log("split: of the sound, the block out to Paula (amic64_audio_frame) %lu us", split_out / split_n);
            amic64_split_report(amic64_split_frames, split_vice / split_n);
        }
        for (i = 0; i < busy_long_n; i++) {
            Sys_Log("speed: long frame %ld: %lu us", busy_long_f[i], busy_long_us[i]);
        }
    }
    if (aud_underruns || aud_overflows) {
        Sys_Log("sound: %lu short blocks, %lu overflows", aud_underruns, aud_overflows);
    }
    {   /* the big menu's fonts freed while the log is open: one still open somewhere is logged (Arnold 86ce91a) */
        extern void Big_FreeFonts(void);
        Sys_MenuClose();
        Big_FreeFonts();
    }
    Sys_LogClose();
    amic64_trace("close: log closed");
}

/* the picture's origin and size in the draw buffer, as KVICE's amiga_compute_crop (full borders) */
static void amic64_geometry(video_canvas_t *c)
{
    viewport_t *vp = c->viewport;
    geometry_t *g = c->geometry;

    org_x = (int)vp->first_x + (int)g->extra_offscreen_border_left - (int)vp->x_offset;
    org_y = (int)vp->first_line - (int)vp->y_offset;
    disp_w = (int)c->draw_buffer->canvas_physical_width;
    disp_h = (int)c->draw_buffer->canvas_physical_height;
}

/* the screen and the sound, once VICE knows the picture size */
static long amic64_env(const char *name)
{
    const char *v = getenv(name);

    return v != NULL && *v ? atol(v) : -1;
}

static int amic64_open(video_canvas_t *c)
{
    int i, period, audint, timer;
    unsigned long fus, clk;

    if (disp_open || disp_failed) {
        return disp_open;
    }
    amic64_geometry(c);
    amic64_trace("open: display");
    if (disp_w <= 0 || disp_h <= 0) {
        return 0;
    }
    Sys_Log("display: C64 picture %dx%d at %d,%d of the draw buffer (pitch %u)",
            disp_w, disp_h, org_x, org_y, c->draw_buffer->draw_buffer_pitch);
    /* the C64's side borders matter (sprites and scrollers live there): the mode's full width
       (Arnold's WIDE, 362 lores columns on PAL) instead of the standard 320, which showed only the
       text area and lost its edges on a real display */
    Sys_WideScreen = 1;
    if (!Sys_OpenDisplay(disp_w, disp_h, 0)) {
        Sys_Log("display: could not open");
        disp_failed = 1;
        return 0;
    }
    disp_open = 1;
    for (i = 0; i < pal_n; i++) {
        Sys_SetPaletteEntry(i, pal_rgb[i][0], pal_rgb[i][1], pal_rgb[i][2]);
    }
    for (i = 0; i < disp_h; i++) {
        Sys_MarkLineDirty(i);
    }

    /* pacing and sound, as Arnold's open_emulation; the frame as the model has it (PAL or NTSC) */
    {
        long cpf = machine_get_cycles_per_frame(), cps = machine_get_cycles_per_second();
        if (cpf > 0 && cps > 0) {
            c64_frame_us = (unsigned long)((unsigned long long)cpf * 1000000ULL / (unsigned long long)cps);
        }
        aud_n = (int)(((unsigned long long)SOUND_RATE * c64_frame_us + 500000ULL) / 1000000ULL) & ~1;
        if (aud_n > AUD_SAMPLES) {
            aud_n = AUD_SAMPLES;
        }
    }
    clk = Sys_ChipClock();
    if (Sys_Display50Hz() && aud_n == AUD_SAMPLES) {
        period = AUD_PERIOD;
        audint = 0;
        timer = 0;
        fus = 20000;
    } else {
        period = (int)(((unsigned long long)C64_FRAME_US * clk + (unsigned long long)aud_n * 500000ULL)
                       / ((unsigned long long)aud_n * 1000000ULL));
        if (period < 124) {
            period = 124;
        }
        audint = 1;
        timer = 1;
        fus = (unsigned long)((unsigned long long)aud_n * period * 1000000ULL / clk);
    }
    {
        /* the Sound menu's choices are set by amic64_ui.c (Sys_AudioTone, Sys_Audio14, AHI); the test
           switches AMIC64_TONE (0 bright, 1 soft, 2 warm) and AMIC64_PAULA14 still win */
        long t = amic64_env("AMIC64_TONE");
        long b14 = amic64_env("AMIC64_PAULA14");

        if (t >= 0 && t <= 2) {
            Sys_AudioTone = (int)t;
        }
        if (b14 >= 0) {
            Sys_Audio14 = b14 != 0;
        }
    }
    Sys_AudioMono = 1;                       /* VICE's sound is mono (amiga_audio.c: one side, copied) */
    Sys_SetPacing(timer, fus);
    /* RTG with Paula: frames on the E-clock, not tied to the HDMI refresh (Arnold's rule: Paula sets the rate) */
    Sys_PaceLock = 0;
    Sys_AudioLock(0);
    Sys_Log("pacing: %s, frame %lu us, Paula period %d, %d samples", timer ? "E-clock" : "one C64 frame per VBlank", fus, period, aud_n);
    amic64_trace("open: sound");
    if (!amic64_menu.sound) {
        Sys_Log("sound: off");
    } else if (Sys_AudioOpen(period, aud_n, audint)) {
        audio_open = 1;
    } else {
        Sys_Log("sound: could not open");
    }
    return 1;
}

int video_arch_get_active_chip(void)
{
    return VIDEO_CHIP_VICII;
}

void video_arch_canvas_init(struct video_canvas_s *canvas)
{
}

int video_arch_cmdline_options_init(void)
{
    return 0;
}

int video_arch_resources_init(void)
{
    return 0;
}

void video_arch_resources_shutdown(void)
{
}

char video_canvas_can_resize(video_canvas_t *canvas)
{
    return 1;
}

video_canvas_t *video_canvas_create(video_canvas_t *canvas, unsigned int *width, unsigned int *height, int mapped)
{
    canvas->created = 1;
    amic64_canvas = canvas;
    amic64_trace("video canvas created");
    return canvas;
}

void video_canvas_destroy(struct video_canvas_s *canvas)
{
    if (amic64_canvas == canvas) {
        amic64_canvas = NULL;
    }
}

/* VICE's changed area of this frame: draw buffer (xs, ys), picture (xi, yi). Arnold's display converts
   only the lines marked dirty, at the frame end. */
void video_canvas_refresh(struct video_canvas_s *canvas, unsigned int xs, unsigned int ys,
                          unsigned int xi, unsigned int yi, unsigned int w, unsigned int h)
{
    unsigned int y;

    amic64_canvas = canvas;
    if (!disp_open) {
        return;
    }
    for (y = 0; y < h; y++) {
        Sys_MarkLineDirty((int)(yi + y));
    }
}

void video_canvas_resize(struct video_canvas_s *canvas, char resize_canvas)
{
    amic64_canvas = canvas;
    if (disp_open) {
        int ow = disp_w, oh = disp_h, ox = org_x, oy = org_y, i;

        amic64_geometry(canvas);
        if (disp_w != ow || disp_h != oh || org_x != ox || org_y != oy) {
            /* a new size (another border mode or video standard): the screen again */
            Sys_Log("display: new picture size %dx%d", disp_w, disp_h);
            if (audio_open) {
                Sys_AudioClose();
                audio_open = 0;
            }
            Sys_CloseDisplay();
            disp_open = 0;
            amic64_open(canvas);
        } else {
            for (i = 0; i < disp_h; i++) {
                Sys_MarkLineDirty(i);
            }
        }
    }
}

/* Display > Palette (1.2): published 16-colour tables put over VICE's first 16 entries, as KVICE does */
static const unsigned long pal_tables[3][16] = {
    {   /* Colodore (Philip "pepto" Timmermann, 2017) */
        0x000000, 0xFFFFFF, 0x813338, 0x75CEC8, 0x8E3C97, 0x56AC4D, 0x2E2C9B, 0xEDF171,
        0x8E5029, 0x553800, 0xC46C71, 0x4A4A4A, 0x7B7B7B, 0xA9FF9F, 0x706DEB, 0xB2B2B2 },
    {   /* Pepto, PAL (2001) */
        0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
        0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595 },
    {   /* Frodo: its own from before Pepto's ("traditional Frodo colors", Display.cpp, Christian Bauer; 1.4, a user's wish) */
        0x000000, 0xFFFFFF, 0x990000, 0x00FFCC, 0xCC00CC, 0x44CC44, 0x110099, 0xFFDD00,
        0xAA5500, 0x663300, 0xFF6666, 0x404040, 0x808080, 0x66FF66, 0x7777FF, 0xC0C0C0 }
};
static struct palette_s *pal_vice;           /* VICE's palette, as it last gave it */
static int pal_applied = -1;

int video_canvas_set_palette(struct video_canvas_s *canvas, struct palette_s *palette)
{
    unsigned int i;
    int p = amic64_menu.palette > 0 && amic64_menu.palette <= 3 ? amic64_menu.palette : 0;

    canvas->palette = palette;
    pal_vice = palette;
    pal_applied = p;
    if (palette == NULL) {
        return 0;
    }
    /* Arnold keeps colour 0 for the screen's surround; VICE's C64 pens are 0-15, colour 0 black,
       which is also the surround on a C64 monitor's edge */
    pal_n = (int)(palette->num_entries < 128 ? palette->num_entries : 128);   /* below SYS_OSD_PEN */
    for (i = 0; i < (unsigned int)pal_n; i++) {
        pal_rgb[i][0] = palette->entries[i].red;
        pal_rgb[i][1] = palette->entries[i].green;
        pal_rgb[i][2] = palette->entries[i].blue;
        if (p > 0 && i < 16) {
            pal_rgb[i][0] = (uint8_t)(pal_tables[p - 1][i] >> 16);
            pal_rgb[i][1] = (uint8_t)(pal_tables[p - 1][i] >> 8);
            pal_rgb[i][2] = (uint8_t)pal_tables[p - 1][i];
        }
        if (disp_open) {
            Sys_SetPaletteEntry((int)i, pal_rgb[i][0], pal_rgb[i][1], pal_rgb[i][2]);
        }
    }
    return 0;
}

int video_init(void)
{
    static int registered = 0;

    amic64_trace("video_init");
    if (!registered) {
        atexit(amic64_close);                /* the log was opened by main (amic64_main.c) */
        registered = 1;
    }
    return 0;
}

void video_shutdown(void)
{
}

/* ---- keyboard: Amiga rawkeys to the C64 matrix, by position (row, col as VICE's keymaps) ---- */

#define K(r, c) (((r) << 4) | (c) | 0x100)
#define KS(r, c) (K(r, c) | 0x200)              /* with the C64's left shift */
static const unsigned short rawmap[0x68] = {
    /* 00 ` 1-0 - = \ */
    K(7,1), K(7,0), K(7,3), K(1,0), K(1,3), K(2,0), K(2,3), K(3,0), K(3,3), K(4,0), K(4,3), K(5,0), K(5,3), K(6,0), 0, 0,
    /* 10 Q-P [ ] */
    K(7,6), K(1,1), K(1,6), K(2,1), K(2,6), K(3,1), K(3,6), K(4,1), K(4,6), K(5,1), K(5,6), K(6,1), 0, 0, 0, 0,
    /* 20 A-L ; ' # */
    K(1,2), K(1,5), K(2,2), K(2,5), K(3,2), K(3,5), K(4,2), K(4,5), K(5,2), K(5,5), K(6,2), K(6,5), 0, 0, 0, 0,
    /* 30 <> Z-M , . / */
    K(6,6), K(1,4), K(2,7), K(2,4), K(3,7), K(3,4), K(4,7), K(4,4), K(5,7), K(5,4), K(6,7), 0, 0, 0, 0, 0,
    /* 40 space, backspace=DEL, tab=CTRL, enter, return, esc=RUN/STOP, del=CLR/HOME */
    K(7,4), K(0,0), K(7,2), K(0,1), K(0,1), K(7,7), K(6,3), 0, 0, 0, 0, 0,
    /* 4c up down right left */
    KS(0,7), K(0,7), K(0,2), KS(0,2),
    /* 50 F1-F8, F9 (none), F10 (RESTORE, below) */
    K(0,4), KS(0,4), K(0,5), KS(0,5), K(0,6), KS(0,6), K(0,3), KS(0,3), 0, 0, 0, 0, 0, 0, 0, 0,
    /* 60 lshift rshift caps ctrl lalt ralt lamiga ramiga */
    K(1,7), K(6,4), 0, K(7,2), K(7,5), K(6,6), K(7,5), K(7,5)
};

static void amic64_lshift(void)
{
    keyboard_set_keyarr(1, 7, (real_lshift || synth_shift > 0) ? 1 : 0);
}

/* Keyboard as joystick (Controls menu): 1 cursors + Right Alt, 2 numeric pad 8 4 6 2 + 0, 3 cursors + Right Amiga.
   1 if the key was taken */
static int amic64_joykey(int raw, int down)
{
    int jk = amic64_menu.joykeys;
    unsigned bit = 0;

    if (jk == 1 || jk == 3) {
        bit = raw == 0x4c ? SYS_JOY_UP : raw == 0x4d ? SYS_JOY_DOWN : raw == 0x4f ? SYS_JOY_LEFT : raw == 0x4e ? SYS_JOY_RIGHT
            : raw == (jk == 1 ? 0x65 : 0x67) ? SYS_JOY_FIRE1 : 0;
    } else if (jk == 2) {
        bit = raw == 0x3e ? SYS_JOY_UP : raw == 0x1e ? SYS_JOY_DOWN : raw == 0x2d ? SYS_JOY_LEFT : raw == 0x2f ? SYS_JOY_RIGHT
            : raw == 0x0f ? SYS_JOY_FIRE1 : 0;
    }
    if (!bit) {
        return 0;
    }
    key_joy = down ? (key_joy | bit) : (key_joy & ~bit);
    return 1;
}

/* press or let go one C64 key (a rawmap / remap value: K or KS) */
static void c64_key(unsigned short m, int down)
{
    if (m & 0x200) {
        synth_shift += down ? 1 : -1;
        if (synth_shift < 0) {
            synth_shift = 0;
        }
        amic64_lshift();
    }
    if (m == K(1, 7)) {                      /* the C64's left shift itself */
        real_lshift = down;
        amic64_lshift();
        return;
    }
    keyboard_set_keyarr((m >> 4) & 7, m & 7, down);
}

/* ---- key map (Controls > Key map, remap= in the prefs; 15 Dec 2026): "RALT:SPACE,Q:JOYUP" ----
   An Amiga key in the map gives only its new key (C64 key or joystick); others are as rawmap has them. */
#define RM_JOY 0x1000                        /* + the joystick bit */
#define RM_RESTORE 0x2000
static unsigned short remap_tab[0x68];
static char remap_built[KM_STR] = "\1";
static const struct { const char *n; unsigned short t; } c64_names[] = {
    {"JOYUP", RM_JOY | 1}, {"JOYDOWN", RM_JOY | 2}, {"JOYLEFT", RM_JOY | 4}, {"JOYRIGHT", RM_JOY | 8}, {"FIRE", RM_JOY | 16},
    {"SPACE", K(7,4)}, {"RETURN", K(0,1)}, {"RUNSTOP", K(7,7)}, {"CBM", K(7,5)}, {"CTRL", K(7,2)}, {"LSHIFT", K(1,7)},
    {"RSHIFT", K(6,4)}, {"HOME", K(6,3)}, {"DEL", K(0,0)}, {"RESTORE", RM_RESTORE},
    {"UP", KS(0,7)}, {"DOWN", K(0,7)}, {"LEFT", KS(0,2)}, {"RIGHT", K(0,2)},
    {"A", K(1,2)}, {"B", K(3,4)}, {"C", K(2,4)}, {"D", K(2,2)}, {"E", K(1,6)}, {"F", K(2,5)}, {"G", K(3,2)}, {"H", K(3,5)},
    {"I", K(4,1)}, {"J", K(4,2)}, {"K", K(4,5)}, {"L", K(5,2)}, {"M", K(4,4)}, {"N", K(4,7)}, {"O", K(4,6)}, {"P", K(5,1)},
    {"Q", K(7,6)}, {"R", K(2,1)}, {"S", K(1,5)}, {"T", K(2,6)}, {"U", K(3,6)}, {"V", K(3,7)}, {"W", K(1,1)}, {"X", K(2,7)},
    {"Y", K(3,1)}, {"Z", K(1,4)},
    {"1", K(7,0)}, {"2", K(7,3)}, {"3", K(1,0)}, {"4", K(1,3)}, {"5", K(2,0)}, {"6", K(2,3)}, {"7", K(3,0)}, {"8", K(3,3)},
    {"9", K(4,0)}, {"0", K(4,3)},
    {"F1", K(0,4)}, {"F2", KS(0,4)}, {"F3", K(0,5)}, {"F4", KS(0,5)}, {"F5", K(0,6)}, {"F6", KS(0,6)}, {"F7", K(0,3)}, {"F8", KS(0,3)},
    {"PLUS", K(5,0)}, {"MINUS", K(5,3)}, {"POUND", K(6,0)}, {"AT", K(5,6)}, {"STAR", K(6,1)}, {"ARROWUP", K(6,6)},
    {"ARROWLEFT", K(7,1)}, {"COLON", K(5,5)}, {"SEMICOLON", K(6,2)}, {"EQUALS", K(6,5)}, {"COMMA", K(5,7)}, {"DOT", K(5,4)},
    {"SLASH", K(6,7)}, {NULL, 0}
};
/* the Amiga's letter and digit keys by rawkey */
static const char *const amiga_rows[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
static const int amiga_row_raw[4] = { 0x01, 0x10, 0x20, 0x31 };

static int amiga_key_code(const char *s)
{
    int i, r;
    const char *c;

    if ((i = KeyMap_AmigaNameCode(s)) >= 0) {
        return i;
    }
    if (s[0] == 'F' && s[1] >= '1' && s[1] <= '9') {
        i = atoi(s + 1);
        if (i >= 1 && i <= 10) {
            return 0x50 + i - 1;
        }
    }
    if (strlen(s) == 1) {
        for (r = 0; r < 4; r++) {
            if ((c = strchr(amiga_rows[r], s[0])) != NULL) {
                return amiga_row_raw[r] + (int)(c - amiga_rows[r]);
            }
        }
    }
    return -1;
}

/* rawkey -> name for the key map editor (amiga_keymap.c); NULL if the key can't be remapped */
const char *Host_AmigaKeyName(int code, char *buf)
{
    const char *n = KeyMap_AmigaCodeName(code);
    int r;

    if (n) {
        return n;
    }
    if (code >= 0x50 && code <= 0x59) {
        sprintf(buf, "F%d", code - 0x50 + 1);
        return buf;
    }
    for (r = 0; r < 4; r++) {
        int l = (int)strlen(amiga_rows[r]);

        if (code >= amiga_row_raw[r] && code < amiga_row_raw[r] + l) {
            buf[0] = amiga_rows[r][code - amiga_row_raw[r]];
            buf[1] = 0;
            return buf;
        }
    }
    return NULL;
}

static void remap_build(const char *str)
{
    struct KeyPair pr[KM_MAXPAIRS];
    int n = KeyMap_Parse(str, pr, KM_MAXPAIRS), i, j, a;

    memset(remap_tab, 0, sizeof remap_tab);
    for (i = 0; i < n; i++) {
        a = amiga_key_code(pr[i].a);
        for (j = 0; c64_names[j].n && strcmp(c64_names[j].n, pr[i].c); j++) {
        }
        if (a < 0 || a >= 0x68 || !c64_names[j].n) {
            Sys_Log("key map: can't map '%s:%s'", pr[i].a, pr[i].c);
            continue;
        }
        remap_tab[a] = c64_names[j].t;
    }
    strncpy(remap_built, str, KM_STR - 1);
    remap_built[KM_STR - 1] = 0;
    if (n) {
        Sys_Log("key map: %s", str);
    }
}

static unsigned state_keys;                  /* F1-F6 pressed with Amiga: not the C64's */

static void amic64_key(int raw, int down, int qual)
{
    unsigned short m;

    if (raw == 0x66 || raw == 0x67) {
        amiga_held[raw - 0x66] = down;
    }
    /* these swallow the press only: a key let go while Amiga is held may have gone down without it */
    if (down && raw >= 0x50 && raw <= 0x53 && (amiga_held[0] || amiga_held[1])) {   /* save state keys: never the C64's */
        state_req = (raw - 0x50 + 1) | (amiga_held[0] ? 0 : 0x100);
        state_keys |= 1u << (raw - 0x50);
        return;
    }
    if (down && (raw == 0x54 || raw == 0x55) && (amiga_held[0] || amiga_held[1])) {   /* disk swap keys: never the C64's */
        disk_req = raw == 0x54 ? -1 : 1;
        state_keys |= 1u << (raw - 0x50);
        return;
    }
    if (!down && raw >= 0x50 && raw <= 0x55 && (state_keys & (1u << (raw - 0x50)))) {   /* and that press's release */
        state_keys &= ~(1u << (raw - 0x50));
        return;
    }
    if (raw == 0x58) {                       /* F9: fast-forward while held; Shift + F9 starts / stops a recording */
        if ((qual & 3) && down) {
            if (Sys_AudioRecOn) {
                Sys_AudioRecStop();
            } else if (!rec_used && Sys_AudioRecStart(300)) {
                rec_used = 1;
            }
        } else if (!(qual & 3) || !down) {
            ffwd_key = down;
        }
        return;
    }
    if (raw == 0x5f) {                       /* Help: the menu (ONEGAME: quit), between two frames */
        if (down) {
            help_pressed = 1;
        }
        return;
    }
    if (raw >= 0 && raw < 0x68 && remap_tab[raw]) {
        m = remap_tab[raw];
        if (m & RM_JOY) {
            key_joy = down ? (key_joy | (m & 0x1f)) : (key_joy & ~(unsigned)(m & 0x1f));
        } else if (m == RM_RESTORE) {
            machine_set_restore_key(down);
        } else {
            c64_key(m, down);
        }
        return;
    }
    if (amic64_joykey(raw, down)) {
        return;
    }
    if (raw == 0x59) {                       /* F10: RESTORE */
        machine_set_restore_key(down);
        return;
    }
    if (raw < 0 || raw >= (int)(sizeof(rawmap) / sizeof(rawmap[0])) || !(m = rawmap[raw])) {
        return;
    }
    c64_key(m, down);
}

/* everything let go: after the menu and a loaded state (the keys and joystick as they are now) */
void amic64_host_keys_reset(void)
{
    key_joy = 0;
    real_lshift = synth_shift = 0;
    amiga_held[0] = amiga_held[1] = 0;
    ffwd_key = 0;
    keyboard_key_clear();
    joy_prev = joy1_prev = 0xffff;
}

/* ---- once a frame ---- */

static long frame_no = 0;


/* the keys that came in since the last look. Twice a frame: in presync, as Help, the disk and the state keys are
   seen to there, and after the frame's wait (30 Dec 2026), so the frame about to run has the latest ones */
static void keys_read(void)
{
    int code, down, qual;

    if (Sys_Poll()) {
        archdep_vice_exit(0);
    }
    while (Sys_GetKey(&code, &down, &qual)) {
        amic64_key(code, down, qual);
    }
}

static void presync_body(void)
{
    static int traced;

    if (!traced) { traced = 1; amic64_trace("first presync"); }


    if (!disp_open) {                        /* Sys_Poll says "quit" while no screen is open */
        if (amic64_hold_display && amic64_ui_state_back()) {   /* a state from the menu: done */
            amic64_menu_run();
            amic64_host_keys_reset();
        } else if (disp_failed && !amic64_hold_display) {      /* it didn't open: the menu says so, and can quit */
            Sys_Log("display: no screen, so the menu");
            amic64_ui_no_display();
            amic64_menu_run();
            amic64_host_keys_reset();
        }
        return;
    }
    if (strcmp(remap_built, amic64_menu.remap)) {   /* the key map changed (menu, game prefs) */
        remap_build(amic64_menu.remap);
    }
    if (amic64_disks_warn) {
        amic64_disks_warn = 0;
        Sys_OsdMessage("Disk not saved: can't write it");
    }
    amic64_cartsave_poll();
    if (amic64_cartsave_warn) {
        amic64_cartsave_warn = 0;
        Sys_OsdMessage("Game not saved: can't write it");
    }
    keys_read();
    if (Sys_Poll()) {
        archdep_vice_exit(0);
    }
    if (help_pressed) {
        help_pressed = 0;
        amic64_menu_run();
        amic64_host_keys_reset();
        if (!disp_open) {
            return;
        }
    }
    if (disk_req) {
        amic64_disk_step(disk_req);          /* disk_put: amic64_swap_quiet before, amic64_swap_done after */
        disk_req = 0;
    }
    if (state_req) {                         /* a save state key: VICE does it at the next instruction */
        amic64_state_request(state_req & 0xff, (state_req & 0x100) != 0);
        state_req = 0;
    }
    {                                        /* Mouse as paddles (1.2): VICE's paddles read the moves */
        int dx, dy;
        unsigned b;
        static unsigned b_prev;

        Sys_ReadMouse(amic64_menu.paddles, &dx, &dy, &b);
        if (dx || dy) {                      /* the paddles turn with -dy; a 1351 takes screen moves, down = +dy */
            mouse_move((float)dx, (float)(amic64_menu.paddles == 2 ? dy : -dy));
        }
        if (b != b_prev) {
            if (amic64_menu.paddles == 2) {  /* 1351 (1.2.1): left = fire, right = up, as on the real mouse */
                mouse_1351_button_left((b & 1) != 0);
                mouse_1351_button_right((b & 2) != 0);
            } else {
                paddles_button_left((b & 1) != 0);
                paddles_button_right((b & 2) != 0);
            }
            b_prev = b;
        }
    }
}

/* Pad 1 (Amiga port 2, plus the keyboard as joystick) in the C64's port 2, or port 1 when swapped;
   Pad 2 (Amiga port 1) in the other. The bits are VICE's (up 1, down 2, left 4, right 8, fire 16).
   Read after the frame's wait (1.2.2), so the frame about to run sees the stick as it is now; read
   before it, in presync, it was as old as the wait (~8 ms in Bounder).
   Set at once, not through joystick_set_value_absolute()'s alarm: that lands a cycle later (upstream.py), which is
   too late when the game is reading the port right now (30 Dec 2026). */
static int stick_reread = 1;                 /* AMIC64_STICK=0: only once a frame, as 1.2.4 */

static void stick_set(int port, unsigned v)
{
    static uint16_t all[JOYPORT_MAX_PORTS];

    all[port] = (uint16_t)v;
    joystick_event_playback(0, all);
}

/* Controls > Second button jumps: a C64 joystick has one button, and many games jump with up */
static unsigned stick_bits(unsigned b)
{
    if (amic64_menu.button2 && (b & SYS_JOY_FIRE2)) {
        b = (b | SYS_JOY_UP) & ~(unsigned)SYS_JOY_DOWN;      /* never both: no real stick does that */
    }
    return b & 0x1f;
}

static void amic64_read_sticks(void)
{
    unsigned joy;

    if (!disp_open) {
        return;
    }
    joy = stick_bits(Sys_ReadJoystick() | key_joy);
    {
        unsigned j1 = amic64_menu.pad2 > SYS_PAD2_NONE ? stick_bits(Sys_Pad2Bits) : 0;
        int sw = amic64_menu.swapports;

        if (joy != joy_prev) {
            stick_set(sw ? JOYPORT_1 : JOYPORT_2, joy);
            joy_prev = joy;
        }
        if (j1 != joy1_prev) {
            stick_set(sw ? JOYPORT_2 : JOYPORT_1, j1);
            joy1_prev = j1;
        }
    }
}

/* The stick again as the game reads its port (30 Dec 2026; as Arnold 1.8). A frame is emulated in 5 to 12 ms, and
   most games look at the stick near its end, in the lines below the picture: by then the reading from the frame's
   start is that old. At most STICK_MORE a frame and STICK_GAP C64 cycles apart, so a game that polls in a loop
   costs little more. A KTRL pad on the low clock is read once a frame, as CD32 games do (amiga_joy.c). */
#define STICK_MORE 3
#define STICK_GAP 4000
static int stick_more = 0;
static CLOCK stick_last = 0;
uint8_t __real_read_joyport_dig(int port);

uint8_t __wrap_read_joyport_dig(int port)
{
    if (stick_more > 0 && maincpu_clk - stick_last >= STICK_GAP) {
        stick_more--;
        stick_last = maincpu_clk;
        Sys_LagReread();
        Sys_JoyPortOnly = 1;                 /* not the USB pads: 0.4 ms */
        amic64_read_sticks();
        Sys_JoyPortOnly = 0;
    }
    return __real_read_joyport_dig(port);
}

void vsyncarch_presync(void)                 /* AMIC64_SPLIT times the input part apart from VICE's frame */
{
    if (split_on > 0 && busy_t0 != 0) {
        unsigned long t = Sys_Micros();

        split_vice += t - busy_t0;
        presync_body();
        split_t0 = Sys_Micros();
        split_in += split_t0 - t;
        return;
    }
    presync_body();
}

/* Before a disk swap (16 Dec 2026): the emulation stops while the disk is read and put in the drive,
   and Paula repeats its last block until it goes on, a buzz or click. So the sound fades out over one
   block and a silent block follows: that is the one repeated. It fades back in after the swap. */
void amic64_swap_quiet(void)
{
    uint16_t *s = (uint16_t *)block;
    int i, n = aud_n;

    if (!audio_open || n <= 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        int16_t v = (int16_t)((int32_t)last_sample * (n - 1 - i) / n);
        uint16_t u = (uint16_t)(((int32_t)v + 32768) >> 1);

        s[2 * i] = u;
        s[2 * i + 1] = u;
    }
    Sys_AudioQueue(block, n);
    for (i = 0; i < 2 * n; i++) {
        s[i] = 16384;
    }
    Sys_AudioQueue(block, n);
}

void amic64_swap_done(void)                  /* the swap took a while: no catch-up, the sound fades back in */
{
    amic64_host_state_done();
    fifo_n = 0;
    last_sample = 0;
    fade_in = aud_n;
}

static void amic64_audio_frame(void)
{
    int i, n = aud_n;
    uint16_t *s = (uint16_t *)block;

    if (fifo_n < n) {                        /* short: hold the last level */
        aud_underruns++;
    }
    for (i = 0; i < n; i++) {
        int16_t v = i < fifo_n ? fifo[i] : last_sample;

        if (fade_in > 0) {                   /* after a disk swap: back in from silence */
            v = (int16_t)((int32_t)v * (aud_n - fade_in) / aud_n);
            if (i < fifo_n) {                /* the held level (silence) doesn't use up the fade */
                fade_in--;
            }
        }

        /* Arnold's audio takes his CPC core's unsigned samples (0..32383, silence mid-way, the DC
           taken off in amiga_audio.c), not signed ones: VICE's -32768..32767 halved and moved up.
           Given signed, every negative sample wrapped to a huge positive one (loud, rough sound). */
        uint16_t u = (uint16_t)(((int32_t)v + 32768) >> 1);

        s[2 * i] = u;
        s[2 * i + 1] = u;
    }
    if (fifo_n > 0) {
        last_sample = fifo[(fifo_n < n ? fifo_n : n) - 1];
    }
    if (fifo_n > n) {
        memmove(fifo, fifo + n, (size_t)(fifo_n - n) * sizeof(int16_t));
        fifo_n -= n;
    } else {
        fifo_n = 0;
    }
    if (fifo_n > 2 * n) {                    /* drifting ahead: drop the excess */
        aud_overflows++;
        memmove(fifo, fifo + (fifo_n - n), (size_t)n * sizeof(int16_t));
        fifo_n = n;
    }
    if (audio_open) {
        Sys_AudioQueue(block, n);
    }
}

/* test switches (AmigaDOS variables, read once): AMIC64_FRAMES=n quits after n frames (runs that end
   by themselves, for WinUAE and the A1200), AMIC64_SNAP=n saves the picture at frame n as
   PROGDIR:snap-<n>.png */
static long test_frames = -1, test_snap = -1, rec_secs = -1, test_help = -1, test_save = -1, test_load = -1, test_ffwd = -1, test_stall = -1, test_late = -1, test_late_ms = -1;
static int test_read = 0, was_warp = 0, tape_fast_was = 0;

/* Power ON (17 Dec 2026): fast tape left on from the last game ends here, before VICE's autostart
   sets warp for the next load (A1200: it ran on from California Games into Leader Board's start).
   Warp goes off too, so the autostart finds it off and puts it back off when it finishes. */
void amic64_fasttape_reset(void)
{
    amic64_tape_reset();
    if (tape_fast_was) {
        Sys_Log("fast tape off at power on");
        tape_fast_was = 0;
    }
    if (ffwd_on && !ffwd_key) {
        ffwd_on = 0;
        vsync_set_warp_mode(0);
        Sys_OsdRelease(">>");
        Sys_Log("fast-forward off at power on");
    }
}
static char test_keys[256];                  /* AMIC64_KEYS: "frame:rawkey(hex):1|0,..." pressed as the keyboard would */
static const char *test_kp;

static void test_keys_run(void)
{
    while (test_kp && *test_kp) {
        char *e;
        long f = strtol(test_kp, &e, 10);
        int raw, down;

        if (e == test_kp || *e != ':') {     /* not "frame:..." : the rest is ignored */
            test_kp = NULL;
            return;
        }
        if (f > frame_no) {
            return;                          /* this entry's frame is still to come */
        }
        raw = (int)strtol(e + 1, &e, 16);
        down = (int)strtol(e + 1, &e, 10);
        Sys_Log("test key %02x %s at frame %ld", raw, down ? "down" : "up", frame_no);
        amic64_key(raw, down, 0);
        test_kp = *e == ',' ? e + 1 : e;
    }
}


static void amic64_snap(void)
{
    char name[64];
    draw_buffer_t *db = amic64_canvas->draw_buffer;

    sprintf(name, "PROGDIR:snap-%ld.png", frame_no);
    Sys_Log("snap: %s %s", name,
            Screenshot_SavePNG(name, db->draw_buffer + (size_t)org_y * db->draw_buffer_pitch + org_x,
                               disp_w, disp_h, (int)db->draw_buffer_pitch, (const unsigned char (*)[3])pal_rgb)
            ? "saved" : "failed");
}

void vsyncarch_postsync(void)
{
    long behind;

    if (!test_read) {
        amic64_trace("first frame end");
        test_read = 1;
        test_frames = amic64_env("AMIC64_FRAMES");
        test_snap = amic64_env("AMIC64_SNAP");
        if (amic64_env("AMIC64_STICK") >= 0) {   /* test */
            stick_reread = (int)amic64_env("AMIC64_STICK");
        }
        if (amic64_env("AMIC64_LATEMARGIN") >= 0) {   /* test: 0 = no late start (AGA) */
            Sys_LateMarginUs = Sys_LateAgaUs = amic64_env("AMIC64_LATEMARGIN");
        }
        rec_secs = amic64_env("AMIC64_REC");
        test_help = amic64_env("AMIC64_HELPAT");   /* test: press Help at this frame (the menu, for remote checks) */
        test_stall = amic64_env("AMIC64_STALLTEST");
        test_late = amic64_env("AMIC64_LATETEST");   /* test: 25 ms lost every this many frames (AGA lateness) */
        test_late_ms = amic64_env("AMIC64_LATEMS");   /* or this many ms */
        if (amic64_env("AMIC64_AUDIT") > 0) {
            Sys_Audit = 2;                   /* test: AGA screen memory checked after each picture left out */
        }
        if (amic64_env("AMIC64_FLIPLINE") >= 0) {   /* test: 0 = AGA paced by the VBlank, as 1.2.4 */
            Sys_FlipLine = amic64_env("AMIC64_FLIPLINE") > 0;
        }
        Sys_FlipDiag = amic64_env("AMIC64_FLIPDIAG") > 0;
        test_save = amic64_env("AMIC64_SAVEAT");   /* test: save state 1 at this frame */
        test_load = amic64_env("AMIC64_LOADAT");   /* test: load state 1 at this frame */
        test_ffwd = amic64_env("AMIC64_FFWDAT");   /* test: hold F9 (fast-forward) for 250 frames from this frame */
        Sys_LeadNoDrop = amic64_env("AMIC64_NODROP") > 0;   /* test: AGA as before 29 Dec 2026, no picture left out */
        Sys_LightCheck = amic64_env("AMIC64_LIGHTCHECK") > 0;   /* test: the light copy checked each frame */
        if (GetVar((STRPTR)"AMIC64_KEYS", (STRPTR)test_keys, sizeof test_keys, 0) > 0) {
            test_kp = test_keys;
        }
        if (amic64_env("AMIC64_HB") > 0) {    /* heartbeat lines straight to the log */
            extern int Sys_HbLog;
            Sys_HbLog = 1;
        }
        amic64_ui_first_frame();             /* Power ON with the game given, or the menu */
        pace_restart_in = PACE_SETTLE;
    }
    if (amic64_canvas != NULL && !disp_open && !disp_failed && !amic64_hold_display) {
        amic64_open(amic64_canvas);
    }
    if (test_kp) {
        test_keys_run();
    }
    amic64_fastboot_poll();
    if (amic64_canvas != NULL && pal_vice != NULL && pal_applied != (amic64_menu.palette > 0 && amic64_menu.palette <= 3 ? amic64_menu.palette : 0)) {
        video_canvas_set_palette(amic64_canvas, pal_vice);   /* Display > Palette changed */
    }
    if (frame_no == test_save) {
        state_req = 1;
    }
    if (frame_no == test_load) {
        state_req = 0x101;
    }
    if (test_ffwd >= 0 && (frame_no == test_ffwd || frame_no == test_ffwd + 250)) {
        ffwd_key = frame_no == test_ffwd;
    }
    {   /* fast tape (17 Dec 2026): F9's fast-forward also runs by itself while the tape plays */
        int tape_fast = amic64_menu.fasttape && amic64_tape_moving();
        int want = ffwd_key || tape_fast;

        if (tape_fast != tape_fast_was) {
            Sys_Log("fast tape %s at frame %ld", tape_fast ? "on" : "off", frame_no);
            tape_fast_was = tape_fast;
        }
        if (want != ffwd_on) {               /* fast-forward starts or ends: VICE's warp, ">>" over the picture */
        ffwd_on = want;
        vsync_set_warp_mode(ffwd_on);
        if (ffwd_on) {
            Sys_OsdHold(">>");
        } else {
            Sys_OsdRelease(">>");
        }
        if (ffwd_on) {
            ffwd_f0 = frame_no;
            ffwd_t0 = Sys_Micros();
            Sys_Log("fast-forward on at frame %ld", frame_no);
        } else {
            unsigned long ms = (Sys_Micros() - ffwd_t0) / 1000;
            Sys_Log("fast-forward off at frame %ld: %ld frames in %lu ms (%lu%% of real speed)", frame_no, frame_no - ffwd_f0, ms,
                    ms ? (unsigned long)(frame_no - ffwd_f0) * 2000UL / ms : 0UL);
        }
        } else if (ffwd_on && !vsync_get_warp_mode()) {
            /* VICE's autostart puts warp back as it found it when it finishes, which for a tape is
               just after the loader starts: fast tape keeps it on (A1200 17 Dec 2026: Last Ninja 2
               ran 111 s of its load at real speed) */
            vsync_set_warp_mode(1);
            Sys_Log("fast-forward: warp back on at frame %ld", frame_no);
        }
    }
    if (vsync_get_warp_mode()) {
        /* warp (VICE's autostart turns it on while a program loads): no pacing and no sound, a
           picture now and then; VICE skips drawing most frames itself */
        if (!was_warp) {
            Sys_Log("warp on at frame %ld", frame_no);
            was_warp = 1;
            if (audio_open) {
                Sys_AudioPause();
            }
        }
        fifo_n = 0;
        if (disp_open && amic64_canvas != NULL && amic64_canvas->draw_buffer != NULL && (frame_no % 25) == 0) {
            draw_buffer_t *db = amic64_canvas->draw_buffer;

            int y;

            for (y = 0; y < disp_h; y++) {   /* and VICE marks none in warp: without this the picture stood still */
                Sys_MarkLineDirty(y);
            }
            Sys_OsdResync();                 /* 24 frames went by unshown: VICE's changed lines are not all known */

            Sys_ShowFrame(db->draw_buffer + (size_t)org_y * db->draw_buffer_pitch + org_x, (int)db->draw_buffer_pitch);
        }
        frame_no++;
        if (test_frames >= 0 && frame_no >= test_frames) {
            Sys_Log("test: %ld frames, quitting (in warp)", frame_no);
            archdep_vice_exit(0);
        }
        amic64_read_sticks();
        return;
    }
    if (rec_secs > 0 && !rec_used && audio_open) {   /* AMIC64_REC=n: n seconds from the first paced frame */
        if (Sys_AudioRecStart((unsigned long)rec_secs)) {
            rec_used = 1;
        }
        rec_secs = 0;
    }
    if (was_warp) {
        busy_t0 = 0;
        Sys_Log("warp off at frame %ld", frame_no);
        was_warp = 0;
        {   /* in warp VICE drew frames that were not shown: the whole picture again, once */
            int y;

            for (y = 0; y < disp_h; y++) {
                Sys_MarkLineDirty(y);
            }
            Sys_OsdResync();
        }
        Sys_PacingRestart();
        pace_restart_in = 0;
    }
    if (pace_restart_in > 0 && --pace_restart_in == 0) {
        busy_t0 = 0;
        Sys_PacingRestart();
        Sys_Log("pacing: restarted at frame %ld (settled after a start)", frame_no);
    }
    if (split_on < 0) {
        split_on = getenv("AMIC64_SPLIT") != NULL;
    }
    amic64_split_frames++;
    if (split_on && busy_t0 != 0) {
        split_t1 = Sys_Micros();
    }
    Sys_StallStage(2);
    amic64_flush_host = 1;
    sound_flush();                           /* this frame's samples into the FIFO */
    amic64_flush_host = 0;
    if (split_on && busy_t0 != 0) {
        split_out -= Sys_Micros();
    }
    amic64_audio_frame();
    if (split_on && busy_t0 != 0) {
        unsigned long t2 = Sys_Micros();

        split_out += t2;

        split_emu += split_t1 - busy_t0;
        split_mid += split_t0 ? split_t1 - split_t0 : 0;
        split_snd += t2 - split_t1;
        split_t1 = t2;
    }
    Sys_StallStage(3);
    Sys_FlipWaitUs = 0;
    if (disp_open && amic64_canvas != NULL && amic64_canvas->draw_buffer != NULL) {
        draw_buffer_t *db = amic64_canvas->draw_buffer;

        Sys_ShowFrame(db->draw_buffer + (size_t)org_y * db->draw_buffer_pitch + org_x, (int)db->draw_buffer_pitch);
        if (frame_no == test_snap) {
            amic64_snap();
        }
    }
    {
        unsigned long now = Sys_Micros();

        Sys_StallStage(0);
        if (split_on && busy_t0 != 0) {
            split_show += now - split_t1 - Sys_FlipWaitUs;
            split_n++;
        }
        if (busy_t0 != 0) {                  /* the frame's own work: from the last wait's end to here */
            unsigned long b = now - busy_t0 - Sys_FlipWaitUs;   /* waiting for the VBlank to flip (AGA) is not work */

            busy_sum += b;
            busy_n++;
            if (b > busy_max) {
                busy_max = b;
                busy_max_f = frame_no;
            }
            if (b > C64_FRAME_US) {
                busy_over++;
                if (b >= 300000) {
                    Sys_StallReport(frame_no, b);
                }
                if (b >= BUSY_LONG_US && busy_long_n < BUSY_LONG_N) {
                    busy_long_f[busy_long_n] = frame_no;
                    busy_long_us[busy_long_n++] = b;
                }
            }
        }
    }
    if (frame_no == test_help) {
        help_pressed = 1;
    }
    behind = Sys_WaitFrame();
    busy_t0 = Sys_Micros();
    Sys_StallStage(1);
    if (disp_open && stick_reread) {
        keys_read();
    }
    amic64_read_sticks();                    /* for the frame about to run */
    stick_more = stick_reread && Sys_PadType != 2 ? STICK_MORE : 0;
    stick_last = maincpu_clk;
    if (!Sys_RtgActive) {
        Sys_LagSample();                     /* AGA: "lag:" in the log, from here to the picture (on RTG it also drives the late start) */
    }
    if (frame_no == test_stall) {            /* AMIC64_STALLTEST=n: a 1 s stall in that frame, for the log */
        while (Sys_Micros() - busy_t0 < 1000000) { }
    }
    if (test_late > 0 && frame_no % test_late == 0) {
        while (Sys_Micros() - busy_t0 < (test_late_ms > 0 ? (unsigned long)test_late_ms * 1000 : 25000)) { }
    }
    if (frame_no % 50 == 0) {
        Sys_Heartbeat(frame_no, behind);
    }
    frame_no++;
    if (test_frames >= 0 && frame_no >= test_frames) {
        Sys_Log("test: %ld frames, quitting", frame_no);
        amic64_trace("test frames done");
        archdep_vice_exit(0);
    }
}

void vsyncarch_advance_frame(void)
{
}

/* ---- for the menu (amic64_ui.c) ---- */

static void release_display(void)            /* RTG: closed once the menu screen is up in front of it */
{
    if (disp_open) {
        Sys_CloseDisplay();
        disp_open = 0;
    }
}

void amic64_host_shut(void)                  /* for a requester at quit: nothing of ours in front of it */
{
    if (audio_open) {
        Sys_AudioClose();
        audio_open = 0;
    }
    Sys_MenuOpenedHook = NULL;
    release_display();
    Sys_MenuClose();
}

void amic64_host_suspend(void)
{
    if (audio_open) {
        Sys_AudioClose();
        audio_open = 0;
    }
    if (disp_open) {
        if (Sys_RtgActive) {
            Sys_MenuOpenedHook = release_display;
        } else {
            release_display();
        }
    }
    fifo_n = 0;
}

int amic64_host_resume(void)
{
    if (disp_open) {                         /* RTG: the menu didn't open, the screen is still there */
        release_display();
    }
    Sys_MenuOpenedHook = NULL;
    disp_failed = 0;
    if (amic64_canvas != NULL && !amic64_open(amic64_canvas)) {
        return 0;
    }
    busy_t0 = 0;
    Sys_PacingRestart();
    pace_restart_in = PACE_SETTLE;
    return 1;
}

void amic64_host_state_done(void)            /* after a state is saved or loaded: no catch-up, keys as now */
{
    amic64_host_keys_reset();
    busy_t0 = 0;
    fifo_n = 0;
    Sys_PacingRestart();
    pace_restart_in = PACE_SETTLE;
}

void amic64_quit(int rc)
{
    archdep_vice_exit(rc);
}

int amic64_screenshot(char *name)
{
    static int n = 0;
    draw_buffer_t *db;
    BPTR l;

    if (amic64_canvas == NULL || (db = amic64_canvas->draw_buffer) == NULL || disp_w <= 0) {
        return 0;
    }
    Sys_MakeDir("PROGDIR:Screenshots");
    do {                                     /* the next free number */
        sprintf(name, "PROGDIR:Screenshots/AmiC64-%03d.png", ++n);
        l = Lock((STRPTR)name, SHARED_LOCK);
        if (l) {
            UnLock(l);
        }
    } while (l && n < 999);
    if (!Screenshot_SavePNG(name, db->draw_buffer + (size_t)org_y * db->draw_buffer_pitch + org_x,
                            disp_w, disp_h, (int)db->draw_buffer_pitch, (const unsigned char (*)[3])pal_rgb)) {
        return 0;
    }
    memmove(name, name + 8, strlen(name + 8) + 1);   /* "Screenshots/AmiC64-001.png" for the status line */
    return 1;
}

/* ---- the sound device: VICE's samples into the FIFO, played one block a frame ---- */

static int amic64_snd_init(const char *param, int *speed, int *fragsize, int *fragnr, int *channels)
{
    *channels = 1;
    fifo_n = 0;
    amic64_trace("sound device: init");
    Sys_Log("sound: VICE at %d Hz, fragments of %d", *speed, *fragsize);
    return 0;
}

static int amic64_snd_write(int16_t *pbuf, size_t nr)
{
    size_t i;

    for (i = 0; i < nr; i++) {
        if (fifo_n >= FIFO_N) {
            aud_overflows++;
            memmove(fifo, fifo + FIFO_N / 2, (FIFO_N / 2) * sizeof(int16_t));
            fifo_n = FIFO_N / 2;
        }
        fifo[fifo_n++] = pbuf[i];
    }
    return 0;
}

static void amic64_snd_close(void)
{
    fifo_n = 0;
}

static const sound_device_t amic64_sound_device = {
    "ahi",            /* the name KVICE's sound.c registers on the Amiga */
    amic64_snd_init,
    amic64_snd_write,
    NULL,
    NULL,
    NULL,             /* no bufferspace: sound.c writes all it has */
    amic64_snd_close,
    NULL,
    NULL,
    0,
    1,
    true              /* timing source: VICE doesn't sleep, vsyncarch_postsync paces */
};

int sound_init_ahi_device(void)
{
    return sound_register_device(&amic64_sound_device);
}
