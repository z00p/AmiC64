/* AmiC64 - games in .zip files (31 Dec 2026)
 *
 * VICE hands a .zip to the Unix program "unzip", which isn't there, and gives up without a word on the screen (a user's
 * report: "AmiC64 gets stuck"). Here a .zip picked as the disk, cartridge, program or tape is opened by us: the
 * C64 files in it are unpacked into a drawer of their own,
 *     Unzipped/<the zip's name>/
 * and the first one goes in. The drawer stays: a game that saves to its disk saves into the copy there, and a save
 * state finds its disk again. A file that's already there is never unpacked over, so those saves are safe. Deleting
 * the drawer brings the originals back.
 *
 * Which files: the slot's own kind first (a disk for Drive 8), else cartridge, disk, program, tape. All of that
 * kind, up to 16; from a bigger zip only the first and the other disks of its set. A game with a .zip for each disk
 * ("Game (Disk 1).zip", "Game (Disk 2).zip") gets them all in one drawer, so that disk swaps work.
 *
 * The .zip is read whole, start to end: on a network drive every seek costs a read through the file. It's a stranger's
 * file, so every length and offset in it is checked. Stored and deflated files only; no passwords, no Zip64.
 *
 * On the PC: tools/phase2/zip_test.sh. GPL-2.0-or-later, as VICE. */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <zlib.h>

#include "amic64_zip.h"

#ifdef AMIC64_APP
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "amiga_sys.h"
#define ZIP_LIST SYS_DISKS
#else
#include <dirent.h>
#define ZIP_LIST 16
#define Sys_Log(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

#define ZIP_PATH 256                         /* SYS_PATH */
#define ZIP_NAME 100                         /* the longest file name made (AmigaDOS: 107 at most) */
#define ZIP_MAX (48L * 1024 * 1024)          /* the biggest .zip read, and the biggest file unpacked */
#define ZIP_FILES 4096                       /* C64 files looked at in one .zip */

const char *amic64_zip_root = "PROGDIR:Unzipped";   /* the menu's file requester knows the name too (amiga_menu.c) */
int amic64_zip_limit;                        /* tests: the file system's longest name (0: find out) */

struct zfile {
    char name[ZIP_NAME + 1];                 /* as it's going to be called */
    const uint8_t *path;                     /* its whole path in the .zip */
    int plen, kind, rank;
    uint32_t crc, csize, usize, off;
    int method, flags;
};

struct zip {
    char name[ZIP_PATH];
    uint8_t *buf;
    long len, base;                          /* base: what's in front of the .zip (a self-extracting one) */
    uint32_t id;                             /* CRC of its directory */
    struct zfile *f;
    int n;
    int order;                               /* the disk number in its name, for a .zip a disk */
};

enum { ZIP_OK, ZIP_BAD, ZIP_BIG, ZIP_LOCKED, ZIP_METHOD, ZIP_EMPTY, ZIP_WRITE, ZIP_GONE };

/* ---- names ---- */

static const struct { const char *ext; int kind, rank; } kinds[] = {
    { ".d64", 1, 0 }, { ".g64", 1, 1 }, { ".x64", 1, 2 }, { ".d71", 1, 3 }, { ".d81", 1, 4 },
    { ".crt", 0, 0 }, { ".prg", 2, 0 }, { ".p00", 2, 1 }, { ".t64", 2, 2 }, { ".tap", 3, 0 }, { NULL, 0, 0 }
};

static const char *file_part(const char *path)
{
    const char *p = path + strlen(path);
    while (p > path && p[-1] != '/' && p[-1] != ':') p--;
    return p;
}

static int has_ext(const char *name, const char *ext)
{
    const char *dot = strrchr(file_part(name), '.');
    return dot != NULL && !strcasecmp(dot, ext);
}

int amic64_zip_is(const char *name) { return has_ext(name, ".zip"); }

/* the other archives people have games in: they can't be opened, and the menu says so */
int amic64_zip_other(const char *name)
{
    static const char *const ext[] = { ".7z", ".rar", ".lha", ".lzh", ".lzx", ".tar", ".tgz", ".zoo", ".arc", ".arj", ".dms", NULL };
    int i;
    for (i = 0; ext[i]; i++) if (has_ext(name, ext[i])) return 1;
    return 0;
}

