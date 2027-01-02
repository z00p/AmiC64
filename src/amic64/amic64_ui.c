/* AmiC64's front end (15 Dec 2026): the start (Workbench icons and Shell words), the prefs, the ROM
 * check, the menu (Arnold's amiga_menu.c, through Sys_Menu) and what its choices do to VICE.
 *
 * The menu opens when Help is pressed (vsyncarch_presync), between two C64 frames: VICE just waits
 * while it is up. Power ON applies the model and starts the media (a cartridge, else the program,
 * the disk or the tape, with VICE's autostart); Continue swaps media without a reset; Reset is the
 * C64's reset button. With ONEGAME (Lupa) Help quits instead.
 *
 * Prefs: PROGDIR:AmiC64.prefs (or the PREFS ToolType / word), one "name=value" a line. Save for game:
 * PROGDIR:Game Prefs/<name>.prefs (before 16 Dec 2026: PROGDIR:Games/, still read), used whenever that
 * game is started; Forget for game deletes it.
 *
 * Save states (15 Dec 2026): VICE snapshots, PROGDIR:States/<game>.<slot>.vsf, four slots a game, from
 * the Project menu or Left Amiga + F1-F4 (save) / Right Amiga + F1-F4 (load) in the game. VICE writes
 * and reads them in a CPU trap (between two instructions); the disks are in the state, the ROMs not.
 *
 * GPL-2.0-or-later, as VICE. */

#include "vice.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>

#include "attach.h"
#include "autostart.h"
#include "c64model.h"
#include "cartridge.h"
#include "datasette.h"
#include "interrupt.h"
#include "joyport.h"
#include "machine.h"
#include "resources.h"
#include "snapshot.h"
#include "vsync.h"
#include "tape.h"

#include "amiga_sys.h"
#include "amic64_ui.h"
#include "amic64_gb64.h"
#include "amic64_drive.h"
#include "amic64_drivesound.h"
#include "c64cartsystem.h"

void amic64_fastboot_cancel(void);           /* amic64_autostart.c */
const char *amic64_disks_flush(void);        /* amic64_diskcache.c */
extern int amic64_disks_warn;
#include "amic64_cartsave.h"
#include "amic64_zip.h"

struct SysMenu amic64_menu;
int amic64_onegame;                          /* ONEGAME: Help quits (Lupa) */
int amic64_sid2x = -1;                       /* resid2x_engine.c: 4 high quality, 0 plain (-1: AMIC64_SID2X) */

static struct SysMenu global;                /* the settings of AmiC64.prefs (game_prefs: menu has a game's) */
static char prefs_name[SYS_PATH] = "PROGDIR:AmiC64.prefs";
static int want_menu;                        /* open the menu first (MENU, or no game given) */
static char missing[SYS_PATH];               /* a game named at the start that isn't there */
static int started;                          /* a Power ON has been done */
static char applied[4][SYS_PATH];            /* media VICE has now: cart, disk, program, tape */
static int applied_reu = 0;                  /* the REU VICE has, in KB (0: none) */
static int saved_paddles;                    /* Mouse as paddles as the prefs file has it (start, Save Prefs) */
static int applied_paddles = 0;             /* VICE starts with joysticks in both ports, mouse off */
static int applied_model = -1, applied_sidq = -1, applied_chip = -1, applied_ro = -1;
static int applied_drive = -1, drive_tde = -1;    /* Drive 8 as set, and whether the true 1541 is on */
static char game_name[64];                   /* the game whose prefs apply (Games/<name>.prefs) */
static char state_game[64] = "BASIC";        /* the game the save states are for (set at Power ON) */

static const int vice_models[SYS_MODELS] = { C64MODEL_C64_PAL, C64MODEL_C64C_PAL, C64MODEL_C64_NTSC, C64MODEL_C64C_NTSC };
static const char *const model_words[SYS_MODELS] = { "c64", "c64c", "c64ntsc", "c64cntsc" };
static const char *const sidq_words[4] = { "high", "fast", "fastsid", "exact" };
#ifdef AMIC64_PPC
extern void amic64_ppc_hook(void);
extern int amic64_ppc_there(void);
extern int amic64_ppc_room(void);
int Sys_ExactSid(void) { return amic64_ppc_there(); }
int Sys_HighPpc(void) { return amic64_ppc_there() && amic64_ppc_room(); }
#else
int Sys_ExactSid(void) { return 0; }
int Sys_HighPpc(void) { return 0; }
#endif
/* resid2x_engine.c's mode for a SID quality; exact without a PPC is high, and high goes to the PPC where there is one (7, ppcsid_engine.c:
   the same samples, about 1.3 ms a frame less for the 68k in IK+) */
static int sid2x_of(int q) { int high = Sys_HighPpc() ? 7 : 4; return q == 0 ? high : q == 3 ? Sys_ExactSid() ? 5 : high : 0; }
static const char *const palette_words[4] = { "vice", "colodore", "pepto", "frodo" };
static const char *const agapos_words[3] = { "widest", "right", "centred" };

/* ---- settings ---- */

static void copy_settings(struct SysMenu *d, const struct SysMenu *s)
{
    d->sound = s->sound; d->tone = s->tone; d->loud = s->loud; d->paula14 = s->paula14; d->sidq = s->sidq; d->sidchip = s->sidchip;
    d->model = s->model; d->truedrive = s->truedrive; d->diskwrite = s->diskwrite; d->joykeys = s->joykeys;
    d->swapports = s->swapports; d->pad = s->pad; d->pad2 = s->pad2; d->usbpads = s->usbpads; d->video = s->video;
    d->scan = s->scan; d->ahiout = s->ahiout; d->ahimode = s->ahimode; d->drivelight = s->drivelight; d->drivesound = s->drivesound;
    d->reu = s->reu; d->autovideo = s->autovideo; d->fasttape = s->fasttape; d->fastload = s->fastload; d->palette = s->palette; d->agapos = s->agapos; d->button2 = s->button2; d->paddles = s->paddles;
    d->rtgpref = s->rtgpref;
    strcpy(d->remap, s->remap);
}

/* Picked by hand (30 Dec 2026): what the user changed in the menu beats the game's own prefs at Power ON. Drive
 * set to Automatic came back as True 1541 without a word, as the game's prefs said so. The picks of a visit to
 * the menu are for the game that's started from it, and stay with that game until another one is started. The
 * game's prefs file isn't touched. */
#define PICKS(X) X(sound) X(tone) X(loud) X(paula14) X(sidq) X(sidchip) X(model) X(truedrive) X(diskwrite) X(joykeys) \
    X(swapports) X(pad) X(pad2) X(usbpads) X(video) X(scan) X(ahiout) X(ahimode) X(drivelight) X(drivesound) X(reu) X(autovideo) \
    X(fasttape) X(fastload) X(palette) X(agapos) X(button2) X(paddles) X(rtgpref)
#define X(f) PICK_##f,
enum { PICKS(X) PICK_remap };
#undef X
#define PICK(f) (1UL << PICK_##f)
static struct SysMenu shown;                 /* the settings as the menu opened */
static struct SysMenu picked;                /* the values picked, and which: in this visit, and for the game */
static unsigned long picks_visit, picks_game;

static void picks_open(void)
{
    shown = amic64_menu;
    shown.rtgpref = Sys_RtgModePref;
    picks_visit = 0;
}

static void picks_note(void)
{
    const struct SysMenu *m = &amic64_menu;
#define X(f) if (m->f != shown.f) { picked.f = m->f; picks_visit |= PICK(f); }
    PICKS(X)
#undef X
    if (strcmp(m->remap, shown.remap)) { strcpy(picked.remap, m->remap); picks_visit |= PICK(remap); }
}

static void picks_put(struct SysMenu *d, unsigned long which)
{
#define X(f) if (which & PICK(f)) d->f = picked.f;
    PICKS(X)
#undef X
    if (which & PICK(remap)) strcpy(d->remap, picked.remap);
}

/* the RTG play mode these settings ask for, if it isn't the one in use (a game's own prefs have one too:
 * until 24 Dec 2026 it stayed for every game after it, and went into the prefs at the next Save Prefs) */
static void rtgmode_follow(const struct SysMenu *m)
{
    char w[16];
    if (m->rtgpref == Sys_RtgModePref) return;
    if (!m->rtgpref) { Sys_RtgModeAuto(); return; }
    sprintf(w, "$%08lX", m->rtgpref);
    Sys_RtgModeStart(w);
}

static void defaults(struct SysMenu *m)
{
    memset(m, 0, sizeof *m);
    m->sound = 1; m->tone = 0; m->paula14 = 1; m->sidq = 0; m->sidchip = 0;   /* the tested default, 15 Dec 2026 */
    m->loud = 1;         /* Louder: on (z00p on the A1200, 30 Dec 2026); prefs from before it have no louder= line, so they get it too */
    m->model = SYS_MODEL_C64; m->truedrive = 2; m->diskwrite = 1; m->running_model = -1;
    m->pad2 = SYS_PAD2_NONE; m->scan = SYS_SCAN_OFF;
    m->drivelight = 1;   /* the drive light: on (15 Dec 2026) */
    m->autovideo = 1;    /* PAL or NTSC as GameBase64 has the game, once it's imported */
    m->reu = 0;          /* no RAM expansion (Sonic wants one: per game) */
    m->fasttape = 1;     /* tapes load flat out (1.2, 17 Dec 2026) */
    m->fastload = 1;     /* True 1541: the first file through the virtual drive (1.2) */
    m->palette = 1;      /* Colodore (picked on the A1200, 17 Dec 2026) */
}

