#ifndef AMIC64_GB64_H
#define AMIC64_GB64_H
/* AmiC64 (15 Dec 2026, z00p): PAL or NTSC for each game, from the user's own copy of the
 * GameBase64 database (www.gb64.com). AmiC64 ships none of GameBase64: the user downloads it,
 * picks its .mdb file in the menu, and gb64_import reads the Games table of that Access file and
 * writes a short list (PROGDIR:GameBase64.db) of each game's title and video standard. At Power
 * ON gb64_lookup finds the game by its file name in that list.
 * Plain C, stdio only, so the PC test (tools/gb64/gb64_test.c) builds the same file. */

#define GB64_DB "PROGDIR:GameBase64.db"

/* The match key of a title or a file name: lower case, letters and digits only, no "The" at
 * either end, no bracketed parts, roman II-IV as digits, cut at a version ("v1.2") or a disk or
 * side word near the end. */
void gb64_key(const char *title, char *key, int size);

/* Reads the Games table of the GameBase64 .mdb at mdb and writes the list to out. Returns the
 * number of titles written (> 0), or 0 with the reason in msg. progress (may be NULL) is called
 * now and then with the per cent done. */
long gb64_import(const char *mdb, const char *out, char *msg, int msgsize,
	void (*progress)(int percent, void *user), void *user);

/* The video standard of the game with this file name (no drawer; the extension may be there):
 * 'P' PAL, 'N' NTSC, 'U' both (keep the user's choice), '?' its versions differ, 0 not in the
 * list (or no list). title (may be NULL) gets GameBase64's name of the game. */
int gb64_lookup(const char *db, const char *file_name, char *title, int tsize);
#endif