/* where a's disk number or letter is (b: another file of what may be the same set): its value (1..), *at its offset,
 * *len its length; 0 if none. See the disk sets in amic64_ui.c. */
int amic64_disk_mark(const char *a, const char *b, int *at, int *len)
{
    int l = 0, i, va = 0, vb = 0, la = 0, lb = 0;
    char pre[16];
    while (a[l] && tolower((unsigned char)a[l]) == tolower((unsigned char)b[l])) l++;
    while (l > 0 && isdigit((unsigned char)a[l - 1]) && isdigit((unsigned char)b[l - 1])) l--;
    if (isdigit((unsigned char)a[l]) && isdigit((unsigned char)b[l])) {
        while (isdigit((unsigned char)a[l + la]) && la < 9) va = va * 10 + a[l + la++] - '0';
        while (isdigit((unsigned char)b[l + lb]) && lb < 9) vb = vb * 10 + b[l + lb++] - '0';
        if (va == 0 || vb == 0 || va > 99 || vb > 99) return 0;
    } else if (isalpha((unsigned char)a[l]) && isalpha((unsigned char)b[l])) {
        va = tolower((unsigned char)a[l]) - 'a' + 1; vb = tolower((unsigned char)b[l]) - 'a' + 1;
        la = lb = 1;
        if (va > 8 || vb > 8 || isalnum((unsigned char)a[l + 1]) || isalnum((unsigned char)b[l + 1])) return 0;
    } else return 0;
    if (va == vb || strcasecmp(a + l + la, b + l + lb)) return 0;   /* the rest (and the extension) the same */
    /* the word before it: up to 15 letters back, past spaces, _ - ( [ */
    i = l;
    while (i > 0 && strchr(" _-([", a[i - 1])) i--;
    {
        int e = i, s = i, k;
        while (s > 0 && isalpha((unsigned char)a[s - 1]) && e - s < 15) s--;
        for (k = 0; k < e - s; k++) pre[k] = (char)tolower((unsigned char)a[s + k]);
        pre[e - s] = 0;
        if (!strcmp(pre, "disk") || !strcmp(pre, "disc") || !strcmp(pre, "side") || !strcmp(pre, "part")
            || !strcmp(pre, "dsk") || (pre[0] && !pre[1] && strchr("sd", pre[0]) && (s == 0 || !isalnum((unsigned char)a[s - 1])))
            || (strlen(pre) > 4 && (!strcmp(pre + strlen(pre) - 4, "disk") || !strcmp(pre + strlen(pre) - 4, "side")))) {
            *at = l; *len = la; return va;
        }
    }
    if (!strncmp(a + l + la, " of ", 4) || !strncmp(a + l + la, " OF ", 4)) { *at = l; *len = la; return va; }
    if (la == 1 && isalpha((unsigned char)a[l]) && l > 0 && (a[l - 1] == '-' || a[l - 1] == '_') && a[l + 1] == '.') {
        *at = l; *len = la; return va;       /* "game-a.d64", "game_b.d64" */
    }
    return 0;
}

/* "2" before "10", letters without case */
static int name_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            int la = 0, lb = 0, c;
            while (*a == '0') a++;
            while (*b == '0') b++;
            while (isdigit((unsigned char)a[la])) la++;
            while (isdigit((unsigned char)b[lb])) lb++;
            if (la != lb) return la - lb;
            if ((c = strncmp(a, b, (size_t)la)) != 0) return c;
            a += la; b += la;
        } else {
            int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
            if (x != y) return x - y;
            a++; b++;
        }
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int file_cmp(const void *pa, const void *pb)
{
    const struct zfile *a = pa, *b = pb;
    int c;
    if (a->kind != b->kind) return a->kind - b->kind;
    if (a->rank != b->rank) return a->rank - b->rank;
    if ((c = name_cmp(a->name, b->name)) != 0) return c;
    return a->path < b->path ? -1 : a->path > b->path;
}