static int word_is(const char *a, const char *b)   /* case-insensitive */
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return *a == *b;
}

static int word_of(const char *v, const char *const *w, int n)
{
    int i;
    for (i = 0; i < n; i++) if (word_is(v, w[i])) return i;
    return -1;
}

/* one "name=value" (prefs file, ToolType or Shell word); 1 if it was a setting */
static int setting(struct SysMenu *m, const char *name, const char *v)
{
    int i;
    if (word_is(name, "sound")) m->sound = atoi(v) != 0;
    else if (word_is(name, "tone")) { if ((i = Sys_ParseTone(v)) >= 0) m->tone = i; }
    else if (word_is(name, "louder")) m->loud = atoi(v) != 0;
    else if (word_is(name, "paula14")) m->paula14 = atoi(v) != 0;
    else if (word_is(name, "drivelight")) m->drivelight = atoi(v) != 0;
    else if (word_is(name, "drivesound")) m->drivesound = atoi(v) != 0;
    else if (word_is(name, "autovideo")) m->autovideo = atoi(v) != 0;
    else if (word_is(name, "fasttape")) m->fasttape = atoi(v) != 0;
    else if (word_is(name, "fastload")) m->fastload = atoi(v) != 0;
    else if (word_is(name, "palette")) { if ((i = word_of(v, palette_words, 4)) >= 0) m->palette = i; }
    else if (word_is(name, "agapicture")) { if ((i = word_of(v, agapos_words, 3)) >= 0) m->agapos = i; }
    else if (word_is(name, "reu")) {         /* KB: VICE's sizes are 128..16384, powers of two */
        int k = 128;
        i = atoi(v);
        while (k < i && k < 16384) k *= 2;
        m->reu = i <= 0 ? 0 : k;
    }
    else if (word_is(name, "sid")) { if ((i = word_of(v, sidq_words, 4)) >= 0) m->sidq = i; }
    else if (word_is(name, "sidchip")) m->sidchip = atoi(v) == 8580 || atoi(v) == 1;
    else if (word_is(name, "model")) { if ((i = word_of(v, model_words, SYS_MODELS)) >= 0) m->model = i; }
    else if (word_is(name, "drive")) m->truedrive = word_is(v, "auto") || atoi(v) == 2 ? 2 : word_is(v, "true") || atoi(v) == 1;
    else if (word_is(name, "diskwrite")) m->diskwrite = atoi(v) != 0;
    else if (word_is(name, "joykeys")) { i = atoi(v); if (i >= 0 && i <= 3) m->joykeys = i; }
    else if (word_is(name, "button2")) m->button2 = word_is(v, "up") || atoi(v) == 1;
    else if (word_is(name, "swapports")) m->swapports = atoi(v) != 0;
    else if (word_is(name, "paddles")) { int p = atoi(v); m->paddles = p >= 0 && p <= 2 ? p : 1; }   /* 2: a 1351 mouse */
    else if (word_is(name, "pad")) { i = atoi(v); if (i >= 0 && i <= 2) m->pad = i; }
    else if (word_is(name, "pad2")) { if ((i = Sys_ParsePad2(v)) >= 0) m->pad2 = i; }
    else if (word_is(name, "usbpads")) { i = atoi(v); if (i >= 0 && i <= 2) m->usbpads = i; }
    else if (word_is(name, "video")) { if ((i = Sys_ParseVideo(v)) >= 0) m->video = i; }
    else if (word_is(name, "scanlines")) { if ((i = Sys_ParseScan(v)) >= 0) m->scan = i; }
    else if (word_is(name, "soundout")) m->ahiout = word_is(v, "ahi");
    else if (word_is(name, "ahimode")) { int o; unsigned long id = 0; if (Sys_ParseAhiMode(v, &o, &id)) { if (o) m->ahimode = id; } }
    else if (word_is(name, "rtgmode")) { Sys_RtgModeStart(v); m->rtgpref = Sys_RtgModePref; }
    else if (word_is(name, "bigmenu") || word_is(name, "menu")) { if ((i = Sys_ParseBigMenu(v)) >= 0) Sys_BigMenu = i; }   /* menu=4:3 as AGB / AMG */
    else if (word_is(name, "remap")) { strncpy(m->remap, v, sizeof m->remap - 1); m->remap[sizeof m->remap - 1] = 0; }
    else if (word_is(name, "gamesdir")) { strncpy(m->gamesdir, v, sizeof m->gamesdir - 1); m->gamesdir[sizeof m->gamesdir - 1] = 0; }
    else return 0;
    return 1;
}

static int load_file(struct SysMenu *m, const char *name)
{
    char line[SYS_PATH + 32], *eq, *e;
    FILE *f = fopen(name, "r");
    if (f == NULL) return 0;
    while (fgets(line, sizeof line, f)) {
        for (e = line + strlen(line); e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); e--) *(e - 1) = 0;
        if (line[0] == ';' || line[0] == '#' || (eq = strchr(line, '=')) == NULL) continue;
        *eq = 0;
        setting(m, line, eq + 1);
    }
    fclose(f);
    return 1;
}

static int save_file(const struct SysMenu *m, const char *name, const char *what)
{
    FILE *f = fopen(name, "w");
    if (f == NULL) return 0;
    fprintf(f, "; AmiC64 %s\n", what);
    fprintf(f, "model=%s\nsid=%s\nsidchip=%d\ndrive=%s\ndiskwrite=%d\n", model_words[m->model >= 0 && m->model < SYS_MODELS ? m->model : 0],
            sidq_words[m->sidq >= 0 && m->sidq <= 3 ? m->sidq : 0], m->sidchip ? 8580 : 6581, m->truedrive == 2 ? "auto" : m->truedrive ? "true" : "virtual", m->diskwrite);
    fprintf(f, "sound=%d\ntone=%s\nlouder=%d\npaula14=%d\nsoundout=%s\n", m->sound, Sys_ToneWords[m->tone >= 0 && m->tone <= 2 ? m->tone : 0], m->loud,
            m->paula14, m->ahiout ? "ahi" : "paula");
    fprintf(f, "drivesound=%d\n", m->drivesound);
    if (m->ahimode) fprintf(f, "ahimode=$%08lX\n", m->ahimode); else fprintf(f, "ahimode=auto\n");
    fprintf(f, "joykeys=%d\nswapports=%d\nbutton2=%s\npaddles=%d\npad=%d\npad2=%s\nusbpads=%d\n", m->joykeys, m->swapports, m->button2 ? "up" : "off", m->paddles, m->pad,
            Sys_Pad2Words[m->pad2 >= 0 && m->pad2 < SYS_PAD2_TYPES ? m->pad2 : 0], m->usbpads);
    fprintf(f, "video=%s\nscanlines=%s\n", Sys_VideoNames[m->video >= 0 && m->video <= 2 ? m->video : 0],
            Sys_ScanWords[m->scan > 0 && m->scan < SYS_SCANS ? m->scan : 0]);
    if (Sys_RtgModePref) fprintf(f, "rtgmode=$%08lX\n", Sys_RtgModePref); else fprintf(f, "rtgmode=auto\n");
    fprintf(f, "drivelight=%d\nreu=%d\nautovideo=%d\nfasttape=%d\nfastload=%d\npalette=%s\nagapicture=%s\n", m->drivelight, m->reu, m->autovideo, m->fasttape, m->fastload,
            palette_words[m->palette > 0 && m->palette <= 3 ? m->palette : 0], agapos_words[m->agapos > 0 && m->agapos <= 2 ? m->agapos : 0]);
    fprintf(f, "remap=%s\n", m->remap);
    if (m->gamesdir[0]) fprintf(f, "gamesdir=%s\n", m->gamesdir);
    fclose(f);
    return 1;
}

/* ---- media ---- */

/* 0 cartridge, 1 disk, 2 program, 3 tape: by the file's extension */
static int media_kind(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (dot == NULL) return 1;
    if (word_is(dot, ".crt")) return 0;
    if (word_is(dot, ".prg") || word_is(dot, ".p00") || word_is(dot, ".t64")) return 2;
    if (word_is(dot, ".tap")) return 3;
    return 1;
}

static char *media_field(struct SysMenu *m, int k)
{
    return k == 0 ? m->cart : k == 1 ? m->diska : k == 2 ? m->diskb : m->tape;
}

static void media_launchers(struct SysMenu *m);

