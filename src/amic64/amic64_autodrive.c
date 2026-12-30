/* AmiC64 - Drive 8: Automatic (29 Dec 2026)
 * GPL-2.0-or-later, as VICE.
 *
 * The true 1541 runs from the start, idle, while the virtual drive's traps answer the C64's KERNAL (as in the
 * fast first load, amic64_autostart.c), and it stays like that after the first file: every ordinary load comes
 * in at once. What the virtual drive can't do is run a game's own code in the drive, and that code can only get
 * there through the command channel (M-W, M-E, B-E, U3 to U8, &), or be looked for with M-R. The first such
 * command is given to the waiting 1541 instead: put into its command buffer as its own serial routine leaves
 * it after UNLISTEN, for the DOS's main loop ($EBE7) to find. From then on the true drive answers, until the
 * next Power ON or Reset. A game that talks to the serial port without the KERNAL reaches the true drive
 * anyway, because it's on the bus.
 *
 * Nothing of what the traps do shows on the serial cable, but a program can look: a drive that's been told to
 * listen holds DATA low until UNLISTEN, and some loaders go by that to see which drives are there (LISTEN 8, then
 * $DD00: 16 of 60 demos looked for a drive for ever, 30 Dec 2026). So it's held low here too while the virtual
 * drive listens.
 *
 * The KERNAL also times every byte with CIA 1's timer B, and reading $DC0D for that clears any interrupt that's
 * waiting. The traps jump over it, so they do it here (with the Virtual drive too): GEOS has a CIA interrupt pending
 * there and nothing of its own to clear it, and hung in its handler from the CLI at $EDAB on (30 Dec 2026).
 *
 * Buffers the program has open in the drive (OPEN 2,8,2,"#") are opened in the 1541 first, by its own DOS, and
 * get the virtual one's contents. */

#include "vice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c64cia.h"
#include "cbmdos.h"
#include "drive.h"
#include "iecbus.h"
#include "iecdrive.h"
#include "log.h"
#include "maincpu.h"
#include "mem.h"
#include "monitor.h"
#include "types.h"
#include "vdrive.h"
#include "vdrive-command.h"

#include "amic64_autodrive.h"

#ifdef AMIC64_APP
#include "amiga_sys.h"
#endif

int __real_vdrive_command_execute(vdrive_t *vdrive, const uint8_t *buf, unsigned int length);
void __real_serial_iec_bus_open(unsigned int device, uint8_t secondary, void (*st_func)(uint8_t));
int __real_serial_trap_attention(void);
int __real_serial_trap_send(void);
int __real_serial_trap_receive(void);
void __real_serial_iec_bus_write(unsigned int device, uint8_t secondary, uint8_t data, void (*st_func)(uint8_t));

/* DATA low, or let go, as a listening device does it: on the bus as unit 4 (a printer's, never there) */
#define HOLD_UNIT 4
static void hold_data(int low)
{
    diskunit_context_t *u = diskunit_context[0];
    uint8_t want = low ? 0x7f : 0xff;

    if (iecbus.drv_bus[HOLD_UNIT] == want) return;
    if (u != NULL && u->enable) drive_cpu_execute_one(u, maincpu_clk);   /* the 1541 sees it from now on, not before */
    iecbus.drv_bus[HOLD_UNIT] = want;
    iec_update_ports();
}

void amic64_autodrive_release(void)
{
    hold_data(0);
}

/* what the KERNAL does with CIA 1 for each byte: $ED92 to $ED9C (sending), $EE20 to $EE2D (receiving) */
static void kernal_timer(uint8_t high)
{
    cia1_store(0xdc07, high);
    cia1_store(0xdc0f, 0x19);
    cia1_read(0xdc0d);
}

int __wrap_serial_trap_send(void)
{
    int trapped = __real_serial_trap_send();
    if (trapped) kernal_timer(4);
    return trapped;
}

int __wrap_serial_trap_receive(void)
{
    int trapped = __real_serial_trap_receive();
    if (trapped) kernal_timer(1);
    return trapped;
}

/* the C64's KERNAL sends a byte under attention: LISTEN, TALK, a secondary address, UNLISTEN, UNTALK */
int __wrap_serial_trap_attention(void)
{
    uint8_t b = mem_read(0x95);              /* before: at UNLISTEN the command goes to the drive, and it may switch */
    int trapped = __real_serial_trap_attention();

    if (trapped) kernal_timer(4);
    if (b == 0x28 && trapped && amic64_autodrive_waiting()) hold_data(1);
    else if ((b & 0xf0) >= 0x20 && (b & 0xf0) <= 0x50) hold_data(0);     /* any other LISTEN or TALK, or the end */
    return trapped;
}

/* the names the channels were opened with: VICE's virtual drive forgets which buffer "#2" asked for */
#define NAME_MAX_LEN 8
static uint8_t open_name[16][NAME_MAX_LEN], open_len[16];

void __wrap_serial_iec_bus_open(unsigned int device, uint8_t secondary, void (*st_func)(uint8_t))
{
    if ((device & 15) == 8) open_len[secondary & 15] = 0;
    __real_serial_iec_bus_open(device, secondary, st_func);
}

void __wrap_serial_iec_bus_write(unsigned int device, uint8_t secondary, uint8_t data, void (*st_func)(uint8_t))
{
    if ((device & 15) == 8 && (secondary & 0xf0) == 0xf0 && open_len[secondary & 15] < NAME_MAX_LEN) {
        open_name[secondary & 15][open_len[secondary & 15]++] = data;
    }
    __real_serial_iec_bus_write(device, secondary, data, st_func);
}