/* a name AmigaDOS takes: from in, at most max characters, an extension kept */
static void clean_name(char *out, const char *in, int len, int max)
{
    int i, n = 0, e = len;
    while (len > 0 && in[0] == ' ') { in++; len--; e--; }
    while (e > 0 && len - e < 5 && in[e - 1] != '.') e--;
    e = e > 1 && in[e - 1] == '.' && len - e < 5 ? len - e + 1 : 0;     /* the extension's length, with its dot */
    if (e >= max) e = 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)in[i];
        if (n >= max - e && i < len - e) i = len - e, c = (unsigned char)in[i];
        if (n >= max) break;
        out[n++] = c < 32 || c > 126 || strchr("/:\\\"*?#%|<>`~'", c) != NULL ? '_' : (char)c;
    }
    if (n == 0) out[n++] = '_';
    out[n] = 0;
}

/* ---- the .zip ---- */

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

static void zip_free(struct zip *z)
{
    free(z->buf);
    free(z->f);
    z->buf = NULL;
    z->f = NULL;
    z->n = 0;
}

/* its directory: the C64 files in it, sorted by kind and name */
static int zip_parse(struct zip *z)
{
    const uint8_t *b = z->buf;
    long e, cd, cdsize, p;
    int i, n, dup;

    for (e = z->len - 22; e >= 0 && e >= z->len - 22 - 65535; e--) {
        if (le32(b + e) == 0x06054b50UL && e + 22 + (long)le16(b + e + 20) <= z->len) break;
    }
    if (e < 0 || e < z->len - 22 - 65535) return ZIP_BAD;
    n = (int)le16(b + e + 10);
    if (n == 0xffff || le32(b + e + 12) > (uint32_t)e || le32(b + e + 16) > (uint32_t)e) return ZIP_BAD;   /* Zip64 too */
    cdsize = (long)le32(b + e + 12);
    cd = (long)le32(b + e + 16);
    if (cd + cdsize > e) return ZIP_BAD;
    z->base = e - cdsize - cd;
    p = z->base + cd;
    z->id = (uint32_t)crc32(crc32(0L, Z_NULL, 0), b + p, (uInt)cdsize);
    if (n > ZIP_FILES) z->f = malloc(sizeof *z->f * ZIP_FILES);
    else z->f = malloc(sizeof *z->f * (size_t)(n + 1));
    if (z->f == NULL) return ZIP_BIG;
    z->n = 0;
    for (i = 0; i < n && z->n < ZIP_FILES; i++) {
        struct zfile *f = &z->f[z->n];
        const char *path;
        int nlen, s, k;
        char ext[5];
        if (e - p < 46 || le32(b + p) != 0x02014b50UL) return ZIP_BAD;
        nlen = (int)le16(b + p + 28);
        if (e - p < 46L + nlen + (long)le16(b + p + 30) + (long)le16(b + p + 32)) return ZIP_BAD;
        path = (const char *)b + p + 46;
        f->path = b + p + 46;
        f->plen = nlen;
        f->flags = (int)le16(b + p + 8);
        f->method = (int)le16(b + p + 10);
        f->crc = le32(b + p + 16);
        f->csize = le32(b + p + 20);
        f->usize = le32(b + p + 24);
        f->off = le32(b + p + 42);
        p += 46L + nlen + (long)le16(b + p + 30) + (long)le16(b + p + 32);
        for (s = nlen; s > 0 && path[s - 1] != '/' && path[s - 1] != '\\'; s--) ;
        if (nlen - s < 5) continue;                              /* a drawer, or no name in front of .xxx */
        if (path[s] == '.' && path[s + 1] == '_') continue;      /* the Mac's own */
        memcpy(ext, path + nlen - 4, 4);
        ext[4] = 0;
        for (k = 0; kinds[k].ext && strcasecmp(kinds[k].ext, ext); k++) ;
        if (!kinds[k].ext || f->usize == 0) continue;
        f->kind = kinds[k].kind;
        f->rank = kinds[k].rank;
        clean_name(f->name, path + s, nlen - s, ZIP_NAME);
        z->n++;
    }
    if (z->n == 0) return ZIP_EMPTY;
    qsort(z->f, (size_t)z->n, sizeof *z->f, file_cmp);
    for (i = 1, dup = 0; i < z->n; i++) if (!strcasecmp(z->f[i].name, z->f[i - 1].name)) dup = 1;
    if (dup) {                               /* "Disk 1/GAME.D64", "Disk 2/GAME.D64": the drawers are part of the names */
        for (i = 0; i < z->n; i++) {
            char t[ZIP_NAME * 2];
            int k, from = z->f[i].plen > (int)sizeof t ? z->f[i].plen - (int)sizeof t : 0, len = z->f[i].plen - from;
            for (k = 0; k < len; k++) {
                char c = (char)z->f[i].path[from + k];
                t[k] = c == '/' || c == '\\' ? ' ' : c;
            }
            /* too long: the end says which one it is */
            k = len > ZIP_NAME ? len - ZIP_NAME : 0;
            clean_name(z->f[i].name, t + k, len - k, ZIP_NAME);
        }
        qsort(z->f, (size_t)z->n, sizeof *z->f, file_cmp);
    }
    return ZIP_OK;
}