/* the game's name for its prefs: the file name of the media that starts it, without the extension */
static void find_game(char *out, int size)
{
    static const int order[4] = { 0, 2, 1, 3 };
    const char *p = NULL;
    int i;
    char *dot;
    out[0] = 0;
    for (i = 0; i < 4 && p == NULL; i++) if (media_field(&amic64_menu, order[i])[0]) p = media_field(&amic64_menu, order[i]);
    if (p == NULL) return;
    if (amic64_menu.disk_n > 1 && (amic64_menu.disk_tape ? p == amic64_menu.tape : p == amic64_menu.diska))
        p = amic64_menu.disk_path[0];        /* a disk set or a tape's sides: by the first */
    if (amic64_zip_game(p, out, size)) return;   /* from a .zip: by the .zip's name */
    strncpy(out, (const char *)FilePart((STRPTR)p), (size_t)size - 1);
    out[size - 1] = 0;
    if ((dot = strrchr(out, '.')) != NULL && dot != out) *dot = 0;
}

static int file_exists(const char *name);

static void game_prefs_path(char *out)
{
    sprintf(out, "PROGDIR:Game Prefs/%.60s.prefs", game_name);
}

/* GameBase64 (15 Dec 2026): the model it picked for the last game and the one the user had,
 * which comes back at the next Power ON unless the user changed the model since */
static int gb64_set = -1, gb64_user = -1;
static void say(const char *t);
static int media_zips(struct SysMenu *m);

static void gb64_apply(void)
{
    struct SysMenu *m = &amic64_menu;
    char title[80], msg[80];
    int v = gb64_lookup(GB64_DB, game_name, title, sizeof title);
    int pal = m->model == SYS_MODEL_C64 || m->model == SYS_MODEL_C64C, want = m->model;
    if (!v) return;
    Sys_Log("GameBase64: %s is %c (%s)", game_name, v, title);
    if (v == 'N' && pal) want = m->model + 2;
    /* 'U' (GameBase64: runs on both) goes PAL too: the files in circulation are nearly all PAL
     * releases and cracks, and some of those break on NTSC (IK+'s cartridge, 15 Dec 2026) */
    else if ((v == 'P' || v == 'U') && !pal) want = m->model - 2;
    if (want == m->model) return;
    gb64_user = m->model;
    m->model = gb64_set = want;
    sprintf(msg, "%.36s: %s, from GameBase64.", title[0] ? title : game_name, v == 'N' ? "NTSC" : "PAL");
    say(msg);
    Sys_OsdMessage(v == 'N' ? "NTSC (GameBase64)" : "PAL (GameBase64)");
}

static void gb64_progress(int percent, void *user)
{
    char t[64];
    (void)user;
    if (percent % 5) return;
    sprintf(t, "Importing GameBase64: %d%%...", percent);
    Sys_MenuStatus(t);
}

/* at Power ON: the game's own settings if it has them, else the global ones again */
static void game_prefs_apply(void)
{
    char path[SYS_PATH];
    struct SysMenu g;
    int pick = amic64_menu.paddles;
    static char picks_name[sizeof game_name];
    if (gb64_set >= 0) {   /* the user's own model again after a GameBase64 game */
        if (amic64_menu.model == gb64_set) amic64_menu.model = gb64_user;
        gb64_set = -1;
    }
    find_game(game_name, sizeof game_name);
    if (strcmp(picks_name, game_name)) {     /* another game: only what was picked for it */
        picks_game = 0;
        strcpy(picks_name, game_name);
    }
    picks_game |= picks_visit;
    if (amic64_menu.game_prefs) copy_settings(&amic64_menu, &global);
    else picks_put(&global, picks_visit & ~PICK(paddles));   /* no game's prefs on: the session's settings */
    amic64_menu.game_prefs = 0;
    {   /* Mouse as paddles takes a joystick port: a tick for one game (Arkanoid) mustn't follow the next
           one (A1200, 17 Dec 2026: Maniac Mansion reads port 1). Another game: the prefs file's setting
           (not the session's: menu changes go into it at Continue). Unless Controls > Mouse was used on this
           visit to the menu: then it's for the game being started (A1200, 24 Dec 2026: 1351 mouse picked,
           then a new program loaded, and Power ON put the mouse back to Off). */
        static char paddles_game[sizeof game_name];
        if (strcmp(paddles_game, game_name)) {
            if (amic64_menu.paddles != saved_paddles && !amic64_menu.mouse_picked) Sys_Log("paddles: back to the saved setting for a new game");
            amic64_menu.paddles = global.paddles = saved_paddles;
            strcpy(paddles_game, game_name);
        }
        if (amic64_menu.mouse_picked) amic64_menu.paddles = pick;
    }
    picks_put(&amic64_menu, picks_game);
    if (!game_name[0]) return;
    game_prefs_path(path);
    if (!file_exists(path)) sprintf(path, "PROGDIR:Games/%.60s.prefs", game_name);   /* the drawer's old name */
    g = amic64_menu;
    if (load_file(&g, path)) {
        copy_settings(&amic64_menu, &g);
        picks_put(&amic64_menu, picks_game);
        amic64_menu.game_prefs = 1;
        Sys_Log("prefs: %s", path);
        if (picks_game) Sys_Log("prefs: picked by hand and kept: %08lx%s", picks_game, picks_game & PICK(truedrive) ? " (the drive too)" : "");
    } else if (amic64_menu.autovideo) gb64_apply();
}

/* ---- disk sets (15 Dec 2026) ----
 * A game on several disks: its other disks are the files in the same drawer whose names differ
 * from this one only in the disk's number or letter, after a word that says it's a disk
 * ("Disk 1", "disk2", "Side A", "_s1", "(Part 1)", "1 of 3", or "-a" / "_b" at the end). "Ultima 4" and "Ultima 5" are
 * two games, not a set. Amiga + F5 / F6 swaps to the previous / next disk; Project > Swap disk
 * lists them. Prefs and save states go by the set's first disk. */
static char set_for[SYS_PATH];               /* the disk the set was last worked out for */

/* the set follows the disk in drive 8, or with none there the tape ("Side 1", "Side 2") */
static void disk_set_follow(void)
{
    struct SysMenu *m = &amic64_menu;
    char dir[SYS_PATH], *name;
    const char *cur = m->diska[0] ? m->diska : m->tape;
    int i, at, len, val[SYS_DISKS];
    BPTR lock;
    struct FileInfoBlock *fib;

    if (!strcmp(cur, set_for)) return;
    strcpy(set_for, cur);
    for (i = 0; i < m->disk_n; i++) {
        if (!strcmp(m->disk_path[i], cur)) { m->disk_cur = i; return; }   /* one of the set */
    }
    m->disk_n = m->disk_cur = 0;
    m->disk_tape = !m->diska[0] && m->tape[0];
    if (!cur[0]) return;
    strcpy(m->disk_path[0], cur);
    m->disk_n = 1;
    strcpy(dir, cur);
    *PathPart((STRPTR)dir) = 0;
    name = (char *)FilePart((STRPTR)cur);
    if ((lock = Lock((STRPTR)dir, SHARED_LOCK)) == 0) return;
    if ((fib = AllocDosObject(DOS_FIB, NULL)) != NULL && Examine(lock, fib)) {
        int mine = 0, set_at = -1;
        while (ExNext(lock, fib) && m->disk_n < SYS_DISKS) {
            const char *f = (const char *)fib->fib_FileName;
            int v, mv;
            if (fib->fib_DirEntryType >= 0 || word_is(f, name)) continue;
            if ((v = amic64_disk_mark(f, name, &at, &len)) == 0) continue;
            mv = amic64_disk_mark(name, f, &at, &len);
            if (set_at >= 0 && at != set_at) continue;   /* "Disk 1 Side A": the disk or the side varies, not both */
            set_at = at;
            mine = mv;
            strcpy(m->disk_path[m->disk_n], dir);
            AddPart((STRPTR)m->disk_path[m->disk_n], (STRPTR)f, SYS_PATH);
            val[m->disk_n++] = v;
        }
        val[0] = mine;
    }
    if (fib) FreeDosObject(DOS_FIB, fib);
    UnLock(lock);
    if (m->disk_n < 2) { m->disk_n = 1; return; }
    for (i = 1; i < m->disk_n; i++) {        /* in disk order (insertion sort: a handful) */
        int j = i, v = val[i];
        char t[SYS_PATH];
        strcpy(t, m->disk_path[i]);
        while (j > 0 && val[j - 1] > v) { val[j] = val[j - 1]; strcpy(m->disk_path[j], m->disk_path[j - 1]); j--; }
        val[j] = v; strcpy(m->disk_path[j], t);
    }
    for (i = 0; i < m->disk_n; i++) {
        if (!strcmp(m->disk_path[i], cur)) m->disk_cur = i;
        Sys_Log("%s set: %d %s", m->disk_tape ? "tape" : "disk", i + 1, m->disk_path[i]);
    }
}

static void drive_set(int start);

