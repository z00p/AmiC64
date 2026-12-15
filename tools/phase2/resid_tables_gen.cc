// AmiC64 (15 Dec 2026): reSID's filter tables, worked out on the PC at build time.
//
// reSID's Filter constructor (filter8580new.cc) solves its op-amp model for both chips the first
// time a SID is made: millions of solver steps, 8 seconds of every AmiC64 start on an A1200 with a
// PiStorm. The results depend only on reSID's own constants, so this program builds them with
// reSID's own code (the copy resid_patch.cmake makes, compiled with RESID_TABLES_GEN) and writes
// them out packed (resid_tables_format.h); AmiC64's copy of the constructor unpacks them.
//
// Usage: resid_tables_gen out.c out.raw
//   out.c    the packed tables as a C array, compiled into AmiC64
//   out.raw  the tables unpacked, to compare with a dump from the Amiga (AMIC64_RESIDDUMP)
//
// GPL-2.0-or-later, as reSID.

#include <cstdio>
#include <cstdlib>
#include <vector>
#include <zlib.h>
#include "filter8580new.h"
#include "resid_tables_hook.h"

const char *rt_gen_c, *rt_gen_raw;

int rt_gen_write(rt_walk *t)
{
    std::vector<unsigned char> raw, d;
    unsigned short w, prev = 0;
    while (rt_get(t, &w)) {
        unsigned short v = (unsigned short)(w - prev);
        raw.push_back((unsigned char)(w >> 8)); raw.push_back((unsigned char)w);
        d.push_back((unsigned char)(v >> 8)); d.push_back((unsigned char)v);
        prev = w;
    }

    FILE *r = fopen(rt_gen_raw, "wb");
    if (!r || fwrite(raw.data(), 1, raw.size(), r) != raw.size() || fclose(r) != 0) return 0;

    uLongf zn = compressBound(d.size());
    std::vector<unsigned char> z(zn);
    if (compress2(z.data(), &zn, d.data(), d.size(), 9) != Z_OK) return 0;
    unsigned long crc = crc32(0L, raw.data(), (uInt)raw.size());

    FILE *c = fopen(rt_gen_c, "w");
    if (!c) return 0;
    fprintf(c, "/* made by tools/phase2/resid_tables_gen: reSID's filter tables, packed; do not edit */\n");
    fprintf(c, "const unsigned long amic64_resid_tables_raw = %luUL;\n", (unsigned long)raw.size());
    fprintf(c, "const unsigned long amic64_resid_tables_crc = 0x%08lxUL;\n", crc);
    fprintf(c, "const unsigned long amic64_resid_tables_zlen = %luUL;\n", (unsigned long)zn);
    fprintf(c, "const unsigned char amic64_resid_tables_z[] = {\n");
    for (uLongf i = 0; i < zn; i++) fprintf(c, "%u%s", z[i], (i % 24 == 23) ? ",\n" : ",");
    fprintf(c, "\n};\n");
    if (fclose(c) != 0) return 0;
    printf("resid_tables_gen: %lu bytes of tables, crc %08lx, packed to %lu bytes\n",
           (unsigned long)raw.size(), crc, (unsigned long)zn);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s out.c out.raw\n", argv[0]);
        return 1;
    }
    rt_gen_c = argv[1];
    rt_gen_raw = argv[2];
    reSID::Filter f;   // works the tables out; the constructor's amic64_resid_built() writes them
    return 0;
}
