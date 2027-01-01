/* one script for host.cc (the PPC way) and ref.cc (plain reSID) */
static void d_init(int model, int method); static void d_reset(void); static void d_write(int r, int v); static int d_read(int r);
static int d_run(int cycles, short *b, int room, int frame_end); static void d_get(unsigned char *o); static void d_cycle_state(int model, int method);
#define STB 96
static void state_bytes(const sid_snapshot_state_t *s, unsigned char *o)
{
    int i, k = 0;
    memset(o, 0, STB);
    for (i = 0; i < 32; i++) o[k++] = s->sid_register[i];
    o[k++] = s->bus_value; o[k++] = s->bus_value_ttl >> 8; o[k++] = s->bus_value_ttl;
    for (i = 0; i < 3; i++) { o[k++] = s->accumulator[i] >> 16; o[k++] = s->accumulator[i] >> 8; o[k++] = s->accumulator[i]; o[k++] = s->shift_register[i] >> 16; o[k++] = s->shift_register[i] >> 8; o[k++] = s->shift_register[i];
        o[k++] = s->rate_counter[i] >> 8; o[k++] = s->rate_counter[i]; o[k++] = s->rate_counter_period[i]; o[k++] = s->exponential_counter[i]; o[k++] = s->exponential_counter_period[i]; o[k++] = s->envelope_counter[i]; o[k++] = s->envelope_state[i]; o[k++] = s->hold_zero[i]; o[k++] = s->envelope_pipeline[i]; o[k++] = s->shift_pipeline[i]; o[k++] = s->pulse_output[i] >> 4; }
    o[k++] = s->write_pipeline; o[k++] = s->write_address; o[k++] = s->voice_mask;
}
static int play(const char *log, int model, int method, int frames, const char *out)
{
    enum { F = 19656 };
    static short b[8192]; unsigned char st[STB], le[4], rd; int have, f, n;
    FILE *l = fopen(log, "rb"), *o = fopen(out, "wb"); unsigned long long now = 0, next, ev = 0; unsigned e[2], q[40], base = 0, k = 0;
    if (!l || !o) return 3;
#define LE() (have = fread(le, 1, 4, l) == 4, e[0] = le[0] | le[1] << 8 | le[2] << 16 | (unsigned)le[3] << 24, have = have && fread(le, 1, 4, l) == 4, e[1] = le[0] | le[1] << 8, e[0] -= base)
#define PUT() do { int i_; for (i_ = 0; i_ < n; i_++) { fputc(b[i_] >> 8, o); fputc(b[i_] & 255, o); } } while (0)
    /* from where the music starts: 30 writes within two frames */
    for (LE(); have && (k < 30 || e[0] - q[k % 30] > 2 * F); k++) { q[k % 30] = e[0]; LE(); }
    base = e[0]; e[0] = 0;
    d_init(model, method); d_reset();
    for (f = 0; f < frames; f++) {
        unsigned long long end = (unsigned long long)(f + 1) * F, line = now;
        while (now < end) {
            next = line + 1008 < end ? line + 1008 : end;
            if (have && e[0] < next) {
                unsigned long long at = e[0] > now ? e[0] : now;
                n = d_run((int)(at - now), b, 8192, 0); now = at;
                d_write((e[1] >> 8) & 31, e[1] & 255); LE(); ev++;
                if (ev % 7 == 0) { rd = d_read(27 + (ev / 7 & 1)); fputc(0, o); fputc(rd, o); }
                continue;
            }
            n = d_run((int)(next - now), b, 8192, next == end); now = line = next;
            if (next == end) PUT();
        }
        if (f == frames / 2) { d_get(st); fwrite(st, 1, STB, o); d_cycle_state(model, method); d_get(st); fwrite(st, 1, STB, o); }
    }
    d_get(st); fwrite(st, 1, STB, o); fclose(o); fclose(l);
    fprintf(stderr, "%s model %d method %d: %d frames, %llu writes\n", log, model, method, frames, ev);
    return 0;
}
