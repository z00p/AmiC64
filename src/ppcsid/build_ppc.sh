#!/bin/bash
# build_ppc.sh <cfg-resid dir> <reSID dir> <resid-tables dir> <out file> <work dir>: the PowerPC program, as ppcsid_68k.c takes it in.
# Needs a 32-bit PowerPC g++ and ld (Debian/Ubuntu: g++-powerpc-linux-gnu) and python3.
set -e
S=$(cd "$(dirname "$0")" && pwd); C=$1; R=$2; T=$3; OUT=$4; W=$5; P=${PPC_PREFIX:-powerpc-linux-gnu-}
rm -rf "$W"; mkdir -p "$W"
F="-O3 -mcpu=750 -w -DNDEBUG -DVERSION=\"x\" -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-asynchronous-unwind-tables -fno-pic -fno-pie -no-pie
 -msdata=none -fno-stack-protector -fno-builtin-sqrt -fno-math-errno -fno-tree-loop-distribute-patterns -fomit-frame-pointer"
p=()
for f in $R/{dac,extfilt,envelope,voice,pot,wave,sid}.cc $T/filter8580new_amic64.cc $S/ppc_main.cc; do
	${P}g++ $F -I$S/shadow -I$S -I$C -I$R -I$S/../../tools/phase2 -c $f -o $W/$(basename $f .cc).o & p+=($!)
done
${P}gcc -c $S/ppc_start.S -o $W/ppc_start.o
for i in "${p[@]}"; do wait $i; done
${P}ld -q -nostdlib -static -T $S/ppc.ld -o $W/sid.elf $W/*.o --start-group $(${P}gcc -print-libgcc-file-name) --end-group
python3 -I $S/mkblob.py $W/sid.elf "$OUT"
