#!/bin/bash
# drive_state_test.sh <x64-drvtest> <out dir>: what a True 1541 disk has in it after saves and state loads
# (src/amic64/amic64_drive.c). BASIC programs saved at the prompt; d64check.py follows every block. ~20 s.
B="$1"; O="$2"; H="$(cd "$(dirname "$0")" && pwd)"
[ -x "$B" ] && [ -n "$O" ] || { echo "usage: $0 <x64-drvtest> <out dir>"; exit 2; }
mkdir -p "$O"; cd "$O" || exit 1
rm -f ./*.d64 ./*.vsf ./*.txt
fail=0
sv() { local u="$1$1$1$1$1$1"; echo "type:new_10 rem ${u}_save'$1',8_"; }
run() {   # name script
	local h; h=$(mktemp -d)
	python3 -I "$H/d64check.py" blank "$1.d64"
	HOME=$h DST_IMAGE="$1.d64" DST_SCRIPT="$2" timeout 100 "$B" +logcolorize -seed 1 -warp -sounddev dummy -drive8truedrive \
		-drive8type 1541 +trapdevice8 -attach8rw -8 "$1.d64" > "$1.txt" 2>&1
	rm -rf "$h"
}
want() {   # image, what the check says (without the size)
	local got; got=$(python3 -I "$H/d64check.py" list "$1.d64")
	if [ "${got% size *}" = "$2" ]; then echo "ok    $1: $got"; else echo "WRONG $1: $got (wanted $2)"; fail=1; fi
}
A="200:$(sv a)"
run old   "$A;900:save:old.vsf;950:load:old.vsf;1000:$(sv b);1900:quit" &
run same  "$A;900:save:same.vsf;950:load1:same.vsf;1000:$(sv b);1900:quit" &
run newer "$A;900:save:newer.vsf;950:$(sv b);1700:load1:newer.vsf;1750:$(sv c);2600:quit" &
run alone "$A;900:save:alone.vsf;950:$(sv b);1700:load0:alone.vsf;1750:$(sv c);2600:quit" &
wait
run menu  "$A;900:copy:menu-before.d64;910:back;920:copy:menu-after.d64;930:quit" &
# a state in the middle of the save, and on from there
for f in 300 330 360 400; do run "mid$f" "$A;$f:save:mid$f.vsf;1000:load1:mid$f.vsf;1900:$(sv b);2700:quit" & done
wait
# and one loaded straight back, at every frame of a save: some fall in the middle of a sector being written
n=0
for f in $(seq 345 1 405); do
	run "now$f" "$A;$f:save:now$f.vsf;$((f + 1)):load1:now$f.vsf;1000:$(sv b);1800:quit" &
	n=$((n + 1)); [ $((n % 4)) = 0 ] && wait
done
wait
grep -h "dst: .*load" [a-m]*.txt newer.txt old.txt same.txt
want old "OK a:1"           # 1.2.1: b never got there
want same "OK a:1 b:1"
want newer "OK a:1 b:1 c:1"
want alone "OK a:1 b:1"
want menu-after "OK a:1"
echo "      menu-before: $(python3 -I "$H/d64check.py" list menu-before.d64)"
for f in 300 330 360 400; do want "mid$f" "OK a:1 b:1"; done
w=0 m=0
for f in $(seq 345 1 405); do
	grep -q "save.*writing" "now$f.txt" && w=$((w + 1))
	got=$(python3 -I "$H/d64check.py" list "now$f.d64")
	[ "${got% size *}" = "OK a:1 b:1" ] && m=$((m + 1)) || { echo "WRONG now$f: $got $(grep -h dst: "now$f.txt" | tr '\n' ' ')"; fail=1; }
done
echo "states loaded straight back during a save: $m of 61 right, $w of them caught the 1541 writing"
exit $fail