/* a disk of the set into drive 8 (the game goes on; no reset) */
static void disk_put(int k)
{
    struct SysMenu *m = &amic64_menu;
    unsigned long t0;
    m->disk_cur = k;
    strcpy(set_for, m->disk_path[k]);
    if (m->disk_tape) {                      /* the other side, at its start, with PLAY pressed */
        strcpy(m->tape, m->disk_path[k]);
        amic64_swap_quiet();
        tape_image_attach(1, m->tape);
        amic64_swap_done();
        datasette_control(0, DATASETTE_CONTROL_START);
        strcpy(applied[3], m->tape);
        Sys_Log("tape swap: side %d of %d, %s", k + 1, m->disk_n, m->tape);
        return;
    }
    strcpy(m->diska, m->disk_path[k]);
    amic64_swap_quiet();
    t0 = Sys_Micros();
    file_system_attach_disk(8, 0, m->diska);
    drive_set(0);
    amic64_swap_done();
    strcpy(applied[1], m->diska);
    Sys_Log("disk swap: %d of %d, %s (%lu ms)", k + 1, m->disk_n, m->diska, (Sys_Micros() - t0) / 1000);
}

void amic64_disk_step(int dir)                /* Amiga + F5 (-1) / F6 (+1) in the game */
{
    struct SysMenu *m = &amic64_menu;
    char msg[40];
    if (!started) return;
    disk_set_follow();
    if (m->disk_n < 2) {
        Sys_OsdMessage(m->diska[0] ? "Only one disk" : m->tape[0] ? "Only one tape side" : "No disk");
        return;
    }
    disk_put((m->disk_cur + dir + m->disk_n) % m->disk_n);
    sprintf(msg, m->disk_tape ? "Tape side %d of %d" : "Disk %d of %d", m->disk_cur + 1, m->disk_n);
    Sys_OsdMessage(msg);
}

/* ---- applying the settings to VICE and the Amiga layer ---- */

/* Drive 8 (29 Dec 2026: Automatic). Automatic is by the disk that's in: with a .d64 the virtual drive answers and
 * the true 1541 waits until a game needs it (amic64_autodrive.c); a .g64 is there for its protection, so it's the
 * true 1541 from the start; with no disk or no 1541 ROM it's the virtual one, and no second 6502 to run.
 * start: Power ON or Reset. Otherwise a game goes on, and a true 1541 that has taken over stays. */
static int drive_start;

static int disk_is(const char *name, const char *ext)
{
    size_t n = strlen(name);
    return n > 4 && word_is(name + n - 4, ext);
}

static void drive_set(int start)
{
    struct SysMenu *m = &amic64_menu;
    int tde = m->truedrive != 0, wait = 0, was = amic64_autodrive_waiting(), was_tde = drive_tde;

    if (m->truedrive == 2) {
        int have = drive_tde > 0;
        if (m->diska[0] && !amic64_drive_roms()) tde = 0;
        else if (disk_is(m->diska, ".g64") || disk_is(m->diska, ".p64")) tde = 1;
        else if (disk_is(m->diska, ".d64")) wait = start || was || !have;
        else if (start) tde = 0;
        else { tde = have; wait = was; }
    }
    if (tde != drive_tde || !tde) {
        amic64_fastboot_cancel();
        if (tde != drive_tde) resources_set_int("Drive8TrueEmulation", tde);
        resources_set_int("TrapDevice8", !tde);
        drive_tde = tde;
        was = 0;
    }
    if (wait && !was) amic64_autodrive_wait();
    else if (!wait && was) amic64_autodrive_handover();
    if (m->truedrive != applied_drive || tde != was_tde || wait != was) {
        Sys_Log("drive 8: %s%s", m->truedrive == 2 ? "automatic, " : "", wait ? "virtual with the true 1541 waiting" : tde ? "true 1541" : "virtual");
    }
    applied_drive = m->truedrive;
}

static void apply_settings(void)
{
    struct SysMenu *m = &amic64_menu;
    int engine = m->sidq == 2 ? 0 : 1;   /* SID_ENGINE_FASTSID 0, SID_ENGINE_RESID 1 */

    Sys_AudioTone = m->tone;
    Sys_AudioLoud = m->loud;
    Sys_Audio14 = m->paula14;
    Sys_DriveLight = m->drivelight;
    amic64_drivesound = m->drivesound;
    Sys_AudioAhi = m->ahiout && Sys_AhiAllowed();
    Sys_AudioAhiMode = m->ahimode;
    Sys_PadType = m->pad;
    Sys_Pad2Type = m->pad2;
    Sys_UsbPads = m->usbpads;
    Sys_VideoMode = m->video;
    Sys_AgaPos = m->agapos;
    Sys_RtgWanted = m->rtg;
    rtgmode_follow(m);
    Sys_RtgScan = m->scan;

    if (m->sidq != applied_sidq) {
        int old_engine = applied_sidq == 2 ? 0 : 1;
        amic64_sid2x = sid2x_of(m->sidq);
        if (applied_sidq >= 0 && engine == old_engine) {
            resources_set_int("SidEngine", !engine);   /* the same engine: opened again for the new rate */
        }
        resources_set_int("SidEngine", engine);
        applied_sidq = m->sidq;
        Sys_Log("sid: %s", sidq_words[m->sidq]);
    }
    {   /* Fast tape and autostart run in VICE's warp with the sound paused: don't emulate the SID
           there either (17 Dec 2026, PC: a tape loads 1.7x faster in warp with reSID fast, 4.2x with
           interpolating; the A1200 managed only 2.4x real speed in warp with it on) */
        static int warp_sound_off;
        if (!warp_sound_off) {
            warp_sound_off = resources_set_int("SoundEmulateOnWarp", 0) == 0;
            Sys_Log("sound: SID %s in warp", warp_sound_off ? "not emulated" : "still emulated (resource refused)");
        }
    }
    if (m->sidchip != applied_chip) {
        resources_set_int("SidModel", m->sidchip ? 1 : 0);
        applied_chip = m->sidchip;
    }
    drive_set(drive_start);
    if (m->paddles * 2 + m->swapports != applied_paddles) {   /* Mouse as paddles: in port 1 (port 2 when swapped) */
        int dev = m->paddles == 2 ? JOYPORT_ID_MOUSE_1351 : m->paddles ? JOYPORT_ID_PADDLES : JOYPORT_ID_JOYSTICK;
        /* Mouse off first: VICE takes the mouse device out of a port only while the mouse is off */
        resources_set_int("Mouse", 0);
        resources_set_int("JoyPort1Device", !m->swapports ? dev : JOYPORT_ID_JOYSTICK);
        resources_set_int("JoyPort2Device", m->swapports ? dev : JOYPORT_ID_JOYSTICK);
        resources_set_int("Mouse", m->paddles != 0);
        applied_paddles = m->paddles * 2 + m->swapports;
        Sys_Log("mouse: %s%s", m->paddles == 2 ? "1351 mouse" : m->paddles ? "paddles" : "off",
                m->paddles ? (m->swapports ? " in port 2" : " in port 1") : "");
    }
    if (!m->diskwrite != applied_ro) {
        resources_set_int("AttachDevice8d0Readonly", !m->diskwrite);
        applied_ro = !m->diskwrite;
    }
}

static void set_model(void)
{
    struct SysMenu *m = &amic64_menu;
    int k = m->model >= 0 && m->model < SYS_MODELS ? m->model : 0;
    if (k != applied_model) {
        c64model_set(vice_models[k]);
        applied_model = k;
        applied_chip = -1;                   /* the model sets the SID: ours again after it */
        Sys_Log("model: %s", model_words[k]);
    }
    m->running_model = k;
    if (m->reu != applied_reu) {             /* the RAM expansion, before the reset */
        if (m->reu) resources_set_int("REUsize", m->reu);
        resources_set_int("REU", m->reu ? 1 : 0);
        applied_reu = m->reu;
        Sys_Log("reu: %d KB", m->reu);
    }
}

/* media changed in the menu: attach or detach what differs (no reset) */
static void apply_media(int start)
{
    struct SysMenu *m = &amic64_menu;
    int k;
    media_launchers(m);
    disk_set_follow();
    for (k = 1; k < 4; k += 2) {             /* disk, tape (the cartridge and program start things) */
        const char *want = media_field(m, k);
        if (!strcmp(want, applied[k])) continue;
        if (k == 1) {
            if (want[0]) file_system_attach_disk(8, 0, want); else file_system_detach_disk(8, 0);
        } else {
            if (want[0]) tape_image_attach(1, want); else tape_image_detach(1);
            if (want[0] && started && !start) {
                datasette_control(0, DATASETTE_CONTROL_START);   /* put in while a game runs: PLAY (its other side, or a cartridge
                                                                    made from a tape that waits for it, as Turrican II at game over) */
                Sys_Log("media: PLAY pressed on the tape");
            }
        }
        Sys_Log("media: %s %s", k == 1 ? "disk" : "tape", want[0] ? want : "(ejected)");
        strcpy(applied[k], want);
    }
    if (!start) drive_set(0);                /* Automatic goes by the disk that's in now */
    if (m->tape_rewind && m->tape[0]) datasette_control(0, DATASETTE_CONTROL_REWIND);
    m->tape_rewind = 0;
    if (strcmp(m->cart, applied[0]) && !start) {
        if (m->cart[0]) cartridge_attach_image(CARTRIDGE_CRT, m->cart);   /* resets the C64 */
        else cartridge_detach_image(0);      /* the game's own slot: -1 takes the RAM expansion out too */
        strcpy(applied[0], m->cart);
    }
    if (strcmp(m->diskb, applied[2]) && !start) {
        strcpy(applied[2], m->diskb);
        if (m->diskb[0]) autostart_autodetect(m->diskb, NULL, 0, AUTOSTART_MODE_RUN);
    }
}

