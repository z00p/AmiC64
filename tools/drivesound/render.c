/* render.c: src/amic64/amic64_drivesound.c on the PC, fed by a log of log.c: the drive sound alone, as AmiC64 makes it a
 * frame at a time (444 samples at 22255 Hz), 16-bit mono to stdout.
 *   render LOG SECONDS [volume 0..4000] > drive.raw
 * Says how many frames had sound and the time it takes. */
#include "../../src/amic64/amic64_drivesound.c"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

CLOCK diskunit_clk[NUM_DISK_UNITS];
struct diskunit_context_s *diskunit_context[NUM_DISK_UNITS];

int main(int argc, char **argv)
{
    static struct diskunit_context_s u;
    static drive_t d;
    static int16_t out[444];
    FILE *f = fopen(argv[1], "r");
    long frame, frames = atol(argv[2]) * 1000000L / 19950, sounding = 0, nev = 0;
    unsigned long long dc, mc, next = 0;
    double lag = 0, first = 1;
    char k;
    int a, b, have;
    clock_t t0;

    if (f == NULL) return 1;
    diskunit_context[0] = &u; u.drives[0] = &d; u.enable = 1;
    amic64_drivesound = 1;
    if (argc > 3) amic64_drivesound_vol = atoi(argv[3]);
    /* the log's drive clock on the C64's time: how far the drive's clock is from the C64's (both from the power on) */
    while (fscanf(f, "%llu %llu %c %d %d", &dc, &mc, &k, &a, &b) == 5) {
        double l = mc / 0.985248 - (double)dc;

        if (first || l < lag) lag = l;
        first = 0;
    }
    rewind(f);
    fprintf(stderr, "the drive's clock is %.0f us behind the C64's at the least\n", lag);
    have = fscanf(f, "%llu %llu %c %d %d", &dc, &mc, &k, &a, &b) == 5;
    t0 = clock();
    for (frame = 1; frame <= frames; frame++) {
        next = (unsigned long long)frame * 19950;
        while (have && (double)dc + lag <= next) {
            diskunit_clk[0] = (CLOCK)((double)dc + lag);
            nev++;
            if (k == 'm') {
                d.byte_ready_active = a ? BRA_MOTOR_ON : 0;
                drive_sound_update(a ? DRIVE_SOUND_MOTOR_ON : DRIVE_SOUND_MOTOR_OFF, 0);
            } else {
                drive_sound_head(a, b, 0);
            }
            have = fscanf(f, "%llu %llu %c %d %d", &dc, &mc, &k, &a, &b) == 5;
        }
        diskunit_clk[0] = next;
        if (amic64_drivesound_frame(out, 444, 22255)) sounding++;
        else memset(out, 0, sizeof out);
        fwrite(out, 2, 444, stdout);
    }
    fprintf(stderr, "%ld frames, %ld with sound, %ld events, %.2f us a frame\n", frames, sounding, nev,
            (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / frames);
    return 0;
}
