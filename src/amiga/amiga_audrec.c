/* Sound capture (AmiC64, 14 Dec 2026). Records the sound at three points, so a fault can be placed:
 *
 *   base-core.wav    the core's blocks as the host hands them to Sys_AudioQueue (16-bit stereo, the
 *                    unsigned 0..32383 convention made signed): is the emulation right?
 *   base-queued.wav  every block as Paula (8-bit) or AHI (16-bit) gets it, after the DC filter, the
 *                    tone and the 8-bit conversion, in order, nothing dropped or repeated: is the
 *                    conversion right?
 *   base.wav         what plays: the queued blocks put back in the order the interrupt (Paula) or the
 *                    sound hook (AHI) started them, with the blocks dropped from a full queue left out
 *                    and the block that repeats when the queue runs dry repeated: is the timing right?
 *   base.txt         rate, format, and the counts (blocks, plays, repeats, drops).
 *
 * Everything is kept in memory while it records (fast RAM; about 8 bytes a sample, 10 MB a minute at
 * 22 kHz) and written by Sys_AudioRecSave, normally at quit, so recording costs no disk time.
 * The events ('Q' queued, 'D' dropped, 'P' a new block started, 'U' the last block repeated) are
 * appended inside Disable() on the main side and from the interrupt, so their order is the real one.
 * The model is the hardware's: Paula latches the pointer written at the feed and plays it when the
 * block playing now ends; no new pointer means the same block again. A line-in recording of the real
 * output is still the final check (the analogue path, the LED filter).
 *
 * GPL-2.0-or-later, as Arnold's Amiga layer. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <proto/exec.h>

#include "amiga_sys.h"
#include "amiga_sys_priv.h"

volatile int Sys_AudioRecOn;
static int rec_fmt;                          /* 0 nothing yet, 8 Paula, 14 Paula 14-bit, 16 AHI */
static unsigned long rec_rate, rec_rate_changes;
static unsigned long rec_max;                /* stereo frames per stream */

static short *rec_core;                      /* L R, signed */
static unsigned long rec_core_n;

static unsigned char *rec_out;               /* queued blocks, bytes: 8-bit L R pairs or 16-bit L R */
static unsigned long rec_out_used, rec_out_size;
static unsigned long *rec_blk_off;
static unsigned short *rec_blk_len;          /* frames */
static unsigned long rec_blk_n, rec_blk_max;

static unsigned char *rec_ev;
static unsigned long rec_ev_n, rec_ev_max;
static unsigned long rec_pre;                /* blocks already waiting when the recording started (not recorded) */

static void rec_free(void)
{
    free(rec_core); rec_core = NULL;
    free(rec_out); rec_out = NULL;
    free(rec_blk_off); rec_blk_off = NULL;
    free(rec_blk_len); rec_blk_len = NULL;
    free(rec_ev); rec_ev = NULL;
}

int Sys_AudioRecStart(unsigned long seconds)
{
    unsigned long rate = rec_rate ? rec_rate : 22168;

    Sys_AudioRecOn = 0;
    rec_free();
    if (seconds < 1) {
        seconds = 1;
    }
    rec_max = seconds * (rate + rate / 50);
    rec_blk_max = seconds * 64 + 16;         /* blocks: up to 60 a second, and some */
    rec_ev_max = rec_blk_max * 4;
    rec_out_size = rec_max * 4 + 4096 * 4;
    rec_core = malloc(rec_max * 4);
    rec_out = malloc(rec_out_size);
    rec_blk_off = malloc(rec_blk_max * sizeof(*rec_blk_off));
    rec_blk_len = malloc(rec_blk_max * sizeof(*rec_blk_len));
    rec_ev = malloc(rec_ev_max);
    if (!rec_core || !rec_out || !rec_blk_off || !rec_blk_len || !rec_ev) {
        rec_free();
        Sys_Log("audio rec: no memory for %lu s", seconds);
        return 0;
    }
    rec_core_n = rec_out_used = rec_blk_n = rec_ev_n = 0;
    rec_fmt = 0;
    rec_rate_changes = 0;
    Disable();                               /* the queue's depth and the start, with no interrupt between */
    rec_pre = (unsigned long)Sys_AudioCount;
    Sys_AudioRecOn = 1;
    Enable();
    Sys_Log("audio rec: recording up to %lu s (%lu blocks already queued)", seconds, rec_pre);
    return 1;
}

void Sys_AudioRecStop(void)
{
    if (Sys_AudioRecOn) {
        Sys_AudioRecOn = 0;
        Sys_Log("audio rec: stopped, %lu frames", rec_core_n);
    }
}

/* ---- hooks, from amiga_audio.c ---- */

void Sys_AudioRecRate(unsigned long rate)
{
    if (rec_rate && rate != rec_rate) {
        rec_rate_changes++;
    }
    rec_rate = rate;
}