/* one file of it, unpacked into memory (free it) */
static int zip_unpack(const struct zip *z, const struct zfile *f, uint8_t **out)
{
    const uint8_t *b = z->buf;
    uint32_t left = (uint32_t)(z->len - z->base), at = f->off;
    uint8_t *d;
    z_stream s;
    int r;

    *out = NULL;
    if (f->flags & 1) return ZIP_LOCKED;
    if (f->method != 0 && f->method != 8) return ZIP_METHOD;
    if (f->usize > (uint32_t)ZIP_MAX) return ZIP_BIG;
    if (at > left || left - at < 30 || le32(b + z->base + at) != 0x04034b50UL) return ZIP_BAD;
    left -= at + 30;
    b += z->base + at + 30;
    at = le16(b - 4) + le16(b - 2);          /* the name and the extra field again */
    if (at > left || f->csize > left - at) return ZIP_BAD;
    b += at;
    if ((d = malloc(f->usize)) == NULL) return ZIP_BIG;
    if (f->method == 0) {
        if (f->csize != f->usize) { free(d); return ZIP_BAD; }
        memcpy(d, b, f->usize);
    } else {
        memset(&s, 0, sizeof s);
        if (inflateInit2(&s, -MAX_WBITS) != Z_OK) { free(d); return ZIP_BIG; }
        s.next_in = (Bytef *)b;
        s.avail_in = (uInt)f->csize;
        s.next_out = d;
        s.avail_out = (uInt)f->usize;
        r = inflate(&s, Z_FINISH);
        inflateEnd(&s);
        if (r != Z_STREAM_END || s.avail_out != 0) { free(d); return ZIP_BAD; }
    }
    if ((uint32_t)crc32(crc32(0L, Z_NULL, 0), d, (uInt)f->usize) != f->crc) { free(d); return ZIP_BAD; }
    *out = d;
    return ZIP_OK;
}

/* ---- files ---- */

static long file_size(const char *name)      /* -1: not there */
{
    struct stat st;
    return stat(name, &st) == 0 ? (long)st.st_size : -1L;
}

static int file_read(const char *name, uint8_t *buf, long len)
{
#ifdef AMIC64_APP
    BPTR fh = Open((STRPTR)name, MODE_OLDFILE);
    int ok = fh && Read(fh, buf, len) == len;
    if (fh) Close(fh);
#else
    FILE *fh = fopen(name, "rb");
    int ok = fh && fread(buf, 1, (size_t)len, fh) == (size_t)len;
    if (fh) fclose(fh);
#endif
    return ok;
}

/* under another name first: a file that's there is always a whole one */
static int file_write(const char *dir, const char *name, const uint8_t *buf, long len)
{
    char tmp[ZIP_PATH], to[ZIP_PATH];
    int ok;
    if (snprintf(tmp, sizeof tmp, "%s/unpacking", dir) >= (int)sizeof tmp || snprintf(to, sizeof to, "%s/%s", dir, name) >= (int)sizeof to) return 0;
#ifdef AMIC64_APP
    {
        BPTR fh = Open((STRPTR)tmp, MODE_NEWFILE);
        ok = fh && Write(fh, (APTR)buf, len) == len;
        if (fh && !Close(fh)) ok = 0;
        if (ok && !Rename((STRPTR)tmp, (STRPTR)to)) ok = 0;
        if (!ok) DeleteFile((STRPTR)tmp);
    }
#else
    {
        FILE *fh = fopen(tmp, "wb");
        ok = fh && fwrite(buf, 1, (size_t)len, fh) == (size_t)len;
        if (fh && fclose(fh)) ok = 0;
        if (ok && rename(tmp, to)) ok = 0;
        if (!ok) remove(tmp);
    }
#endif
    return ok;
}

