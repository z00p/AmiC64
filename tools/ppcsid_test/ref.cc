/* the same script with plain reSID on the PC: what the PPC must give, sample for sample. VICE's own state code (sid/resid.cc's). */
#include <stdio.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "sid.h"
extern "C" {
#include "sid/sid-snapshot.h"
}
#include "play.h"
using namespace reSID;
extern "C" int rand(void) { static unsigned d = 12345; d = d * 1103515245U + 12345U; return (int)((d >> 1) & 0x7fffffff); }
extern "C" int amic64_sid_box;      /* wave.cc, as sidbox.py writes it */
static int hi, owed;                /* method 3, AmiC64's High: the SID is only run where something touches it and at the end of a frame */
static SID *s; static int two; static short in[65536]; static int nin;
static const int H[3][14] = { { 44, 11, -83, -16, 127, 18, -198, -31, 308, 54, -540, -157, 1371, 2283 }, { 1, -2, 2, -3, 3, -3, 2, 0, -4, 12, -31, 81, -280, 4537 }, { 49, 12, -92, -19, 140, 22, -219, -40, 339, 72, -588, -214, 1400, 2372 } };
static void d_init(int model, int method)
{
    static unsigned char z[sizeof(SID)] __attribute__((aligned(16)));
    memset(z, 0, sizeof z); s = new (z) SID; two = method != 2; hi = method == 3; amic64_sid_box = hi; owed = 0; nin = 25; memset(in, 0, sizeof in);
    for (int i = 0; i <= 0x18; i++) s->write(i, 0);
    s->set_chip_model(model ? MOS8580 : MOS6581); s->set_voice_mask(model == 2 ? 15 : 7); s->input(model == 2 ? -32768 : 0);
    s->enable_filter(true); s->adjust_filter_bias(model ? 0 : 0.5); s->enable_external_filter(true);
    double r = two ? 44510 : 22255; if (!s->set_sampling_parameters(985248, hi ? SAMPLE_FAST : two ? SAMPLE_INTERPOLATE : SAMPLE_RESAMPLE, r, r * 90 / 200, 0.97)) exit(4);
}
static void catch_up(void) { while (owed > 0) nin += s->clock(owed, in + nin, 65536 - nin, 1); }
static void d_reset(void) { catch_up(); s->reset(); }
static void d_write(int r, int v) { catch_up(); s->write(r, v); }
static int d_read(int r) { catch_up(); return s->read(r); }
static int d_run(int c, short *b, int, int end)
{
    owed += c;
    if (!hi || end) catch_up();
    if (!end) return 0;
    int n = 0, i = 0;
    for (; i + 27 <= nin; i += two ? 2 : 1) { double a = 0; for (int k = 0; k < 27; k++) a += (double)H[hi ? 2 : !two][k < 14 ? k : 26 - k] * in[i + k]; a = floor((a + 2048) / 4096); b[n++] = (short)(a > 32767 ? 32767 : a < -32768 ? -32768 : a); }
    memmove(in, in + i, (nin -= i) * 2); return n;
}
static void get(sid_snapshot_state_t *o) { catch_up(); SID::State t = s->read_state(); int i; memset(o, 0, sizeof *o);
    for (i = 0; i < 32; i++) o->sid_register[i] = t.sid_register[i]; o->bus_value = t.bus_value; o->bus_value_ttl = t.bus_value_ttl;
    for (i = 0; i < 3; i++) { o->accumulator[i] = t.accumulator[i]; o->shift_register[i] = t.shift_register[i]; o->rate_counter[i] = t.rate_counter[i]; o->rate_counter_period[i] = t.rate_counter_period[i]; o->exponential_counter[i] = t.exponential_counter[i]; o->exponential_counter_period[i] = t.exponential_counter_period[i]; o->envelope_counter[i] = t.envelope_counter[i]; o->envelope_state[i] = t.envelope_state[i]; o->hold_zero[i] = t.hold_zero[i]; o->envelope_pipeline[i] = t.envelope_pipeline[i]; o->shift_pipeline[i] = t.shift_pipeline[i]; o->shift_register_reset[i] = t.shift_register_reset[i]; o->floating_output_ttl[i] = t.floating_output_ttl[i]; o->pulse_output[i] = t.pulse_output[i]; }
    o->write_pipeline = t.write_pipeline; o->write_address = t.write_address; o->voice_mask = t.voice_mask; }
static void d_get(unsigned char *o) { sid_snapshot_state_t t; get(&t); state_bytes(&t, o); }
static void d_cycle_state(int model, int method) { catch_up(); SID::State t = s->read_state(); d_init(model, method); s->write_state(t); }
int main(int, char **v) { return play(v[1], atoi(v[2]), atoi(v[3]), atoi(v[4]), v[5]); }
