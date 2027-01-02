#!/bin/bash
# the pad rules on a PC, and fakepad for the Amiga (into the folder given)
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -r "$T"' EXIT
mkdir -p $T/exec; touch $T/exec/types.h $T/exec/semaphores.h
gcc -g -Wall -Wno-unused -fsanitize=address,undefined -DUNIPAD_TEST -DSOUNDMENU -I$T -I$R/src/amiga -o $T/t $R/tools/unipad/logic_test.c && $T/t
[ -z "$1" ] || { /opt/amiga/bin/m68k-amigaos-gcc -noixemul -m68020 -O2 -Wall -o "$1/fakepad" $R/tools/unipad/fakepad.c; ls -l "$1/fakepad"; }
