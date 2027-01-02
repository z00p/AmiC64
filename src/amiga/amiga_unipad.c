/* AmiC64 on AmigaOS: Xbox and PlayStation pads on USB, through Lemaru's unipad.class (Poseidon 6, Neptune 6.3).
 * 1 Jan 2027, asked for by a user whose pads did nothing: the class puts its first pad on lowlevel.library's port 1,
 * which is the joystick port to us, and "USB pads" only looked at ports 2 and 3.
 * The class also publishes its pads in a public semaphore, "unipad.state" (unipad/unipad.h, its own header, as it
 * comes). That is read here: nothing to open, nothing when the class isn't there, and never a wait: if the class is
 * writing at that moment, the last reading stands. Directions as the class makes them: the d-pad, or the left stick
 * past the dead zone set in the class (and 5% back before it lets go). A (cross) is fire; B, X and Y the 2nd button. */
#ifndef UNIPAD_TEST
#include <exec/types.h>
#include <exec/semaphores.h>
#include <proto/exec.h>
#endif
#include <stdio.h>
#include <string.h>
#include "amiga_sys.h"
#include "unipad/unipad.h"

unsigned Sys_UniBits[2];             /* SYS_JOY_* of pad 1 and pad 2 */
unsigned Sys_UniPorts;               /* the lowlevel ports the class feeds (bit 0-3): not to be read a second time */
static int uni_there;                /* the class runs: 0 no, 1 yes, -1 a version we don't know */
static int uni_slot[2] = { -1, -1 }; /* the class's slot of pad 1 and pad 2 */
static int uni_type[2];
static unsigned uni_held[UNIPADSTATE_PADS];   /* the stick's directions at the last reading */

static unsigned stick_dirs(int x, int y, int dz, int round, unsigned held)
{
	unsigned d = 0;
	int on, off;

	if (dz < 5) dz = 5;
	if (dz > 90) dz = 90;
	on = dz * 327;
	off = dz > 5 ? (dz - 5) * 327 : 0;
	if (round) {
		int sx = x / 128, sy = y / 128, lim = (held ? off : on) / 128;
		if (sx * sx + sy * sy <= lim * lim) return 0;
		on = off = off / 2;
	}
	if (y > (held & SYS_JOY_UP ? off : on)) d |= SYS_JOY_UP;
	if (-y > (held & SYS_JOY_DOWN ? off : on)) d |= SYS_JOY_DOWN;
	if (-x > (held & SYS_JOY_LEFT ? off : on)) d |= SYS_JOY_LEFT;
	if (x > (held & SYS_JOY_RIGHT ? off : on)) d |= SYS_JOY_RIGHT;
	return d;
}

static unsigned pad_bits(const struct UniPadInfo *p, int dz, int round, int leftstick, unsigned *held)
{
	unsigned b = p->up_Buttons, m = 0, s;

	if (b & UNIPADB_DPAD_UP) m |= SYS_JOY_UP;
	if (b & UNIPADB_DPAD_DOWN) m |= SYS_JOY_DOWN;
	if (b & UNIPADB_DPAD_LEFT) m |= SYS_JOY_LEFT;
	if (b & UNIPADB_DPAD_RIGHT) m |= SYS_JOY_RIGHT;
	s = *held = leftstick ? stick_dirs(p->up_LX, p->up_LY, dz, round, *held) : 0;
	/* the d-pad wins on each axis: never up and down at once */
	if (m & (SYS_JOY_UP | SYS_JOY_DOWN)) s &= ~(unsigned)(SYS_JOY_UP | SYS_JOY_DOWN);
	if (m & (SYS_JOY_LEFT | SYS_JOY_RIGHT)) s &= ~(unsigned)(SYS_JOY_LEFT | SYS_JOY_RIGHT);
	m |= s;
	if (b & UNIPADB_A) m |= SYS_JOY_FIRE1;
	if (b & (UNIPADB_B | UNIPADB_X | UNIPADB_Y)) m |= SYS_JOY_FIRE2;
	return m;
}

static const char *type_name(int t)
{
	static const char *const n[] = { "USB pad", "Xbox pad", "Xbox 360 pad", "DualShock 3", "DualShock 4", "DualSense" };
	return n[t >= 0 && t <= UNIPADTYPE_DS5 ? t : 0];
}

/* who is pad 1 and who pad 2: a pad keeps its place while it's connected, also when the other one goes;
 * a new one takes the first free place */
