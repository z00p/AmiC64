/* AmiC64 - the sound of the 1541 itself (1 Jan 2027, a user's wish)
 *
 * The recordings (motor starting, running and stopping, two head steps, the knock against the stop) and which one plays
 * when are VICE's, drive/drive-sound.c by Kajtar Zsolt. VICE mixes them as a sound chip, and catches the SID up at every
 * step; here the steps are noted with the drive's clock, and the host asks for a frame of sound at a time. So the SID
 * isn't touched, and it's the same for reSID on the 68k and on the PowerPC.
 *
 * Only the true 1541 has a motor and a head: with the virtual drive there is nothing to hear.
 * Only VICE's own calls here, so the PC builds have it too (tools/drivesound checks it).
 *
 * GPL-2.0-or-later, as VICE. */

#include "vice.h"

#include <string.h>

#include "types.h"
#include "datasette-sound.h"
#include "drive.h"
#include "drive-sound.h"
#include "drivetypes.h"

#include "amic64_drivesound.h"
#include "drive_samples.h"

int amic64_drivesound;

int amic64_drivesound_vol = 1000;            /* of VICE's DriveSoundEmulationVolume, 0..4000: VICE's own default, z00p's pick too */

/* ---- what the drive does, with its clock (1 MHz) ---- */

enum { EV_STEP, EV_STEP2, EV_BUMP, EV_ON, EV_OFF };
#define EVENTS 64                            /* a frame has a handful: a step takes the 1541 milliseconds */
static struct { uint32_t clk; uint8_t what, vol; } ev[EVENTS];
static unsigned int ev_in, ev_out;
static uint32_t last_clk;
static int synced;

static void note(int what, int vol)
{
    if (ev_in - ev_out == EVENTS) {          /* nobody fetched them (fast-forward): the newest stay */
        ev_out++;
    }
    ev[ev_in % EVENTS].clk = (uint32_t)diskunit_clk[0];
    ev[ev_in % EVENTS].what = (uint8_t)what;
    ev[ev_in % EVENTS].vol = (uint8_t)vol;
    ev_in++;
}

void drive_sound_update(int i, int unit)
{
    if (amic64_drivesound && unit == 0) {
        note(i == DRIVE_SOUND_MOTOR_ON ? EV_ON : EV_OFF, 0);
    }
}

void drive_sound_head(int track, int dir, int unit)     /* track: the half track, from 2 */
{
    if (amic64_drivesound && unit == 0) {
        note(track == 2 && dir == -1 ? EV_BUMP : track < 18 ? EV_STEP : EV_STEP2, track < 100 ? 100 - track : 0);
    }
}

/* ---- the sound ---- */

struct voice { const signed char *s; int len; uint32_t at; int vol; };   /* at: 16.16; s NULL: silent */
static struct voice motor, head;

#define MOTOR_VOL 10
#define START(v, smp, volume) ((v).s = (smp), (v).len = (int)sizeof(smp), (v).at = 0, (v).vol = (volume))

void drive_sound_stop(void)
{
    motor.s = head.s = NULL;
    ev_in = ev_out = 0;
    synced = 0;
}

void drive_sound_init(void)
{
    drive_sound_stop();
}

static void play(int what, int vol)
{
    switch (what) {
        case EV_ON:    START(motor, spinup, MOTOR_VOL); break;
        case EV_OFF:   START(motor, spindown, MOTOR_VOL); break;
        case EV_STEP:  START(head, stepping, vol); break;
        case EV_STEP2: START(head, stepping2, vol); break;
        case EV_BUMP:
            if (head.s == NULL) {            /* as VICE: the knocks in a row don't cut each other off */
                START(head, bump, vol);
            }
            break;
    }
}

static void add(struct voice *v, int32_t *mix, int n, uint32_t step, int level)
{
    int gain = v->vol * level, i;

    for (i = 0; i < n && v->s != NULL; i++) {
        int k = (int)(v->at >> 16);

        if (k >= v->len - 1) {
            if (v->s == spinup || v->s == hum) {     /* the motor runs on */
                v->at -= (uint32_t)(v->len - 1) << 16;
                v->s = hum;
                v->len = (int)sizeof hum;
                k = (int)(v->at >> 16);
            } else {
                v->s = NULL;
                break;
            }
        }
        mix[i] += (v->s[k] + v->s[k + 1]) * gain;    /* two of the recording's samples for each one played */
        v->at += step;
    }
}

int amic64_drivesound_frame(int16_t *out, int n, int rate)
{
    static int32_t mix[AMIC64_DRVSND_MAX];
    diskunit_context_t *unit = diskunit_context[0];
    uint32_t now = (uint32_t)diskunit_clk[0], span = now - last_clk, step;
    int level = amic64_drivesound_vol, at = 0, on, i;

    if (!amic64_drivesound || unit == NULL || !unit->enable || unit->drives[0] == NULL || n > AMIC64_DRVSND_MAX || rate <= 0) {
        if (synced || ev_in != ev_out) {
            drive_sound_stop();
        }
        return 0;
    }
    last_clk = now;
    if (!synced || span == 0 || span > 100000) {     /* just switched on, or back from fast-forward: what's past is past */
        ev_out = ev_in;
        synced = 1;
    }
    on = (unit->drives[0]->byte_ready_active & BRA_MOTOR_ON) != 0;
    if (ev_in == ev_out) {                   /* a loaded state, or switched on meanwhile: the motor as it is */
        if (on && (motor.s == NULL || motor.s == spindown)) {
            START(motor, hum, MOTOR_VOL);
        } else if (!on && motor.s != NULL && motor.s != spindown) {
            START(motor, spindown, MOTOR_VOL);
        }
        if (motor.s == NULL && head.s == NULL) {
            return 0;
        }
    }
    step = (uint32_t)(((uint64_t)44100 << 16) / (unsigned int)rate);
    memset(mix, 0, (size_t)n * sizeof mix[0]);
    while (at < n) {
        int to = n;

        if (ev_out != ev_in) {               /* up to the next event, in its place in the frame */
            uint32_t d = span - (now - ev[ev_out % EVENTS].clk);

            to = d >= span ? n - 1 : (int)((uint64_t)d * (unsigned int)n / span);
            if (to < at) {
                to = at;
            }
        }
        add(&motor, mix + at, to - at, step, level);
        add(&head, mix + at, to - at, step, level);
        at = to;
        if (ev_out != ev_in) {
            play(ev[ev_out % EVENTS].what, ev[ev_out % EVENTS].vol);
            ev_out++;
        }
    }
    for (i = 0; i < n; i++) {
        int32_t v = mix[i] >> 9;             /* VICE's >> 8, and the two samples' average */

        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    return 1;
}

/* The tape's sound isn't built (KVICE's amiga_nosoundfx.c, which this file replaces, had these too) */
void datasette_sound_init(void)
{
}

void datasette_sound_add_to_circular_buffer(CLOCK gap)
{
}

void datasette_sound_set_halfwaves(char halfwaves)
{
}