static void make_dir(const char *name)
{
#ifdef AMIC64_APP
    Sys_MakeDir(name);
#else
    mkdir(name, 0777);
#endif
}

/* the longest file name this drawer takes: 30 on the Amiga's old file systems, which cut a longer one short
 * without a word, and with it the .d64 at its end */
static int name_limit(const char *dir)
{
    if (amic64_zip_limit) return amic64_zip_limit;
#ifdef AMIC64_APP
    {
        static const char probe[] = "a name of more than thirty characters.tmp";
        char p[ZIP_PATH];
        struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
        BPTR l;
        int ok = 0;
        if (snprintf(p, sizeof p, "%s/%s", dir, probe) < (int)sizeof p && (l = Open((STRPTR)p, MODE_NEWFILE)) != 0) {
            Close(l);
            if (fib && (l = Lock((STRPTR)p, SHARED_LOCK)) != 0) {
                ok = Examine(l, fib) && !strcasecmp((const char *)fib->fib_FileName, probe);
                UnLock(l);
            }
            DeleteFile((STRPTR)p);
        }
        if (fib) FreeDosObject(DOS_FIB, fib);
        return ok ? ZIP_NAME : 30;
    }
#else
    (void)dir;
    return ZIP_NAME;
#endif
}

static int zip_load(struct zip *z)
{
    long len = file_size(z->name);
    int r;
    z->buf = NULL;
    z->f = NULL;
    z->n = 0;
    if (len < 0) return ZIP_GONE;
    if (len < 22) return ZIP_BAD;
    if (len > ZIP_MAX || (z->buf = malloc((size_t)len)) == NULL) return ZIP_BIG;
    z->len = len;
    r = file_read(z->name, z->buf, len) ? zip_parse(z) : ZIP_GONE;
    if (r != ZIP_OK) zip_free(z);
    return r;
}

/* the .zips of the game's other disks, in the same drawer: z[0] is the one picked; how many, in disk order */
static int zip_siblings(struct zip *z, int max)
{
    char dir[ZIP_PATH];
    const char *name = file_part(z[0].name);
    int n = 1, at, len, set_at = -1, v, mv;
    size_t dl = (size_t)(name - z[0].name);

    memcpy(dir, z[0].name, dl);
    dir[dl] = 0;
#define SIBLING(F) \
        if (n < max && has_ext(F, ".zip") && strcasecmp(F, name) && (v = amic64_disk_mark(F, name, &at, &len)) != 0) { \
            mv = amic64_disk_mark(name, F, &at, &len); \
            if ((set_at < 0 || at == set_at) && snprintf(z[n].name, ZIP_PATH, "%s%s", dir, F) < ZIP_PATH) { \
                set_at = at; z[0].order = mv; z[n++].order = v; \
            } \
        }
#ifdef AMIC64_APP
    {
        struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
        BPTR l = Lock((STRPTR)dir, SHARED_LOCK);
        if (l && fib && Examine(l, fib)) {
            while (ExNext(l, fib)) {
                const char *f = (const char *)fib->fib_FileName;
                if (fib->fib_DirEntryType >= 0) continue;
                SIBLING(f)
            }
        }
        if (l) UnLock(l);
        if (fib) FreeDosObject(DOS_FIB, fib);
    }
#else
    {
        DIR *d = opendir(dir[0] ? dir : ".");
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL) SIBLING(e->d_name)
        if (d) closedir(d);
    }
#endif
    return n;
}

/* the drawer for this .zip: the one it made before, or a new one. A drawer of the same name from another .zip isn't
 * used: "Game 2" then. The file in it says which .zip it was. */
