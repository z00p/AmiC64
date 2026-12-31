/* AmiC64 - what a game saves on its cartridge (31 Dec 2026)
 *
 * EasyFlash games save by writing to the cartridge's flash chips, GMod2 games to its 2 KB EEPROM. VICE writes the
 * whole EasyFlash .crt again each time the cartridge comes out or VICE quits (EasyFlashWriteCRT, on by default), also
 * for a game that saved nothing, and straight over the user's file: a power cut then costs the game. A crash before
 * that loses the save. For GMod2 it wants the name of an EEPROM file, and we never gave it one. Here the .crt is
 * never written to (EasyFlashWriteCRT off): what differs from it goes to a file of its own,
 *     Saves/<cartridge's name>.sav
 * and goes back into the cartridge the next time it's put in. Deleting that file gives the cartridge as it was.
 *
 * Written about a second after the game's last write, when the menu opens, and when the cartridge comes out or
 * AmiC64 quits. The file: a header (the .crt's own hash with it, so another version of a game with the same file name
 * gets a file of its own), the 8 KB pieces of the flash that differ from the .crt, or the EEPROM, and a hash of it all:
 * one cut short or damaged isn't used (it's renamed to .bad). It's written under another name first, then renamed.
 *
 * Save states hold the whole cartridge, so loading one also brings the cartridge back as it was then. That
 * reaches the file only once the game saves again.
 *
 * Link-time wraps, KVICE stays as it is: easyflash.c, gmod2.c, flash040core.c and m93c86.c (CMakeLists.txt).
 * On the PC it's off unless AMIC64_SAVES names a drawer (tools/phase2/cartsave_test.sh). */

#include "vice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef AMIC64_APP
#include <proto/dos.h>
#include "amiga_sys.h"
#else
#include <sys/stat.h>
#define Sys_Log(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

#include "types.h"
#include "flash040.h"
#include "m93c86.h"
#include "resources.h"
#include "snapshot.h"
#include "amic64_cartsave.h"

extern uint8_t *roml_banks, *romh_banks;

#define CS_PAGE 0x2000u
#define CS_PAGES 128u           /* EasyFlash: 0-63 the low chip, 64-127 the high one; GMod2: 0-63, the ROM */
#define CS_EEPROM 2048u         /* M93C86_SIZE */
#define CS_PATH 600
#define CS_SETTLE 50            /* frames without a write before the file is written */
enum { CS_NONE, CS_EASYFLASH, CS_GMOD2 };

static struct {
    int kind;                   /* the cartridge that's in now */
    int last;                   /* and the last one whose name and hashes are below, for a save state */
    char name[CS_PATH];         /* the .crt */
    char path[CS_PATH];         /* its save file */
    uint32_t cart;              /* hash of the whole .crt's ROM */
    uint32_t orig[CS_PAGES];    /* each piece as the .crt has it */
    uint32_t kept[CS_PAGES];    /* and as the save file has it (= orig if it isn't in there) */
    uint8_t eeprom[CS_EEPROM];  /* the EEPROM as the save file has it */
    int touched, bad;
    unsigned long at;           /* the frame of the last write */
    flash040_context_t *chip[2];
    uint8_t dirty[2];           /* the 64 KB sectors of each chip that aren't known to be as in kept[] */
} cs;
static char cs_pending[CS_PATH];
static unsigned long cs_frame;
int amic64_cartsave_warn;       /* couldn't be written, and nobody has been told yet */

/* ---- small things ---- */

static uint32_t cs_hash(uint32_t h, const uint8_t *p, unsigned int n)
{
    uint32_t w;
    for (; n >= 4; n -= 4, p += 4) {
        memcpy(&w, p, 4);
#if !defined(AMIC64_APP) && !defined(WORDS_BIGENDIAN)
        w = w >> 24 | (w >> 8 & 0xff00) | (w << 8 & 0xff0000) | w << 24;
#endif
        h = (h ^ w) * 0x01000193u;
        h ^= h >> 15;
    }
    while (n--) h = (h ^ *p++) * 0x01000193u;
    return h;
}

