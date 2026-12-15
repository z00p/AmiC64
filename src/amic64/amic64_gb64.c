/* AmiC64 (15 Dec 2026, z00p): PAL or NTSC for each game from the user's own GameBase64
 * database (see amic64_gb64.h). The .mdb reader knows only what the Games table needs: Access
 * 2000+ ("Jet 4") files with 4096-byte pages, the table's definition and its data pages, and
 * plain and compressed Unicode text. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amic64_gb64.h"

#define PG 4096
#define MAXCOLS 256

static unsigned g16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned long g32(const unsigned char *p)
{
	return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* ---- the match key ---- */

/* Latin-1 0xC0-0xFF without their accents (space: not a letter) */
static const char fold_hi[] = "aaaaaaaceeeeiiiidnooooo ouuuuy saaaaaaaceeeeiiiidnooooo ouuuuy y";

void gb64_key(const char *title, char *key, int size)
{
	char w[24][32];
	int n = 0, len = 0, depth = 0, i, k = 0;
	const unsigned char *s = (const unsigned char *)title;
	for (;; s++) {
		int c = *s;
		if (c >= 'A' && c <= 'Z') c += 32;
		else if (c >= 0xC0) c = fold_hi[c - 0xC0];
		if (c == '(' || c == '[' || c == '{') depth++;
		else if ((c == ')' || c == ']' || c == '}') && depth) { depth--; c = ' '; }
		if (depth && c) continue;   /* the end of the text ends an open bracket too */
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
			if (n < 24 && len < 31) w[n][len++] = (char)c;
			continue;
		}
		if (len) { w[n][len] = 0; n++; len = 0; }
		if (c == '&' && n < 24) strcpy(w[n++], "and");
		if (c == 0 || n >= 24) break;
	}
	for (i = 1; i < n; i++) {   /* a version ("v1", "v1.2"): the rest isn't the title */
		const char *p = w[i];
		if (p[0] == 'v' && p[1] >= '0' && p[1] <= '9') { n = i; break; }
	}
	for (i = 1; i < n; i++)     /* "Disk 1", "Side A" in the last two words */
		if (i >= n - 2 && (!strcmp(w[i], "disk") || !strcmp(w[i], "disc") || !strcmp(w[i], "side"))) { n = i; break; }
	i = 0;
	if (n > 1 && !strcmp(w[n - 1], "the")) n--;
	if (n > 1 && !strcmp(w[0], "the")) i = 1;
	for (; i < n; i++) {
		const char *p = w[i];
		if (!strcmp(p, "ii")) p = "2";
		else if (!strcmp(p, "iii")) p = "3";
		else if (!strcmp(p, "iv")) p = "4";
		while (*p && k < size - 1) key[k++] = *p++;
	}
	key[k] = 0;
}

/* ---- the .mdb reader ---- */

struct col { int type, num, varnum, fixed, fixoff, size, fixord; char name[32]; };
struct tdef { int ncols, nvar; struct col c[MAXCOLS]; };

static long at = -1;   /* where the file is: page reads in a row don't seek (a network drive reads on at a seek) */
static int read_page(FILE *f, unsigned long pg, unsigned char *buf)
{
	long want = (long)(pg * PG);
	if (want != at && fseek(f, want, SEEK_SET) != 0) { at = -1; return 0; }
	if (fread(buf, 1, PG, f) != PG) { at = -1; return 0; }
	at = want + PG;
	return 1;
}

/* Jet 4 text: UTF-16LE, or "compressed" (FF FE, then one byte a character, 00 switches) */
static void text(const unsigned char *p, int n, char *out, int size)
{
	int k = 0, comp = 0, i = 0;
	if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) { comp = 1; i = 2; }
	while (i < n && k < size - 1) {
		unsigned c;
		if (comp) {
			if (p[i] == 0) { comp = 0; i++; continue; }
			c = p[i++];
		} else {
			if (i + 1 >= n) break;
			c = g16(p + i); i += 2;
		}
		out[k++] = (char)(c < 256 ? c : '?');
	}
	out[k] = 0;
}