/* VICE knows no such file: it only wrote that in its log, and the C64 sat at READY (a user, Dec 2026) */
static void started_ok(int r, const char *name)
{
    char msg[80];
    if (r >= 0) return;
    snprintf(msg, sizeof msg, "%.36s isn't a C64 file AmiC64 can start.", (const char *)FilePart((STRPTR)name));
    Sys_Log("power on: %s", msg);
    say(msg);
    Sys_OsdMessage("Not a C64 file");
}

/* Power ON: the model, the game's prefs, then the media from the cartridge down */
static void power_on(void)
{
    struct SysMenu *m = &amic64_menu;

    amic64_fasttape_reset();
    amic64_fastboot_cancel();                /* the last game may still be loading */
    media_launchers(m);
    disk_set_follow();                       /* before the game's name: a set goes by its first disk */
    game_prefs_apply();
    strcpy(state_game, game_name[0] ? game_name : "BASIC");
    set_model();
    drive_start = 1;
    apply_settings();
    drive_start = 0;
    {   /* a cartridge starts itself, whatever else is in; what VICE has in the slot counts, as a state brings its
           own. Slot 0 only: -1 would take the RAM expansion out as well. */
        int in = cart_getid_slotmain() != CARTRIDGE_NONE, same = in && m->cart[0] && !strcmp(m->cart, applied[0]);
        if (in && !same) cartridge_detach_image(0);
        strcpy(applied[0], m->cart);
        if (m->cart[0]) {
            if (autostart_in_progress()) autostart_reset();
            apply_media(1);
            strcpy(applied[2], m->diskb);
            if (same) machine_trigger_reset(MACHINE_RESET_MODE_POWER_CYCLE);
            else cartridge_attach_image(CARTRIDGE_CRT, m->cart);
            Sys_Log("power on: cartridge %s%s", m->cart, same ? " (still in)" : "");
            started = 1;
            return;
        }
    }
    strcpy(applied[2], m->diskb);
    if (m->diskb[0]) {
        apply_media(1);
        started_ok(autostart_autodetect(m->diskb, NULL, 0, AUTOSTART_MODE_RUN), m->diskb);
        Sys_Log("power on: program %s", m->diskb);
    } else if (m->diska[0]) {
        strcpy(applied[1], m->diska);        /* autostart attaches it */
        apply_media(1);
        /* .d64 only: on the PC test the protected .g64 originals (Gunship, Times of Lore) hang with it,
           and the others gain nothing (17 Dec 2026) */
        if (m->truedrive == 1 && m->fastload && amic64_drive_roms() && disk_is(m->diska, ".d64")) {
            amic64_fastboot_arm();           /* the first file through the virtual drive (amic64_autostart.c) */
            Sys_Log("power on: fast first load");
        }
        started_ok(autostart_autodetect(m->diska, NULL, 0, AUTOSTART_MODE_RUN), m->diska);
        Sys_Log("power on: disk %s", m->diska);
    } else if (m->tape[0]) {
        strcpy(applied[3], m->tape);
        apply_media(1);
        started_ok(autostart_autodetect(m->tape, NULL, 0, AUTOSTART_MODE_RUN), m->tape);
        Sys_Log("power on: tape %s", m->tape);
    } else {
        apply_media(1);
        machine_trigger_reset(MACHINE_RESET_MODE_POWER_CYCLE);
        Sys_Log("power on: BASIC");
    }
    started = 1;
}

/* ---- save states ---- */

static int file_exists(const char *name);

static void state_path(int slot, char *out)
{
    sprintf(out, "PROGDIR:States/%.60s.%d.vsf", state_game, slot);
}

/* the slot labels for the Project menu: whether each one holds a state of this game */
static void state_labels(struct SysMenu *m)
{
    int i;
    for (i = 0; i < SYS_STATE_SLOTS; i++) {
        char p[SYS_PATH];
        BPTR l = 0;
        state_path(i + 1, p);
        if (m->can_continue && (l = Lock((STRPTR)p, SHARED_LOCK)) != 0) {
            struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
            long n = 0;
            if (fib && Examine(l, fib)) n = fib->fib_Size;
            if (fib) FreeDosObject(DOS_FIB, fib);
            UnLock(l);
            sprintf(m->state_label[i], "Slot %d (%ld KB)", i + 1, (n + 1023) / 1024);
        } else sprintf(m->state_label[i], "Slot %d%s", i + 1, m->can_continue ? " (empty)" : "");
    }
}

/* a loaded state may be another model or SID chip, drive type or RAM expansion: the menu follows it. The SID
 * engine and what's plugged into the joystick ports are the user's here, not the state's: set again. */
static void state_sync(int waiting)          /* waiting: Automatic, and the true 1541 hadn't been needed yet */
{
    int i, chip = 0, vm = c64model_get(), v = 0, size = 0, p1 = 0, p2 = 0;
    struct SysMenu *m = &amic64_menu;
    if (resources_get_int("Drive8TrueEmulation", &v) == 0) {
        drive_tde = v != 0;
        Sys_Log("state: drive 8 is %s", v && waiting ? "the virtual one, with the true 1541 waiting" : v ? "the true 1541" : "the virtual one");
        resources_set_int("TrapDevice8", !v);     /* not in the state: with both off there's no drive 8 */
        if (v && waiting) amic64_autodrive_wait();
        if (m->truedrive != 2) m->truedrive = v && waiting ? 2 : v != 0;   /* Automatic stays: it takes any of them */
        applied_drive = m->truedrive;
    }
    if (resources_get_int("REU", &v) == 0 && resources_get_int("REUsize", &size) == 0) m->reu = applied_reu = v ? size : 0;
    if (resources_get_int("SidEngine", &v) == 0 && v != (m->sidq == 2 ? 0 : 1)) applied_sidq = -1;
    if (resources_get_int("JoyPort1Device", &p1) == 0 && resources_get_int("JoyPort2Device", &p2) == 0) {
        int dev = m->paddles == 2 ? JOYPORT_ID_MOUSE_1351 : m->paddles ? JOYPORT_ID_PADDLES : JOYPORT_ID_JOYSTICK;
        if (p1 != (!m->swapports ? dev : JOYPORT_ID_JOYSTICK) || p2 != (m->swapports ? dev : JOYPORT_ID_JOYSTICK)) applied_paddles = -1;
    }
    if (cart_getid_slotmain() == CARTRIDGE_NONE && applied[0][0]) {   /* a state without the cartridge */
        applied[0][0] = 0;
        m->cart[0] = 0;
    }
    for (i = 0; i < SYS_MODELS; i++) {
        if (vice_models[i] == vm) amic64_menu.model = applied_model = i;
    }
    if (resources_get_int("SidModel", &chip) == 0) amic64_menu.sidchip = applied_chip = chip != 0;
    m->running_model = applied_model;
    apply_settings();
}

/* <state>.disk: which disk was in drive 8 (VICE's state has the drive, not which file it was). After the name a
 * zero byte and "F" if everything the game had written was in the file when the state was saved (24 Dec 2026;
 * older versions read as far as the zero byte). 29 Dec 2026: "W" is an "F" with Automatic's true 1541 still waiting, "w"
 * the same without the "F". Loading: 1 if the file had everything, + 2 if the 1541 was waiting. */
static int state_disk(const char *state, int save)
{
    char p[SYS_PATH + 8], d[SYS_PATH];
    BPTR fh;
    LONG n;
    sprintf(p, "%s.disk", state);
    if (save) {
        DeleteFile((STRPTR)p);
        if (applied[1][0] && (fh = Open((STRPTR)p, MODE_NEWFILE)) != 0) {
            Write(fh, applied[1], (LONG)strlen(applied[1]));
            {
                int all = amic64_drive_joined() && amic64_disks_flush() == NULL;
                if (amic64_autodrive_waiting()) Write(fh, (APTR)(all ? "\0W" : "\0w"), 2);
                else if (all) Write(fh, (APTR)"\0F", 2);
            }
            Close(fh);
        }
        return 0;
    }
    if ((fh = Open((STRPTR)p, MODE_OLDFILE)) == 0) return 0;
    n = Read(fh, d, SYS_PATH - 1);
    Close(fh);
    if (n <= 0) return 0;
    d[n] = 0;
    if (strcmp(d, applied[1]) && file_exists(d)) {
        strcpy(amic64_menu.diska, d);
        disk_set_follow();
        file_system_attach_disk(8, 0, d);
        strcpy(applied[1], d);
        Sys_Log("state: disk %s back in drive 8", d);
    }
    if ((LONG)strlen(d) + 2 != n) return 0;
    return (d[n - 1] == 'F' || d[n - 1] == 'W' ? 1 : 0) + (d[n - 1] == 'W' || d[n - 1] == 'w' ? 2 : 0);
}