static unsigned int cs_npages(int kind) { return kind == CS_EASYFLASH ? 128 : 64; }
static uint8_t *cs_page(unsigned int i) { return i < 64 ? roml_banks + i * CS_PAGE : romh_banks + (i - 64) * CS_PAGE; }

static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static const char *cs_dir(int make)
{
#ifdef AMIC64_APP
    if (make) Sys_MakeDir("PROGDIR:Saves");
    return "PROGDIR:Saves";
#else
    const char *d = getenv("AMIC64_SAVES");
    if (d != NULL && make) mkdir(d, 0777);
    return d;
#endif
}

static int cs_rename(const char *from, const char *to)
{
#ifdef AMIC64_APP
    DeleteFile((STRPTR)to);
    return Rename((STRPTR)from, (STRPTR)to) != 0;
#else
    return rename(from, to) == 0;
#endif
}

/* ---- the file: "AMIC64CS", version, kind, the .crt's hash, number of pieces; the pieces (number, 8 KB) or
 * the EEPROM; the hash of everything before it. All numbers 32 bits, high byte first ---- */
#define CS_HEAD 24
static uint8_t *cs_read(const char *path, int kind, uint32_t cart, unsigned int *pieces, int *other)
{
    unsigned int n, len, unit = kind == CS_EASYFLASH ? CS_PAGE + 4 : CS_EEPROM;
    uint8_t h[CS_HEAD], *b = NULL;
    FILE *f = fopen(path, "rb");

    *other = 0;
    if (f == NULL) return NULL;
    if (fread(h, 1, CS_HEAD, f) == CS_HEAD && memcmp(h, "AMIC64CS", 8) == 0) {
        if (get32(h + 8) != 1 || get32(h + 12) != (uint32_t)kind || get32(h + 16) != cart) {
            *other = 1;                 /* another cartridge's, or a later AmiC64's */
        } else if ((n = get32(h + 20)) <= CS_PAGES) {
            len = CS_HEAD + n * unit + 4;
            if ((b = malloc(len)) != NULL) {
                memcpy(b, h, CS_HEAD);
                if (fread(b + CS_HEAD, 1, len - CS_HEAD, f) != len - CS_HEAD
                    || get32(b + len - 4) != cs_hash(0x811c9dc5u, b, len - 4)) {
                    free(b);
                    b = NULL;
                }
            }
            *pieces = n;
        }
    }
    fclose(f);
    if (b == NULL && !*other) {         /* out of the way of the game's next save, not lost */
        char bad[CS_PATH + 8];
        snprintf(bad, sizeof bad, "%s.bad", path);
        Sys_Log("cartridge save: %s is damaged, not used%s", path, cs_rename(path, bad) ? " (now .bad)" : "");
    }
    return b;
}

static int cs_write(const uint8_t *b, unsigned int len)
{
    char tmp[CS_PATH + 8];
    FILE *f;
    int ok;

    cs_dir(1);
    snprintf(tmp, sizeof tmp, "%s.tmp", cs.path);
    if ((f = fopen(tmp, "wb")) == NULL) return 0;
    ok = fwrite(b, 1, len, f) == len;
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        remove(tmp);
        return 0;
    }
    return cs_rename(tmp, cs.path);
}

/* the cartridge's save file, and what's in it (NULL: nothing to put back) */
static uint8_t *cs_find(unsigned int *pieces)
{
    const char *dir = cs_dir(0), *b, *e, *p;
    char tmp[CS_PATH + 8];
    uint8_t *d;
    int other, len;

    cs.path[0] = 0;
    if (dir == NULL) return NULL;
    for (b = p = cs.name; *p; p++) {
        if (*p == '/' || *p == ':' || *p == '\\') b = p + 1;
    }
    e = strrchr(b, '.');
    len = e != NULL && e != b ? (int)(e - b) : (int)strlen(b);
    if (len > 90) len = 90;
    snprintf(cs.path, sizeof cs.path, "%s/%.*s.sav", dir, len, b);
    d = cs_read(cs.path, cs.kind, cs.cart, pieces, &other);
    if (other) {                        /* another version of the game has that name */
        snprintf(cs.path, sizeof cs.path, "%s/%.*s %08lX.sav", dir, len, b, (unsigned long)cs.cart);
        d = cs_read(cs.path, cs.kind, cs.cart, pieces, &other);
    }
    if (d == NULL) {                    /* power off between the write and the rename */
        snprintf(tmp, sizeof tmp, "%s.tmp", cs.path);
        d = cs_read(tmp, cs.kind, cs.cart, pieces, &other);
    }
    return d;
}

