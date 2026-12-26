/* AmiC64: program start. VICE's main_program with AmiC64's defaults in front of the user's words,
 * so a word the user gives wins (VICE takes the last one).
 * GPL-2.0-or-later, as VICE. */

#include "vice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "machine.h"
#include "main.h"
#include "resources.h"
#include "sysfile.h"

#include "amiga_sys.h"
#include "amic64_ui.h"

/* Two VICE calls wrapped at link time (-Wl,--wrap, CMakeLists.txt), VICE itself unchanged; both cost
 * seconds of every start with the drawer on the NAS, where each file operation is a network trip
 * (15 Dec 2026):
 * - setvbuf: VICE's log file is unbuffered (setbuf(f, NULL) in log.c), two or three network writes
 *   a line, 60 lines a start. Buffered instead; Sys_LogFlush writes it out with AmiC64.log.
 * - sysfile_load: VICE looks for a ROM for every drive type it knows (1540, 1571, 1581, CMD HD,
 *   the PET drives...), each one a search of PROGDIR: and PROGDIR:/data that finds nothing. AmiC64's
 *   drive 8 is a 1541-II or a 1541, so only those two are looked for. */
/* fopen: the logs (T:AmiC64.log, T:AmiC64-vice.log) are emptied and then held in append mode. A file
 * opened with "w" holds an exclusive lock, so Sys_LogFlush couldn't read it to copy it to the drawer
 * while it was open (A1200, 15 Dec 2026); one opened with "a" can be read meanwhile. */
FILE *__real_fopen(const char *name, const char *mode);
FILE *__wrap_fopen(const char *name, const char *mode)
{
    extern char Sys_LogT[], Sys_ViceLogT[];
    if (mode[0] == 'w' && (strcmp(name, Sys_LogT) == 0 || strcmp(name, Sys_ViceLogT) == 0)) {   /* the two logs only: a save state seeks back to write its sizes, which "a" would send to the end */
        FILE *f = __real_fopen(name, "w");
        if (f == NULL) {
            return NULL;
        }
        fclose(f);
        return __real_fopen(name, "a");
    }
    return __real_fopen(name, mode);
}

int __real_setvbuf(FILE *f, char *buf, int mode, size_t size);
int __wrap_setvbuf(FILE *f, char *buf, int mode, size_t size)
{
    if (mode == _IONBF && f != stdout && f != stderr && getenv("AMIC64_LOGFLUSH") == NULL) {
        buf = NULL;
        mode = _IOFBF;
        size = 16384;
    }
    return __real_setvbuf(f, buf, mode, size);
}

int __real_sysfile_load(const char *name, const char *subpath, uint8_t *dest, int minsize, int maxsize);
int __wrap_sysfile_load(const char *name, const char *subpath, uint8_t *dest, int minsize, int maxsize)
{
    if (name != NULL && subpath != NULL && strcmp(subpath, "DRIVES") == 0) {
        const char *a = NULL, *b = NULL;
        resources_get_string("DosName1541", &a);
        resources_get_string("DosName1541ii", &b);
        if (!(a != NULL && strcmp(name, a) == 0) && !(b != NULL && strcmp(name, b) == 0)) {
            return -1;
        }
    }
    return __real_sysfile_load(name, subpath, dest, minsize, maxsize);
}

/* start-up trace: one line per stage with the milliseconds since main() started, kept in memory;
 * with AMIC64_TRACE set (variable, any value) written to PROGDIR:AmiC64-trace.txt at the first frame
 * and when the menu opens */
static char trace_buf[4096];
static int trace_len;
static unsigned long trace_t0;

void amic64_trace(const char *what)
{
    unsigned long now = Sys_Micros();
    int n;

    if (trace_t0 == 0) trace_t0 = now ? now : 1;
    n = snprintf(trace_buf + trace_len, sizeof trace_buf - (size_t)trace_len, "%6lu ms  %s\n",
                 (now - trace_t0) / 1000, what);
    if (n > 0 && trace_len + n < (int)sizeof trace_buf) trace_len += n;
}

void amic64_trace_write(void);
void amic64_trace_atexit(void)
{
    extern void Sys_TimerClose(void);

    amic64_trace("exit");
    amic64_trace_write();
    Sys_TimerClose();                        /* the traces after the log's end opened it again */
}

void amic64_trace_write(void)
{
    FILE *f;

    if (getenv("AMIC64_TRACE") == NULL) {
        return;
    }
    f = fopen("PROGDIR:AmiC64-trace.txt", "w");
    if (f != NULL) {
        fwrite(trace_buf, 1, (size_t)trace_len, f);
        fclose(f);
    }
}

static const char ver[] __attribute__((used)) = "$VER: AmiC64 1.2.3 (26.12.2026) GPL-2.0";

/* -soundrate 22255: 444 samples per PAL C64 frame (19656 cycles at 985248 Hz), Arnold's Paula block
 * (VICE 3.10 draws every frame outside warp: no -refresh); -residsamp 0: reSID's fast sampling (the
 * high-quality option runs it at 2x, resid2x_engine.c). The model, SID and drive words come from the
 * prefs (amic64_ui_start). */
static const char *defaults[] = {
    "-sounddev", "ahi", "-soundrate", "22255", "-soundoutput", "1", "-residsamp", "0", "+logcolorize",
    /* KVICE's Amiga builds log nothing by default (log.c); AmiC64 keeps VICE's log for bug reports */
    "-logtofile", "-logfile", "T:AmiC64-vice.log"   /* copied to PROGDIR: with AmiC64.log (Sys_LogFlush) */
};
#define NDEF ((int)(sizeof(defaults) / sizeof(defaults[0])))

int main(int argc, char **argv)
{
    char **av = malloc(sizeof(char *) * (size_t)((argc > 0 ? argc : 1) + NDEF + 16));
    int i, n = 0, rc = 0;

    amic64_trace("main");
    {
        extern void amic64_trace_atexit(void);
        atexit(amic64_trace_atexit);          /* first in, so it runs last */
    }
    if (av == NULL) {
        return 20;
    }
    /* VICE writes its log itself (-logfile above); anything else on stderr goes nowhere (a Workbench
     * start has no console, and the log file is locked by VICE) */
    freopen("NIL:", "w", stderr);
    Sys_LogOpen();
    Sys_LogStart(argc);
    amic64_trace("log open");
    av[n++] = argc < 1 ? "AmiC64" : argv[0];   /* Workbench start: argv is the WBStartup message */
    for (i = 0; i < NDEF; i++) {
        extern char Sys_ViceLogT[];
        av[n++] = strcmp(defaults[i], "T:AmiC64-vice.log") ? (char *)defaults[i] : Sys_ViceLogT;   /* this copy's own (Sys_Tag) */
    }
    {   /* test aid: AMIC64_VICEARG=<one VICE word>, e.g. -VICIIvcache */
        const char *x = getenv("AMIC64_VICEARG");
        if (x != NULL && *x) av[n++] = (char *)x;
    }
    /* the icons or Shell words, the prefs, the ROM check; the model, SID and drive words for VICE */
    n = amic64_ui_start(argc, argv, av, n, &rc);
    amic64_trace("start: settings and ROM check done");
    if (n < 0) {
        Sys_LogClose();
        return rc;
    }
    av[n] = NULL;
    amic64_trace("main: calling main_program");
    i = main_program(n, av);
    amic64_trace("main: main_program returned");
    return i;
}

void main_exit(void)
{
    log_message(LOG_DEFAULT, "\nExiting...");
    machine_shutdown();
}
