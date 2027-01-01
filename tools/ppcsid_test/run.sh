#!/bin/bash
# tools/ppcsid_test/run.sh [release build dir]: builds the PPC program and checks it on the PC against plain reSID, sample for sample,
# reads and saved states too. On Linux, with qemu-ppc-static and the PowerPC compiler. LOGS: a folder of your own logs of a game's SID writes
# (play.h has the format; ours are commercial music, so they aren't here), named as in the list at the end.
B=${1:-/root/opt-zip3}; H=$(cd "$(dirname "$0")" && pwd); S=$H/../../src/ppcsid; V=/src/vice/src; O=${OUT:-/root/ppcsid2}; L=${LOGS:-$H/../../build/sidauth/measure/pc}; FR=${FR:-500}
mkdir -p $O; cd $O; R=$B/sidbox/resid; T=$B/resid-tables; C=$B/cfg-resid
bash $S/build_ppc.sh $C $R $T $O/sid.ppc $O/ob || exit 1
g++ -O1 -w -I$H -I$C -I$R -I$H/../phase2 -I$T -o segs $H/segs.cc $R/dac.cc -fpermissive && ./segs > segs.txt || exit 1
powerpc-linux-gnu-g++ -O2 -w -static -pthread -DPPCSID_HOST -DSEGS="$(cat segs.txt)" -I$H -I$S -I$C -I$V -c $H/host.cc -o host.o &&
powerpc-linux-gnu-gcc -O2 -static -pthread -DPPCSID_HOST -I$H -I$S -I$C -I$V -c $S/ppcsid_68k.c -o cl.o && powerpc-linux-gnu-g++ -static -pthread -o host host.o cl.o || exit 1
g++ -O2 -w -DNDEBUG -DVERSION='"x"' -I$H -I$C -I$R -I$V -o ref $H/ref.cc $R/{dac,extfilt,envelope,voice,pot,wave,sid,filter8580new}.cc || exit 1
one() { ./ref $L/$1.sid $2 $3 $FR $1.$2.$3.ref 2>/dev/null; qemu-ppc-static ./host sid.ppc $T/resid_tables.raw $L/$1.sid $2 $3 $FR $1.$2.$3.ppc 2> $1.$2.$3.log
  if cmp -s $1.$2.$3.ref $1.$2.$3.ppc && [ -s $1.$2.$3.ref ]; then echo "same      $1 model $2 method $3, $(stat -c %s $1.$2.$3.ref) bytes; $(grep writes $1.$2.$3.log | sed 's/.*: //'), $(grep -o 'reads.*' $1.$2.$3.log)"; else echo "DIFFERENT $1 model $2 method $3: $(cmp $1.$2.$3.ref $1.$2.$3.ppc 2>&1)"; tail -3 $1.$2.$3.log; fi; }
export -f one; export L FR T
printf '%s\n' "Commando_hq6581 0 1" "ikplus_js 0 1" "skate_js 0 1" "briley_js 1 1" "ikplus_js 2 1" "ikplus_js 0 2" "briley_js 1 2" "Flimbos_Quest_hq6581 0 1" \
 "Commando_hq6581 0 3" "ikplus_js 0 3" "skate_js 0 3" "briley_js 1 3" "ikplus_js 2 3" "Flimbos_Quest_hq6581 0 3" "Arkanoid_hq8580 1 3" | xargs -P 3 -I{} bash -c 'one {}'
qemu-ppc-static ./host sid.ppc $T/resid_tables.raw x 0 1 1 /dev/null stall 2>&1 | tail -3