/* ---- in, saved, out ---- */

/* a cartridge from its .crt is in: note how it was, then put back what the game saved */
static void cs_begin(int kind)
{
    unsigned int i, n = 0, np = cs_npages(kind);
    uint8_t *d, *p;

    memset(&cs, 0, sizeof cs);
    if (!cs_pending[0] || roml_banks == NULL || cs_dir(0) == NULL) return;
    strcpy(cs.name, cs_pending);
    cs_pending[0] = 0;
    cs.kind = cs.last = kind;
    cs.cart = 0x811c9dc5u;
    for (i = 0; i < np; i++) {
        uint8_t h[4];
        cs.orig[i] = cs.kept[i] = cs_hash(0x811c9dc5u, cs_page(i), CS_PAGE);
        put32(h, cs.orig[i]);
        cs.cart = cs_hash(cs.cart, h, 4);
    }
    d = cs_find(&n);
    if (kind == CS_EASYFLASH) {
        for (i = 0, p = d + CS_HEAD; d != NULL && i < n; i++, p += CS_PAGE + 4) {
            unsigned int k = get32(p);
            if (k >= np) continue;
            memcpy(cs_page(k), p + 4, CS_PAGE);
            cs.kept[k] = cs_hash(0x811c9dc5u, p + 4, CS_PAGE);
        }
    } else {                            /* the EEPROM: VICE's stays as the last game left it, so a blank one if there's no file */
        char tmp[CS_PATH + 8];
        FILE *f;
        if (d != NULL && n == 1) memcpy(cs.eeprom, d + CS_HEAD, CS_EEPROM);
        cs_dir(1);
        snprintf(tmp, sizeof tmp, "%s.ee", cs.path);
        if ((f = fopen(tmp, "wb")) != NULL) {
            fwrite(cs.eeprom, 1, CS_EEPROM, f);
            fclose(f);
            m93c86_open_image(tmp, 0);
            m93c86_close_image(0);
            remove(tmp);
        }
    }
    if (d != NULL) Sys_Log("cartridge save: %s, %u piece%s put back", cs.path, n, n == 1 ? "" : "s");
    free(d);
}

static int cs_eeprom_now(uint8_t *to)
{
    char tmp[CS_PATH + 8];
    FILE *f;
    int ok = 0;

    cs_dir(1);
    snprintf(tmp, sizeof tmp, "%s.ee", cs.path);
    if (m93c86_save_image(tmp) == 0 && (f = fopen(tmp, "rb")) != NULL) {
        ok = fread(to, 1, CS_EEPROM, f) == CS_EEPROM;
        fclose(f);
    }
    remove(tmp);
    return ok;
}

static int cs_busy(void)                /* a flash command under way: an erase takes up to a second */
{
    int i;
    for (i = 0; i < 2; i++) {
        if (cs.kind == CS_EASYFLASH && cs.chip[i] != NULL && cs.chip[i]->flash_state != FLASH040_STATE_READ) return 1;
    }
    return 0;
}

