/* fakepad: publishes unipad.class's pad list ("unipad.state") with made-up pads, to test AmiC64 without a USB pad.
 * fakepad <steps> [<wait> [<ticks>]]: two pads with nothing pressed for <wait> seconds (a C64 that starts reads a pressed
 * port 1 as typing), then goes round the steps (<ticks> each, 10 = 0.2 s) until <steps> are done, then takes the list
 * away, as the class does when it's removed. In step 12 the list stays locked for writing. Never run it with the
 * real class there: it stops if the name is taken. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../src/amiga/unipad/unipad.h"

static const struct { UBYTE on0; UWORD b0; WORD x0, y0; UBYTE on1; UWORD b1; } steps[] = {
	{ 1, 0, 0, 0, 1, 0 },
	{ 1, UNIPADB_DPAD_UP, 0, 0, 1, 0 },                          /* 01 00 */
	{ 1, UNIPADB_DPAD_DOWN | UNIPADB_A, 0, 0, 1, 0 },            /* 12 00 */
	{ 1, UNIPADB_DPAD_LEFT, 0, 0, 1, UNIPADB_A },                /* 04 10 */
	{ 1, UNIPADB_DPAD_RIGHT, 0, 0, 1, UNIPADB_DPAD_LEFT },       /* 08 04 */
	{ 1, 0, -30000, 20000, 1, 0 },                               /* 05 00: the stick, up and left */
	{ 1, 0, 8000, -8000, 1, 0 },                                 /* 00 00: inside the dead zone */
	{ 1, UNIPADB_DPAD_UP, 0, -32768, 1, 0 },                     /* 01 00: the d-pad wins over the stick */
	{ 1, UNIPADB_B, 0, 0, 1, UNIPADB_DPAD_DOWN },                /* 01 or 00, 02: the 2nd button, up when it jumps */
	{ 0, 0, 0, 0, 1, UNIPADB_DPAD_RIGHT },                       /* 00 08: pad 1 gone, pad 2 stays pad 2 */
	{ 1, UNIPADB_A, 0, 0, 1, UNIPADB_DPAD_UP },                  /* 10 01: pad 1 is back as pad 1 */
	{ 1, UNIPADB_DPAD_RIGHT | UNIPADB_A, 0, 0, 1, 0 },           /* 18 00, then locked: it must stand */
};
#define STEPS (sizeof steps / sizeof *steps)

int main(int argc, char **argv)
{
	struct UniPads *st;
	long left = argc > 1 ? atoi(argv[1]) : 50, ticks = argc > 3 ? atoi(argv[3]) : 10;
	unsigned i = 0;

	if (!(st = AllocVec(sizeof *st, MEMF_PUBLIC | MEMF_CLEAR))) return 20;
	st->us_Version = UNIPADSTATE_VERSION;
	st->us_NumPads = UNIPADSTATE_PADS;
	st->us_PadSize = sizeof(struct UniPadInfo);
	st->us_DeadZone = 35;
	st->us_LeftStick = 1;
	st->us_PadType[0] = UNIPADTYPE_X360;
	st->us_PadType[1] = UNIPADTYPE_DS3;
	st->us_Pad[0].up_Port = 1;
	st->us_Pad[1].up_Port = 2;
	st->us_Pad[0].up_Vendor = 0x045e; st->us_Pad[0].up_Product = 0x028e;
	st->us_Pad[1].up_Vendor = 0x054c; st->us_Pad[1].up_Product = 0x0268;
	st->us_Sem.ss_Link.ln_Name = (char *)UNIPADSTATE_NAME;
	Forbid();
	if (FindSemaphore((STRPTR)UNIPADSTATE_NAME)) { Permit(); FreeVec(st); puts("unipad.state is there already"); return 20; }
	AddSemaphore(&st->us_Sem);
	Permit();
	st->us_Pad[0].up_Connected = st->us_Pad[1].up_Connected = 1;
	if (argc > 2) Delay(50L * atoi(argv[2]));
	while (left-- > 0) {
		ObtainSemaphore(&st->us_Sem);
		st->us_Pad[0].up_Connected = steps[i].on0;
		st->us_Pad[0].up_Buttons = steps[i].b0;
		st->us_Pad[0].up_LX = steps[i].x0;
		st->us_Pad[0].up_LY = steps[i].y0;
		st->us_Pad[1].up_Connected = steps[i].on1;
		st->us_Pad[1].up_Buttons = steps[i].b1;
		ReleaseSemaphore(&st->us_Sem);
		if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) break;
		Delay(ticks);
		if (++i == STEPS) {
			i = 0;
			ObtainSemaphore(&st->us_Sem);          /* written half way: nobody may read this */
			st->us_Pad[0].up_Buttons = UNIPADB_DPAD_LEFT | UNIPADB_DPAD_RIGHT;
			Delay(50);
			st->us_Pad[0].up_Buttons = 0;
			ReleaseSemaphore(&st->us_Sem);
		}
	}
	ObtainSemaphore(&st->us_Sem);
	RemSemaphore(&st->us_Sem);
	ReleaseSemaphore(&st->us_Sem);
	FreeVec(st);
	return 0;
}