int amic64_autodrive_custom(const uint8_t *b, unsigned int n)
{
    if (n >= 3 && b[0] == 'M' && b[1] == '-' && (b[2] == 'W' || b[2] == 'E' || b[2] == 'R')) return 1;
    if (n >= 3 && b[0] == 'B' && b[1] == '-' && b[2] == 'E') return 1;
    if (n >= 2 && b[0] == 'U' && ((b[1] >= '3' && b[1] <= '8') || (b[1] >= 'C' && b[1] <= 'H'))) return 1;
    if (n >= 1 && b[0] == '&') return 1;
    return 0;
}

/* the 1541 alone goes on by so many cycles: the C64 stands still meanwhile */
static void run_ahead(diskunit_context_t *u, CLOCK cycles)
{
    u->cpu->last_clk -= cycles;
    drive_cpu_execute_one(u, maincpu_clk);
}

/* on until the DOS has nothing to do: in its main loop, with no command waiting. At most two seconds of the
 * 1541's own time: starting up, or a first look at the disk */
static void settle(diskunit_context_t *u)
{
    int i;
    for (i = 0; i < 4000; i++) {
        unsigned int pc = u->cpu->cpu_regs.pc;
        if (pc >= 0xebe7 && pc < 0xec9e && u->drive_ram[0x255] == 0) return;
        run_ahead(u, 500);
    }
}

/* A command (secondary $6F) or a file name (OPEN, $Fn) into the 1541's command buffer, as its serial routine
 * leaves it. The 1541 sits in its idle loop, up to a millisecond away from looking for one, and the C64's next
 * would land on top of it. After a real UNLISTEN the DOS goes to $EBE7 with a fresh stack and looks at once: so
 * here too. */
static void dos_command(diskunit_context_t *u, const uint8_t *b, unsigned int n, uint8_t secondary)
{
    uint8_t *r = u->drive_ram;
    memcpy(r + 0x200, b, n);
    r[0xa3] = (uint8_t)n;            /* the command buffer's pointer: the DOS takes the length from it */
    r[0xa4] = 0x02;
    r[0x82] = 4;                     /* the command channel */
    r[0x83] = secondary & 0x0f;
    r[0x84] = secondary;
    r[0x85] = b[n - 1];
    r[0xf8] = 0;                     /* the last byte had EOI */
    r[0x255] = 1;                    /* a command is waiting */
    u->cpu->cpu_regs.sp = 0x45;
    u->cpu->cpu_regs.pc = 0xebe7;
    u->cpu->monitor_interface->set_bank_base(u);
}

/* the DOS in the drive is the 1541's or the 1541-II's: its main loop is where this looks for it */
static int dos_known(diskunit_context_t *u)
{
    static const uint8_t loop[6] = { 0x58, 0xad, 0x00, 0x18, 0x29, 0xe5 };
    const uint8_t *rom = u->cpud->read_base_tab_ptr[0xeb];
    return rom != NULL && !memcmp(rom + 0xebe7, loop, sizeof loop);
}

/* a buffer the program opened: the same one in the 1541, with what's in it */
static int dos_buffer(diskunit_context_t *u, unsigned int ch, const bufferinfo_t *p)
{
    static const uint8_t any[1] = { '#' };
    uint8_t *r = u->drive_ram;
    int named = open_len[ch] > 0 && open_name[ch][0] == '#';
    unsigned int c, b, at = p->bufptr & 255;

    dos_command(u, named ? open_name[ch] : any, named ? open_len[ch] : 1, (uint8_t)(0xf0 | ch));
    run_ahead(u, 100);
    settle(u);
    c = r[0x22b + ch];
    if (c == 0xff) return 0;
    c &= 15;
    b = c < 7 ? r[0xa7 + c] : 0xff;
    if (b > 4) return 0;
    memcpy(r + 0x300 + b * 256, p->buffer, 256);
    r[0x23e + c] = p->buffer[at];    /* the DOS has the next byte ready, and moves on after sending it */
    r[0x99 + 2 * b] = (uint8_t)at;
    return 1;
}

int __wrap_vdrive_command_execute(vdrive_t *vdrive, const uint8_t *buf, unsigned int length)
{
    diskunit_context_t *u = diskunit_context[0];
    char hex[3 * 12 + 1], line[160];
    unsigned int i, files = 0, buffers = 0, bad = 0;

    if (vdrive->unit != 8 || !amic64_autodrive_waiting() || length == 0 || length > 42 || u == NULL
        || !amic64_autodrive_custom(buf, length) || !dos_known(u)) {
        return __real_vdrive_command_execute(vdrive, buf, length);
    }
    drive_cpu_execute_one(u, maincpu_clk);
    settle(u);
    amic64_autodrive_handover();
    for (i = 0; i < 15; i++) {
        if (vdrive->buffers[i].mode == BUFFER_MEMORY_BUFFER) {
            buffers++;
            bad += !dos_buffer(u, i, &vdrive->buffers[i]);
        } else files += vdrive->buffers[i].mode != BUFFER_NOT_IN_USE;
    }
    dos_command(u, buf, length, 0x6f);
    hex[0] = 0;
    for (i = 0; i < length && i < 12; i++) sprintf(hex + 3 * i, "%02x ", buf[i]);
    snprintf(line, sizeof line, "drive 8: the true 1541 takes over: %s(%u bytes), %.1f s, %u buffers (%u not opened), %u files open",
             hex, length, (double)maincpu_clk / 985248.0, buffers, bad, files);
#ifdef AMIC64_APP
    Sys_Log("%s", line);
    Sys_OsdMessage("True 1541");
#else
    log_message(LOG_DEFAULT, "autodrive: %s", line);
#endif
    return CBMDOS_IPE_OK;
}