/* what the game has written since: to the file. 1 if all's well (nothing new counts), 0 if it couldn't be written */
int amic64_cartsave_flush(void)
{
    uint32_t now[CS_PAGES];
    uint8_t *b, *p;
    unsigned int i, np, n = 0, len;
    int fresh = 0, ok = 0;

    if (cs.kind == CS_NONE || !cs.path[0] || !(cs.touched || cs.bad)) return 1;
    np = cs_npages(cs.kind);
    cs.touched = cs_busy();             /* from the menu in the middle of an erase: again once it's done */
    if (cs.kind == CS_EASYFLASH) {
        for (i = 0; i < np; i++) {      /* only what the game touched: all 1 MB takes a whole frame */
            now[i] = cs.dirty[i >> 6] >> (i >> 3 & 7) & 1 ? cs_hash(0x811c9dc5u, cs_page(i), CS_PAGE) : cs.kept[i];
#ifndef AMIC64_APP                      /* the PC test build checks the sectors left out */
            if (now[i] != cs_hash(0x811c9dc5u, cs_page(i), CS_PAGE)) Sys_Log("cartridge save: BAD, piece %u changed unseen", i);
#endif
            fresh |= now[i] != cs.kept[i];
            n += now[i] != cs.orig[i];
        }
        len = CS_HEAD + n * (CS_PAGE + 4) + 4;
    } else {
        n = 1;
        len = CS_HEAD + CS_EEPROM + 4;
    }
    if (cs.kind == CS_EASYFLASH && !fresh) {
        cs.bad = 0;
        if (!cs.touched) cs.dirty[0] = cs.dirty[1] = 0;
        return 1;
    }
    if ((b = malloc(len)) != NULL) {
        memcpy(b, "AMIC64CS", 8);
        put32(b + 8, 1);
        put32(b + 12, (uint32_t)cs.kind);
        put32(b + 16, cs.cart);
        put32(b + 20, n);
        p = b + CS_HEAD;
        if (cs.kind == CS_EASYFLASH) {
            for (i = 0; i < np; i++) {
                if (now[i] == cs.orig[i]) continue;
                put32(p, i);
                memcpy(p + 4, cs_page(i), CS_PAGE);
                p += CS_PAGE + 4;
            }
            fresh = 1;
        } else if (cs_eeprom_now(p)) {
            fresh = memcmp(p, cs.eeprom, CS_EEPROM) != 0;
            p += CS_EEPROM;
        } else {
            p = NULL;
        }
        if (p != NULL && !fresh) {
            ok = 1;
        } else if (p != NULL) {
            put32(p, cs_hash(0x811c9dc5u, b, (unsigned int)(p - b)));
            ok = cs_write(b, len);
            if (ok && cs.kind == CS_EASYFLASH) memcpy(cs.kept, now, sizeof(uint32_t) * np);
            if (ok && cs.kind == CS_GMOD2) memcpy(cs.eeprom, b + CS_HEAD, CS_EEPROM);
            if (ok) Sys_Log("cartridge save: %s, %u piece%s, %u bytes", cs.path, n, n == 1 ? "" : "s", len);
        }
        free(b);
    }
    if (!ok) {
        if (!cs.bad) {
            amic64_cartsave_warn = 1;
            Sys_Log("cartridge save: can't write %s", cs.path);
        }
        cs.bad = 1;
    } else {
        cs.bad = 0;
        if (!cs.touched) cs.dirty[0] = cs.dirty[1] = 0;
    }
    return ok;
}

/* once a frame */
void amic64_cartsave_poll(void)
{
    cs_frame++;
    if (!cs.touched || cs_frame - cs.at < CS_SETTLE || cs_busy()) return;
    amic64_cartsave_flush();
}

static void cs_exit(void) { amic64_cartsave_flush(); }

static void cs_out(void)
{
    amic64_cartsave_flush();
    cs.kind = CS_NONE;
    cs.touched = cs.bad = 0;
    cs.chip[0] = cs.chip[1] = NULL;
}

/* a save state with a cartridge: ours again if it's the one that was in last (its first piece as in the .crt, and
 * at least three quarters of the rest). Otherwise what the game saves stays in memory and in the states only */