/* the definition of the table whose first definition page is pg; 1 if it has the wanted columns */
static int read_tdef(FILE *f, unsigned long pg, struct tdef *t, int *name_ix, int *pal_ix)
{
	unsigned char page[PG];
	unsigned char *b = malloc(16 * PG);
	long len = 0, pos;
	unsigned long next = pg;
	int i, nidx, steps = 0, ok = 0;
	if (!b) return 0;
	while (next && steps++ < 16) {
		if (!read_page(f, next, page) || page[0] != 2) break;
		if (len == 0) { memcpy(b, page, PG); len = PG; }
		else { memcpy(b + len, page + 8, PG - 8); len += PG - 8; }
		next = g32(page + 4);
	}
	if (len < 63) goto out;
	t->ncols = (int)g16(b + 45);
	t->nvar = (int)g16(b + 43);
	nidx = (int)g32(b + 51);
	if (t->ncols <= 0 || t->ncols > MAXCOLS || nidx < 0 || nidx > 1000) goto out;
	pos = 63 + 12L * nidx;
	if (pos + 25L * t->ncols > len) goto out;
	for (i = 0; i < t->ncols; i++) {
		const unsigned char *c = b + pos + 25 * i;
		struct col *k = &t->c[i];
		k->type = c[0];
		k->num = (int)g16(c + 5);
		k->varnum = (int)g16(c + 7);
		k->fixed = c[15] & 1;
		k->fixoff = (int)g16(c + 21);
		k->size = (int)g16(c + 23);
		k->name[0] = 0;
	}
	pos += 25L * t->ncols;
	for (i = 0; i < t->ncols; i++) {
		int n;
		if (pos + 2 > len) goto out;
		n = (int)g16(b + pos);
		if (n > 128 || pos + 2 + n > len) goto out;
		text(b + pos + 2, n, t->c[i].name, sizeof t->c[i].name);
		pos += 2 + n;
	}
	for (i = 0; i < t->ncols; i++) {   /* the place of each fixed column among the fixed ones */
		int j, o = 0;
		for (j = 0; j < t->ncols; j++) if (t->c[j].fixed && t->c[j].num < t->c[i].num) o++;
		t->c[i].fixord = o;
	}
	*name_ix = *pal_ix = -1;
	for (i = 0; i < t->ncols; i++) {
		if (!strcmp(t->c[i].name, "Name") && t->c[i].type == 0x0A) *name_ix = i;
		if (!strcmp(t->c[i].name, "V_PalNTSC") && t->c[i].type == 0x04 && t->c[i].fixed) *pal_ix = i;
	}
	ok = *name_ix >= 0 && *pal_ix >= 0;
out:
	free(b);
	return ok;
}

/* the bytes of column k in the row p[0..len-1]; NULL if it's null or not in the row */
static const unsigned char *field(const struct tdef *t, const struct col *k, const unsigned char *p, int len, int *size)
{
	int cols, mask, vcols = 0, end = len - 1, start, nextoff;
	const unsigned char *nulls;
	if (len < 3) return NULL;
	cols = (int)g16(p);
	mask = (cols + 7) / 8;
	if (end - mask - 1 < 2) return NULL;
	nulls = p + end - mask + 1;
	if (k->num / 8 >= mask || !((nulls[k->num / 8] >> (k->num % 8)) & 1)) return NULL;
	if (t->nvar > 0) vcols = (int)g16(p + end - mask - 1);
	if (k->fixed) {
		if (k->fixord >= cols - vcols) return NULL;
		start = k->fixoff + 2;
		*size = k->size;
	} else {
		int at = end - mask - 3 - k->varnum * 2;
		if (k->varnum >= vcols || at - 2 < 0) return NULL;
		start = (int)g16(p + at);
		nextoff = (int)g16(p + at - 2);
		*size = nextoff - start;
	}
	if (start < 2 || *size < 0 || start + *size > len) return NULL;
	return p + start;
}

struct ent { char *key, *name; char v; };
static struct ent *ents;
static long nents, maxents;

