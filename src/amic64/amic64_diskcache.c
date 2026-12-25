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
 * If the real file can't be written (the NAS gone, the disk full), the copy is kept and tried again at the
 * next of those moments, and the user is told. At quit a requester offers another try; if that's no good
 * either, the copy stays in T: under a name the next start won't write over (24 Dec 2026).
 *
 * Link-time wraps: -Wl,--wrap=zfile_fopen -Wl,--wrap=zfile_fclose (fsimage.c opens images with these).
 * AMIC64_NODISKCACHE (an AmigaDOS variable) turns it off. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include "zlib.h"

#include "amiga_sys.h"

FILE *__real_zfile_fopen(const char *name, const char *mode);
int __real_zfile_fclose(FILE *stream);
const char *amic64_disks_flush(void);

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
    int unsaved;             /* the last write back failed: the copy is the only one with the game's changes */
};

static struct dcache dc[DC_MAX];
static int dc_init, dc_off;
int amic64_disks_warn;       /* a write back failed and nobody has been told yet (the host shows it) */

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

/* the copy over the real file, if it changed: written beside it first, then renamed over it. 0: it couldn't be */
static int write_back_try(struct dcache *d)
{
    char tmp[DC_PATH + 16];
    unsigned long c, t0;
    if (d->ro || !d->real[0]) return 1;
    if (d->open) fflush(d->open);
    c = file_crc(d->copy);
    if (c == d->crc) return 1;
    t0 = Sys_Micros();
    sprintf(tmp, "%.*s.amic64", DC_PATH - 1, d->real);
    if (!copy_file(d->copy, tmp, NULL)) {
        Sys_Log("disk: can't write %s back (%ld)", d->real, (long)IoErr());
        return 0;
    }
    if (!DeleteFile((STRPTR)d->real) && IoErr() != ERROR_OBJECT_NOT_FOUND) {
        Sys_Log("disk: can't replace %s (%ld)", d->real, (long)IoErr());
        DeleteFile((STRPTR)tmp);             /* the old one is still there, and the copy in T: */
        return 0;
    }
    if (!Rename((STRPTR)tmp, (STRPTR)d->real)) {
        Sys_Log("disk: can't write %s back: the new copy is %s", d->real, tmp);
        return 0;
    }
    d->crc = c;
    real_stat(d->real, &d->size, &d->mtime, NULL);
    Sys_Log("disk: written back to %s in %lu ms", d->real, (Sys_Micros() - t0) / 1000);
    return 1;
}

static int write_back(struct dcache *d)
{
    int ok = write_back_try(d);
    if (!ok && !d->unsaved) amic64_disks_warn = 1;
    d->unsaved = !ok;
    return ok;
}

/* the copy, with changes that can't go back to the real file, under a name of its own that stays in T: */
static void keep_copy(struct dcache *d, char *kept, int len)
{
    const char *base = (const char *)FilePart((STRPTR)d->real);
    int n;
    for (n = 1; n < 100; n++) {
        BPTR l;
        snprintf(kept, (size_t)len, "T:Unsaved %d %.70s", n, base);
        if ((l = Lock((STRPTR)kept, SHARED_LOCK)) != 0) { UnLock(l); continue; }
        if (Rename((STRPTR)d->copy, (STRPTR)kept)) {
            Sys_Log("disk: %s couldn't be saved: the changed disk is %s", d->real, kept);
            return;
        }
        break;
    }
    snprintf(kept, (size_t)len, "%s", d->copy);
    Sys_Log("disk: %s couldn't be saved: the changed disk is %s", d->real, kept);
}

/* quitting: the last chance for this copy */
static void last_write_back(struct dcache *d)
{
    char kept[108];
    while (!write_back(d)) {
        extern void amic64_host_shut(void);
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"AmiC64",
            (STRPTR)"The game saved to its disk, but AmiC64 can't write\n%s.\n\nIs its drive or network there, with room on it?",
            (STRPTR)"Try again|Give up" };
        if (getenv("AMIC64_FRAMES") == NULL) {   /* a test run: nobody there to answer */
            amic64_host_shut();                  /* our screen may still be in front */
            if (EasyRequest(NULL, &es, NULL, (APTR)d->real) == 1) continue;
        }
        keep_copy(d, kept, (int)sizeof kept);
        if (getenv("AMIC64_FRAMES") == NULL) {
            struct EasyStruct ek = { sizeof(struct EasyStruct), 0, (STRPTR)"AmiC64",
                (STRPTR)"The disk with the game's save is still in memory:\n%s\n\nCopy it somewhere safe before you switch off or reset.",
                (STRPTR)"OK" };
            EasyRequest(NULL, &ek, NULL, (APTR)kept);
        }
        d->real[0] = 0;
        return;
    }
    DeleteFile((STRPTR)d->copy);
    d->real[0] = 0;
}

static void dc_exit(void)
{
    int i;
    dc_init = 2;
    for (i = 0; i < DC_MAX; i++) {
        if (!dc[i].real[0]) continue;
        if (dc[i].open) write_back(&dc[i]);   /* VICE closes it after this, and the close wrap ends it */
        else last_write_back(&dc[i]);
    }
}

/* every disk a game wrote to: back to its file now. The name of the first that couldn't be, NULL if all's well */
const char *amic64_disks_flush(void)
{
    const char *bad = NULL;
    int i;
    for (i = 0; i < DC_MAX; i++) {
        if (!dc[i].real[0] || !((dc[i].open && dc[i].writing) || dc[i].unsaved)) continue;
        if (!write_back(&dc[i]) && bad == NULL) bad = (const char *)FilePart((STRPTR)dc[i].real);
    }
    return bad;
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
        char kept[108];
        if (d->unsaved) keep_copy(d, kept, (int)sizeof kept);
        else DeleteFile((STRPTR)d->copy);
        d->real[0] = 0;
        d->unsaved = 0;
        d = NULL;
    }
    if (d == NULL) {
        for (i = 0; i < DC_MAX && slot < 0; i++) if (!dc[i].real[0]) slot = i;
        for (i = 0; i < DC_MAX && slot < 0; i++) {   /* full: the first one that's closed (written back) */
            if (!dc[i].open && write_back(&dc[i])) { DeleteFile((STRPTR)dc[i].copy); dc[i].real[0] = 0; slot = i; }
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
        d->unsaved = 0;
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
            if (dc_init == 2) last_write_back(&dc[i]);   /* after dc_exit */
            else if (dc[i].writing) write_back(&dc[i]);
            dc[i].writing = 0;
            break;
        }
    }
    return r;
}
