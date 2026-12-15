/* AmiC64 - disk images worked on in T: (15 Dec 2026)
 *
 * VICE reads a disk image a sector at a time, seeking all over it. From the NAS (SMB) every seek is a
 * trip over the network: Musketeer took 15.3 s to start from the NAS and 2.4 s with its .d64 in RAM
 * (A1200, PiStorm32). So the first time VICE opens a disk image, the whole file is copied to T: in one
 * read and VICE gets the copy. Nothing above this changes: VICE keeps the real name, so the menu, game
 * prefs, save states and disk sets all see the real file.
 *
 * A game that writes to its disk writes to the copy. The copy goes back over the real file when VICE
 * closes the image (eject, another disk, quit) and when the menu opens, and only if it changed (CRC).
 * A copy is used again while the real file's size and date stay as they were.
 *
 * Link-time wraps: -Wl,--wrap=zfile_fopen -Wl,--wrap=zfile_fclose (fsimage.c opens images with these).
 * AMIC64_NODISKCACHE (an AmigaDOS variable) turns it off. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <proto/dos.h>
#include "zlib.h"

#include "amiga_sys.h"

FILE *__real_zfile_fopen(const char *name, const char *mode);
int __real_zfile_fclose(FILE *stream);
void amic64_disks_flush(void);

#define DC_MAX 8
#define DC_PATH 512

struct dcache {
    char real[DC_PATH];      /* the image itself */
    char copy[32];           /* T:AmiC64-diskN.ext */
    long size;               /* the real file's size and date when copied (or last written back) */
    long mtime;
    unsigned long crc;       /* the copy's CRC when it last matched the real file */
    FILE *open;              /* VICE's handle on the copy, NULL when closed */
    int writing;             /* opened read/write */
    int ro;                  /* the real file can't be written: the copy is never written back */
};

static struct dcache dc[DC_MAX];
static int dc_init, dc_off;

static int disk_ext(const char *name)
{
    static const char *const exts[] = { "d64", "d71", "d81", "d80", "d82", "g64", "g71", "x64", "p64", "d67",
        "d1m", "d2m", "d4m", NULL };
    const char *dot = strrchr(name, '.');
    int i;
    if (dot == NULL || strlen(dot + 1) != 3) return 0;
    for (i = 0; exts[i]; i++) {
        if (tolower((unsigned char)dot[1]) == exts[i][0] && tolower((unsigned char)dot[2]) == exts[i][1]
            && tolower((unsigned char)dot[3]) == exts[i][2]) return 1;
    }
    return 0;
}

static int in_ram(const char *name)
{
    return !strncasecmp(name, "T:", 2) || !strncasecmp(name, "RAM:", 4);
}

static int real_stat(const char *name, long *size, long *mtime, int *ro)
{
    struct stat st;
    if (stat(name, &st) != 0) return 0;
    *size = (long)st.st_size;
    *mtime = (long)st.st_mtime;
    if (ro) *ro = (st.st_mode & S_IWUSR) == 0;
    return 1;
}

/* the whole file from one to the other in big reads; the CRC of what was copied in *crc */
static int copy_file(const char *from, const char *to, unsigned long *crc)
{
    BPTR in, out;
    LONG n;
    int ok = 1;
    char *buf = malloc(65536);
    unsigned long c = crc32(0L, Z_NULL, 0);
    if (buf == NULL) return 0;
    if ((in = Open((STRPTR)from, MODE_OLDFILE)) == 0) { free(buf); return 0; }
    if ((out = Open((STRPTR)to, MODE_NEWFILE)) == 0) { Close(in); free(buf); return 0; }
    while ((n = Read(in, buf, 65536)) > 0) {
        c = crc32(c, (const Bytef *)buf, (uInt)n);
        if (Write(out, buf, n) != n) { ok = 0; break; }
    }
    if (n < 0) ok = 0;
    Close(in);
    Close(out);
    free(buf);
    if (!ok) DeleteFile((STRPTR)to);
    else if (crc) *crc = c;
    return ok;
}

static unsigned long file_crc(const char *name)
{
    BPTR in;
    LONG n;
    char *buf = malloc(65536);
    unsigned long c = crc32(0L, Z_NULL, 0);
    if (buf == NULL) return 0;
    if ((in = Open((STRPTR)name, MODE_OLDFILE)) != 0) {
        while ((n = Read(in, buf, 65536)) > 0) c = crc32(c, (const Bytef *)buf, (uInt)n);
        Close(in);
    }
    free(buf);
    return c;
}