/* the core's block (Sys_AudioQueue's input: unsigned 16-bit stereo, native order) */
void Sys_AudioRecCore(const unsigned short *s16, int frames)
{
    int i;

    if (!Sys_AudioRecOn) {
        return;
    }
    if (rec_core_n + (unsigned long)frames > rec_max) {
        Sys_AudioRecStop();
        return;
    }
    for (i = 0; i < 2 * frames; i++) {
        rec_core[2 * rec_core_n + i] = (short)(((long)s16[i] - 16384) * 2 > 32767 ? 32767 : ((long)s16[i] - 16384) * 2);
    }
    rec_core_n += frames;
}

static int rec_block(int fmt, unsigned long bytes, unsigned short frames)
{
    if (!Sys_AudioRecOn) {
        return 0;
    }
    if (rec_fmt && rec_fmt != fmt) {         /* Paula <-> AHI mid-recording: stop there */
        Sys_Log("audio rec: sound output changed, recording stopped");
        Sys_AudioRecStop();
        return 0;
    }
    if (rec_blk_n >= rec_blk_max || rec_out_used + bytes > rec_out_size) {
        Sys_AudioRecStop();
        return 0;
    }
    rec_fmt = fmt;
    rec_blk_off[rec_blk_n] = rec_out_used;
    rec_blk_len[rec_blk_n] = frames;
    return 1;
}

/* a Paula block as queued: two signed 8-bit channels; returns 1 if kept (log its 'Q' then) */
int Sys_AudioRecPaula(const signed char *l, const signed char *r, int frames)
{
    int i;
    unsigned char *d;

    if (!rec_block(8, (unsigned long)frames * 2, (unsigned short)frames)) {
        return 0;
    }
    d = rec_out + rec_out_used;
    for (i = 0; i < frames; i++) {
        d[2 * i] = (unsigned char)(l[i] + 128);   /* WAV 8-bit is unsigned */
        d[2 * i + 1] = (unsigned char)(r[i] + 128);
    }
    rec_out_used += (unsigned long)frames * 2;
    rec_blk_n++;
    return 1;
}

/* a 14-bit Paula block: high bytes (volume 64) and the 6 bits below (volume 1) per side, kept as 16-bit */
int Sys_AudioRecPaula14(const signed char *lh, const signed char *ll, const signed char *rh, const signed char *rl, int frames)
{
    int i;
    unsigned char *d;

    if (!rec_block(14, (unsigned long)frames * 4, (unsigned short)frames)) {
        return 0;
    }
    d = rec_out + rec_out_used;
    for (i = 0; i < frames; i++) {
        unsigned short l = (unsigned short)((lh[i] * 64 + (ll[i] & 63)) * 4);
        unsigned short r = (unsigned short)((rh[i] * 64 + (rl[i] & 63)) * 4);

        d[4 * i] = l & 0xff; d[4 * i + 1] = l >> 8;
        d[4 * i + 2] = r & 0xff; d[4 * i + 3] = r >> 8;
    }
    rec_out_used += (unsigned long)frames * 4;
    rec_blk_n++;
    return 1;
}

/* an AHI block as queued: 16-bit stereo, native (big-endian) order */
int Sys_AudioRecAhi(const short *s, int frames)
{
    int i;
    unsigned char *d;

    if (!rec_block(16, (unsigned long)frames * 4, (unsigned short)frames)) {
        return 0;
    }
    d = rec_out + rec_out_used;
    for (i = 0; i < 2 * frames; i++) {        /* to little-endian for the WAV */
        d[2 * i] = (unsigned char)(s[i] & 0xff);
        d[2 * i + 1] = (unsigned char)((unsigned short)s[i] >> 8);
    }
    rec_out_used += (unsigned long)frames * 4;
    rec_blk_n++;
    return 1;
}

/* 'Q' 'D' 'P' 'U': inside Disable() or from the interrupt */
void Sys_AudioRecEvent(int e)
{
    if (rec_ev && rec_ev_n < rec_ev_max && (Sys_AudioRecOn || e != 'Q')) {
        rec_ev[rec_ev_n++] = (unsigned char)e;
    }
}

/* ---- saving ---- */

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; p[2] = (v >> 16) & 0xff; p[3] = (v >> 24) & 0xff;
}

static FILE *wav_open(const char *name, unsigned long rate, int bits)
{
    unsigned char h[44];
    FILE *f = fopen(name, "wb");

    if (f == NULL) {
        Sys_Log("audio rec: can't write %s", name);
        return NULL;
    }
    memcpy(h, "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0", 24);
    put32(h + 24, rate);
    put32(h + 28, rate * 2 * (bits / 8));
    h[32] = (unsigned char)(2 * (bits / 8)); h[33] = 0;
    h[34] = (unsigned char)bits; h[35] = 0;
    memcpy(h + 36, "data\0\0\0\0", 8);
    fwrite(h, 1, 44, f);
    return f;
}

