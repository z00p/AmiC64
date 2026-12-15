/* AmiC64 phase 2: wall time of a whole run, printed at exit (the run ends itself with -limitcycles).
 * With the frames hash (kvice_framecheck.c) this gives the speed and proves the emulation matches the PC. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

static struct timeval amic64_t0;

#include <proto/exec.h>
#include <dos/dosextens.h>

static void amic64_bench_end(void)
{
    struct timeval t1;
    long ms;
    /* only from a shell (the test scripts): from Workbench the printf opened an empty output window at exit */
    if (!((struct Process *)FindTask(NULL))->pr_CLI) return;
    gettimeofday(&t1, NULL);
    ms = (t1.tv_sec - amic64_t0.tv_sec) * 1000L + (t1.tv_usec - amic64_t0.tv_usec) / 1000L;
    printf("amic64bench: wall %ld ms\n", ms);
    fflush(stdout);
}

/* libnix's getenv() does not see AmigaDOS variables (SetEnv / Set), so KVICE's test switches
 * (KVICE_DUMPSCREEN etc.) were never read on the Amiga: ask dos.library instead. */
#include <proto/dos.h>

char *getenv(const char *name)
{
    static char buf[4][256];
    static int next = 0;
    char *b = buf[next];

    next = (next + 1) & 3;
    if (GetVar((STRPTR)name, (STRPTR)b, sizeof(buf[0]), 0) < 0) {
        return NULL;
    }
    return b;
}

__attribute__((constructor)) static void amic64_bench_start(void)
{
    gettimeofday(&amic64_t0, NULL);
    atexit(amic64_bench_end);
}