/* Save/Load state from the menu (15 Dec 2026: "stay in the menu"): the menu stays on screen and
 * the emulation screen shut (amic64_hold_display) while the CPU runs to the trap below, then the menu
 * comes back with the result on its status line. 1 = waiting for the trap, 2 = done. */
static int state_menu, state_wait;
static void say(const char *t);

int amic64_ui_state_back(void)
{
    if (state_menu == 1 && ++state_wait > 25) {          /* half a second and no trap: give up */
        say("The state wasn't saved or loaded: the C64 didn't get to it.");
        state_menu = 2;
    }
    return state_menu == 2;
}

/* A state goes through T: (RAM). VICE reads a state by going back to the start of the file for each
 * of its parts; on a network drawer (the NAS over SMB) every such seek reads the file through again,
 * and a 230 KB state took about 25 s to load on the A1200 (15 Dec 2026). So the drawer only sees
 * one straight read or write. */
static char state_ram[32];
static const char *state_ram_name(void)   /* T:AmiC64-state.vsf, with this copy's tag (Sys_Tag) */
{
    extern char Sys_Tag[];
    if (!state_ram[0]) sprintf(state_ram, "T:AmiC64%s-state.vsf", Sys_Tag);
    return state_ram;
}
#define STATE_RAM state_ram_name()

static int copy_whole(const char *from, const char *to)
{
    BPTR in, out;
    char *buf;
    LONG n = 0;
    int ok = 0;
    if ((buf = AllocVec(65536, MEMF_ANY)) == NULL) return 0;
    if ((in = Open((STRPTR)from, MODE_OLDFILE)) != 0) {
        if ((out = Open((STRPTR)to, MODE_NEWFILE)) != 0) {
            ok = 1;
            while (ok && (n = Read(in, buf, 65536)) > 0) ok = Write(out, buf, n) == n;
            if (n < 0) ok = 0;
            Close(out);
            if (!ok) DeleteFile((STRPTR)to);
        }
        Close(in);
    }
    FreeVec(buf);
    return ok;
}

/* VICE's trap: between two instructions, the machine state is whole */
static void state_trap(uint16_t addr, void *data)
{
    int r = (int)(long)data, slot = r & 0xff, load = (r & 0x100) != 0, disk = AMIC64_DRIVE_NOTHING;
    char path[SYS_PATH], tmp[SYS_PATH + 8], msg[48];
    unsigned long t0 = Sys_Micros(), tj;
    (void)addr;
    state_path(slot, path);
    if (load) {
        const char *from = path;
        int there = file_exists(path), saved = 0, was = amic64_autodrive_waiting();
        if (there) {
            amic64_drive_writeback();        /* the last track the game wrote, before the state's disk replaces it */
            amic64_fastboot_cancel();
            saved = state_disk(path, 0);     /* the disk that was in the drive, back in first */
            if (copy_whole(path, STATE_RAM)) from = STATE_RAM;
        }
        if (!there) sprintf(msg, "No state %d", slot);
        else if ((autostart_in_progress() ? (autostart_reset(), 0) : 0) || machine_read_snapshot((char *)from, 0) < 0) {
            sprintf(msg, "State %d refused (%d)", slot, snapshot_get_error());
            amic64_drive_rejoin(1);          /* it may have got as far as the disk */
            if (was) amic64_autodrive_wait();
        } else {
            sprintf(msg, "Loaded %d", slot);
            tj = Sys_Micros();
            disk = amic64_drive_rejoin(saved & 1);   /* VICE leaves the 1541 without its disk file (amic64_drive.c) */
            tj = Sys_Micros() - tj;
            if (disk != AMIC64_DRIVE_NOTHING) Sys_Log("state: drive 8's disk (%lu ms) %s", tj / 1000, disk == AMIC64_DRIVE_SAME ? "is the file's"
                : disk == AMIC64_DRIVE_FILE ? "was older than the file: the file's is in" : "isn't the file's: what the game saves to it isn't kept");
            vsync_set_warp_mode(0);          /* a load during the autostart: its warp ends with it */
            state_sync((saved & 2) != 0);
        }
        if (from != path) DeleteFile((STRPTR)STATE_RAM);
    } else {
        int via_ram;
        Sys_MakeDir("PROGDIR:States");
        sprintf(tmp, "%s.tmp", path);
        via_ram = machine_write_snapshot(STATE_RAM, 0, 1, 0) >= 0;
        if (via_ram) {
            if (!copy_whole(STATE_RAM, tmp)) DeleteFile((STRPTR)tmp);
            DeleteFile((STRPTR)STATE_RAM);
        }
        if (!via_ram ? machine_write_snapshot(tmp, 0, 1, 0) < 0 : !file_exists(tmp)) {
            DeleteFile((STRPTR)tmp);
            sprintf(msg, "Not saved (%d)", snapshot_get_error());
        } else {
            DeleteFile((STRPTR)path);
            if (Rename((STRPTR)tmp, (STRPTR)path)) { sprintf(msg, "Saved %d", slot); state_disk(path, 1); }
            else sprintf(msg, "Not saved: can't write");
        }
    }
    Sys_Log("state: %s (%s) in %lu ms", msg, path, (Sys_Micros() - t0) / 1000);
    if (state_menu == 1) {
        char t[96];
        if (disk == AMIC64_DRIVE_ALONE) sprintf(t, "State %d loaded, but saves to its disk won't be kept.", slot);
        else if (!strncmp(msg, "Loaded", 6)) sprintf(t, "State %d loaded. Continue plays it from there.", slot);
        else if (!strncmp(msg, "Saved", 5)) sprintf(t, "State saved in slot %d.", slot);
        else sprintf(t, "%s.", msg);
        say(t);
        state_menu = 2;
    } else {
        Sys_OsdMessage(disk == AMIC64_DRIVE_ALONE ? "Loaded: disk saves won't be kept" : msg);
    }
    amic64_host_state_done();
}

void amic64_state_request(int slot, int load)
{
    if (!started || slot < 1 || slot > SYS_STATE_SLOTS) return;
    interrupt_maincpu_trigger_trap(state_trap, (void *)(long)(slot | (load ? 0x100 : 0)));
}

/* ---- the menu ---- */

static void say(const char *t)
{
    strncpy(amic64_menu.status, t, sizeof amic64_menu.status - 1);
    amic64_menu.status[sizeof amic64_menu.status - 1] = 0;
}