static void places(const struct UniPads *st)
{
	int i, k;

	for (k = 0; k < 2; k++) if (uni_slot[k] >= 0 && !st->us_Pad[uni_slot[k]].up_Connected) {
		Sys_Log("joystick: USB pad %d (%s) is gone", k + 1, type_name(uni_type[k]));
		uni_slot[k] = -1;
	}
	for (i = 0; i < UNIPADSTATE_PADS; i++) {
		if (!st->us_Pad[i].up_Connected) { uni_held[i] = 0; continue; }
		if (i == uni_slot[0] || i == uni_slot[1]) continue;
		k = uni_slot[0] < 0 ? 0 : uni_slot[1] < 0 ? 1 : 2;
		if (k > 1) continue;
		uni_slot[k] = i;
		uni_type[k] = st->us_Version >= 4 ? st->us_PadType[i] : 0;
		Sys_Log("joystick: USB pad %d: %s (unipad.class, slot %d, USB ID %04x:%04x)", k + 1, type_name(uni_type[k]), i + 1,
		        st->us_Pad[i].up_Vendor, st->us_Pad[i].up_Product);
	}
}

static void take(const struct UniPads *st)
{
	int i, k, v2 = st->us_Version >= 2;

	Sys_UniPorts = 0;
	for (i = 0; i < UNIPADSTATE_PADS; i++)
		if (st->us_Pad[i].up_Connected && st->us_Pad[i].up_Port < 4) Sys_UniPorts |= 1u << st->us_Pad[i].up_Port;
	places(st);
	for (k = 0; k < 2; k++)
		Sys_UniBits[k] = uni_slot[k] < 0 ? 0 : pad_bits(&st->us_Pad[uni_slot[k]], v2 ? st->us_DeadZone : 35,
			v2 && st->us_RoundDeadZone, v2 ? st->us_LeftStick : 1, &uni_held[uni_slot[k]]);
}

static void none(int there)
{
	if (there != uni_there) {
		if (uni_there == 1) Sys_Log("joystick: unipad.class is gone");
		if (there < 0) Sys_Log("joystick: unipad.class has a pad list we don't know: not used");
	}
	uni_there = there;
	uni_slot[0] = uni_slot[1] = -1;
	Sys_UniBits[0] = Sys_UniBits[1] = Sys_UniPorts = 0;
}

void Sys_UniPadRead(void)
{
	struct UniPads *st, copy;
	int ok;

	if (Sys_UsbPads == SYS_USBPADS_OFF) { uni_there = 0; none(0); return; }
	Forbid();
	st = (struct UniPads *)FindSemaphore((STRPTR)UNIPADSTATE_NAME);
	if (!st) { Permit(); if (uni_there) none(0); return; }
	ok = AttemptSemaphoreShared(&st->us_Sem);
	Permit();
	if (!ok) return;                 /* the class is writing: the last reading stands */
	if (st->us_Version < 1 || st->us_NumPads < UNIPADSTATE_PADS || st->us_PadSize != sizeof(struct UniPadInfo)) {
		ReleaseSemaphore(&st->us_Sem);
		none(-1);
		return;
	}
	/* an older class's structure is shorter: only what it has */
	memset(&copy, 0, sizeof copy);
	copy.us_Version = st->us_Version;
	memcpy(copy.us_Pad, st->us_Pad, sizeof copy.us_Pad);
	if (st->us_Version >= 2) {
		copy.us_DeadZone = st->us_DeadZone;
		copy.us_RoundDeadZone = st->us_RoundDeadZone;
		copy.us_LeftStick = st->us_LeftStick;
	}
	if (st->us_Version >= 4) memcpy(copy.us_PadType, st->us_PadType, sizeof copy.us_PadType);
	ReleaseSemaphore(&st->us_Sem);
	if (uni_there != 1) { uni_there = 1; Sys_Log("joystick: unipad.class is there (its pad list version %d)", copy.us_Version); }
	take(&copy);
}

/* the menu's status line */
const char *Sys_UniPadText(void)
{
	static char t[96];

	Sys_UniPadRead();
	if (uni_there != 1) strcpy(t, "USB pads: unipad.class isn't running.");
	else if (uni_slot[0] < 0 && uni_slot[1] < 0) strcpy(t, "USB pads: unipad.class is running, but no pad is connected.");
	else {
		strcpy(t, "USB pads: ");
		if (uni_slot[0] >= 0) sprintf(t + strlen(t), "%s is pad 1", type_name(uni_type[0]));
		if (uni_slot[1] >= 0) sprintf(t + strlen(t), "%s%s is pad 2", uni_slot[0] >= 0 ? ", " : "", type_name(uni_type[1]));
		strcat(t, ".");
	}
	return t;
}