static void wav_close(FILE *f, unsigned long bytes)
{
    unsigned char b[4];

    put32(b, bytes + 36);
    fseek(f, 4, SEEK_SET); fwrite(b, 1, 4, f);
    put32(b, bytes);
    fseek(f, 40, SEEK_SET); fwrite(b, 1, 4, f);
    fclose(f);
}

int Sys_AudioRecSave(const char *base)
{
    char name[160];
    FILE *f;
    unsigned long i, bytes, fb, *fifo, fh = 0, ft = 0, qi = 0;
    unsigned long plays = 0, repeats = 0, drops = 0, lost = 0, played_frames = 0, pre = rec_pre;
    long cur = -1;

    Sys_AudioRecStop();
    if (rec_core == NULL || rec_core_n == 0) {
        return 0;
    }
    fb = rec_fmt == 8 ? 2 : 4;               /* bytes per stereo frame of the output streams */

    /* the core's blocks, 16-bit little-endian */
    sprintf(name, "%s-core.wav", base);
    if ((f = wav_open(name, rec_rate, 16)) != NULL) {
        for (i = 0; i < rec_core_n * 2; i++) {
            unsigned char b[2];

            b[0] = (unsigned char)(rec_core[i] & 0xff);
            b[1] = (unsigned char)((unsigned short)rec_core[i] >> 8);
            fwrite(b, 1, 2, f);
        }
        wav_close(f, rec_core_n * 4);
    }
    if (rec_fmt) {
        /* every block queued, in order */
        sprintf(name, "%s-queued.wav", base);
        if ((f = wav_open(name, rec_rate, rec_fmt == 8 ? 8 : 16)) != NULL) {
            fwrite(rec_out, 1, rec_out_used, f);
            wav_close(f, rec_out_used);
        }
        /* as played: the events replayed against a queue of block numbers */
        fifo = malloc((rec_blk_n + 1) * sizeof(*fifo));
        sprintf(name, "%s.wav", base);
        if (fifo != NULL && (f = wav_open(name, rec_rate, rec_fmt == 8 ? 8 : 16)) != NULL) {
            bytes = 0;
            for (i = 0; i < rec_ev_n; i++) {
                switch (rec_ev[i]) {
                case 'Q':
                    if (qi < rec_blk_n) {
                        fifo[ft++] = qi++;
                    }
                    break;
                case 'D':
                    if (pre > 0) {           /* a block from before the recording */
                        pre--;
                    } else if (fh < ft) {
                        fh++;
                    }
                    drops++;
                    break;
                case 'P':
                    if (pre > 0) {           /* a block from before the recording starts: not in the file */
                        pre--;
                        cur = -1;
                        break;
                    }
                    if (fh < ft) {
                        cur = (long)fifo[fh++];
                        plays++;
                    } else if (cur >= 0) {
                        lost++;          /* a start with no block we recorded (the end) */
                        continue;
                    }
                    /* fall through */
                case 'U':
                    if (cur < 0) {
                        break;
                    }
                    if (rec_ev[i] == 'U') {
                        repeats++;
                    }
                    fwrite(rec_out + rec_blk_off[cur], 1, (size_t)rec_blk_len[cur] * fb, f);
                    bytes += (unsigned long)rec_blk_len[cur] * fb;
                    played_frames += rec_blk_len[cur];
                    break;
                }
            }
            wav_close(f, bytes);
        }
        free(fifo);
    }
    sprintf(name, "%s.txt", base);
    if ((f = fopen(name, "w")) != NULL) {
        fprintf(f, "output %s, %lu Hz%s\n", rec_fmt == 16 ? "AHI 16-bit" : rec_fmt == 14 ? "Paula 14-bit" : rec_fmt == 8 ? "Paula 8-bit" : "none",
                rec_rate, rec_rate_changes ? " (the rate changed while recording)" : "");
        fprintf(f, "core frames %lu (%.2f s)\n", rec_core_n, rec_rate ? (double)rec_core_n / rec_rate : 0.0);
        fprintf(f, "blocks queued %lu, played %lu, repeated (queue empty) %lu, dropped (queue full) %lu, starts past the end %lu\n",
                rec_blk_n, plays, repeats, drops, lost);
        fprintf(f, "played frames %lu (%.2f s)\n", played_frames, rec_rate ? (double)played_frames / rec_rate : 0.0);
        fprintf(f, "events %lu of %lu kept\n", rec_ev_n, rec_ev_max);
        fclose(f);
    }
    Sys_Log("audio rec: saved %s (.wav, -queued, -core, .txt): %lu blocks, %lu repeats, %lu drops",
            base, rec_blk_n, repeats, drops);
    rec_free();
    return 1;
}