static void add(const char *name, long v)
{
	char key[64];
	char c = v == 0 || v == 3 ? 'P' : v == 2 ? 'N' : v == 1 ? 'U' : 0;
	struct ent *e;
#ifdef GB64_DUMP
	fprintf(stderr, "%s\t%ld\n", name, v);
#endif
	if (!c || !name[0]) return;
	gb64_key(name, key, sizeof key);
	if (!key[0]) return;
	if (nents == maxents) {
		long m = maxents ? maxents * 2 : 4096;
		struct ent *x = realloc(ents, (size_t)m * sizeof *x);
		if (!x) return;
		ents = x; maxents = m;
	}
	e = &ents[nents];
	e->key = malloc(strlen(key) + strlen(name) + 2);
	if (!e->key) return;
	strcpy(e->key, key);
	e->name = e->key + strlen(key) + 1;
	strcpy(e->name, name);
	e->v = c;
	nents++;
}

static void row(const struct tdef *t, int ni, int pi, const unsigned char *p, int len)
{
	int ns, ps;
	const unsigned char *n = field(t, &t->c[ni], p, len, &ns), *v = field(t, &t->c[pi], p, len, &ps);
	char name[256];
	if (!n || !v || ps != 4) return;
	text(n, ns, name, sizeof name);
	add(name, (long)g32(v));
}

static int cmp(const void *a, const void *b)
{
	const struct ent *x = a, *y = b;
	int d = strcmp(x->key, y->key);   /* then by name: the same order on every machine */
	if (!d) d = strcmp(x->name, y->name);
	return d ? d : x->v - y->v;
}

static void clear(void)
{
	long i;
	for (i = 0; i < nents; i++) free(ents[i].key);
	free(ents);
	ents = NULL; nents = maxents = 0;
}

long gb64_import(const char *mdb, const char *out, char *msg, int msgsize,
	void (*progress)(int percent, void *user), void *user)
{
	FILE *f = fopen(mdb, "rb"), *o;
	unsigned char *page = malloc(PG), *other = malloc(PG);
	struct tdef *t = malloc(sizeof *t);
	unsigned long pages, pg, tpg = 0;
	int ni = -1, pi = -1, last = -1;
	long written = 0, i;
	msg[0] = 0;
	at = -1;
	if (!f || !page || !other || !t) { snprintf(msg, msgsize, "can't open that file"); goto out; }
	setvbuf(f, NULL, _IOFBF, 32768);
	if (!read_page(f, 0, page) || memcmp(page + 4, "Standard Jet DB", 15) || page[0x14] < 1) {
		snprintf(msg, msgsize, "that isn't a GameBase64 database (.mdb)");
		goto out;
	}
	fseek(f, 0, SEEK_END);
	pages = (unsigned long)ftell(f) / PG;
	at = -1;
	for (pg = 1; pg < pages && !tpg; pg++)   /* the Games table: the definition with its columns */
		if (read_page(f, pg, page) && page[0] == 2 && page[1] == 1
			&& read_tdef(f, pg, t, &ni, &pi)) tpg = pg;
	if (!tpg) { snprintf(msg, msgsize, "no GameBase64 Games table in that file"); goto out; }
	for (pg = 1; pg < pages; pg++) {
		int nrows, r;
		if (progress && (int)(pg * 100 / pages) != last) progress(last = (int)(pg * 100 / pages), user);
		if (!read_page(f, pg, page) || page[0] != 1 || g32(page + 4) != tpg) continue;
		nrows = (int)g16(page + 12);
		for (r = 0; r < nrows && 14 + 2 * r + 1 < PG; r++) {
			unsigned off = g16(page + 14 + 2 * r);
			int start = (int)(off & 0x1FFF), end = r == 0 ? PG : (int)(g16(page + 12 + 2 * r) & 0x1FFF);
			if (off & 0x4000) continue;            /* deleted */
			if (end <= start) continue;
			if (off & 0x8000) {                    /* moved: page and row number of where it is */
				unsigned long where = g32(page + start);
				unsigned long opg = where >> 8;
				int orow = (int)(where & 0xFF), on, os, oe;
				if (end - start < 4 || opg >= pages || !read_page(f, opg, other)) continue;
				on = (int)g16(other + 12);
				if (orow >= on) continue;
				os = (int)(g16(other + 14 + 2 * orow) & 0x1FFF);
				oe = orow == 0 ? PG : (int)(g16(other + 12 + 2 * orow) & 0x1FFF);
				if (oe > os) row(t, ni, pi, other + os, oe - os);
				continue;
			}
			row(t, ni, pi, page + start, end - start);
		}
	}
	if (!nents) { snprintf(msg, msgsize, "no games in that database"); goto out; }
	qsort(ents, (size_t)nents, sizeof *ents, cmp);
	o = fopen(out, "w");
	if (!o) { snprintf(msg, msgsize, "can't write %s", out); goto out; }
	fprintf(o, "; AmiC64: PAL or NTSC for each game, made from your own copy of GameBase64\n"
		"; (www.gb64.com) by Import GameBase64 in the menu. It's GameBase64's data: keep it to\n"
		"; yourself (the GameBase64 licence). Lines: key, P/N/U/?, GameBase64's name.\n");
	for (i = 0; i < nents; ) {
		long j = i;
		int p = 0, n = 0;
		while (j < nents && !strcmp(ents[j].key, ents[i].key)) {
			if (ents[j].v == 'P') p = 1;
			if (ents[j].v == 'N') n = 1;
			j++;
		}
		fprintf(o, "%s\t%c\t%s\n", ents[i].key, p && n ? '?' : n ? 'N' : p ? 'P' : 'U', ents[i].name);
		written++;
		i = j;
	}
	if (fclose(o) != 0) { snprintf(msg, msgsize, "can't write %s", out); written = 0; }
out:
	clear();
	if (f) fclose(f);
	free(page); free(other); free(t);
	return written;
}