static void cs_state(int kind)
{
    unsigned int i, same = 0, np = cs_npages(kind);

    if (cs.last != kind || roml_banks == NULL) return;
    for (i = 0; i < np; i++) {
        int eq = cs_hash(0x811c9dc5u, cs_page(i), CS_PAGE) == cs.orig[i];
        if (!eq && (i == 0 || i == 64)) return;
        same += eq;
    }
    if (same * 4 < np * 3) return;
    cs.kind = kind;
    cs.dirty[0] = cs.dirty[1] = 0xff;
    Sys_Log("cartridge save: the state's cartridge goes with %s", cs.path);
}

/* ---- the wraps ---- */

static void cs_name(const char *filename)
{
    static int once;
    if (!once) {
        once = 1;
        atexit(cs_exit);
    }
    snprintf(cs_pending, sizeof cs_pending, "%s", filename != NULL ? filename : "");
    if (cs_dir(0) != NULL) resources_set_int("EasyFlashWriteCRT", 0);
}

int __real_easyflash_crt_attach(FILE *fd, uint8_t *rawcart, const char *filename);
int __wrap_easyflash_crt_attach(FILE *fd, uint8_t *rawcart, const char *filename)
{
    int r = __real_easyflash_crt_attach(fd, rawcart, filename);
    cs_name(r == 0 ? filename : NULL);
    return r;
}

int __real_gmod2_crt_attach(FILE *fd, uint8_t *rawcart, const char *filename);
int __wrap_gmod2_crt_attach(FILE *fd, uint8_t *rawcart, const char *filename)
{
    int r = __real_gmod2_crt_attach(fd, rawcart, filename);
    cs_name(r == 0 ? filename : NULL);
    return r;
}

void __real_easyflash_config_setup(uint8_t *rawcart);
void __wrap_easyflash_config_setup(uint8_t *rawcart)
{
    __real_easyflash_config_setup(rawcart);
    cs_begin(CS_EASYFLASH);
}

void __real_gmod2_config_setup(uint8_t *rawcart);
void __wrap_gmod2_config_setup(uint8_t *rawcart)
{
    __real_gmod2_config_setup(rawcart);
    cs_begin(CS_GMOD2);
}

void __real_easyflash_detach(void);
void __wrap_easyflash_detach(void)
{
    cs_out();
    __real_easyflash_detach();
}

void __real_gmod2_detach(void);
void __wrap_gmod2_detach(void)
{
    cs_out();
    __real_gmod2_detach();
}

int __real_easyflash_snapshot_read_module(snapshot_t *s);
int __wrap_easyflash_snapshot_read_module(snapshot_t *s)
{
    int r = __real_easyflash_snapshot_read_module(s);
    if (r == 0) cs_state(CS_EASYFLASH);
    return r;
}

int __real_gmod2_snapshot_read_module(snapshot_t *s);
int __wrap_gmod2_snapshot_read_module(snapshot_t *s)
{
    int r = __real_gmod2_snapshot_read_module(s);
    if (r == 0) cs_state(CS_GMOD2);
    return r;
}

/* a command to a flash chip (the chip leaves its read state) counts as a write; a stray write to the ROM doesn't */
void __real_flash040core_store(flash040_context_t *f, unsigned int addr, uint8_t v);
void __wrap_flash040core_store(flash040_context_t *f, unsigned int addr, uint8_t v)
{
    int was = f->flash_state;
    __real_flash040core_store(f, addr, v);
    if (cs.kind == CS_EASYFLASH && (was != FLASH040_STATE_READ || f->flash_state != FLASH040_STATE_READ)) {
        cs.dirty[f->flash_data == romh_banks] |= f->flash_state == FLASH040_STATE_CHIP_ERASE ? 0xff : 1 << (addr >> 16 & 7);
        cs.touched = 1;
        cs.at = cs_frame;
        cs.chip[f->flash_data == romh_banks] = f;
    }
}

/* the EEPROM's chip select going off ends each of its commands */
void __real_m93c86_write_select(uint8_t v);
void __wrap_m93c86_write_select(uint8_t v)
{
    static uint8_t was;
    __real_m93c86_write_select(v);
    if (cs.kind == CS_GMOD2 && was && !v) {
        cs.touched = 1;
        cs.at = cs_frame;
    }
    was = v;
}
