/* AmiC64's exact SID on Emu68's PowerPC (1 Jan 2027). GPL-2.0-or-later, as reSID.
 *
 * The 68k runs the C64, the PPC runs reSID one cycle at a time, both at once. They share this block of memory and nothing
 * else: no library is called while they work. Everything is 32-bit and big-endian on both, so neither has to translate.
 *
 *   68k                                          PPC
 *   posts events: "after this many cycles,       waits for head to move, asleep; runs the SID up to
 *   write this register" ... head++              each event, does it ... tail++
 *   carries on with the C64                      puts samples into out[], out_head += n
 *   at the end of a frame, or when a game reads a SID register: waits until tail == head
 *
 * Each side writes only its own cache lines. Ordering: 68k NOP (Emu68: a full barrier), PPC sync. */
#ifndef AMIC64_PPCSID_H
#define AMIC64_PPCSID_H
typedef unsigned int u32;

enum {
    EV_RUN = 1,     /* only the cycles; + 1: the end of a frame */
    EV_WRITE,       /* reg << 8 | value */
    EV_READ,        /* reg; the answer in reply */
    EV_RESET,
    EV_INIT,        /* a new SID from init */
    EV_GETSTATE,    /* the SID's state into state[] */
    EV_SETSTATE,
    EV_QUIT
};
#define EV_N 2048           /* events the ring holds; a power of 2 */
#define OUT_N 8192          /* samples: 18 PAL frames; a power of 2 */
#define SEG_N 40            /* resid_tables_format.h's rt_walk */

struct ps_init {
    u32 model;              /* VICE's SidModel: 0 6581, 1 8580, 2 8580 + digi boost */
    u32 filters, raw;
    int bias_mv;
    u32 clock_hz, speed;    /* speed: the output rate */
    u32 passband, gain;     /* per cent */
    u32 method;             /* Exact: 1 interpolate at twice the rate, then 2:1; 2 resample to the output rate. 3: High, as the 68k makes it */
    u32 regs[32];
};

/* a state as VICE's snapshot has it (sid_snapshot_state_t), one word each: see ps_state.h */
#define PS_STATE_N 128

struct ps_shared {
    volatile u32 head;      u32 p0[31];     /* 68k: events posted */
    volatile u32 tail;                      /* PPC: events done */
    volatile u32 out_head;                  /* PPC: samples made */
    volatile u32 reply;
    volatile u32 alive;                     /* PPC: 1 in its loop, 2 left */
    volatile u32 ok;                        /* PPC: the last EV_INIT worked */
    volatile u32 busy;                      /* PPC: time base ticks (54 MHz) spent on events */
    u32 p1[26];
    volatile u32 out_tail;  u32 p2[31];     /* 68k: samples taken */
    struct { u32 what, cycles; } ev[EV_N];  /* what: EV_ << 24 | reg << 8 | value */
    short out[OUT_N];
    struct ps_init init;
    u32 state[PS_STATE_N];
    u32 nseg;                               /* reSID's filter tables, where the 68k has them */
    struct { u32 p, bytes; } seg[SEG_N];
};

/* the PPC program as mkblob.py packs it */
#define BLOB_MAGIC 0x50534931u
struct ps_blob { u32 magic, image, bss, entry, mboxp, n32, nha; };
#endif
