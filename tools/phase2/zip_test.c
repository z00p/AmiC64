/* zip_test: src/amic64/amic64_zip.c on the PC (zip_test.sh).
 * zip_test open <root> <limit> <slot> <zip>: what a pick of this .zip does. zip_test fuzz <root> <zip> <n>: n damaged ones. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amic64_zip.h"

int main(int argc, char **argv)
{
    char game[256], msg[80], nm[64] = "";
    if (argc < 5) return 2;
    amic64_zip_root = argv[2];
    if (!strcmp(argv[1], "open")) {
        int r;
        amic64_zip_limit = atoi(argv[3]);
        r = amic64_zip_open(argv[5], atoi(argv[4]), game, sizeof game, msg, sizeof msg);
        if (r) amic64_zip_game(game, nm, sizeof nm);
        printf("%d|%s|%s|%s\n", r, r ? game + strlen(argv[2]) + 1 : "", nm, msg);
    } else {
        static unsigned char b[1 << 20], c[1 << 20];
        size_t n, m;
        int i, k, ok = 0, bad = 0, N = atoi(argv[4]);
        char p[300];
        FILE *f = fopen(argv[3], "rb");
        n = fread(b, 1, sizeof b, f);
        fclose(f);
        freopen("/dev/null", "w", stderr);
        srand(7);
        for (i = 0; i < N; i++) {
            memcpy(c, b, n);
            m = i % 5 == 0 ? (size_t)rand() % (n + 1) : n;
            for (k = rand() % 6 + (m == n); k > 0; k--) {
                size_t at = i % 3 ? n - 1 - (size_t)rand() % (n < 700 ? n : 700) : (size_t)rand() % n;   /* mostly in the directory */
                c[at] = rand() % 3 ? (unsigned char)rand() : rand() & 1 ? 0xff : 0;
            }
            snprintf(p, sizeof p, "%s-fuzz%d.zip", argv[2], i);   /* a drawer of its own */
            f = fopen(p, "wb"); fwrite(c, 1, m, f); fclose(f);
            if (amic64_zip_open(p, 1, game, sizeof game, msg, sizeof msg)) ok++;
            else { bad++; if (!msg[0]) { printf("no reason given\n"); return 1; } }
            remove(p);
        }
        printf("%d damaged ones: %d opened, %d refused\n", N, ok, bad);
    }
    return 0;
}