void amic64_menu_run(void)
{
    struct SysMenu *m = &amic64_menu;
    char path[SYS_PATH];
    int action;

    if (amic64_onegame && started) {
        Sys_Log("ONEGAME: Help quits");
        amic64_quit(0);
        return;
    }
    amic64_host_suspend();
    if (!amic64_drive_writeback()) Sys_Log("disk: the 1541 is writing: its last track goes to the file later");
    {   /* a disk the game wrote to: back to its file now */
        const char *bad = amic64_disks_flush();
        if (bad != NULL) {
            char t[80];
            snprintf(t, sizeof t, "Not saved yet: can't write %.36s. Tried again later.", bad);
            say(t);
        }
        amic64_disks_warn = 0;
        if (!amic64_cartsave_flush()) say("The game's save isn't written yet: can't write to Saves. Tried again later.");
        amic64_cartsave_warn = 0;
    }
again:
    amic64_hold_display = 0;
    state_menu = 0;
    picks_open();
    for (;;) {
        m->can_continue = started;
        state_labels(m);
        if (!m->status[0] && m->truedrive && !amic64_drive_roms()) say(m->truedrive == 2 ? "Drive 8: no 1541 ROM in DRIVES/, so only the virtual drive."
                                                                                           : "True 1541: the drive ROMs are missing from DRIVES/.");
        action = Sys_Menu(m);
        m->rtgpref = Sys_RtgModePref;        /* picked in the menu, perhaps */
        picks_note();
        Sys_Log("menu action %d", action);
        if (action == SYS_MENU_QUIT) {
            Sys_MenuClose();
            amic64_quit(0);
            return;
        }
        if ((action == SYS_MENU_POWER || action == SYS_MENU_CONTINUE || action == SYS_MENU_RESET || action == SYS_MENU_SAVEGAME
             || action == SYS_MENU_SAVESTATE || action == SYS_MENU_LOADSTATE) && !media_zips(m)) continue;
        if (action == SYS_MENU_SAVE) {
            int keep = m->model;
            if (gb64_set >= 0 && m->model == gb64_set) m->model = gb64_user;   /* the user's model, not GameBase64's */
            copy_settings(&global, m);
            if (save_file(m, prefs_name, "prefs")) {
                saved_paddles = m->paddles;
                strcpy(m->prefs, prefs_name);
                say(m->game_prefs ? "Saved as AmiC64's prefs (the game's own settings stay too)." : "Prefs saved.");
            } else say("Prefs: could not write the file.");
            m->model = keep;
            continue;
        }
        if (action == SYS_MENU_GB64) {
            char msg[96];
            long n;
            Sys_MenuStatus("Importing GameBase64: 0%...");
            n = gb64_import(m->gb64file, GB64_DB, msg, sizeof msg, gb64_progress, NULL);
            Sys_Log("GameBase64 import of %s: %ld titles %s", m->gb64file, n, msg);
            if (n) {
                m->autovideo = 1;
                sprintf(path, "GameBase64: %ld games. PAL/NTSC follows them at Power ON.", n);
            } else sprintf(path, "GameBase64: %.60s.", msg);
            say(path);
            continue;
        }
        if (action == SYS_MENU_SAVEGAME) {
            find_game(game_name, sizeof game_name);
            if (!game_name[0]) { say("Save for game: insert a game first."); continue; }
            Sys_MakeDir("PROGDIR:Game Prefs");
            game_prefs_path(path);
            if (save_file(m, path, "settings for one game")) {
                m->game_prefs = 1;
                sprintf(path, "Saved for %.40s.", game_name);
                say(path);
            } else say("Save for game: could not write the file.");
            continue;
        }
        if (action == SYS_MENU_FORGETGAME) {
            game_prefs_path(path);
            DeleteFile((STRPTR)path);
            sprintf(path, "PROGDIR:Games/%.60s.prefs", game_name);   /* and one under the drawer's old name */
            DeleteFile((STRPTR)path);
            copy_settings(m, &global);
            rtgmode_follow(m);
            m->game_prefs = 0;
            picks_game = 0;
            picks_open();                    /* AmiC64's own settings from here, not picks for the game */
            say("This game's own settings are gone: AmiC64's prefs apply.");
            continue;
        }
        if (action == SYS_MENU_SHOT) {
            say(amic64_screenshot(path) ? path : "Screenshot: could not save it.");
            continue;
        }
        if (action == SYS_MENU_LOADSTATE) {
            state_path(m->state_slot, path);
            if (!file_exists(path)) {
                sprintf(path, "Slot %d has no state of %.40s.", m->state_slot, state_game);
                say(path);
                continue;
            }
        }
        if ((action == SYS_MENU_SAVESTATE || action == SYS_MENU_LOADSTATE) && started) {
            apply_settings();
            apply_media(0);
            picks_game |= picks_visit;
            if (!m->game_prefs) copy_settings(&global, m);
            state_menu = 1;                  /* the menu stays up; back once the trap has run */
            state_wait = 0;
            amic64_hold_display = 1;
            sprintf(path, "%s state %d...", action == SYS_MENU_LOADSTATE ? "Loading" : "Saving", m->state_slot);
            Sys_MenuStatus(path);
            amic64_state_request(m->state_slot, action == SYS_MENU_LOADSTATE);
            return;
        }
        if (action == SYS_MENU_SAVESTATE || action == SYS_MENU_LOADSTATE) {
            say("Start a game first: there's nothing to save or load into.");
            continue;
        }
        if (action == SYS_MENU_POWER) {
            Sys_MenuOpenedHook = NULL;
            power_on();
        } else {
            apply_settings();
            apply_media(0);
            if (action == SYS_MENU_RESET) {
                if (!started) power_on();
                else {
                    drive_set(1);            /* Automatic: from the beginning again */
                    machine_trigger_reset(MACHINE_RESET_MODE_RESET_CPU);
                }
            }
        }
        break;
    }
    m->mouse_picked = 0;
    if (action != SYS_MENU_POWER) picks_game |= picks_visit;     /* Continue, Reset: for the game that's running */
    if (!m->game_prefs) copy_settings(&global, m);   /* menu changes are the session's settings */
    if (!amic64_host_resume()) {
        say("The game's display didn't open: try another one under Display.");
        if (amic64_onegame) { Sys_MenuClose(); amic64_quit(20); return; }
        goto again;                          /* no screen, no Help key: back to the menu */
    }
    Sys_MenuClose();
}

/* the game's screen didn't open (amic64_host.c): the menu comes next. A one-game start has no menu to go to. */
void amic64_ui_no_display(void)
{
    if (amic64_onegame) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"AmiC64",
            (STRPTR)"The game's display didn't open.\nStart AmiC64 on its own and try another one under Display.", (STRPTR)"OK" };
        if (getenv("AMIC64_FRAMES") == NULL) EasyRequest(NULL, &es, NULL);
        amic64_quit(20);
        return;
    }
    say("The game's display didn't open: try another one under Display.");
}

/* ---- the start ---- */

static int file_exists(const char *name)
{
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    if (l) UnLock(l);
    return l != 0;
}

/* a ROM counts only at its real size: an empty or wrong file would stop VICE with no word why */
static int rom_ok(const char *name, long size)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    int ok = 0;

    if (l && fib && Examine(l, fib)) ok = fib->fib_DirEntryType < 0 && fib->fib_Size == size;
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return ok;
}

int amic64_drive_roms(void)
{
    return rom_ok("PROGDIR:DRIVES/dos1541-325302-01+901229-05.bin", 16384) || rom_ok("PROGDIR:DRIVES/dos1541ii-251968-03.bin", 16384);
}

static const char *const c64_rom_names[3] = { "kernal-901227-03.bin", "basic-901226-01.bin", "chargen-901225-01.bin" };
static const long c64_rom_sizes[3] = { 8192, 8192, 4096 };

/* the first C64 ROM missing or the wrong size, or NULL */
static const char *c64_roms_bad(void)
{
    char p[64];
    int i;

    for (i = 0; i < 3; i++) {
        sprintf(p, "PROGDIR:C64/%s", c64_rom_names[i]);
        if (!rom_ok(p, c64_rom_sizes[i])) return c64_rom_names[i];
    }
    return NULL;
}

/* One of AmiC64's game launchers (a short script beside the games: /AmiC64 ... "games/x.crt") picked in
 * place of the game itself: the game it names, found from the launcher's drawer. 1 and the game in out,
 * or 0 when it isn't a launcher. (15 Dec 2026: a launcher picked as the disk loaded nothing.) */
static int launcher_game(const char *path, char *out)
{
    static const char *exts[] = { ".d64", ".g64", ".x64", ".d71", ".d81", ".crt", ".prg", ".p00", ".t64", ".tap", ".zip", NULL };
    char buf[2048], *line, *next, *q, *e;
    BPTR fh;
    LONG n;
    int i;

    if (path == NULL || !path[0] || strrchr(FilePart((STRPTR)path), '.') != NULL) return 0;   /* launchers have no extension */
    if ((fh = Open((STRPTR)path, MODE_OLDFILE)) == 0) return 0;
    n = Read(fh, buf, sizeof buf - 1);
    Close(fh);
    if (n <= 0 || n >= (LONG)sizeof buf - 1) return 0;                          /* empty, or too big for one */
    buf[n] = 0;
    if ((LONG)strlen(buf) != n) return 0;                                       /* a NUL: a binary, not a script */
    for (line = buf; line != NULL; line = next) {
        next = strchr(line, '\n');
        if (next != NULL) *next++ = 0;
        if (line[0] == ';') continue;
        for (q = line; *q && !(toupper((unsigned char)q[0]) == 'A' && toupper((unsigned char)q[1]) == 'M' && toupper((unsigned char)q[2]) == 'I' && q[3] == 'C' && q[4] == '6' && q[5] == '4'); q++) ;
        if (!*q) continue;                                                      /* not the line that starts AmiC64 */
        while ((q = strchr(q, '"')) != NULL && (e = strchr(q + 1, '"')) != NULL) {
            *e = 0;
            for (i = 0; exts[i]; i++) {
                size_t l = strlen(q + 1), x = strlen(exts[i]);
                if (l > x && word_is(q + 1 + l - x, exts[i])) break;
            }
            if (exts[i] && strlen(path) + strlen(q + 1) + 2 < SYS_PATH) {
                if (strchr(q + 1, ':') != NULL) strcpy(out, q + 1);
                else {
                    strcpy(out, path);
                    *PathPart((STRPTR)out) = 0;
                    AddPart((STRPTR)out, (STRPTR)(q + 1), SYS_PATH);
                }
                if (file_exists(out)) {
                    Sys_Log("media: %s is a launcher: %s", path, out);
                    return 1;
                }
            }
            q = e + 1;
        }
    }
    return 0;
}

/* each media field that holds a launcher gets its game instead, in the field for that kind of game */
static void media_launchers(struct SysMenu *m)
{
    char game[SYS_PATH];
    int k;
    for (k = 0; k < 4; k++) {
        char *f = media_field(m, k);
        if (launcher_game(f, game)) {
            f[0] = 0;
            strcpy(media_field(m, media_kind(game)), game);
        } else if (f[0] && k != 2 && media_kind(f) != k) {
            /* a file loaded into the wrong slot (17 Dec 2026, A1200: a .d64 picked with the Cart's
               Load went in as a cartridge, READY): it goes where its kind belongs. The Program
               slot takes anything (autostart). */
            int to = media_kind(f);
            strcpy(game, f);
            f[0] = 0;
            strcpy(media_field(m, to), game);
            Sys_Log("media: %s moved to the %s slot", game, to == 0 ? "cartridge" : to == 1 ? "disk" : to == 2 ? "program" : "tape");
        }
    }
}