/* the copy over the real file, if it changed: written beside it first, then renamed over it */
static void write_back(struct dcache *d)
{
    char tmp[DC_PATH + 16];
    unsigned long c, t0;
    if (d->ro || !d->real[0]) return;
    if (d->open) fflush(d->open);
    c = file_crc(d->copy);
    if (c == d->crc) return;
    t0 = Sys_Micros();
    sprintf(tmp, "%.*s.amic64", DC_PATH - 1, d->real);
    if (!copy_file(d->copy, tmp, NULL)) {
        Sys_Log("disk: can't write %s back (%ld)", d->real, (long)IoErr());
        return;
    }
    DeleteFile((STRPTR)d->real);
    if (!Rename((STRPTR)tmp, (STRPTR)d->real)) {
        Sys_Log("disk: can't write %s back: the new copy is %s", d->real, tmp);
        return;
    }
    d->crc = c;
    real_stat(d->real, &d->size, &d->mtime, NULL);
    Sys_Log("disk: written back to %s in %lu ms", d->real, (Sys_Micros() - t0) / 1000);
}

static void dc_exit(void)
{
    int i;
    dc_init = 2;
    for (i = 0; i < DC_MAX; i++) {
        if (!dc[i].real[0]) continue;
        write_back(&dc[i]);
        if (!dc[i].open) { DeleteFile((STRPTR)dc[i].copy); dc[i].real[0] = 0; }
        /* still open: VICE closes it after this (machine_shutdown), and the close wrap ends it */
    }
}

void amic64_disks_flush(void)
{
    int i;
    for (i = 0; i < DC_MAX; i++) if (dc[i].real[0] && dc[i].open && dc[i].writing) write_back(&dc[i]);
}

FILE *__wrap_zfile_fopen(const char *name, const char *mode)
{
    struct dcache *d = NULL;
    long size, mtime;
    int i, ro, write_mode, slot = -1;
    FILE *f;
    unsigned long t0;

    if (!dc_init) {
        dc_init = 1;
        dc_off = getenv("AMIC64_NODISKCACHE") != NULL;
        atexit(dc_exit);
    }
    if (dc_off || name == NULL || !disk_ext(name) || in_ram(name) || strlen(name) >= DC_PATH
        || !real_stat(name, &size, &mtime, &ro)) {
        return __real_zfile_fopen(name, mode);
    }
    write_mode = strchr(mode, 'w') != NULL || strchr(mode, '+') != NULL;
    if (write_mode && ro) return NULL;       /* as VICE would: it opens the image read-only instead */
    for (i = 0; i < DC_MAX; i++) {
        if (dc[i].real[0] && !strcmp(dc[i].real, name)) { d = &dc[i]; break; }
    }
    if (d != NULL && d->open) return __real_zfile_fopen(name, mode);   /* open twice: the real file */
    if (d != NULL && (d->size != size || d->mtime != mtime)) {         /* changed by something else */
        DeleteFile((STRPTR)d->copy);
        d->real[0] = 0;
        d = NULL;
    }
    if (d == NULL) {
        for (i = 0; i < DC_MAX && slot < 0; i++) if (!dc[i].real[0]) slot = i;
        for (i = 0; i < DC_MAX && slot < 0; i++) {   /* full: the first one that's closed (written back) */
            if (!dc[i].open) { write_back(&dc[i]); DeleteFile((STRPTR)dc[i].copy); dc[i].real[0] = 0; slot = i; }
        }
        if (slot < 0) return __real_zfile_fopen(name, mode);
        d = &dc[slot];
        { extern char Sys_Tag[]; sprintf(d->copy, "T:AmiC64%s-disk%d%s", Sys_Tag, slot, strrchr(name, '.')); }
        t0 = Sys_Micros();
        if (!copy_file(name, d->copy, &d->crc)) {
            Sys_Log("disk: can't copy %s to %s, used as it is", name, d->copy);
            return __real_zfile_fopen(name, mode);
        }
        strcpy(d->real, name);
        d->size = size;
        d->mtime = mtime;
        d->ro = ro;
        Sys_Log("disk: %s worked on in %s (%ld bytes, %lu ms)", name, d->copy, size, (Sys_Micros() - t0) / 1000);
    }
    f = __real_zfile_fopen(d->copy, mode);
    if (f == NULL) return __real_zfile_fopen(name, mode);
    d->open = f;
    d->writing = write_mode;
    return f;
}

int __wrap_zfile_fclose(FILE *stream)
{
    int i, r = __real_zfile_fclose(stream);
    for (i = 0; i < DC_MAX; i++) {
        if (dc[i].real[0] && dc[i].open == stream) {
            dc[i].open = NULL;
            if (dc[i].writing) write_back(&dc[i]);
            dc[i].writing = 0;
            if (dc_init == 2) { DeleteFile((STRPTR)dc[i].copy); dc[i].real[0] = 0; }   /* after dc_exit */
            break;
        }
    }
    return r;
}
