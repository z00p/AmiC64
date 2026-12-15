/* AmiC64 phase 2: KVICE's core calls these Amiga UI hooks (arch/amiga: MUI, AHI, VBlank server,
 * tooltypes, LEDs, joysticks). The headless speed build has no UI, so they do nothing; the run is
 * warp + -limitcycles, so nothing waits. */
#include "vice.h"
#include <stddef.h>
#include "archdep_tick.h"

int  amiga_wait_init(void) { return 0; }
void amiga_wait_until(tick_t deadline)
{
    while ((int32_t)(deadline - tick_now()) > 0) {
    }
}
void amiga_wait_for_roms(void) { }
void amiga_tooltypes_args(int *argc, char ***argv) { (void)argc; (void)argv; }
void amiga_tooltypes_failed(void) { }
const char *amiga_cmdline_unsupported(const char *name) { (void)name; return NULL; }
void amiga_monitor_autoload_labels(const char *path, int forget) { (void)path; (void)forget; }
void amiga_leds_virtual_activity(unsigned int device) { (void)device; }
#ifndef AMIC64_APP   /* the AmiC64 program registers its own sound device (src/amic64/amic64_host.c) */
int  sound_init_ahi_device(void) { return 0; }
#endif
void joystick_arch_init(void) { }
void joystick_arch_shutdown(void) { }
const char *kbd_arch_builtin_keymap(void) { return ""; }
void kbd_arch_keymap_loaded(void) { }