#define ZIP_NOTE "Unzipped by AmiC64.txt"
static int zip_drawer(const struct zip *z, char *dir)
{
    char base[ZIP_NAME + 1], text[ZIP_PATH + 200], old[ZIP_PATH + 200], note[ZIP_PATH + 32];
    const char *f = file_part(z->name);
    int i, n, limit;
    long len;

    make_dir(amic64_zip_root);
    limit = name_limit(amic64_zip_root);
    n = (int)strlen(f) - 4;                  /* without .zip */
    clean_name(base, f, n, (limit < 80 ? limit : 80) - 3);
    for (n = (int)strlen(base); n > 1 && (base[n - 1] == ' ' || base[n - 1] == '.'); ) base[--n] = 0;
    n = snprintf(text, sizeof text, "%08lX\nThese came out of %.200s. What a game saves goes into the disk here.\nDelete this drawer to have the originals again.\n",
                 (unsigned long)z->id, f);
    for (i = 1; i < 100; i++) {
        if (i == 1) snprintf(dir, ZIP_PATH, "%s/%s", amic64_zip_root, base);
        else snprintf(dir, ZIP_PATH, "%s/%s %d", amic64_zip_root, base, i);
        snprintf(note, sizeof note, "%s/%s", dir, ZIP_NOTE);
        if (file_size(dir) < 0) {
            make_dir(dir);
            return file_write(dir, ZIP_NOTE, (const uint8_t *)text, n);
        }
        len = file_size(note);
        if (len >= 9 && len < (long)sizeof old && file_read(note, (uint8_t *)old, len) && !memcmp(old, text, 9)) return 1;
    }
    return 0;
}

/* the name this file gets in the drawer: k is its number (from 1) if there are more than one, else 0 */
static void out_name(char *out, const char *name, int kind, int k, int limit)
{
    const char *dot = strrchr(name, '.');
    int stem = (int)(dot - name);
    char t[ZIP_NAME + 1], no[16] = "";
    if ((int)strlen(name) <= limit) { strcpy(out, name); return; }
    /* too long for the file system: "Long name of the (Disk 2).d64" */
    if (k) snprintf(no, sizeof no, " (%s %d)", kind == 1 ? "Disk" : kind == 3 ? "Side" : "File", k);
    if (stem > limit - 4 - (int)strlen(no)) stem = limit - 4 - (int)strlen(no);
    while (stem > 1 && name[stem - 1] == ' ') stem--;
    snprintf(t, sizeof t, "%.*s%s%s", stem, name, no, dot);
    strcpy(out, t);
}

static const char *why(int r, const char *name, char *msg, int len)
{
    const char *f = file_part(name);
    switch (r) {
    case ZIP_EMPTY:  snprintf(msg, (size_t)len, "No C64 disk, tape, cartridge or program in %.34s.", f); break;
    case ZIP_BIG:    snprintf(msg, (size_t)len, "%.36s is too big to open here: unpack it first.", f); break;
    case ZIP_LOCKED: snprintf(msg, (size_t)len, "%.36s has a password: unpack it first.", f); break;
    case ZIP_METHOD: snprintf(msg, (size_t)len, "%.30s is packed in a way AmiC64 can't read.", f); break;
    case ZIP_WRITE:  snprintf(msg, (size_t)len, "Can't unpack into AmiC64's Unzipped drawer. Is the disk full?"); break;
    case ZIP_GONE:   snprintf(msg, (size_t)len, "Can't read %.50s.", f); break;
    default:         snprintf(msg, (size_t)len, "%.36s is damaged, or not really a .zip.", f); break;
    }
    return msg;
}

/* The game in a .zip, for the menu's slot (0 cartridge, 1 disk, 2 program, 3 tape). 1: it's unpacked and game is its
 * file (msg: something to tell the user, or empty). 0: msg says why not. */