/* ---- the lookup ---- */

int gb64_lookup(const char *db, const char *file_name, char *title, int tsize)
{
	char base[256], k[3][64], line[400];
	const char *rest;
	char *dot, *dash;
	int found[3] = { 0, 0, 0 }, nk = 1, i;
	char tt[3][128];
	FILE *f;
	if (title && tsize > 0) title[0] = 0;
	strncpy(base, file_name, sizeof base - 1); base[sizeof base - 1] = 0;
	if ((dot = strrchr(base, '.')) != NULL && dot != base && strlen(dot) <= 4) *dot = 0;
	gb64_key(base, k[0], sizeof k[0]);
	rest = base;   /* "014 - Galencia (2018)": a set's number in front */
	{
		const char *p = base;
		while (*p >= '0' && *p <= '9') p++;
		if (p != base && p[0] == ' ' && p[1] == '-' && p[2] == ' ') rest = p + 3;
	}
	if (rest != base) gb64_key(rest, k[nk++], sizeof k[0]);
	if ((dash = strstr(rest, " - ")) != NULL) {   /* "Last Ninja 2 - Back with a Vengeance" */
		char sub[256];
		size_t n = (size_t)(dash - rest);
		if (n >= sizeof sub) n = sizeof sub - 1;
		memcpy(sub, rest, n); sub[n] = 0;
		gb64_key(sub, k[nk++], sizeof k[0]);
	}
	if (!k[0][0] || (f = fopen(db, "r")) == NULL) return 0;
	setvbuf(f, NULL, _IOFBF, 16384);
	while (fgets(line, sizeof line, f)) {
		char *t1, *t2, *e;
		int past = 1;
		if (line[0] == ';' || (t1 = strchr(line, '\t')) == NULL) continue;
		*t1 = 0;
		for (i = 0; i < nk; i++) if (!found[i] && strcmp(line, k[i]) <= 0) past = 0;
		if (past) break;   /* the list is in key order: the rest come after every key */
		for (i = 0; i < nk; i++) {
			if (found[i] || strcmp(line, k[i])) continue;
			found[i] = (unsigned char)t1[1];
			t2 = strchr(t1 + 1, '\t');
			tt[i][0] = 0;
			if (t2) {
				strncpy(tt[i], t2 + 1, sizeof tt[i] - 1); tt[i][sizeof tt[i] - 1] = 0;
				if ((e = strpbrk(tt[i], "\r\n")) != NULL) *e = 0;
			}
		}
		if (found[0]) break;
	}
	fclose(f);
	for (i = 0; i < nk; i++)
		if (found[i]) {
			if (title && tsize > 0) { strncpy(title, tt[i], (size_t)tsize - 1); title[tsize - 1] = 0; }
			return found[i];
		}
	return 0;
}
