/* AmiC64 - games in .zip files: see amic64_zip.c */
#ifndef AMIC64_ZIP_H
#define AMIC64_ZIP_H

extern const char *amic64_zip_root;          /* the drawer they're unpacked in */
extern int amic64_zip_limit;

int amic64_zip_is(const char *name);         /* a .zip, by its name */
int amic64_zip_other(const char *name);      /* another kind of archive, which can't be opened */
int amic64_zip_open(const char *name, int slot, char *game, int size, char *msg, int len);
int amic64_zip_game(const char *path, char *out, int size);
int amic64_disk_mark(const char *a, const char *b, int *at, int *len);

#endif