int amic64_zip_open(const char *name, int slot, char *game, int size, char *msg, int len)
{
    struct zip *z = calloc(ZIP_LIST, sizeof *z);
    int i, j, nz, first, r, kind, count = 0, limit, others = 0, total, k = 0;
    char dir[ZIP_PATH];

    msg[0] = game[0] = 0;
    if (z == NULL || strlen(name) >= ZIP_PATH) { free(z); why(ZIP_BIG, name, msg, len); return 0; }
    strcpy(z[0].name, name);
    r = zip_load(&z[0]);
    if (r != ZIP_OK) { why(r, name, msg, len); free(z); return 0; }
    {
        int have[4] = { 0, 0, 0, 0 };
        for (i = 0; i < z[0].n; i++) have[z[0].f[i].kind]++;
        kind = slot >= 0 && slot < 4 && have[slot] ? slot : have[0] ? 0 : have[1] ? 1 : have[2] ? 2 : 3;
        total = have[kind];
    }
    nz = zip_siblings(z, ZIP_LIST);
    for (i = 1; i < nz; i++) {
        if ((r = zip_load(&z[i])) != ZIP_OK) Sys_Log("zip: %s left out (%d)", z[i].name, r);
    }
    for (first = 0, i = 1; i < nz; i++) if (z[i].buf && z[i].order < z[first].order) first = i;
    r = zip_drawer(&z[first], dir) ? ZIP_OK : ZIP_WRITE;
    limit = r == ZIP_OK ? name_limit(dir) : 30;
    /* in disk order, whichever was picked: the numbers of cut names have to come out the same each time */
    for (j = 0; r == ZIP_OK && j < nz; j++) {
        struct zip *q = NULL;
        const struct zfile *lead = NULL;
        int mine = 0;
        for (i = 0; i < nz; i++) if (z[i].buf && z[i].order >= 0 && (q == NULL || z[i].order < q->order)) q = &z[i];
        if (q == NULL) break;
        q->order = -1;                       /* done */
        for (i = 0; i < q->n; i++) mine += q->f[i].kind == kind;
        for (i = 0; i < q->n; i++) {
            const struct zfile *f = &q->f[i];
            char nm[ZIP_NAME + 1], out[ZIP_NAME + 1], full[ZIP_PATH];
            uint8_t *d;
            int at, l, e, set;
            if (f->kind != kind) continue;
            set = lead == NULL || amic64_disk_mark(f->name, lead->name, &at, &l) != 0;
            if (q == &z[0] && !set) others++;
            if (!set && mine > ZIP_LIST) continue;
            if (nz > 1 && mine == 1) {       /* a .zip a disk: the .zips' names have the disk numbers, the files' may not */
                const char *b = file_part(q->name);
                clean_name(nm, b, (int)strlen(b) - 4, ZIP_NAME - 4);
                strcat(nm, strrchr(f->name, '.'));
            } else strcpy(nm, f->name);
            k++;
            out_name(out, nm, kind, nz > 1 || mine > 1 ? k : 0, limit);
            if (snprintf(full, sizeof full, "%s/%s", dir, out) >= (int)sizeof full) e = ZIP_WRITE;
            else if (file_size(full) > 0) e = ZIP_OK;             /* there already, perhaps with a game's saves in it */
            else if ((e = zip_unpack(q, f, &d)) == ZIP_OK) {
                if (!file_write(dir, out, d, (long)f->usize)) e = ZIP_WRITE;
                free(d);
                count++;
            }
            if (e != ZIP_OK) Sys_Log("zip: %s from %s: failed (%d)", f->name, q->name, e);
            if (lead == NULL) {
                lead = f;
                if (q == &z[0]) {            /* the one that goes in */
                    r = e;
                    if (e == ZIP_OK) snprintf(game, (size_t)size, "%s", full);
                    else break;
                }
            }
        }
    }
    Sys_Log("zip: %s: %d unpacked into %s, in goes %s", name, count, dir, game[0] ? file_part(game) : "nothing");
    if (r != ZIP_OK) why(r, name, msg, len);
    else if (others) {
        if (total == 2) snprintf(msg, (size_t)len, "%.30s is in. The zip's other file is in Unzipped.", file_part(game));
        else snprintf(msg, (size_t)len, total > ZIP_LIST ? "%.28s is in. For the zip's other %d files, unpack it." : "%.28s is in. The zip's other %d files are in Unzipped.",
                 file_part(game), total - 1);
    }
    for (i = 0; i < nz; i++) zip_free(&z[i]);
    free(z);
    return r == ZIP_OK && game[0];
}

/* a file from a .zip: the .zip's name (its drawer's) in out, for the game's prefs and states */
int amic64_zip_game(const char *path, char *out, int size)
{
    size_t n = strlen(amic64_zip_root);
    const char *e;
    if (strncmp(path, amic64_zip_root, n) || path[n] != '/' || (e = strchr(path + n + 1, '/')) == NULL) return 0;
    snprintf(out, (size_t)size, "%.*s", (int)(e - path - n - 1), path + n + 1);
    return 1;
}
