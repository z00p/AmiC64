/* The pad rules of src/amiga/amiga_unipad.c on a PC: gcc -DUNIPAD_TEST -I shim -I src/amiga */
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
typedef uint8_t UBYTE; typedef uint16_t UWORD; typedef int16_t WORD; typedef uint32_t ULONG; typedef int32_t LONG; typedef char *STRPTR;
struct SignalSemaphore { int x; };
static struct SignalSemaphore *found; static int busy, forbid, holds;
#define Forbid() (forbid++)
#define Permit() (forbid--)
static void *FindSemaphore(STRPTR n) { (void)n; return found; }
static int AttemptSemaphoreShared(struct SignalSemaphore *s) { (void)s; if (busy) return 0; holds++; return 1; }
static void ReleaseSemaphore(struct SignalSemaphore *s) { (void)s; holds--; }
#include "../../src/amiga/amiga_unipad.c"
int Sys_UsbPads;
void Sys_Log(const char *f, ...) { va_list a; va_start(a, f); printf("  log: "); vprintf(f, a); puts(""); va_end(a); }
static int bad, n;
static void is(const char *w, unsigned a, unsigned b) { n++; if (a != b) { bad++; printf("WRONG %s: %x, not %x\n", w, a, b); } }
#define P(k) st.us_Pad[k]
#define R() Sys_UniPadRead()
#define B Sys_UniBits
int main(void)
{
	static struct UniPads st; int x, y;
	R(); is("no class", B[0] | B[1] | Sys_UniPorts, 0); puts(Sys_UniPadText());
	st.us_Version = 4; st.us_NumPads = 4; st.us_PadSize = 28; st.us_DeadZone = 35; st.us_LeftStick = 1;
	found = &st.us_Sem; R(); puts(Sys_UniPadText());
	P(2).up_Connected = 1; P(2).up_Port = 3; st.us_PadType[2] = 2; P(2).up_Buttons = UNIPADB_A; R();
	is("slot 3 alone is pad 1", B[0], 0x10); is("its port", Sys_UniPorts, 8); puts(Sys_UniPadText());
	P(0).up_Connected = 1; P(0).up_Port = 1; st.us_PadType[0] = 3; P(0).up_Buttons = UNIPADB_DPAD_UP; R();
	is("pad 1 keeps its place", B[0], 0x10); is("the new one is pad 2", B[1], 1); is("ports", Sys_UniPorts, 10); puts(Sys_UniPadText());
	P(1).up_Connected = 1; P(1).up_Port = 0xff; P(1).up_Buttons = UNIPADB_DPAD_DOWN; R(); is("a third is left out", B[0] << 8 | B[1], 0x1001);
	P(2).up_Connected = 0; R(); is("the third steps in as pad 1", B[0], 2); is("pad 2 stays", B[1], 1);
	P(1).up_Connected = 0; R(); is("pad 1 free", B[0], 0); is("pad 2 stays 2", B[1], 1); puts(Sys_UniPadText());
	P(1).up_Connected = 1; P(1).up_Buttons = 0; R(); P(1).up_LY = 11400; R(); is("under the dead zone", B[0], 0);
	P(1).up_LY = 11500; R(); is("over it: up", B[0], 1); P(1).up_LY = 10000; R(); is("5% back: held", B[0], 1);
	P(1).up_LY = 9800; R(); is("let go", B[0], 0); P(1).up_LY = -32768; P(1).up_LX = 32767; R(); is("down and right", B[0], 10);
	P(1).up_Buttons = UNIPADB_DPAD_UP; R(); is("the d-pad wins up/down only", B[0], 9);
	st.us_LeftStick = 0; R(); is("stick off in the class", B[0], 1); st.us_LeftStick = 1; P(1).up_Buttons = 0;
	st.us_RoundDeadZone = 1; P(1).up_LX = 9000; P(1).up_LY = 9000; R(); is("round: a diagonal", B[0], 9);
	P(1).up_LX = 2000; P(1).up_LY = 2000; R(); is("round: middle", B[0], 0);
	for (x = -32768; x < 32768; x += 255) for (y = -32768; y < 32768; y += 255) {
		P(1).up_LX = x; P(1).up_LY = y; st.us_RoundDeadZone = (x ^ y) & 1; R();
		if ((B[0] & 3) == 3 || (B[0] & 12) == 12) { bad++; puts("WRONG both ways"); } }
	n++; P(1).up_LX = P(1).up_LY = 0; P(1).up_Buttons = UNIPADB_X; R(); is("X", B[0], 0x20); P(1).up_Buttons = UNIPADB_MENU; R(); is("Start", B[0], 0);
	P(1).up_Buttons = UNIPADB_A; R(); busy = 1; P(1).up_Buttons = 0; R(); is("locked: the last reading stands", B[0], 0x10); busy = 0; R(); is("free again", B[0], 0);
	st.us_Version = 1; st.us_LeftStick = 0; st.us_DeadZone = 90; P(1).up_LX = 20000; R(); is("version 1: 35%, stick on", B[0], 8);
	st.us_PadSize = 40; R(); is("an unknown layout", B[0] | B[1], 0); R(); st.us_PadSize = 28; R(); is("known again", B[0] != 0 || B[1] != 0, 1);
	Sys_UsbPads = SYS_USBPADS_OFF; R(); is("off", B[0] | B[1] | Sys_UniPorts, 0); Sys_UsbPads = 0; R(); found = 0; R(); is("class gone", B[0] | B[1], 0);
	is("nothing held", holds, 0); is("no Forbid left", forbid, 0);
	printf("unipad logic: %d checks, %d wrong\n", n, bad); return bad != 0;
}