/* A .zip in a media field: the game in it goes in instead (amic64_zip.c). 0 if one can't be opened: the menu says why, and
 * the slot has again what was in it. Before anything else looks at the fields. */
static int media_zips(struct SysMenu *m)
{
    char game[SYS_PATH], msg[sizeof m->status];
    int k;
    for (k = 0; k < 4; k++) {
        char *f = media_field(m, k);
        if (launcher_game(f, game)) strcpy(f, game);
        if (amic64_zip_is(f)) {
            snprintf(msg, sizeof msg, "Opening %.60s...", (const char *)FilePart((STRPTR)f));
            Sys_MenuStatus(msg);
            if (amic64_zip_open(f, k, game, (int)sizeof game, msg, (int)sizeof msg)) {
                f[0] = 0;
                strcpy(media_field(m, media_kind(game)), game);
                if (msg[0]) say(msg);
                continue;
            }
        } else if (amic64_zip_other(f)) {
            snprintf(msg, sizeof msg, "AmiC64 opens .zip, not %.8s: unpack %.36s first.", strrchr(f, '.'), (const char *)FilePart((STRPTR)f));
        } else continue;
        Sys_Log("media: %s", msg);
        say(msg);
        strcpy(f, applied[k]);
        return 0;
    }
    return 1;
}

static void take_media(const char *name)
{
    char game[SYS_PATH];
    int k;
    char *f;
    if (launcher_game(name, game)) name = game;
    k = media_kind(name);
    f = media_field(&amic64_menu, k);
    strncpy(f, name, SYS_PATH - 1);
    f[SYS_PATH - 1] = 0;
}

/* Workbench or Shell start: the settings, the media and the words for VICE (av, n so far); returns the
 * new n, or -1 to quit with *rc */
int amic64_ui_start(int argc, char **argv, char **av, int n, int *rc)
{
    struct SysStart st;
    int wb, i, rtg = -1, nuser = 0;
    const char *bad;
    char prefs_arg[SYS_PATH] = "";
    char nomenu[4];
    char **user = malloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));   /* VICE's own words, after ours */

    defaults(&amic64_menu);
    wb = Sys_WBStart(argc, argv, &st);
    if (st.bigmenu >= 0) Sys_BigMenu = st.bigmenu;   /* the BIGMENU ToolType (BIGMENU=4:3: the 4:3 layout) */
    if (wb) {
        if (st.prefs[0]) strcpy(prefs_arg, st.prefs);
        if (st.media[0]) take_media(st.media);
        if (st.menu || !st.media[0]) want_menu = 1;
        if (st.rtg >= 0) rtg = st.rtg;
        amic64_onegame = Sys_LupaOneGame;
    } else {
        for (i = 1; i < argc; i++) {
            const char *w = argv[i], *eq = strchr(w, '=');
            if (word_is(w, "MENU")) want_menu = 1;
            else if (word_is(w, "AGA")) rtg = 0;
            else if (word_is(w, "RTG")) rtg = 1;
            else if (word_is(w, "ONEGAME")) amic64_onegame = 1;
            else if (word_is(w, "NOSOUND")) amic64_menu.sound = 0;
            else if (eq && eq - w == 5 && !strncmp(w, "PREFS", 5)) strncpy(prefs_arg, eq + 1, SYS_PATH - 1);
            else if (word_is(w, "-autostart") && i + 1 < argc) take_media(argv[++i]);
            else if (w[0] != '-' && w[0] != '+' && file_exists(w)) take_media(w);
            else if (w[0] != '-' && w[0] != '+' && (i == 1 || (argv[i - 1][0] != '-' && argv[i - 1][0] != '+'))) {
                /* not an option or an option's value: a game that isn't there (a renamed or moved file);
                 * VICE would fail its autostart and quit with no word, so the menu says so instead */
                strncpy(missing, w, SYS_PATH - 1);
                Sys_Log("start: no such file: %s", w);
            }
            else if (user != NULL) user[nuser++] = argv[i];   /* VICE's own words (tests): after ours, so they win */
        }
        if (missing[0]) want_menu = 1;
        if (!amic64_menu.cart[0] && !amic64_menu.diska[0] && !amic64_menu.diskb[0] && !amic64_menu.tape[0]
            && GetVar((STRPTR)"AMIC64_NOMENU", (STRPTR)nomenu, sizeof nomenu, 0) < 0) want_menu = 1;   /* AMIC64_NOMENU (tests): BASIC straight away */
    }
    if (prefs_arg[0]) strcpy(prefs_name, prefs_arg);
    {
        int keep_sound = amic64_menu.sound;
        if (load_file(&amic64_menu, prefs_name)) strcpy(amic64_menu.prefs, prefs_name);   /* the status line names it */
        if (!keep_sound) amic64_menu.sound = 0;
    }
    /* the screen: the icon or word, else ENV:AmiEmu/Display (Lupa), else AMIC64_DISPLAY, else AGA */
    if (rtg < 0) {
        int e = Sys_EnvDisplay();
        if (e >= 0) rtg = e == 2 ? Sys_RtgAvailable() : e;
    }
    if (rtg < 0) {
        const char *d = getenv("AMIC64_DISPLAY");
        rtg = d != NULL && (d[0] == 'R' || d[0] == 'r');
    }
    amic64_menu.rtg = rtg;
    global = amic64_menu;
    saved_paddles = amic64_menu.paddles;
    Sys_Log("start: %s, prefs %s, %s%s", wb ? "Workbench" : "Shell", prefs_name, rtg ? "RTG" : "AGA",
            amic64_onegame ? ", ONEGAME" : "");
    if ((bad = c64_roms_bad()) != NULL) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"AmiC64",
            (STRPTR)"AmiC64 needs the C64's ROMs in its C64 drawer:\nkernal-901227-03.bin (8192 bytes), basic-901226-01.bin (8192)\nand chargen-901225-01.bin (4096).\n\n%s is missing or not the right size.\nSee the ReadMe for where to get them.",
            (STRPTR)"OK" };
        Sys_Log("start: C64 ROM missing or the wrong size: %s", bad);
        EasyRequest(NULL, &es, NULL, (APTR)bad);
        *rc = 20;
        return -1;
    }
    /* VICE starts as the prefs say, so nothing has to change at the first Power ON */
    av[n++] = "-model";
    av[n++] = (char *)model_words[amic64_menu.model];
    av[n++] = "-sidengine";
    av[n++] = amic64_menu.sidq == 2 ? "0" : "1";
    av[n++] = "-sidmodel";
    av[n++] = amic64_menu.sidchip ? "1" : "0";
    av[n++] = amic64_menu.truedrive == 1 ? "-drive8truedrive" : "+drive8truedrive";   /* Automatic: at Power ON, by the disk */
    av[n++] = amic64_menu.truedrive == 1 ? "+trapdevice8" : "-trapdevice8";
    /* VICE's drive 8 is a 1541-II; with only the first 1541's ROM, make it a 1541 */
    if (!rom_ok("PROGDIR:DRIVES/dos1541ii-251968-03.bin", 16384) && rom_ok("PROGDIR:DRIVES/dos1541-325302-01+901229-05.bin", 16384)) {
        av[n++] = "-drive8type";
        av[n++] = "1541";
        Sys_Log("start: drive 8 is a 1541 (no 1541-II ROM)");
    }
#ifdef AMIC64_PPC
    amic64_ppc_hook();                       /* before VICE opens the SID */
#endif
    amic64_sid2x = sid2x_of(amic64_menu.sidq);
    if (amic64_menu.sidq == 3 && !Sys_ExactSid()) Sys_Log("sid: exact needs Emu68's PowerPC, none here: high");
    {
        const char *e = getenv("AMIC64_SID2X");   /* test switch, still wins */
        if (e != NULL && *e) amic64_sid2x = atoi(e);
    }
    for (i = 0; i < nuser; i++) {
        av[n++] = user[i];
    }
    applied_model = amic64_menu.model;
    applied_sidq = amic64_menu.sidq;
    applied_chip = amic64_menu.sidchip;
    applied_drive = amic64_menu.truedrive;
    drive_tde = amic64_menu.truedrive == 1;
    return n;
}

/* the first frame: Power ON with the media given, or the menu first */
void amic64_ui_first_frame(void)
{
    extern void amic64_trace(const char *what), amic64_trace_write(void);
    amic64_trace("first frame: settings");
    apply_settings();
    amic64_trace("first frame: settings applied, menu or Power ON next");
    amic64_trace_write();
    Sys_LogFlush();
    if (want_menu) {
        if (missing[0]) {
            const char *b = FilePart((STRPTR)missing);
            char t[80];
            snprintf(t, sizeof t, "Can't find %s", b);
            say(t);
        } else {
            say(amic64_onegame ? "Ready." : "Ready: insert a game and press Power ON.");
        }
        amic64_onegame = 0;                  /* the menu was asked for: Help comes back here */
        amic64_menu_run();
    } else if (!media_zips(&amic64_menu)) {
        amic64_onegame = 0;                  /* it can't be opened: the menu says why */
        amic64_menu_run();
    } else {
        power_on();
    }
}
